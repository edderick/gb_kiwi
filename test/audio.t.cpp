#include <gtest/gtest.h>
#include "../Memory.h"

namespace {
using namespace gbemu;
class Audio : public ::testing::Test {
protected:
    Cartridge cart;
    Graphics lcd{Graphics::Display::Headless};
    Memory mem{&cart, &lcd};

    void SetUp() override {
        mem.write(0xFF26, 0x80);
        mem.write(0xFF24, 0x77);
    }
};

TEST_F(Audio, SpeedChangesKeepOutputAt48kHz) {
    auto &apu = mem.apu();
    for (unsigned percent : {200, 50, 125, 100}) {
        const auto hz = EmulationClock::normalHz * percent / 100;
        apu.setClockHz(hz);
        apu.tick(hz / 64);
        EXPECT_EQ(2 * Apu::rate / 64, apu.buffer().size());
        apu.clear();
    }
}

TEST_F(Audio, VolumeAttenuatesBothChannelsWithoutChangingRegisters) {
    mem.write(0xFF25, 0x11);
    mem.write(0xFF12, 0xF0);
    mem.write(0xFF14, 0x80);
    mem.tick(1024);
    auto &apu = mem.apu();
    auto original = apu.buffer();
    ASSERT_FALSE(original.empty());
    ASSERT_NE(0, original[0]);
    apu.applyVolume(50);
    for (size_t i = 0; i < original.size(); ++i)
        EXPECT_EQ(original[i] / 2, apu.buffer()[i]);
    apu.applyVolume(0);
    for (auto sample : apu.buffer()) EXPECT_EQ(0, sample);
    EXPECT_EQ(0x77, mem[0xFF24]);
}

TEST_F(Audio, TriggerLengthAndPower) {
    mem.write(0xFF11, 63);
    mem.write(0xFF12, 0xF0);
    mem.write(0xFF14, 0xC0);
    EXPECT_EQ(0xF1, mem[0xFF26]);
    mem.tick(8192);
    EXPECT_EQ(0xF0, mem[0xFF26]);
    mem.write(0xFF30, 0xAB);
    mem.write(0xFF26, 0);
    EXPECT_EQ(0x70, mem[0xFF26]);
    EXPECT_EQ(0, mem[0xFF24]);
    EXPECT_EQ(0xAB, mem[0xFF30]);
}

TEST_F(Audio, AllChannelsProduceStereoSamplesAt48kHz) {
    for (int i = 0; i < 4; ++i) {
        mem.write(0xFF25, 0x10 << i);
        mem.write(0xFF30, 0xF0);
        mem.write(0xFF1A, 0x80);
        mem.write(0xFF12 + 5 * i, i == 2 ? 0x20 : 0xF0);
        mem.write(0xFF14 + 5 * i, 0x80);
        mem.tick(16384);
        const auto &pcm = mem.apu().buffer();
        ASSERT_EQ((i % 2 ? 188 : 187) * 2u, pcm.size());
        bool audible = false;
        for (unsigned j = 0; j < pcm.size(); j += 2) {
            audible |= pcm[j] != 0;
            ASSERT_EQ(0, pcm[j + 1]);
        }
        EXPECT_TRUE(audible);
        mem.apu().clear();
    }
}

TEST_F(Audio, SweepOverflowAndDacDisableStopChannels) {
    mem.write(0xFF10, 0x11);
    mem.write(0xFF12, 0xF0);
    mem.write(0xFF14, 0x86);
    EXPECT_EQ(0, mem[0xFF26] & 1);
    mem.write(0xFF17, 0xF0);
    mem.write(0xFF19, 0x80);
    EXPECT_EQ(2, mem[0xFF26] & 2);
    mem.write(0xFF17, 0);
    EXPECT_EQ(0, mem[0xFF26] & 2);
}
TEST_F(Audio, EnvelopeFadesRightChannelToSilence) {
    mem.write(0xFF25, 2);
    mem.write(0xFF17, 0x11);
    mem.write(0xFF19, 0x80);
    mem.tick(65536);
    const auto &pcm = mem.apu().buffer();
    ASSERT_EQ(1500u, pcm.size());
    EXPECT_EQ(0, pcm[0]);
    EXPECT_NE(0, pcm[1]);
    EXPECT_EQ(0, pcm.back());
}
} // namespace
