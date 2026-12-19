#include "Graphics.h"
#include <algorithm>
#include <iostream>
#include <iomanip>
#include <sstream>

namespace gbemu {

namespace { // Anonymous Namespace
unsigned char tilePixel(const unsigned char *row, unsigned x) {
    // The first byte contains the low plane, leftmost pixel in bit 7.
    const unsigned shift = 7 - x;
    return ((row[0] >> shift) & 1) | (((row[1] >> shift) & 1) << 1);
}

void handle_tile(const unsigned char tile[16],
                 unsigned char buf[256][256],
                 int tile_index) {
    const int y = (tile_index / 32) * 8;
    const int x = (tile_index % 32) * 8;
    for (int row = 0; row < 8; ++row)
        for (int col = 0; col < 8; ++col)
            buf[y + row][x + col] = tilePixel(tile + 2 * row, col);
}

bool is_set(int reg, int i) {
    return (((0x1 << i) & reg) != 0);
}

} // Close Anonymous namespace

Graphics::Graphics(Display display)
: IGraphics(), d_VRAM()
, d_OAM()
{
    d_master_palette[0] = 0xFFFFFFFF;
    d_master_palette[1] = 0xAAAAAAFF;
    d_master_palette[2] = 0x555555FF;
    d_master_palette[3] = 0x000000FF;

    if (display == Display::Headless) return;
    if (SDL_Init(SDL_INIT_VIDEO) != 0){
        std::cout << "SDL_Init Error: "
                  << SDL_GetError()
                  << '\n' << std::flush;
        return;
    }

    ownsSDL = true;
    d_sdl_window = SDL_CreateWindow("GB Kiwi",
                                    0, 0, controls.width(), controls.gameHeight() + Controls::height,
                                    SDL_WINDOW_SHOWN);
    if (d_sdl_window == nullptr) {
        std::cout << "SDL_CreateWindow Error: "
                  << SDL_GetError()
                  << '\n' << std::flush;
        return;
    }

    d_sdl_renderer = SDL_CreateRenderer(d_sdl_window,
                                        -1,
                                        SDL_RENDERER_ACCELERATED);
    if (d_sdl_renderer == nullptr) {
        std::cout << "SDL_CreateRenderer Error: "
                  << SDL_GetError()
                  << '\n' << std::flush;
        return;
    }

    d_sdl_texture = SDL_CreateTexture(d_sdl_renderer, SDL_PIXELFORMAT_RGBA8888,
                                      SDL_TEXTUREACCESS_STREAMING, 160, 144);
    if (!d_sdl_texture)
        std::cerr << "SDL_CreateTexture Error: " << SDL_GetError() << '\n';
}

Graphics::~Graphics() {
    if (d_sdl_texture) SDL_DestroyTexture(d_sdl_texture);
    if (d_sdl_renderer) SDL_DestroyRenderer(d_sdl_renderer);
    if (d_sdl_window) SDL_DestroyWindow(d_sdl_window);
    if (ownsSDL) SDL_Quit();
}

unsigned char Graphics::updateStatus(unsigned mode) {
    bool coincidence = d_line_y == d_line_y_cmp;
    d_LCDC_status = 0x80 | (d_LCDC_status & 0x78) | (coincidence ? 4 : 0) | mode;

    // All enabled STAT sources share one interrupt line. A transition between
    // two asserted sources must not generate a second request.
    bool modeSource = mode < 3 && (d_LCDC_status & (8u << mode));
    bool lineSource = coincidence && (d_LCDC_status & 0x40);
    bool signal = (d_LCDC & 0x80) && (modeSource || lineSource);
    bool rising = signal && !statSignal;
    statSignal = signal;
    return rising ? 0x02 : 0;
}

unsigned char Graphics::step(unsigned cycles) {
    // Fixed transfer time for now. A pixel pipeline can extend mode 3 at
    // the expense of HBlank while keeping each line at 456 clocks.
    constexpr unsigned oamEnd = 80, transferEnd = 252, lineEnd = 456;
    constexpr unsigned visibleLines = 144, totalLines = 154;
    if (!(d_LCDC & 0x80)) {
        lineClock = 0;
        windowTriggered = false;
        windowRow = 0;
        d_line_y = 0;
        frameReady = false;
        return updateStatus(0);
    }

    unsigned char requests = 0;
    // Evaluate even on zero-clock register writes and exact boundaries.
    for (;;) {
        unsigned mode, boundary;
        if (d_line_y >= visibleLines) {
            mode = 1;
            boundary = lineEnd;
        } else if (lineClock < oamEnd) {
            mode = 2;
            boundary = oamEnd;
        } else if (lineClock < transferEnd) {
            mode = 3;
            boundary = transferEnd;
        } else {
            mode = 0;
            boundary = lineEnd;
        }
        requests |= updateStatus(mode);
        if (!cycles) return requests;

        // Sample WY at the start of OAM search, even if the window is hidden.
        if (mode == 2 && lineClock == 0 && d_line_y == d_window_y)
            windowTriggered = true;

        unsigned delta = std::min(cycles, boundary - lineClock);
        lineClock += delta;
        cycles -= delta;
        if (mode == 3 && lineClock == transferEnd) renderLine(d_line_y);
        if (lineClock == lineEnd) {
            lineClock = 0;
            if (++d_line_y == totalLines) {
                d_line_y = 0;
                windowTriggered = false;
                windowRow = 0;
            }
            if (d_line_y == visibleLines) {
                requests |= 0x01;
                frameReady = true;
            }
        }
    }
}

bool Graphics::takeFrame() {
    bool ready = frameReady;
    frameReady = false;
    return ready;
}

unsigned char& Graphics::operator[](unsigned int i) {
    if (i >= 0xFE00) {
        return d_OAM[i - 0xFE00];
    }

    return d_VRAM[i - 0x8000];
}

const unsigned char& Graphics::operator[](unsigned int i) const {
    if (i >= 0xFE00) {
        return d_OAM[i - 0xFE00];
    }

    return d_VRAM[i - 0x8000];
}

void Graphics::dump_state() const {
    std::cout << "LCDC: " << std::hex << (int) d_LCDC << "  ";
    std::cout << "LCDC Status: " << std::hex << (int) d_LCDC_status << "\n";
    std::cout << "scroll_y: " << std::hex << (int) d_scroll_y << "  ";
    std::cout << "scroll_x: " << std::hex << (int) d_scroll_x << "\n";
    std::cout << "line_y: " << std::hex << (int) d_line_y << "  ";
    std::cout << "line_y_cmp: " << std::hex << (int) d_line_y_cmp << "\n";
    std::cout << "window_y: " << std::hex << (int) d_window_y << "  ";
    std::cout << "window_x: " << std::hex << (int) d_window_x << "\n";
}

void Graphics::dump_tiles() const {
    for (int i = 0; i < 384; i++) {
        std::stringstream ss;
        bool b = false;
        for (int j = 0; j < 16; j++) { 
            if (d_VRAM[i * 16 + j] != 0) {
                b = true;
            }
        }

        if (b) {
            std::cout << "HEX "
                      << std::setw(3) << std::setfill('0') << std::dec
                      << i << ": ";

            for (int j = 0; j < 16; j++) { 
                ss << std::hex << std::setw(2) << std::setfill('0')
                   << (int) d_VRAM[i * 16 + j];
            }

            std::cout << ss.str() << '\n';
        }
    } 
}

void Graphics::dump_map_indices() const {
    for (int i = 0x9800; i < 0x9800 + 32*32*2; i++) {
        std::stringstream ss;
        if ((*this)[i] != 0) {
            if (i < 0x9C00) { 
                std::cout << "Map 1 Tile ("
                     << std::dec << (i - 0x9800) / 32 << ", "
                     << std::dec << (i - 0x9800) % 32 << "): ";
            } else { 
                std::cout << "Map 2 Tile ("
                     << std::dec << (i - 0x9C00) / 32 << ", "
                     << std::dec << (i - 0x9C00) % 32 << "): ";
            }

            ss << std::dec << (int) (*this)[i];
            std::cout << ss.str() << '\n';
        }
    } 
}

const unsigned char* Graphics::get_tile(unsigned int tile_offset,
                                        unsigned int index) const {
    if (tile_offset == 0x8000) {
        return &(*this)[tile_offset + index * 16];
    } else {
        signed char i = (signed char) index; 
        return &(*this)[tile_offset + i * 16];
    }
}

void Graphics::generate_map(unsigned int tile_offset,
                            unsigned int map_offset,
                            unsigned char buf[256][256]) const {
    for (int i = 0; i < 32*32; i++) {
        unsigned int index = (*this)[map_offset + i];
        handle_tile(get_tile(tile_offset, index), buf, i);
    }
}

void Graphics::dump_map(unsigned int tile_offset,
                        unsigned int map_offset) const {
    unsigned char buf[256][256] = {{0}};
    generate_map(tile_offset, map_offset, buf);

    for (int i = 0; i < 256; i++) {
        for (int j = 0; j < 256; j++) {
            if (buf[i][j] == 0) {
                std::cout << '.';
            } else { 
                std::cout << std::dec << (int) buf[i][j];
            }
        }
        std::cout << '\n';
    }
}

void Graphics::dump_map_one_tileset_one() const {
    dump_map(0x8000, 0x9800);    
}

void Graphics::dump_map_one_tileset_two() const {
    dump_map(0x9000, 0x9800);    
}

void Graphics::dump_map_two_tileset_one() const {
    dump_map(0x8000, 0x9C00);    
}

void Graphics::dump_map_two_tileset_two() const {
    dump_map(0x9000, 0x9C00);    
}

Graphics::lcdc_info Graphics::decode_LCDC(unsigned char lcdc) const {
    Graphics::lcdc_info l;
   
    l.operation = is_set(lcdc, 7);
    l.window_display = is_set(lcdc, 5);
    l.sprite_display = is_set(lcdc, 1);
    l.bg_window_display = is_set(lcdc, 0);

    l.window_tile_map_addr = is_set(lcdc, 6) ?  0x9C00 : 0x9800; 
    l.bg_tile_map_addr = is_set(lcdc, 3) ? 0x9C00 : 0x9800;
    l.tile_data_addr = is_set(lcdc, 4) ? 0x8000 : 0x9000; 

    l.sprite_width = 8;
    l.sprite_height = is_set(lcdc, 2) ? 16 : 8; 

    return l;
}

void Graphics::use_palettes() {
    //BGP = FF47
    d_bg_palette[0] = d_master_palette[d_bgp & 0x3];
    d_bg_palette[1] = d_master_palette[(d_bgp & (0x3 << 2)) >> 2];
    d_bg_palette[2] = d_master_palette[(d_bgp & (0x3 << 4)) >> 4];
    d_bg_palette[3] = d_master_palette[(d_bgp & (0x3 << 6)) >> 6];

    //OBP0 = FF48
    d_ob0_palette[0] = d_master_palette[d_obp0 & 0x3];
    d_ob0_palette[1] = d_master_palette[(d_obp0 & (0x3 << 2)) >> 2];
    d_ob0_palette[2] = d_master_palette[(d_obp0 & (0x3 << 4)) >> 4];
    d_ob0_palette[3] = d_master_palette[(d_obp0 & (0x3 << 6)) >> 6];

    //OBP1 = FF49
    d_ob1_palette[0] = d_master_palette[d_obp1 & 0x3];
    d_ob1_palette[1] = d_master_palette[(d_obp1 & (0x3 << 2)) >> 2];
    d_ob1_palette[2] = d_master_palette[(d_obp1 & (0x3 << 4)) >> 4];
    d_ob1_palette[3] = d_master_palette[(d_obp1 & (0x3 << 6)) >> 6];
}

void Graphics::renderLine(unsigned y) {
    const lcdc_info lcd = decode_LCDC(d_LCDC);
    use_palettes();
    // WX is biased by seven. Keep the origin signed so a clipped first
    // tile still uses the correct source column.
    const int windowLeft = int(d_window_x) - 7;
    const bool showWindow = lcd.bg_window_display && lcd.window_display &&
                            windowTriggered && windowLeft < 160;
    unsigned char background[160]{};
    for (int x = 0; x < 160; ++x) {
        if (!lcd.bg_window_display) {
            pixels[y][x] = d_master_palette[0];
            continue;
        }
        const bool inWindow = showWindow && x >= windowLeft;
        const unsigned sx = inWindow ? x - windowLeft : (x + d_scroll_x) & 255;
        const unsigned sy = inWindow ? windowRow : (y + d_scroll_y) & 255;
        const unsigned map = inWindow ? lcd.window_tile_map_addr : lcd.bg_tile_map_addr;
        const unsigned index = (*this)[map + (sy / 8) * 32 + sx / 8];
        const auto tile = get_tile(lcd.tile_data_addr, index);
        // Window color zero is opaque, but allows low-priority sprites through.
        background[x] = tilePixel(tile + 2 * (sy % 8), sx % 8);
        pixels[y][x] = d_bg_palette[background[x]];
    }
    if (showWindow) ++windowRow;
    if (!lcd.sprite_display) return;

    // OAM selection is by Y alone. Even hidden X positions consume a slot.
    const unsigned char *selected[10];
    int count = 0;
    for (unsigned i = 0; i < sizeof(d_OAM) && count < 10; i += 4) {
        const auto obj = d_OAM + i;
        if (y + 16 >= obj[0] && y + 16 < unsigned(obj[0] + lcd.sprite_height))
            selected[count++] = obj;
    }

    // DMG priority: smaller X wins, then earlier OAM entry. Color zero
    // lets the next object through. A background-hidden winner still wins.
    unsigned char winningX[160];
    std::fill_n(winningX, 160, 0xFF);
    for (int i = 0; i < count; ++i) {
        const auto obj = selected[i];
        const unsigned flags = obj[3];
        const auto palette = (flags & 0x10) ? d_ob1_palette : d_ob0_palette;
        unsigned row = y + 16 - obj[0];
        if (flags & 0x40) row = lcd.sprite_height - 1 - row;
        const unsigned tile = lcd.sprite_height == 16 ? obj[2] & 0xFE : obj[2];
        const auto data = d_VRAM + tile * 16 + row * 2;
        for (int col = 0; col < 8; ++col) {
            const int x = obj[1] - 8 + col;
            if (x < 0 || x >= 160 || obj[1] >= winningX[x]) continue;
            const unsigned color = tilePixel(data, (flags & 0x20) ? 7 - col : col);
            if (!color) continue;
            winningX[x] = obj[1];
            pixels[y][x] = (flags & 0x80) && background[x]
                ? d_bg_palette[background[x]] : palette[color];
        }
    }
}

void Graphics::dump_display() {
    if (!(d_LCDC & 0x80) || !d_sdl_texture) return;
    if (SDL_UpdateTexture(d_sdl_texture, nullptr, pixels, sizeof(pixels[0])) != 0) {
        std::cerr << "SDL_UpdateTexture Error: " << SDL_GetError() << '\n';
        return;
    }
    present();
}

void Graphics::applyControls(const Controls &settings) {
    if (d_sdl_window && settings.scale != controls.scale)
        SDL_SetWindowSize(d_sdl_window, settings.width(), settings.gameHeight() + Controls::height);
    controls = settings;
    present();
}

void Graphics::present() {
    if (!d_sdl_renderer) return;
    SDL_SetRenderDrawColor(d_sdl_renderer, 0, 0, 0, 255);
    SDL_RenderClear(d_sdl_renderer);
    const int width = 160 * controls.scale;
    SDL_Rect game{(controls.width() - width) / 2, 0, width, controls.gameHeight()};
    if (d_sdl_texture && (d_LCDC & 0x80))
        SDL_RenderCopy(d_sdl_renderer, d_sdl_texture, nullptr, &game);
    controls.draw(d_sdl_renderer);
    SDL_RenderPresent(d_sdl_renderer);
}

} // namespace gbemu
