#pragma once
#include "Apu.h"
#include <array>
#include <deque>
#include <string>
#include <vector>

namespace gbemu {

// ARM7TDMI machine. Time inside the core is measured in 16.78 MHz clocks.
class Gba {
    using u8 = std::uint8_t;
    using u16 = std::uint16_t;
    using u32 = std::uint32_t;
    using s32 = std::int32_t;
    using u64 = std::uint64_t;
public:
    static constexpr unsigned width = 240, height = 160;
    explicit Gba(const std::string &path);
    Gba(const Gba &) = delete;
    Gba &operator=(const Gba &) = delete;
    u32 read(u32 address, unsigned size = 4);
    void write(u32 address, u32 value, unsigned size = 4);
    void step();
    void tick(unsigned clocks);
    void keys(unsigned pressed);
    void saveBattery();
    bool takeFrame() { bool ready = frame; frame = false; return ready; }
    const u32 *pixels() const { return screen.data(); }
    u64 baseClocks() const { return clocks / 4; }
    Apu &apu() { return audio; }
    u32 reg(unsigned i) const { return r[i]; }

private:
    std::vector<u8> rom, save;
    std::string savePath;
    bool dirty = false, flash = false, flashId = false, eeprom = false;
    unsigned flashState = 0, flashBase = 0;
    std::vector<u8> serial;
    unsigned serialOut = 0, serialBase = 0;
    void writeSave(unsigned address, u8 value);
    void writeSerial(unsigned bit, unsigned length);
    u8 *mapped(u32 address);
    std::array<u8, 0x40000> ewram{};
    std::array<u8, 0x8000> iwram{};
    std::array<u8, 0x400> io{}, palette{}, oam{};
    std::array<u8, 0x18000> vram{};
    std::array<u32, width * height> screen{};
    u8 sound[0x40]{};
    Apu audio{sound};
    std::deque<u8> fifo[2];
    int direct[2]{};
    u64 clocks = 0;
    unsigned dot = 0, line = 0;
    bool frame = false, halted = false;
    struct Timer { unsigned reload{}, phase{}; } timers[4];
    struct Dma { u32 source{}, dest{}; bool busy{}; } dma[4];
    static u32 get(const u8 *p, unsigned size = 2);
    static void put(u8 *p, u32 v, unsigned size = 2);
    unsigned port(unsigned i) const { return get(io.data() + i); }
    void port(unsigned i, unsigned v) { put(io.data() + i, v); }
    void writeIo(unsigned i, u32 v, unsigned size);
    void transfer(unsigned channel);
    void trigger(unsigned timing);
    void advanceTimers(unsigned cycles);
    // Internal BG2/BG3 reference points advance independently of the IO registers.
    struct AffineOrigin { s32 x{}, y{}; };
    AffineOrigin origins[2]{}, mosaicOrigins[2]{};
    void reloadOrigin(unsigned offset);
    void render();
    void irq(unsigned mask) { port(0x202, port(0x202) | mask); }

    static constexpr u32 N = 1u<<31, Z = 1u<<30, C = 1u<<29, V = 1u<<28;
    static constexpr unsigned T = 32, I = 128;
    u32 r[16]{}, psr = 0x1F, savedStatus[6]{}, stacks[6][2]{};
    u32 fiq[5]{};
    unsigned bank = 0, waitMask = 0;
    unsigned cost = 0;
    u32 operand(unsigned i) const { return r[i] + (i == 15 ? (psr & T ? 2 : 4) : 0); }
    void status(u32 value);
    void branch(u32 target, bool exchange = false);
    bool condition(unsigned code) const;
    void nz(u32 value);
    u32 add(u32 a, u32 b, bool carry, bool flags);
    u32 shift(u32 value, unsigned kind, unsigned amount, bool immediate, bool flags);
    u32 alu(unsigned op, u32 a, u32 b, bool flags);
    void block(u32 start, unsigned list, bool load);
    void arm(u32 op);
    void thumb(u16 op);
    void swi(unsigned id);
    void interrupt();
};
}
