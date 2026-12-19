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

Graphics::Graphics(Display display, bool advance)
: IGraphics(), d_VRAM()
, d_OAM()
{
    controls.advance = advance;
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
    if (!d_sdl_renderer) d_sdl_renderer = SDL_CreateRenderer(d_sdl_window,-1,SDL_RENDERER_SOFTWARE);
    if (d_sdl_renderer == nullptr) {
        std::cout << "SDL_CreateRenderer Error: "
                  << SDL_GetError()
                  << '\n' << std::flush;
        return;
    }

    d_sdl_texture = SDL_CreateTexture(d_sdl_renderer, SDL_PIXELFORMAT_RGBA8888,
                                      SDL_TEXTUREACCESS_STREAMING, advance ? 240 : 160, advance ? 160 : 144);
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

    return d_VRAM[vramBank * 0x2000 + i - 0x8000];
}

const unsigned char& Graphics::operator[](unsigned int i) const {
    if (i >= 0xFE00) {
        return d_OAM[i - 0xFE00];
    }

    return d_VRAM[vramBank * 0x2000 + i - 0x8000];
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
    l.bg_window_display = cgb || is_set(lcdc, 0);

    l.window_tile_map_addr = is_set(lcdc, 6) ?  0x9C00 : 0x9800; 
    l.bg_tile_map_addr = is_set(lcdc, 3) ? 0x9C00 : 0x9800;
    l.tile_data_addr = is_set(lcdc, 4) ? 0x8000 : 0x9000; 

    l.sprite_width = 8;
    l.sprite_height = is_set(lcdc, 2) ? 16 : 8; 

    return l;
}

static Uint8 shadeFor(Uint8 palette, unsigned color) {
    return (palette >> (2 * color)) & 3;
}

Graphics::Pixel Graphics::colour(bool object, unsigned palette, unsigned index) const {
    const auto data = paletteRam[object] + 8 * palette + 2 * index;
    return {Uint16(data[0] | (data[1] << 8)), Source::Background};
}

void Graphics::renderLine(unsigned y) {
    const lcdc_info lcd = decode_LCDC(d_LCDC);
    // WX is biased by seven. Keep the origin signed so a clipped first
    // tile still uses the correct source column.
    const int windowLeft = int(d_window_x) - 7;
    const bool showWindow = lcd.bg_window_display && lcd.window_display &&
                            windowTriggered && windowLeft < 160;
    unsigned char background[160]{};
    bool priority[160]{};
    Pixel backdrop[160]{};
    for (int x = 0; x < 160; ++x) {
        if (!lcd.bg_window_display) {
            pixels[y][x] = {};
            continue;
        }
        const bool inWindow = showWindow && x >= windowLeft;
        const unsigned sx = inWindow ? x - windowLeft : (x + d_scroll_x) & 255;
        const unsigned sy = inWindow ? windowRow : (y + d_scroll_y) & 255;
        const unsigned map = inWindow ? lcd.window_tile_map_addr : lcd.bg_tile_map_addr;
        // The PPU reads both banks independently of the CPU's VBK register.
        const unsigned offset = map - 0x8000 + (sy / 8) * 32 + sx / 8;
        const unsigned index = d_VRAM[offset];
        const unsigned attr = cgb ? d_VRAM[0x2000 + offset] : 0;
        const unsigned tile = lcd.tile_data_addr == 0x8000 ? index : 256 + int8_t(index);
        const unsigned bank = (attr & 8) ? 0x2000 : 0;
        const unsigned row = (sy & 7) ^ ((attr & 0x40) ? 7 : 0);
        const unsigned col = (sx & 7) ^ ((attr & 0x20) ? 7 : 0);
        const auto id = tilePixel(d_VRAM + bank + tile * 16 + row * 2, col);
        background[x] = id;
        priority[x] = attr & 0x80;
        pixels[y][x] = backdrop[x] = cgb ? colour(false, attr & 7, id)
            : Pixel{shadeFor(d_bgp, id), Source::Background};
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

    // CGB uses OAM order unless OPRI selects DMG coordinate priority.
    // A transparent object pixel yields to the next object. A hidden one wins.
    unsigned char winningRank[160];
    std::fill_n(winningRank, 160, 0xFF);
    for (int i = 0; i < count; ++i) {
        const auto obj = selected[i];
        const unsigned flags = obj[3];
        const auto source = (flags & 0x10) ? Source::Object1 : Source::Object0;
        const auto palette = (flags & 0x10) ? d_obp1 : d_obp0;
        unsigned row = y + 16 - obj[0];
        if (flags & 0x40) row = lcd.sprite_height - 1 - row;
        const unsigned tile = lcd.sprite_height == 16 ? obj[2] & 0xFE : obj[2];
        const unsigned bank = cgb && (flags & 8) ? 0x2000 : 0;
        const auto data = d_VRAM + bank + tile * 16 + row * 2;
        const unsigned rank = cgb && !coordinatePriority ? i : obj[1];
        for (int col = 0; col < 8; ++col) {
            const int x = obj[1] - 8 + col;
            if (x < 0 || x >= 160 || rank >= winningRank[x]) continue;
            const unsigned color = tilePixel(data, (flags & 0x20) ? 7 - col : col);
            if (!color) continue;
            winningRank[x] = rank;
            const bool behind = (!cgb || (d_LCDC & 1)) && background[x] &&
                                (priority[x] || (flags & 0x80));
            if (behind) pixels[y][x] = backdrop[x];
            else if (cgb) pixels[y][x] = colour(true, flags & 7, color);
            else pixels[y][x] = {shadeFor(palette, color), source};
        }
    }
}

void Graphics::dump_display() {
    if (!(d_LCDC & 0x80) || !d_sdl_texture) return;
    void *data;
    int pitch;
    if (SDL_LockTexture(d_sdl_texture, nullptr, &data, &pitch) != 0) {
        std::cerr << "SDL_LockTexture Error: " << SDL_GetError() << '\n';
        return;
    }
    for (unsigned y = 0; y < 144; ++y) {
        auto row = reinterpret_cast<Uint32 *>(static_cast<Uint8 *>(data) + y * pitch);
        for (unsigned x = 0; x < 160; ++x) row[x] = pixel(x, y);
    }
    SDL_UnlockTexture(d_sdl_texture);
    present();
}

void Graphics::applyControls(const Controls &settings) {
    if (d_sdl_window && settings.scale != controls.scale)
        SDL_SetWindowSize(d_sdl_window, settings.width(), settings.gameHeight() + Controls::height);
    const bool recolour = settings.palette != controls.palette;
    controls = settings;
    if (recolour && (d_LCDC & 0x80) && d_sdl_texture) dump_display();
    else present();
}

void Graphics::showAdvance(const Uint32 *frame) {
    if (d_sdl_texture && controls.advance)
        SDL_UpdateTexture(d_sdl_texture, nullptr, frame, 240 * sizeof(Uint32));
    present();
}

void Graphics::present() {
    if (!d_sdl_renderer) return;
    SDL_SetRenderDrawColor(d_sdl_renderer, 0, 0, 0, 255);
    SDL_RenderClear(d_sdl_renderer);
    const int width = controls.gameWidth();
    SDL_Rect game{(controls.width() - width) / 2, 0, width, controls.gameHeight()};
    if (d_sdl_texture && (controls.advance || (d_LCDC & 0x80)))
        SDL_RenderCopy(d_sdl_renderer, d_sdl_texture, nullptr, &game);
    controls.draw(d_sdl_renderer);
    SDL_RenderPresent(d_sdl_renderer);
}

} // namespace gbemu
