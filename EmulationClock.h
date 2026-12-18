#pragma once
#include <chrono>

namespace gbemu {

class EmulationClock {
public:
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;

    explicit EmulationClock(Time start, unsigned long long cycles = 0)
        : origin(start), baseCycles(cycles) {}

    Time deadline(unsigned long long cycles, Time now) {
        using namespace std::chrono;
        constexpr long long frequency = 4194304;
        using Ticks = duration<long long, std::ratio<1, frequency>>;

        // Convert from the same origin on every batch to retain fractional
        // ticks. Split off whole seconds to keep intermediate products small.
        const auto elapsed = cycles - baseCycles;
        const auto target = origin + seconds(elapsed / frequency)
            + duration_cast<Clock::duration>(Ticks(elapsed % frequency));

        // Recover small scheduling delays, but don't replay a long suspension.
        if (now > target + milliseconds(100)) {
            origin = now;
            baseCycles = cycles;
            return now;
        }
        return target;
    }

private:
    Time origin;
    unsigned long long baseCycles;
};

} // namespace gbemu
