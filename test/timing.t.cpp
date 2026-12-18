#include "../EmulationClock.h"
#include <gtest/gtest.h>

namespace {
using namespace std::chrono;
using gbemu::EmulationClock;
using Time = EmulationClock::Time;
const Time start = Time{} + seconds(5);

TEST(Timing, OneSecondAtNormalGameBoySpeed) {
    EmulationClock clock(start);
    EXPECT_EQ(start + seconds(1), clock.deadline(4194304, start + milliseconds(997)));
}

TEST(Timing, FrameDeadlinesIncludeWorkAndDoNotAccumulateRoundingOrOversleep) {
    EmulationClock clock(start);
    auto now = start;
    for (unsigned frame = 1; frame <= 10000; ++frame) {
        const auto deadline = clock.deadline(frame * 70224ull, now);
        const auto expected = duration<double>(frame * 70224.0 / 4194304);
        ASSERT_EQ(start + duration_cast<Time::duration>(expected), deadline);
        now = deadline + milliseconds(2);
    }
}

TEST(Timing, ShortStallsCatchUpButLongPausesResetTheSchedule) {
    EmulationClock clock(start);
    const auto late = start + milliseconds(25);
    EXPECT_LE(clock.deadline(65536, late), late);
    EXPECT_EQ(start + microseconds(31250), clock.deadline(131072, late));
    const auto resumed = start + seconds(30);
    EXPECT_EQ(resumed, clock.deadline(196608, resumed));
    EXPECT_EQ(resumed + microseconds(15625), clock.deadline(262144, resumed));
}

TEST(Timing, ResumeUsesCurrentCycleCountEvenAfterHoursOfPlay) {
    constexpr auto stoppedAt = 4194304ull * 60 * 60 * 12;
    EmulationClock clock(start, stoppedAt);
    EXPECT_EQ(start + microseconds(15625), clock.deadline(stoppedAt + 65536, start));
}
} // namespace
