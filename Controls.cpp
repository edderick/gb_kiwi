#include "Controls.h"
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

bool Controls::handle(const SDL_Event &event) {
    for (int i = 0; i < 6; ++i) {
        const auto rect = button(i / 2, i % 2);
        if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT) {
            SDL_Point point{event.button.x, event.button.y};
            if (!SDL_PointInRect(&point, &rect)) continue;
        } else if (event.type != SDL_KEYDOWN || event.key.keysym.sym != keys[i]) {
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
