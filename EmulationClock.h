#pragma once
#include <chrono>

namespace gbemu {

class EmulationClock {
public:
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    static constexpr unsigned normalHz = 4194304;

    void setSpeed(unsigned percent, Time now, unsigned long long cycles) {
        frequency = normalHz * percent / 100;
        reset(now, cycles);
    }

    unsigned hz() const { return frequency; }

    void reset(Time now, unsigned long long cycles) {
        origin = now;
        baseCycles = cycles;
    }

    explicit EmulationClock(Time start, unsigned long long cycles = 0)
        : origin(start), baseCycles(cycles) {}

    Time deadline(unsigned long long cycles, Time now) {
        using namespace std::chrono;

        // Convert from the same origin on every batch to retain fractional
        // ticks. Split off whole seconds to keep intermediate products small.
        const auto elapsed = cycles - baseCycles;
        const auto target = origin + seconds(elapsed / frequency)
            + duration_cast<Clock::duration>(duration<double>(double(elapsed % frequency) / frequency));

        // Recover small scheduling delays, but don't replay a long suspension.
        if (now > target + milliseconds(100)) {
            reset(now, cycles);
            return now;
        }
        return target;
    }

private:
    unsigned frequency = normalHz;
    Time origin;
    unsigned long long baseCycles;
};

} // namespace gbemu
