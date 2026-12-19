#include "Apu.h"
#include <algorithm>

namespace gbemu {

unsigned Apu::period(unsigned i) const {
    if (i == 3) {
        const unsigned control = io[0x22];
        const unsigned divisor = control & 7;
        return (divisor ? divisor * 16 : 8) << (control >> 4);
    }
    const unsigned base = 0x10 + 5 * i;
    const unsigned frequency = io[base + 3] | ((io[base + 4] & 7) << 8);
    return (2048 - frequency) * (i == 2 ? 2 : 4);
}

void Apu::sweep(bool apply) {
    const unsigned shift = io[0x10] & 7;
    if (!shift) return;
    const int delta = shadow >> shift;
    const int next = int(shadow) + ((io[0x10] & 8) ? -delta : delta);
    if (next > 2047) {
        stop(0);
    } else if (apply) {
        shadow = next;
        io[0x13] = next & 255;
        io[0x14] = (io[0x14] & 0xF8) | (next >> 8);
        sweep(false); // Hardware checks the following step for overflow too.
    }
}

void Apu::write(unsigned reg, unsigned char value) {
    if (reg == 0x26) {
        if (!(value & 0x80)) {
            std::fill(io + 0x10, io + 0x26, 0);
            for (auto &channel : channels) channel = {};
            frameClock = step = 0;
            io[0x26] = 0x70;
        } else io[0x26] |= 0x80;
        return;
    }
    if (!(io[0x26] & 0x80)) return;
    io[reg] = value;
    if (reg >= 0x24) return;

    const unsigned i = (reg - 0x10) / 5;
    const unsigned base = 0x10 + i * 5;
    auto &c = channels[i];
    const unsigned maxLength = i == 2 ? 256 : 64;
    if (reg == base + 1) c.length = maxLength - (value % maxLength);
    const unsigned env = io[base + 2];
    const bool dac = i == 2 ? io[0x1A] & 0x80 : env & 0xF8;
    if (!dac) stop(i);
    if (!dac || reg != base + 4 || !(value & 0x80)) return;

    io[0x26] |= 1 << i;
    if (!c.length) c.length = maxLength;
    c.timer = period(i);
    c.volume = env >> 4;
    c.envelope = env & 7;
    if (i == 2) c.phase = 0;
    if (i == 3) noise = 0x7FFF;
    if (i == 0) {
        shadow = io[0x13] | ((value & 7) << 8);
        sweepTimer = (io[0x10] >> 4) & 7;
        sweep(false);
    }
}

// Eight steps at 512 Hz clock length, sweep and volume at 256, 128 and 64 Hz.
void Apu::sequence() {
    for (unsigned i = 0; i < 4; ++i) {
        auto &c = channels[i];
        const unsigned base = 0x10 + 5 * i;
        if (!(step & 1) && (io[base + 4] & 0x40) && c.length && !--c.length)
            stop(i);
        if (step == 7 && i != 2 && c.envelope && !--c.envelope) {
            const unsigned env = io[base + 2];
            c.envelope = env & 7;
            if (env & 8) {
                if (c.volume < 15) ++c.volume;
            } else if (c.volume) --c.volume;
        }
    }
    if ((step & 3) == 2 && active(0) && sweepTimer && !--sweepTimer) {
        sweepTimer = (io[0x10] >> 4) & 7;
        if (sweepTimer) sweep(true);
    }
    step = (step + 1) & 7;
}

void Apu::mix() {
    if (samples.size() >= 2048) return; // Bound unattended headless runs.
    int left = 0, right = 0;
    for (unsigned i = 0; i < 4; ++i) {
        if (!active(i)) continue;
        const auto &c = channels[i];
        int level;
        if (i < 2) {
            static constexpr unsigned duty[] = {0x01, 0x81, 0x87, 0x7E};
            const auto pattern = duty[io[0x11 + 5 * i] >> 6];
            level = (pattern & (1 << (c.phase & 7))) ? int(c.volume) : -int(c.volume);
        } else if (i == 2) {
            const int packed = io[0x30 + (c.phase & 31) / 2];
            const int nibble = (c.phase & 1) ? packed & 15 : packed >> 4;
            const int volume = (io[0x1C] >> 5) & 3;
            level = volume ? (2 * nibble - 15) / (1 << (volume - 1)) : 0;
        } else {
            level = (noise & 1) ? -int(c.volume) : int(c.volume);
        }
        if (io[0x25] & (0x10 << i)) left += level;
        if (io[0x25] & (1 << i)) right += level;
    }
    samples.push_back(std::clamp(left * (((io[0x24] >> 4) & 7) + 1) * 64 + pcmLeft, -32768, 32767));
    samples.push_back(std::clamp(right * ((io[0x24] & 7) + 1) * 64 + pcmRight, -32768, 32767));
}

void Apu::tick(unsigned cycles) {
    while (cycles) {
        const unsigned delta = std::min({cycles, 8192 - frameClock,
                                         (frequency - sampleClock + rate - 1) / rate});
        cycles -= delta;
        if (io[0x26] & 0x80) {
            for (unsigned i = 0; i < 4; ++i) {
                if (!active(i)) continue;
                auto &c = channels[i];
                while (c.timer <= delta) {
                    c.timer += period(i);
                    if (i != 3) ++c.phase;
                    else {
                        const unsigned feedback = (noise ^ (noise >> 1)) & 1;
                        noise = (noise >> 1) | (feedback << 14);
                        if (io[0x22] & 8) noise = (noise & ~64u) | (feedback << 6);
                    }
                }
                c.timer -= delta;
            }
            frameClock += delta;
            if (frameClock == 8192) {
                frameClock = 0;
                sequence();
            }
        }
        sampleClock += delta * rate;
        if (sampleClock >= frequency) {
            sampleClock -= frequency;
            mix();
        }
    }
}
} // namespace gbemu
