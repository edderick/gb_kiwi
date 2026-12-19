#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include <cstdio>
#include <fstream>
#include <filesystem>
#include <stdexcept>
#include <utility>
#include <vector>
#include "../cpu.h"
#include "mock_graphics.h"

namespace {
using namespace gbemu;

class CartridgeBus : public ::testing::Test {
protected:
    Cartridge cart;
    MockGraphics graphics;
    CPU cpu{&cart, &graphics};
    Memory &mem = cpu.memory();
    const std::string path = std::string(TEST_ROM_PATH) + ".cartridge";

    const std::string save = std::string(TEST_ROM_PATH) + ".sav";
    const std::string rtc = std::string(TEST_ROM_PATH) + ".rtc";

    void TearDown() override {
        std::remove(path.c_str());
        std::remove(save.c_str());
        std::remove(rtc.c_str());
    }

    // Fill each 16 KiB bank with its number so both ends identify the mapping.
    void load(unsigned type, unsigned romCode, unsigned ramCode = 0) {
        std::ofstream file(path, std::ios::binary);
        for (unsigned bank = 0; bank < (2u << romCode); ++bank) {
            std::string data(0x4000, static_cast<char>(bank));
            if (bank == 0) {
                data[0x147] = type;
                data[0x148] = romCode;
                data[0x149] = ramCode;
            }
            file.write(data.data(), data.size());
        }
        file.close();
        ASSERT_TRUE(file.good());
        cart.load_rom(path);
        mem.write(0xFF50, 1);
    }
};

TEST_F(CartridgeBus, RomOnlyIgnoresControllerWrites) {
    load(0, 0);
    mem.write(0x2000, 3);
    mem.write(0x4000, 2);
    EXPECT_EQ(0, mem[0x2000]);
    EXPECT_EQ(1, mem[0x4000]);
    EXPECT_EQ(1, mem[0x7FFF]);
}

TEST_F(CartridgeBus, TicTacToeCompatibilityOnlyAppliesToTheBundledRevision) {
    cart.load_rom(TTT_ROM_PATH);
    ASSERT_EQ(0xCD, cart[0x04D2]); // Call the two-phase wait
    cart.load_rom(TTT_ROM_PATH, Cartridge::LoadMode::Original);
    ASSERT_EQ(0x8000u, cart.size());
    ASSERT_EQ(0xF0, cart[0x04D2]); // Original STAT poll
    ASSERT_EQ(0, cart[0x3000]);

    // A revision with the same header and global checksum must be left alone.
    std::vector<unsigned char> revision(cart.size());
    for (unsigned i = 0; i < cart.size(); ++i) revision[i] = cart[i];
    std::swap(revision[0x0100], revision[0x0101]);
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(revision.data()), revision.size());
    file.close();
    ASSERT_TRUE(file.good());
    cart.load_rom(path);
    EXPECT_EQ(0xF0, cart[0x04D2]);
    EXPECT_EQ(0, cart[0x3000]);
}

TEST_F(CartridgeBus, SwitchesLowBitsAndRemapsZero) {
    load(1, 3);
    EXPECT_EQ(1, mem[0x4000]);
    mem.write(0x2000, 0xE5);
    EXPECT_EQ(5, mem[0x4000]);
    EXPECT_EQ(5, mem[0x7FFF]);
    EXPECT_EQ(0, mem[0x3FFF]);
    mem.write(0x3FFF, 0x20);
    EXPECT_EQ(1, mem[0x4000]);
}

TEST_F(CartridgeBus, UpperBitsAndAdvancedModeSelectBothWindows) {
    load(1, 6);
    mem.write(0x4000, 0xFE);
    mem.write(0x2000, 0);
    EXPECT_EQ(0, mem[0]);
    EXPECT_EQ(65, mem[0x4000]);
    mem.write(0x6000, 1);
    EXPECT_EQ(64, mem[0]);
    EXPECT_EQ(64, mem[0x3FFF]);
    EXPECT_EQ(65, mem[0x4000]);
    mem.write(0x7FFF, 0);
    EXPECT_EQ(0, mem[0]);
}

TEST_F(CartridgeBus, SmallRomUsesOnlyConnectedAddressLines) {
    load(1, 1);
    mem.write(0x5FFF, 3);
    mem.write(0x2000, 6);
    EXPECT_EQ(2, mem[0x4000]);
    mem.write(0x2000, 4);
    EXPECT_EQ(0, mem[0x4000]);
}

TEST_F(CartridgeBus, NoRamDoesNotExposeRomBytes) {
    load(1, 1);
    mem.write(0x0000, 0x0A);
    mem.write(0xA000, 0x55);
    EXPECT_EQ(0xFF, mem[0xA000]);
    EXPECT_EQ(0xFF, mem[0xBFFF]);
    EXPECT_EQ(2, cart[0xA000]);
}

TEST_F(CartridgeBus, RamEnableUsesLowNibbleAndIgnoresDisabledWrites) {
    load(2, 1, 2);
    EXPECT_EQ(0xFF, mem[0xA000]);
    mem.write(0x1FFF, 0xFA);
    mem.write(0xA000, 0x12);
    mem.write(0xBFFF, 0x34);
    mem.write(0, 0x0B);
    mem.write(0xA000, 0x56);
    EXPECT_EQ(0xFF, mem[0xBFFF]);
    mem.write(0, 0x0A);
    EXPECT_EQ(0x12, mem[0xA000]);
    EXPECT_EQ(0x34, mem[0xBFFF]);
    EXPECT_EQ(2, cart[0xA000]);
}

TEST_F(CartridgeBus, FourRamBanksAreIndependentAndSimpleModeUsesBankZero) {
    load(3, 1, 3);
    mem.write(0, 0x0A);
    mem.write(0x6000, 1);
    for (int i = 0; i < 4; ++i) {
        mem.write(0x4000, i);
        mem.write(0xA123, 0x40 + i);
    }
    mem.write(0x6000, 0);
    EXPECT_EQ(0x40, mem[0xA123]);
    mem.write(0x6000, 1);
    for (int i = 0; i < 4; ++i) {
        mem.write(0x4000, i);
        EXPECT_EQ(0x40 + i, mem[0xA123]);
    }
}

TEST_F(CartridgeBus, ReloadReplacesImageAndResetsMapper) {
    load(2, 2, 2);
    mem.write(0x2000, 5);
    mem.write(0, 0x0A);
    load(1, 1);
    EXPECT_EQ(0x10000u, cart.size());
    EXPECT_EQ(1, cart.get_type());
    EXPECT_EQ(1, mem[0x4000]);
    EXPECT_EQ(0xFF, mem[0xA000]);
}

TEST_F(CartridgeBus, CpuStoreChangesNextInstructionFetch) {
    load(1, 1);
    cpu.A = 2;
    cpu.PC = 0x3FFD;
    cart[0x3FFD] = 0xEA; // LD ($2000),A
    cart[0x3FFE] = 0;
    cart[0x3FFF] = 0x20;
    cart[0x8000] = 0x3E; // LD A,$42 in bank 2
    cart[0x8001] = 0x42;
    cpu.fetch_and_execute();
    ASSERT_EQ(0x4000, cpu.PC);
    cpu.fetch_and_execute();
    EXPECT_EQ(0x42, cpu.A);
}

TEST_F(CartridgeBus, RejectsTruncatedImageWithoutReplacingCurrentCartridge) {
    load(1, 1);
    std::ofstream(path, std::ios::binary).write("short", 5);
    EXPECT_THROW(cart.load_rom(path), std::runtime_error);
    EXPECT_EQ(0x10000u, cart.size());
}

TEST_F(CartridgeBus, MissingFileReportsError) {
    EXPECT_THROW(cart.load_rom(path + ".missing"), std::runtime_error);
}

TEST_F(CartridgeBus, PlainRamIsAlwaysAccessibleAndSeparateFromRom) {
    load(8, 1, 2);
    mem.write(0xA000, 0x55);
    EXPECT_EQ(0x55, mem[0xA000]);
    EXPECT_EQ(2, cart[0xA000]);
}

TEST_F(CartridgeBus, RomOnlyHasNoRamWindow) {
    load(0, 0);
    for (unsigned addr : {0xA000, 0xBFFF}) {
        mem.write(addr, 0x31);
        EXPECT_EQ(0xFF, mem[addr]);
    }
    EXPECT_THROW(cart[0x8000], std::out_of_range);
}

TEST_F(CartridgeBus, SmallRamWindowStaysWithinAllocation) {
    load(2, 0, 1);
    mem.write(0, 0x0A);
    mem.write(0xA7FF, 0x77);
    mem.write(0xA800, 0x44);
    EXPECT_EQ(0x77, mem[0xA7FF]);
    EXPECT_EQ(0xFF, mem[0xA800]);
    EXPECT_EQ(0xFF, mem[0xBFFF]);
}

TEST_F(CartridgeBus, IncompleteMbc1BankSetIsRejected) {
    load(1, 1);
    std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
    file.seekp(0x148);
    file.put(6);
    file.close();
    ASSERT_TRUE(file.good());
    EXPECT_THROW(cart.load_rom(path), std::runtime_error);
    EXPECT_EQ(1, cart.get_rom_size_code());
}

TEST_F(CartridgeBus, DirectCpuStoreSelectsBankWithoutEditingRom) {
    load(1, 1);
    unsigned char low = 0, high = 0x20;
    cpu.A = 3;
    cpu.execute(0xEA, low, high);
    EXPECT_EQ(3, mem[0x4000]);
    EXPECT_EQ(0, cart[0x2000]);
}
TEST_F(CartridgeBus, DmaReadsSelectedRomBank) {
    load(1, 1);
    Graphics lcd(Graphics::Display::Headless);
    Memory bus(&cart, &lcd);
    bus.write(0x2000, 3);
    bus.write(0xFF46, 0x40);
    bus.tick(640);
    EXPECT_EQ(3, bus[0xFE00]);
    EXPECT_EQ(3, bus[0xFE9F]);
}

TEST_F(CartridgeBus, Mbc5SelectsNineBitRomBanksIncludingZeroAndSixteenRamBanks) {
    load(0x1B, 8, 4);
    cart[256 * 0x4000] = 0xAB;
    mem.write(0x2000, 0);
    EXPECT_EQ(0, mem[0x4000]);
    mem.write(0x3000, 1);
    EXPECT_EQ(0xAB, mem[0x4000]);
    mem.write(0x2FFF, 0xFF);
    EXPECT_EQ(0xFF, mem[0x4000]);
    EXPECT_EQ(0, mem[0x3FFF]);
    mem.write(0, 0x0A);
    mem.write(0x4000, 15);
    mem.write(0xA000, 42);
    mem.write(0x4000, 0);
    EXPECT_EQ(0, mem[0xA000]);
    cart.saveBattery();
    cart.load_rom(path);
    mem.write(0, 0x0A);
    mem.write(0x4000, 15);
    EXPECT_EQ(42, mem[0xA000]);
}

TEST_F(CartridgeBus, Mbc5RumbleBitDoesNotSelectRamBankEight) {
    load(0x1D, 1, 5);
    mem.write(0, 0x0A);
    mem.write(0x4000, 7);
    mem.write(0xA000, 42);
    mem.write(0x4000, 15);
    EXPECT_EQ(42, mem[0xA000]);
}

TEST_F(CartridgeBus, Mbc3SelectsSevenBitBanksWithoutChangingFixedWindow) {
    load(0x11, 6);
    EXPECT_TRUE(cart.hasBankController());
    EXPECT_EQ(1, mem[0x4000]);
    for (unsigned bank : {2, 0x20, 0x40, 0x60, 0x7F}) {
        mem.write(0x2000, bank | 0x80);
        mem.write(0x4000, 3);
        EXPECT_EQ(0, mem[0x3FFF]);
        EXPECT_EQ(bank, mem[0x4000]);
        EXPECT_EQ(bank, mem[0x7FFF]);
    }
    mem.write(0x3FFF, 0x80);
    EXPECT_EQ(1, mem[0x4000]);
    mem.write(0, 0x0A);
    EXPECT_EQ(0xFF, mem[0xA000]);
}

TEST_F(CartridgeBus, Mbc3RejectsIncompleteRomWithoutReplacingCurrentMapper) {
    load(0x11, 2);
    mem.write(0x2000, 4);
    std::filesystem::resize_file(path, 0x8000);
    EXPECT_THROW(cart.load_rom(path), std::runtime_error);
    EXPECT_EQ(4, mem[0x4000]);
}

TEST_F(CartridgeBus, Mbc3RamIsGatedAndIndependentOfRomAndClockSelection) {
    load(0x12, 5, 3);
    mem.write(0x2000, 0x62);
    EXPECT_EQ(0x22, mem[0x4000]);
    mem.write(0xA000, 0x88);
    mem.write(0, 0x0A);
    EXPECT_EQ(0, mem[0xA000]);
    for (int bank = 0; bank < 4; ++bank) {
        mem.write(0x4000, bank);
        mem.write(0xBFFF, 0x50 + bank);
    }
    for (int bank : {4, 8, 12, 255}) {
        mem.write(0x4000, bank);
        mem.write(0xBFFF, 0);
        EXPECT_EQ(0xFF, mem[0xBFFF]);
    }
    for (int bank = 0; bank < 4; ++bank) {
        mem.write(0x5FFF, bank);
        EXPECT_EQ(0x50 + bank, mem[0xBFFF]);
    }
    mem.write(0x1FFF, 0);
    EXPECT_EQ(0xFF, mem[0xBFFF]);
    EXPECT_EQ(0x22, mem[0x4000]);
    cart.saveBattery();
    EXPECT_FALSE(std::filesystem::exists(save));
}

TEST_F(CartridgeBus, BatteryRamSurvivesRestartAndOnlyWritesWhenChanged) {
    load(0x13, 5, 3);
    cart.saveBattery();
    EXPECT_FALSE(std::filesystem::exists(save));
    mem.write(0, 0x0A);
    mem.write(0x4000, 3);
    mem.write(0xBFFF, 0x42);
    mem.write(0, 0);
    cart.saveBattery();
    ASSERT_TRUE(std::filesystem::exists(save));
    EXPECT_EQ(32768u, std::filesystem::file_size(save));
    Cartridge reopened;
    reopened.load_rom(path);
    EXPECT_EQ(0xFF, reopened.mappedByte(0xBFFF));
    reopened.write(0, 0x0A);
    reopened.write(0x4000, 3);
    EXPECT_EQ(0x42, reopened.mappedByte(0xBFFF));
    reopened.write(0xBFFF, 0x55);
    reopened.saveBattery();
    cart.load_rom(path);
    mem.write(0, 0x0A);
    mem.write(0x4000, 3);
    EXPECT_EQ(0x55, mem[0xBFFF]);
}

TEST_F(CartridgeBus, BatteryRejectsTruncatedSaveWithoutOverwritingIt) {
    load(0x13, 1, 3);
    std::ofstream(save, std::ios::binary).write("short", 5);
    EXPECT_THROW(cart.load_rom(path), std::runtime_error);
    EXPECT_EQ(5u, std::filesystem::file_size(save));
}

TEST_F(CartridgeBus, Mbc3ClockLatchesHaltsAndCarriesAcrossRestart) {
    load(0x10, 1, 3);
    static std::time_t now;
    now = 1000;
    auto clock = [] { return now; };
    Cartridge timed(clock);
    timed.load_rom(path);
    timed.write(0, 0x0A);
    auto set = [&](unsigned reg, unsigned value) {
        timed.write(0x4000, reg);
        timed.write(0xA000, value);
    };
    set(12, 0x41);
    set(11, 255);
    set(10, 23);
    set(9, 59);
    set(8, 59);
    now += 10;
    set(12, 1);
    timed.write(0x6000, 0);
    timed.write(0x6000, 1);
    timed.write(0x4000, 8);
    now += 2;
    timed.write(0x6000, 1);
    EXPECT_EQ(59, timed.mappedByte(0xBFFF));
    timed.saveBattery();
    now += 5;
    Cartridge reopened(clock);
    reopened.load_rom(path);
    reopened.write(0, 0x0A);
    reopened.write(0x6000, 0);
    reopened.write(0x6000, 1);
    reopened.write(0x4000, 8);
    EXPECT_EQ(6, reopened.mappedByte(0xA000));
    reopened.write(0x4000, 12);
    EXPECT_EQ(0x80, reopened.mappedByte(0xA000));
}

TEST_F(CartridgeBus, Mbc3TimerOnlyGatesClockWithoutProvidingRam) {
    load(0x0F, 1);
    mem.write(0x4000, 12);
    mem.write(0xA000, 0x40);
    mem.write(0x6000, 0);
    mem.write(0x6000, 1);
    EXPECT_EQ(0xFF, mem[0xA000]);
    mem.write(0, 0x0A);
    EXPECT_EQ(0, mem[0xA000]);
    mem.write(0xBFFF, 0x40);
    mem.write(0x6000, 0);
    mem.write(0x6000, 1);
    EXPECT_EQ(0x40, mem[0xA000]);
    mem.write(0x4000, 0);
    EXPECT_EQ(0xFF, mem[0xA000]);
    cart.saveBattery();
    EXPECT_TRUE(std::filesystem::exists(rtc));
    EXPECT_FALSE(std::filesystem::exists(save));
}

TEST_F(CartridgeBus, PokemonRedReachesNewGameAndProfessorOak) {
    // Isolate the run from any save next to the user's ROM.
    std::filesystem::copy_file(RED_ROM_PATH, path, std::filesystem::copy_options::overwrite_existing);
    cart.load_rom(path, Cartridge::LoadMode::Original);
    Graphics lcd(Graphics::Display::Headless);
    CPU game(&cart, &lcd);
    Memory &bus = game.memory();
    bus.write(0xFF50, 1);
    game.PC = 0x100;
    game.A = 1;
    game.SP = 0xFFFE;
    auto runTo = [&](unsigned seconds) {
        while (game.CLK < seconds * 4194304u) {
            auto before = game.CLK;
            game.fetch_and_execute();
            if (before == game.CLK) return false;
        }
        return true;
    };
    ASSERT_TRUE(runTo(7));
    bus.start = true;
    ASSERT_TRUE(runTo(8));
    bus.start = false;
    ASSERT_TRUE(runTo(11));
    bus.start = true;
    ASSERT_TRUE(runTo(12));
    bus.start = false;
    ASSERT_TRUE(runTo(15));
    bus.a = true;
    ASSERT_TRUE(runTo(16));
    bus.a = false;
    ASSERT_TRUE(runTo(20));
    // Decode the game's text tiles from the window map.
    auto text = [&](unsigned x, unsigned y, unsigned length) {
        std::string result;
        while (length--) {
            unsigned tile = lcd[0x9C00 + 32 * y + x++];
            if (tile >= 0x80 && tile < 0x9A) result += 'A' + tile - 0x80;
            else if (tile >= 0xA0 && tile < 0xBA) result += 'a' + tile - 0xA0;
            else result += tile == 0x7F ? ' ' : '?';
        }
        return result;
    };
    ASSERT_EQ("NEW GAME", text(2, 2, 8));
    bus.a = true;
    ASSERT_TRUE(runTo(21));
    bus.a = false;
    ASSERT_TRUE(runTo(27));
    EXPECT_EQ("Hello there", text(1, 14, 11));
}
} // namespace
