#pragma once
#include <SDL.h>
#include <algorithm>

namespace gbemu {

struct Controls {
    int scale = 2;
    int volume = 100;
    int speed = 100;

    static constexpr int height = 44;
    int width() const { return std::max(320, 160 * scale); }
    int gameHeight() const { return 144 * scale; }

    SDL_Rect button(int group, int side) const {
        return {width() / 2 - 154 + group * 104 + side * 70, gameHeight() + 6, 30, 32};
    }

    bool handle(const SDL_Event &event);
    void draw(SDL_Renderer *renderer) const;
};

} // namespace gbemu
