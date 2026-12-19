#include "Mbc3Clock.h"
#include <istream>
#include <ostream>
#include <stdexcept>

namespace gbemu {

void Mbc3Clock::advance(std::time_t now) {
    const auto previous = lastUpdate;
    lastUpdate = now;
    if ((live[4] & 0x40) || now <= previous) return;

    // The nine-bit day counter wraps every 512 days. Carry stays set
    // until the game clears it, including while the emulator is closed.
    const unsigned days = live[3] | ((live[4] & 1) << 8);
    unsigned long long elapsed = now - previous;
    elapsed += live[0] + 60 * (live[1] + 60 * (live[2] + 24 * days));
    live[0] = elapsed % 60;
    live[1] = (elapsed / 60) % 60;
    live[2] = (elapsed / 3600) % 24;
    const auto totalDays = elapsed / 86400;
    live[3] = totalDays & 0xFF;
    live[4] = (live[4] & 0x80) | (totalDays >= 512 ? 0x80 : 0) | ((totalDays >> 8) & 1);
}

void Mbc3Clock::write(unsigned reg, unsigned char value, std::time_t now) {
    static constexpr unsigned masks[] = {0x3F, 0x3F, 0x1F, 0xFF, 0xC1};
    advance(now);
    live[reg - 8] = value & masks[reg - 8];
}

void Mbc3Clock::latch(unsigned char value, std::time_t now) {
    if (latchArmed && value == 1) {
        advance(now);
        snapshot = live;
    }
    latchArmed = value == 0;
}

void Mbc3Clock::save(std::ostream &out) const {
    out << lastUpdate;
    for (auto value : live) out << ' ' << unsigned(value);
    out << '\n';
}

void Mbc3Clock::load(std::istream &in, std::time_t now) {
    if (!(in >> lastUpdate) || lastUpdate < 0) throw std::runtime_error("Invalid RTC timestamp");
    for (auto &reg : live) {
        unsigned value;
        if (!(in >> value) || value > 255) throw std::runtime_error("Invalid RTC register");
        reg = value;
    }
    advance(now);
    snapshot = live;
}

} // namespace gbemu
