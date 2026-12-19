#include "../EmulationClock.h"
#include "../Controls.h"
#include <gtest/gtest.h>

namespace {
using namespace std::chrono;
using gbemu::EmulationClock;
using Time = EmulationClock::Time;
const Time start = Time{} + seconds(5);

TEST(Controls, MouseAndKeyboardAdjustLiveSettings) {
    gbemu::Controls settings;
    SDL_Event event{};
    event.type = SDL_MOUSEBUTTONDOWN;
    event.button.button = SDL_BUTTON_LEFT;
    event.button.y = 100;
    EXPECT_FALSE(settings.handle(event));
    for (int i : {1, 2, 5}) {
        const auto rect = settings.button(i / 2, i % 2);
        event.button.x = rect.x + rect.w / 2;
        event.button.y = rect.y + rect.h / 2;
        EXPECT_TRUE(settings.handle(event));
    }
    EXPECT_EQ(480, settings.width());
    EXPECT_EQ(432, settings.gameHeight());
    EXPECT_EQ(90, settings.volume);
    EXPECT_EQ(125, settings.speed);

    event.type = SDL_KEYDOWN;
    for (auto key : {SDLK_1, SDLK_4, SDLK_5}) {
        event.key.keysym.sym = key;
        for (int n = 0; n < 10; ++n) EXPECT_TRUE(settings.handle(event));
    }
    EXPECT_EQ(1, settings.scale);
    EXPECT_EQ(100, settings.volume);
    EXPECT_EQ(50, settings.speed);
}

TEST(Controls, PlusAndMinusScaleTheDisplayOnBothKeyboards) {
    gbemu::Controls settings;
    SDL_Event event{};
    event.type = SDL_KEYDOWN;
    for (auto key : {SDLK_PLUS, SDLK_EQUALS, SDLK_KP_PLUS}) {
        event.key.keysym.sym = key;
        ASSERT_TRUE(settings.handle(event));
    }
    EXPECT_EQ(5, settings.scale);
    for (auto key : {SDLK_MINUS, SDLK_KP_MINUS}) {
        event.key.keysym.sym = key;
        ASSERT_TRUE(settings.handle(event));
    }
    EXPECT_EQ(3, settings.scale);
    event.type = SDL_KEYUP;
    EXPECT_FALSE(settings.handle(event));
    EXPECT_EQ(3, settings.scale);
}

TEST(Controls, SwatchesSelectTheDisplayedPaletteAtEveryScale) {
    gbemu::Controls settings;
    SDL_Event click{};
    click.type = SDL_MOUSEBUTTONDOWN;
    click.button.button = SDL_BUTTON_LEFT;
    for (int scale = 1; scale <= 6; ++scale) {
        settings.scale = scale;
        for (int i = 0; i < int(settings.palettes.size()); ++i) {
            const auto rect = settings.swatch(i);
            EXPECT_GE(rect.x, 0);
            EXPECT_LE(rect.x + rect.w, settings.width());
            click.button.x = rect.x + rect.w / 2;
            click.button.y = rect.y + rect.h / 2;
            EXPECT_TRUE(settings.handle(click));
            EXPECT_EQ(i, settings.palette);
        }
    }
}

TEST(Timing, ChangingSpeedRebasesDeadlinesAndSurvivesStop) {
    EmulationClock clock(start);
    const auto change = start + seconds(10);
    const auto cycles = 10ull * EmulationClock::normalHz;
    clock.setSpeed(200, change, cycles);
    EXPECT_EQ(change + milliseconds(500), clock.deadline(cycles + EmulationClock::normalHz, change));
    clock.reset(change + seconds(1), cycles);
    EXPECT_EQ(change + milliseconds(1500), clock.deadline(cycles + EmulationClock::normalHz, change));
    clock.setSpeed(50, change, cycles);
    EXPECT_EQ(change + seconds(2), clock.deadline(cycles + EmulationClock::normalHz, change));
}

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
