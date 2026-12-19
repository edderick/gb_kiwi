#pragma once

#include <array>
#include <ctime>
#include <iosfwd>

namespace gbemu {

class Mbc3Clock {
    using Registers = std::array<unsigned char, 5>;
    Registers live{};
    Registers snapshot{};
    std::time_t lastUpdate;
    bool latchArmed = false;

    void advance(std::time_t now);

public:
    explicit Mbc3Clock(std::time_t now = 0) : lastUpdate(now) {}
    unsigned char &read(unsigned reg) { return snapshot[reg - 8]; }
    void write(unsigned reg, unsigned char value, std::time_t now);
    void latch(unsigned char value, std::time_t now);
    void save(std::ostream &out) const;
    void load(std::istream &in, std::time_t now);
};

} // namespace gbemu
