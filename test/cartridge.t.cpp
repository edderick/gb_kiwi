#include <gtest/gtest.h>
#include <gmock/gmock.h>
#include <cstdio>
#include <fstream>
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

    void TearDown() override { std::remove(path.c_str()); }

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
} // namespace
