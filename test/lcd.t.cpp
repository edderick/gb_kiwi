#include <gtest/gtest.h>
#include "../cpu.h"

namespace {
using namespace gbemu;
constexpr unsigned LCDC = 0xFF40, STAT = 0xFF41, LY = 0xFF44, LYC = 0xFF45;
constexpr unsigned IF = 0xFF0F, IE = 0xFFFF;
constexpr unsigned line = 456;

class Lcd : public ::testing::Test {
protected:
    Cartridge cartridge;
    Graphics graphics{Graphics::Display::Headless};
    CPU cpu{&cartridge, &graphics};
    Memory &mem = cpu.memory();

    void enable() { mem.write(LCDC, 0x80); }
    int mode() { return mem[STAT] & 3; }
};

TEST_F(Lcd, VisibleModeBoundaries) {
    enable();
    EXPECT_EQ(0, mem[LY]);
    EXPECT_EQ(2, mode());
    mem.tick(79);
    EXPECT_EQ(2, mode());
    mem.tick(1);
    EXPECT_EQ(3, mode());
    mem.tick(171);
    EXPECT_EQ(3, mode());
    mem.tick(1);
    EXPECT_EQ(0, mode());
    mem.tick(203);
    EXPECT_EQ(0, mem[LY]);
    mem.tick(1);
    EXPECT_EQ(1, mem[LY]);
    EXPECT_EQ(2, mode());
}

TEST_F(Lcd, VBlankRequestsOncePerFrameAndPreservesOtherRequests) {
    enable();
    mem[IF] = 4;
    mem.tick(144 * line - 1);
    EXPECT_EQ(143, mem[LY]);
    EXPECT_EQ(4, mem[IF]);
    mem.tick(1);
    EXPECT_EQ(144, mem[LY]);
    EXPECT_EQ(1, mode());
    EXPECT_EQ(5, mem[IF]);
    mem[IF] = 0;
    mem.tick(10 * line - 1);
    EXPECT_EQ(153, mem[LY]);
    EXPECT_EQ(0, mem[IF]);
    mem.tick(1);
    EXPECT_EQ(0, mem[LY]);
    EXPECT_EQ(2, mode());
    mem.tick(144 * line);
    EXPECT_EQ(1, mem[IF]);
}

TEST_F(Lcd, DisabledLcdResetsAndFreezesScan) {
    enable();
    mem.tick(line + 120);
    mem.write(LCDC, 0);
    mem.tick(154 * line);
    EXPECT_EQ(0, mem[LY]);
    EXPECT_EQ(0, mode());
    EXPECT_EQ(0, mem[IF]);
    enable();
    mem.tick(79);
    EXPECT_EQ(2, mode());
}

TEST_F(Lcd, CoincidenceRespondsToLineAndRegisterChanges) {
    mem.write(LYC, 1);
    mem.write(STAT, 0x40);
    enable();
    EXPECT_EQ(0, mem[STAT] & 4);
    mem.tick(line);
    EXPECT_EQ(4, mem[STAT] & 4);
    EXPECT_EQ(2, mem[IF]);
    mem[IF] = 0;
    mem.tick(100);
    EXPECT_EQ(0, mem[IF]);
    mem.write(LYC, 2);
    EXPECT_EQ(0, mem[STAT] & 4);
    mem.write(LYC, 1);
    EXPECT_EQ(2, mem[IF]);
}

TEST_F(Lcd, StatUsesCombinedRisingEdge) {
    mem.write(STAT, 0x28); // OAM and HBlank
    enable();
    EXPECT_EQ(2, mem[IF]);
    mem[IF] = 0;
    mem.tick(252);
    EXPECT_EQ(2, mem[IF]);
    mem[IF] = 0;
    mem.tick(204); // HBlank to OAM stays asserted
    EXPECT_EQ(0, mem[IF]);
    mem.tick(252);
    EXPECT_EQ(2, mem[IF]);
}

TEST_F(Lcd, VBlankCanRequestBothInterrupts) {
    mem.write(STAT, 0x10);
    enable();
    mem.tick(144 * line);
    EXPECT_EQ(3, mem[IF]);
}

TEST_F(Lcd, StatusAndLineAreReadOnly) {
    enable();
    mem.tick(line + 80);
    mem.write(LY, 42);
    mem.write(STAT, 0xFF);
    EXPECT_EQ(1, mem[LY]);
    EXPECT_EQ(0xFB, mem[STAT]);
}

TEST_F(Lcd, VideoMemoryAccessTracksMode) {
    mem.write(0x8000, 1);
    mem.write(0xFE00, 2);
    enable();
    EXPECT_EQ(1, mem[0x8000]);
    EXPECT_EQ(0xFF, mem[0xFE00]);
    mem.write(0xFE00, 3);
    mem.tick(80);
    EXPECT_EQ(0xFF, mem[0x8000]);
    EXPECT_EQ(0xFF, mem[0xFE00]);
    mem.write(0x8000, 4);
    mem.write(0xFE00, 5);
    mem.tick(172);
    EXPECT_EQ(1, mem[0x8000]);
    EXPECT_EQ(2, mem[0xFE00]);
    mem.write(0x8000, 6);
    mem.write(0xFE00, 7);
    mem.tick(144 * line - 252);
    EXPECT_EQ(6, mem[0x8000]);
    EXPECT_EQ(7, mem[0xFE00]);
}

TEST_F(Lcd, CpuAndHaltAdvanceDisplayAndDispatchVBlank) {
    cpu.PC = 0xC000;
    cpu.SP = 0xFFFE;
    mem[IE] = 1;
    mem[0xC000] = 0xFB; // EI
    mem[0xC001] = 0x00; // NOP
    mem[0xC002] = 0x76; // HALT
    enable();
    mem.tick(144 * line - 16);
    cpu.fetch_and_execute();
    cpu.fetch_and_execute();
    cpu.fetch_and_execute();
    EXPECT_EQ(0, mem[IF]);
    cpu.fetch_and_execute();
    EXPECT_EQ(1, mem[IF]);
    cpu.fetch_and_execute();
    EXPECT_EQ(0x40, cpu.PC);
    EXPECT_EQ(0, mem[IF]);
}

TEST_F(Lcd, FrameReadyOnceAtVBlankEvenWithInterruptsMasked) {
    enable();
    mem.tick(144 * line - 1);
    EXPECT_FALSE(graphics.takeFrame());
    mem.tick(1);
    EXPECT_TRUE(graphics.takeFrame());
    EXPECT_FALSE(graphics.takeFrame());
    mem.tick(154 * line);
    EXPECT_TRUE(graphics.takeFrame());
}

TEST_F(Lcd, CpuDispatchesStatAndAdvancesDuringInterruptEntry) {
    cpu.PC = 0xC000;
    cpu.SP = 0xFFFE;
    mem[0xC000] = 0xFB; // EI
    mem[0xC001] = 0x00;
    mem[IE] = 2;
    mem.write(STAT, 0x20);
    enable();
    mem.tick(52);
    cpu.fetch_and_execute();
    cpu.fetch_and_execute();
    EXPECT_EQ(2, mode());
    cpu.fetch_and_execute();
    EXPECT_EQ(0x48, cpu.PC);
    EXPECT_EQ(0, mem[IF]);
    EXPECT_EQ(3, mode());
}

TEST_F(Lcd, TakenBranchAdvancesFourMoreClocksThanFallthrough) {
    cpu.PC = 0xC000;
    mem[0xC000] = mem[0xC002] = 0x20; // JR NZ,+0
    enable();
    mem.tick(60);
    cpu.flag.Z = true;
    cpu.fetch_and_execute();
    EXPECT_EQ(8, cpu.CLK);
    EXPECT_EQ(2, mode());
    cpu.flag.Z = false;
    cpu.fetch_and_execute();
    EXPECT_EQ(20, cpu.CLK);
    EXPECT_EQ(3, mode());
}
} // namespace
