#include "Controls.h"
#include "Cart.h"
#include <string>

namespace gbemu {
namespace {
constexpr SDL_Keycode keys[] = {SDLK_1, SDLK_2, SDLK_3, SDLK_4, SDLK_5, SDLK_6};

// Three pixels per row, most significant pixel on the left.
const char *glyph(char c) {
    static const char *digits[] = {"75557", "26227", "71747", "71717", "55711",
                                   "74717", "74757", "71111", "75757", "75717"};
    if (c >= '0' && c <= '9') return digits[c - '0'];
    switch (c) {
        case 'G': return "74457";
        case 'R': return "75765";
        case 'Y': return "55222";
        case 'N': return "57775";
        case 'M': return "57555";
        case 'B': return "65656";
        case 'U': return "55557";
        case 'S': return "74617";
        case 'C': return "74447";
        case 'A': return "25755";
        case 'L': return "44447";
        case 'E': return "74647";
        case 'V': return "55552";
        case 'O': return "25552";
        case 'P': return "75744";
        case 'D': return "65556";
        case 'X': return "55255";
        case '%': return "51245";
        case '+': return "02720";
        case '-': return "00700";
        default: return "00000";
    }
}

void label(SDL_Renderer *renderer, int center, int y, const std::string &text, int size = 2) {
    int x = center - (4 * int(text.size()) - 1) * size / 2;
    for (char c : text) {
        const auto rows = glyph(c);
        for (int row = 0; row < 5; ++row) {
            for (int col = 0; col < 3; ++col) {
                if ((rows[row] - '0') & (4 >> col)) {
                    SDL_Rect pixel{x + col * size, y + row * size, size, size};
                    SDL_RenderFillRect(renderer, &pixel);
                }
            }
        }
        x += 4 * size;
    }
}
} // namespace

void Controls::selectForCartridge(const Cartridge &cart) {
    nativeColor = cart.is_color();
    palettes.back() = Palette::gbc(&cart);
    selectForTitle(cart.get_title());
    if (palette == 0) palette = paletteCount - 1;
}

void Controls::selectForTitle(std::string_view title) {
    palette = 0;
    for (int i = 0; i < int(palettes.size()); ++i) {
        if (!palettes[i].title.empty() && palettes[i].title == title) {
            palette = i;
            break;
        }
    }
}

bool Controls::handle(const SDL_Event &event) {
    if (!nativeColor && event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_p && !event.key.repeat) {
        palette = (palette + 1) % palettes.size();
        return true;
    }
    if (!nativeColor && event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
        SDL_Point point{event.button.x, event.button.y};
        for (int i = 0; i < int(palettes.size()); ++i) {
            const auto rect = swatch(i);
            if (SDL_PointInRect(&point, &rect)) {
                palette = i;
                return true;
            }
        }
    }
    auto key = event.type == SDL_KEYDOWN ? event.key.keysym.sym : SDLK_UNKNOWN;
    if (key == SDLK_MINUS || key == SDLK_KP_MINUS) key = SDLK_1;
    // SDL reports Shift + '=' as SDLK_EQUALS on common layouts.
    if (key == SDLK_PLUS || key == SDLK_EQUALS || key == SDLK_KP_PLUS) key = SDLK_2;
    for (int i = 0; i < 6; ++i) {
        const auto rect = button(i / 2, i % 2);
        if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
            SDL_Point point{event.button.x, event.button.y};
            if (!SDL_PointInRect(&point, &rect)) continue;
        } else if (key != keys[i]) {
            continue;
        }
        const int direction = i % 2 ? 1 : -1;
        switch (i / 2) {
            case 0: scale = std::clamp(scale + direction, 1, 6); break;
            case 1: volume = std::clamp(volume + direction * 10, 0, 100); break;
            case 2: speed = std::clamp(speed + direction * 25, 50, 200); break;
        }
        return true;
    }
    return false;
}

void Controls::draw(SDL_Renderer *renderer) const {
    const char *names[] = {"SCALE", "VOL", "SPEED"};
    const std::string values[] = {std::to_string(scale) + "X", std::to_string(volume) + "%",
                                  std::to_string(speed) + "%"};
    SDL_Rect bar{0, gameHeight(), width(), height};
    SDL_SetRenderDrawColor(renderer, 23, 30, 38, 255);
    SDL_RenderFillRect(renderer, &bar);
    if (nativeColor) {
        SDL_SetRenderDrawColor(renderer, 180, 242, 157, 255);
        label(renderer, width() / 2, gameHeight() + 55, advance ? "GBA COLOUR" : "GBC COLOUR");
    }
    for (int i = 0; !nativeColor && i < int(palettes.size()); ++i) {
        const auto rect = swatch(i);
        if (i == palette) {
            SDL_SetRenderDrawColor(renderer, 180, 242, 157, 255);
            SDL_RenderDrawRect(renderer, &rect);
        } else {
            SDL_SetRenderDrawColor(renderer, 157, 183, 190, 255);
        }
        const auto &theme = palettes[i];
        label(renderer, rect.x + rect.w / 2, rect.y + 19, theme.name);
        const int w = (rect.w - 8) / 4;
        const int x = rect.x + (rect.w - 4 * w) / 2;
        auto strip = [&](const Palette::Colours &colours, int y, int height) {
            for (int shade = 0; shade < 4; ++shade) {
                const auto rgba = colours[shade];
                SDL_SetRenderDrawColor(renderer, rgba >> 24, (rgba >> 16) & 255, (rgba >> 8) & 255, 255);
                SDL_Rect chip{x + shade * w, rect.y + y, w, height};
                SDL_RenderFillRect(renderer, &chip);
            }
        };
        strip(theme.shades, 4, 5);
        strip(theme.object0, 9, 3);
        strip(theme.object1, 12, 3);
    }
    for (int group = 0; group < 3; ++group) {
        const int center = button(group, 0).x + 50;
        SDL_SetRenderDrawColor(renderer, 157, 183, 190, 255);
        label(renderer, center, bar.y + 9, names[group]);
        SDL_SetRenderDrawColor(renderer, 180, 242, 157, 255);
        label(renderer, center, bar.y + 25, values[group]);
        for (int side = 0; side < 2; ++side) {
            auto rect = button(group, side);
            SDL_SetRenderDrawColor(renderer, 47, 62, 73, 255);
            SDL_RenderFillRect(renderer, &rect);
            SDL_SetRenderDrawColor(renderer, 238, 246, 249, 255);
            label(renderer, rect.x + 15, rect.y + 6, side ? "+" : "-", 4);
        }
    }
}
} // namespace gbemu
