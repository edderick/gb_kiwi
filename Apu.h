#pragma once
#include "EmulationClock.h"
#include <cstdint>
#include <vector>

namespace gbemu {

class Apu {
    struct Channel {
        unsigned timer{}, phase{}, length{}, volume{}, envelope{};
    } channels[4];
    unsigned char *io;
    unsigned frameClock{}, step{}, sampleClock{};
    unsigned frequency = EmulationClock::normalHz;
    unsigned noise{}, sweepTimer{}, shadow{};
    std::vector<std::int16_t> samples;

    int pcmLeft{}, pcmRight{};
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
    void setDirect(int left, int right) { pcmLeft = left; pcmRight = right; }
    void tick(unsigned cycles);
    void setClockHz(unsigned hz) {
        // Keep the fractional sample when changing cycles per output frame.
        sampleClock = std::uint64_t(sampleClock) * hz / frequency;
        frequency = hz;
    }
    void applyVolume(int percent) {
        if (percent != 100)
            for (auto &sample : samples) sample = sample * percent / 100;
    }
    const auto &buffer() const { return samples; }
    void clear() { samples.clear(); }
};

} // namespace gbemu
