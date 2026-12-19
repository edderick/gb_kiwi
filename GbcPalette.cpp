#include "Controls.h"
#include "Cart.h"

namespace gbemu {
namespace {

// DMG compatibility mode. Hardware colour and mapping data from
// https://github.com/LIJI32/SameBoy/blob/master/BootROMs/cgb_boot.asm
// Colours are packed as BGR555. Some selections span two rows.
constexpr Uint16 colours[] = {
    0x7FFF, 0x32BF, 0x00D0, 0x0000,
    0x639F, 0x4279, 0x15B0, 0x04CB,
    0x7FFF, 0x6E31, 0x454A, 0x0000,
    0x7FFF, 0x1BEF, 0x0200, 0x0000,
    0x7FFF, 0x421F, 0x1CF2, 0x0000,
    0x7FFF, 0x5294, 0x294A, 0x0000,
    0x7FFF, 0x03FF, 0x012F, 0x0000,
    0x7FFF, 0x03EF, 0x01D6, 0x0000,
    0x7FFF, 0x42B5, 0x3DC8, 0x0000,
    0x7E74, 0x03FF, 0x0180, 0x0000,
    0x67FF, 0x77AC, 0x1A13, 0x2D6B,
    0x7ED6, 0x4BFF, 0x2175, 0x0000,
    0x53FF, 0x4A5F, 0x7E52, 0x0000,
    0x4FFF, 0x7ED2, 0x3A4C, 0x1CE0,
    0x03ED, 0x7FFF, 0x255F, 0x0000,
    0x036A, 0x021F, 0x03FF, 0x7FFF,
    0x7FFF, 0x01DF, 0x0112, 0x0000,
    0x231F, 0x035F, 0x00F2, 0x0009,
    0x7FFF, 0x03EA, 0x011F, 0x0000,
    0x299F, 0x001A, 0x000C, 0x0000,
    0x7FFF, 0x027F, 0x001F, 0x0000,
    0x7FFF, 0x03E0, 0x0206, 0x0120,
    0x7FFF, 0x7EEB, 0x001F, 0x7C00,
    0x7FFF, 0x3FFF, 0x7E00, 0x001F,
    0x7FFF, 0x03FF, 0x001F, 0x0000,
    0x03FF, 0x001F, 0x000C, 0x0000,
    0x7FFF, 0x033F, 0x0193, 0x0000,
    0x0000, 0x4200, 0x037F, 0x7FFF,
    0x7FFF, 0x7E8C, 0x7C00, 0x0000,
    0x7FFF, 0x1BEF, 0x6180, 0x0000,
};

struct Selection {
    Uint8 checksum;
    char fourth; // Zero for checksums with no title collision
    Uint8 background, object0, object1; // Offsets in colours, in words
};

constexpr Selection selections[] = {
    {0x00,  0 , 116,  16,  16}, // Default
    {0x88,  0 ,  36,  36,  36},
    {0x16,  0 ,   0,   0,   0},
    {0x36,  0 ,  60, 111,  16},
    {0xD1,  0 ,  56, 111,   0},
    {0xDB,  0 ,  96,  96,  96}, // Tetris
    {0xF2,  0 ,  96,  96,  88},
    {0x3C,  0 , 112, 112,  16},
    {0x8C,  0 ,  32,  64,  32},
    {0x92,  0 ,   0,   0,   0},
    {0x3D,  0 ,  72,  16,  16},
    {0x5C,  0 ,  36,  76,  91},
    {0x58,  0 ,  20,  20,  20},
    {0xC9,  0 ,  40,  64, 112},
    {0x3E,  0 ,  80,  80,  88},
    {0x70,  0 ,  16,  84, 112},
    {0x1D,  0 ,  36,  76,  76},
    {0x59,  0 ,  32,  64,  88},
    {0x69,  0 ,  96,  96,  88},
    {0x19,  0 ,  80,  16,  16},
    {0x35,  0 ,   0,   0,   0},
    {0xA8,  0 ,  52,  68,  16},
    {0x14,  0 ,  16,  12,  16}, // Pokémon Red
    {0xAA,  0 , 116,  16, 116},
    {0x75,  0 ,   0,   0,   0},
    {0x95,  0 ,  72,  72,  88},
    {0x99,  0 ,   0,   0,   0},
    {0x34,  0 ,  28,  16,  16},
    {0x6F,  0 , 104, 104, 104},
    {0x15,  0 ,  96,  96,  96},
    {0xFF,  0 ,  80,  80,  80},
    {0x97,  0 ,   0, 112, 112},
    {0x4B,  0 ,  12,  16,  16},
    {0x90,  0 ,  12,  16,  16},
    {0x17,  0 ,  12,  16, 112},
    {0x10,  0 ,   0, 112,  12},
    {0x39,  0 ,   0, 112, 112},
    {0xF7,  0 ,   0,  12, 112},
    {0xF6,  0 ,   0, 112,  12},
    {0xA2,  0 ,   0,  12, 112},
    {0x49,  0 ,  36,  76,  91},
    {0x4E,  0 , 112,  16,  92},
    {0x43,  0 ,   0, 112, 112},
    {0x68,  0 ,   0, 112,  12},
    {0xE0,  0 ,  80,  80,  88},
    {0x8B,  0 ,  12,  16, 112},
    {0xF0,  0 ,  56, 111,   0},
    {0xCE,  0 ,  56, 111,   0},
    {0x0C,  0 ,   0,   0,   0},
    {0x29,  0 ,   0, 112,  12},
    {0xE8,  0 , 108, 108, 108},
    {0xB7,  0 ,   0,   0,   0},
    {0x86,  0 ,  52,  68,  16},
    {0x9A,  0 ,  12,  16,  16},
    {0x52,  0 ,   0, 112,  12},
    {0x01,  0 ,   0, 112,  12},
    {0x9D,  0 ,   8,  16,   0},
    {0x71,  0 ,  80,  80,  80},
    {0x9C,  0 ,   8,   8,  68},
    {0xBD,  0 ,  12,  16,  16},
    {0x5D,  0 ,   0, 112,  12},
    {0x6D,  0 ,   0, 112,  12},
    {0x67,  0 ,   0,   0,   0},
    {0x3F,  0 , 116,  16,  16},
    {0x6B,  0 ,   8,  68,  88},
    {0xB3, 'B',  36,  76,  91},
    {0x46, 'E',  44,  15,  15}, // Super Mario Land
    {0x28, 'F',  12,  16,  16},
    {0xA5, 'A', 108, 108, 108},
    {0xC6, 'A',  32,  64,  88},
    {0xD3, 'R',   8,  16,   8},
    {0x27, 'B',  36,  76,  91},
    {0x61, 'E', 112,  16, 112},
    {0x18, 'K',   8,  68,  88},
    {0x66, 'E',  28,  16,  16},
    {0x6A, 'K',   8,  68,  88},
    {0xBF, ' ',   8,  16,  16},
    {0x0D, 'R',  96,  96,  88},
    {0xF4, '-', 116,  16, 112},
    {0xB3, 'U',  32,  64,  64},
    {0x46, 'R', 112, 100,  12},
    {0x28, 'A', 108, 108, 108},
    {0xA5, 'R',   0,  12,  12},
    {0xC6, ' ', 116,  16,  16},
    {0xD3, 'I',  32,   0, 112},
    {0x27, 'N',  12,  16, 112},
    {0x61, 'A',  12,  16, 112},
    {0x18, 'I', 116,  16,  16},
    {0x66, 'L', 116,  16,  16},
    {0x6A, 'I',  72,  16,  16},
    {0xBF, 'C',  56, 111,   0},
    {0x0D, 'E',   8,  68,  68},
    {0xF4, ' ',  28,  16,  16},
    {0xB3, 'R',  72,  72,  88},
};

Selection lookup(const Cartridge &cart) {
    const auto fallback = selections[0];
    const bool nintendo = cart[0x14B] == 1 ||
        (cart[0x14B] == 0x33 && cart[0x144] == '0' && cart[0x145] == '1');
    if (!nintendo) return fallback;

    Uint8 sum = 0;
    for (int i = 0x134; i <= 0x143; ++i) sum += cart[i];
    for (const auto &entry : selections) {
        if (entry.checksum == sum && (!entry.fourth || entry.fourth == cart[0x137]))
            return entry;
    }
    return fallback;
}

Palette::Colours expand(unsigned offset) {
    Palette::Colours result{};
    auto component = [](Uint32 bits) { return ((bits & 31) * 255 + 15) / 31; };
    for (auto &rgba : result) {
        const auto rgb = colours[offset++];
        rgba = (component(rgb) << 24) | (component(rgb >> 5) << 16)
             | (component(rgb >> 10) << 8) | 0xFF;
    }
    return result;
}
} // namespace

Palette Palette::gbc(const Cartridge *cart) {
    const auto entry = cart ? lookup(*cart) : selections[0];
    return {"GBC", expand(entry.background), expand(entry.object0), expand(entry.object1)};
}

} // namespace gbemu
