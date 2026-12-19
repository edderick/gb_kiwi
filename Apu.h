#pragma once
#include <cstdint>
#include <vector>

namespace gbemu {

class Apu {
    struct Channel {
        unsigned timer{}, phase{}, length{}, volume{}, envelope{};
    } channels[4];
    unsigned char *io;
    unsigned frameClock{}, step{}, sampleClock{};
    unsigned noise{}, sweepTimer{}, shadow{};
    std::vector<std::int16_t> samples;

    bool active(unsigned i) const { return io[0x26] & (1 << i); }
    void stop(unsigned i) { io[0x26] &= ~(1 << i); }
    unsigned period(unsigned i) const;
    void sweep(bool apply);
    void sequence();
    void mix();

public:
    static constexpr unsigned rate = 48000;
    explicit Apu(unsigned char *ports) : io(ports) { io[0x26] = 0x70; }
    void write(unsigned reg, unsigned char value);
    void tick(unsigned cycles);
    const auto &buffer() const { return samples; }
    void clear() { samples.clear(); }
};

} // namespace gbemu
