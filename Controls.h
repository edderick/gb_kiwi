#pragma once
#include <SDL.h>
#include <algorithm>
#include <array>
#include <string_view>

namespace gbemu {

class Cartridge;

struct Palette {
    const char *name;
    using Colours = std::array<Uint32, 4>; // RGBA8888 by DMG shade
    Colours shades;
    Colours object0 = shades;
    Colours object1 = shades;
    std::string_view title{};

    static constexpr Uint32 rgb555(Uint16 rgb) {
        auto component = [](Uint32 bits) { return ((bits & 31) * 255 + 15) / 31; };
        return (component(rgb) << 24) | (component(rgb >> 5) << 16)
             | (component(rgb >> 10) << 8) | 0xFF;
    }
    static Palette gbc(const Cartridge *cart = nullptr);
};

struct Controls {
    static constexpr int paletteCount = 7;
    std::array<Palette, paletteCount> palettes{{
        {"GREY",  {0xFFFFFFFF, 0xAAAAAAFF, 0x555555FF, 0x000000FF}},
        {"GREEN", {0xE0F8B0FF, 0x88C070FF, 0x346856FF, 0x081820FF}},
        {"AMBER", {0xFFF1BDFF, 0xF1B657FF, 0xA3551CFF, 0x321909FF}},
        {"BLUE",  {0xE0F6FFFF, 0x84C3E8FF, 0x3966A2FF, 0x101A3AFF}},
        {"ROSE",  {0xFFEAF1FF, 0xF59BB6FF, 0xAA416DFF, 0x380F2AFF}},
        {"LAND",  {0xA5E2FFFF, 0x57AD62FF, 0xB86A36FF, 0x382539FF},
                  {0xFFF0CDFF, 0xFFD39AFF, 0x2257B8FF, 0xBC2033FF},
                  {0xFFF0CDFF, 0xFFCA4BFF, 0xE17A25FF, 0x472338FF}, "SUPER MARIOLAND"},
        Palette::gbc(),
    }};
    void selectForCartridge(const Cartridge &);
    void selectForTitle(std::string_view title);
    bool advance = false;
    bool nativeColor = false;
    int palette = 0;
    int scale = 2;
    int volume = 100;
    int speed = 100;

    static constexpr int height = 84;
    int gameWidth() const { return (advance ? 240 : 160) * scale; }
    int width() const { return std::max(320, gameWidth()); }
    int gameHeight() const { return (advance ? 160 : 144) * scale; }

    SDL_Rect swatch(int index) const {
        constexpr int pitch = 310 / paletteCount;
        constexpr int span = pitch * paletteCount - 2;
        return {(width() - span) / 2 + index * pitch, gameHeight() + 44, pitch - 2, 34};
    }

    SDL_Rect button(int group, int side) const {
        return {width() / 2 - 154 + group * 104 + side * 70, gameHeight() + 6, 30, 32};
    }

    bool handle(const SDL_Event &event);
    void draw(SDL_Renderer *renderer) const;
};

} // namespace gbemu
