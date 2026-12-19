#include <gtest/gtest.h>
#include <fstream>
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
constexpr Uint32 white = 0xFFFFFFFF, light = 0xAAAAAAFF, dark = 0x555555FF, black = 0x000000FF;

TEST_F(Lcd, DmaCopiesOneBytePerFourClocks) {
    for (int i = 0; i < 160; ++i) mem.write(0xC000 + i, i + 1);
    mem.write(0xFF46, 0xC0);
    mem.tick(3);
    EXPECT_EQ(0, graphics[0xFE00]);
    mem.tick(1);
    EXPECT_EQ(1, graphics[0xFE00]);
    EXPECT_EQ(0, graphics[0xFE01]);
    mem.tick(635);
    EXPECT_EQ(159, graphics[0xFE9E]);
    EXPECT_EQ(0, graphics[0xFE9F]);
    mem.tick(1);
    for (int i = 0; i < 160; ++i) ASSERT_EQ(i + 1, mem[0xFE00 + i]);
}

TEST_F(Lcd, DmaBlocksCpuExceptHighRamAndCanRestart) {
    mem.write(0xC000, 11);
    mem.write(0xD000, 22);
    mem.write(0xFF46, 0xC0);
    mem.tick(8);
    EXPECT_EQ(0xFF, mem[0xC000]);
    EXPECT_EQ(0xFF, mem[0xFE00]);
    mem.write(0xC000, 33);
    mem.write(0xFF80, 44);
    EXPECT_EQ(44, mem[0xFF80]);
    mem.write(0xFF46, 0xD0);
    mem.tick(640);
    EXPECT_EQ(22, mem[0xFE00]);
    EXPECT_EQ(11, mem[0xC000]);
}

TEST_F(Lcd, DmaUsesVideoMemoryDuringTransferMode) {
    mem.write(0x8000, 42);
    enable();
    mem.tick(80);
    mem.write(0xFF46, 0x80);
    mem.tick(4);
    EXPECT_EQ(42, graphics[0xFE00]);
}

class Sprites : public Lcd {
protected:
    void SetUp() override {
        mem.write(0xFF47, 0xE4);
        mem.write(0xFF48, 0xE4);
        mem.write(0xFF49, 0xFC);
        graphics[0x8010] = 0xA0; // Tile 1 starts with colors 1, 2, 3, 0.
        graphics[0x8011] = 0x60;
    }

    void sprite(int index, int x, int y, int tile, int flags = 0) {
        unsigned addr = 0xFE00 + index * 4;
        graphics[addr] = y + 16;
        graphics[addr + 1] = x + 8;
        graphics[addr + 2] = tile;
        graphics[addr + 3] = flags;
    }

    void frame(unsigned control = 0x93) {
        mem.write(LCDC, control);
        mem.tick(144 * line);
        ASSERT_TRUE(graphics.takeFrame());
        graphics.dump_display();
    }
};

class TicTacToe : public Lcd {
protected:
    void checkCursor(unsigned releaseDelay) {
        cartridge.load_rom(TTT_ROM_PATH);
        // Replay from cartridge entry without depending on the working
        // directory for the boot ROM. Preserve the traced LCD phase.
        constexpr unsigned bootClocks = 23580484;
        constexpr unsigned second = 4194304;
        cpu.PC = 0x0100;
        mem.write(0xFF50, 1);
        mem.write(LCDC, 0x91);
        mem.tick(153 * line + 108);

        auto runUntil = [&](unsigned target) {
            while (cpu.CLK + bootClocks < target) {
                const auto before = cpu.CLK;
                cpu.fetch_and_execute();
                if (cpu.CLK == before) return false;
            }
            return true;
        };
        ASSERT_TRUE(runUntil(9 * second));
        mem.start = true;
        ASSERT_TRUE(runUntil(10 * second));
        mem.start = false;
        ASSERT_TRUE(runUntil(12 * second));
        mem.a = true;
        ASSERT_TRUE(runUntil(13 * second + releaseDelay));
        mem.a = false;
        ASSERT_TRUE(runUntil(14 * second));

        // Both input sequences reach the board with the cursor centered.
        ASSERT_EQ(0x4C, graphics[0xFE00]);
        ASSERT_EQ(0x54, graphics[0xFE01]);
        EXPECT_EQ(3, graphics[0xFE02]);
        EXPECT_EQ(black, graphics.pixel(79, 60));
    }
};

TEST_F(TicTacToe, CenterCursorVisibleAfterARelease) {
    checkCursor(0);
}

TEST_F(TicTacToe, CenterCursorVisibleAfterLaterARelease) {
    checkCursor(150000);
}

TEST_F(Sprites, TicTacToeCursorWaitsForOamAccessAcrossScanlines) {
    // ttt.gb at 0x04D2 polls STAT before assigning tile 3 to sprite 0.
    const unsigned char program[] = {
        0xF0, 0x41, // LDH A,(STAT)
        0xE6, 0x02, // AND 2
        0x20, 0xFA, // JR NZ, back to LDH
        0x7A,       // LD A,D
        0x77        // LD (HL),A
    };
    cpu.PC = 0xC000;
    for (unsigned i = 0; i < sizeof(program); ++i) mem[cpu.PC + i] = program[i];
    cpu.H = 0xFE;
    cpu.L = 0x02;
    cpu.D = 3;
    sprite(0, 0, 2, 0);
    graphics[0x8030] = graphics[0x8031] = 0x18; // Cursor's top row.
    mem.write(LCDC, 0x93);
    mem.tick(line - 4);
    ASSERT_EQ(0, mode());

    // Only the opcode fetch fits in HBlank. The STAT read sees OAM
    // search on the next line, so the loop must wait for its HBlank.
    const unsigned end = cpu.PC + sizeof(program);
    for (unsigned i = 0; i < 64 && cpu.PC != end; ++i) cpu.fetch_and_execute();
    ASSERT_EQ(end, cpu.PC);
    EXPECT_EQ(1, mem[LY]);
    EXPECT_EQ(0, mode());
    EXPECT_EQ(3, graphics[0xFE02]);
    mem.tick(2 * line); // Finish line 2 even if the loop exited early.
    EXPECT_EQ(black, graphics.pixel(3, 2));
}

TEST_F(Lcd, CursorTileWriteIsBlockedWhenOnlyOpcodeFetchFitsInHBlank) {
    cpu.PC = 0xC000;
    mem[cpu.PC] = 0x77; // LD (HL),A
    cpu.H = 0xFE;
    cpu.L = 0x02;
    cpu.A = 3;
    enable();
    mem.tick(line - 4);
    ASSERT_EQ(0, mode());
    cpu.fetch_and_execute();
    EXPECT_EQ(2, mode());
    EXPECT_EQ(0, graphics[0xFE02]);
}

TEST_F(Sprites, GbcUsesPokemonRedHeaderAndRecoloursBothObjectPalettes) {
    // Read just the header so local battery saves have no bearing on the test.
    cartridge.load_rom(TEST_ROM_PATH);
    std::ifstream rom(RED_ROM_PATH, std::ios::binary);
    ASSERT_TRUE(rom.read(reinterpret_cast<char*>(&cartridge[0]), 0x150));
    Controls controls;
    controls.selectForCartridge(cartridge);
    EXPECT_STREQ("GBC", controls.palettes[controls.palette].name);
    sprite(0, 0, 0, 1);
    sprite(1, 8, 0, 1, 0x10);
    mem.write(0xFF49, 0xE4);
    graphics[0x8000] = 0x10;
    frame();
    graphics.applyControls(controls);
    EXPECT_EQ(0x7BFF31FFu, graphics.pixel(0, 0));
    EXPECT_EQ(0x008400FFu, graphics.pixel(1, 0));
    EXPECT_EQ(0xFF8484FFu, graphics.pixel(3, 0));
    EXPECT_EQ(0x943A3AFFu, graphics.pixel(9, 0));
}

TEST_F(Lcd, GbcChecksLicenseeAllSixteenBytesAndFourthLetter) {
    cartridge.load_rom(TEST_ROM_PATH);
    for (int i = 0x134; i <= 0x143; ++i) cartridge[i] = 0;
    cartridge[0x14B] = 1;
    cartridge[0x143] = 0xDB; // Tetris checksum
    Controls controls;
    auto colours = [&]() {
        controls.selectForCartridge(cartridge);
        return controls.palettes.back();
    };
    EXPECT_EQ(0xFFFF00FFu, colours().shades[1]);
    cartridge[0x14B] = 0x33;
    cartridge[0x144] = '0';
    cartridge[0x145] = '2';
    EXPECT_EQ(0x7BFF31FFu, colours().shades[1]); // Default
    cartridge[0x145] = '1';
    cartridge[0x137] = 'E';
    cartridge[0x143] = 0x46 - 'E';
    EXPECT_EQ(0x000000FFu, colours().object0[0]); // Unaligned Mario palette
    cartridge[0x137] = 'R';
    cartridge[0x143] = 256 + 0x46 - 'R';
    EXPECT_EQ(0xFFFF00FFu, colours().object0[0]);
    cartridge[0x137] = 'Z';
    cartridge[0x143] = 256 + 0x46 - 'Z';
    EXPECT_EQ(0x7BFF31FFu, colours().shades[1]);
}

TEST_F(Sprites, LandSeparatesSpriteColoursFromSceneryAndRestoresGrey) {
    mem.write(0xFF49, 0xE4);
    sprite(0, 0, 0, 1);
    sprite(1, 8, 0, 1, 0x10);
    sprite(2, 16, 0, 1, 0x80);
    graphics[0x8000] = 0x90;
    frame();
    Controls controls;
    controls.selectForTitle("SUPER MARIOLAND");
    graphics.applyControls(controls);
    EXPECT_EQ(0xFFD39AFFu, graphics.pixel(0, 0)); // Face
    EXPECT_EQ(0x2257B8FFu, graphics.pixel(1, 0)); // Overalls
    EXPECT_EQ(0xBC2033FFu, graphics.pixel(2, 0)); // Cap
    EXPECT_EQ(0xFFCA4BFFu, graphics.pixel(8, 0)); // Second object palette
    EXPECT_EQ(0x57AD62FFu, graphics.pixel(3, 0)); // Transparent sprite pixel
    EXPECT_EQ(graphics.pixel(3, 0), graphics.pixel(16, 0)); // Behind scenery
    controls.selectForTitle("TETRIS");
    graphics.applyControls(controls);
    EXPECT_EQ(light, graphics.pixel(0, 0));
    EXPECT_EQ(black, graphics.pixel(2, 0));
}

TEST_F(Sprites, DisplayPaletteRecoloursExistingSpritesAndBackground) {
    sprite(0, 0, 0, 1);
    graphics[0x8000] = 0x10; // Background shade 1 behind transparent sprite pixel.
    frame();
    Controls controls;
    EXPECT_EQ(light, graphics.pixel(0, 0));
    SDL_Event key{};
    key.type = SDL_KEYDOWN;
    key.key.keysym.sym = SDLK_p;
    for (int i = 1; i <= int(controls.palettes.size()); ++i) {
        ASSERT_TRUE(controls.handle(key));
        graphics.applyControls(controls);
        const auto &palette = controls.palettes[i % controls.palettes.size()];
        EXPECT_EQ(palette.object0[1], graphics.pixel(0, 0));
        EXPECT_EQ(palette.object0[2], graphics.pixel(1, 0));
        EXPECT_EQ(palette.object0[3], graphics.pixel(2, 0));
        EXPECT_EQ(palette.shades[1], graphics.pixel(3, 0));
        EXPECT_EQ(palette.shades[0], graphics.pixel(4, 0));
    }
    EXPECT_EQ(0, controls.palette);
}

TEST_F(Sprites, DmaFeedsSpritesWithTransparentColorZero) {
    mem.write(0xC000, 16);
    mem.write(0xC001, 8);
    mem.write(0xC002, 1);
    mem.write(0xFF46, 0xC0);
    mem.tick(640);
    graphics[0x8000] = 0x10;
    frame();
    EXPECT_EQ(light, graphics.pixel(0, 0));
    EXPECT_EQ(dark, graphics.pixel(1, 0));
    EXPECT_EQ(black, graphics.pixel(2, 0));
    EXPECT_EQ(light, graphics.pixel(3, 0));
}

TEST_F(Sprites, FlipsAndSecondPaletteWithClipping) {
    sprite(0, 0, 0, 1, 0x70);
    sprite(1, -1, 9, 1);
    sprite(2, 159, 143, 1);
    frame();
    EXPECT_EQ(black, graphics.pixel(7, 7));
    EXPECT_EQ(white, graphics.pixel(0, 0));
    EXPECT_EQ(dark, graphics.pixel(0, 9));
    EXPECT_EQ(light, graphics.pixel(159, 143));
}

TEST_F(Sprites, TallSpritesUseEvenTileAndFlipBothHalves) {
    graphics[0x8020] = 0x80;
    graphics[0x8031] = 0x80;
    sprite(0, 0, 0, 3);
    sprite(1, 8, 0, 3, 0x40);
    frame(0x86);
    EXPECT_EQ(light, graphics.pixel(0, 0));
    EXPECT_EQ(dark, graphics.pixel(0, 8));
    EXPECT_EQ(dark, graphics.pixel(8, 7));
    EXPECT_EQ(light, graphics.pixel(8, 15));
}

TEST_F(Sprites, LowerXThenEarlierOamWins) {
    sprite(0, 1, 0, 1, 0x10);
    sprite(1, 0, 0, 1);
    sprite(2, 0, 0, 1, 0x10);
    frame();
    EXPECT_EQ(dark, graphics.pixel(1, 0));
    EXPECT_EQ(black, graphics.pixel(3, 0));
}

TEST_F(Sprites, FirstTenMatchingSpritesIncludeOffscreenX) {
    for (int i = 0; i < 9; ++i) sprite(i, -8, 0, 1);
    sprite(9, 16, 0, 1);
    sprite(10, 0, 0, 1);
    frame();
    EXPECT_EQ(light, graphics.pixel(16, 0));
    EXPECT_EQ(white, graphics.pixel(0, 0));
}

TEST_F(Sprites, PriorityUsesBackgroundColorBeforePaletteMapping) {
    mem.write(0xFF47, 0x03); // Color zero maps to black, color one to white.
    graphics[0x8000] = 0x80;
    sprite(0, 0, 0, 1, 0x80);
    sprite(1, 0, 0, 1, 0x10);
    frame();
    EXPECT_EQ(white, graphics.pixel(0, 0));
    EXPECT_EQ(dark, graphics.pixel(1, 0));
}

TEST_F(Sprites, HBlankPaletteWritesOnlyAffectLaterLines) {
    sprite(0, 0, 0, 1);
    graphics[0x8012] = 0x80;
    mem.write(LCDC, 0x82);
    mem.tick(252);
    mem.write(0xFF48, 0xFC);
    mem.tick(144 * line - 252);
    graphics.dump_display();
    EXPECT_EQ(light, graphics.pixel(0, 0));
    EXPECT_EQ(black, graphics.pixel(0, 1));
}
TEST_F(Lcd, HighRamRoutineStartsDmaAtEndOfStoreAndKeepsRunning) {
    mem.write(0xC000, 0x91);
    mem.write(0xC09F, 0x92);
    cpu.PC = 0xFF80;
    cpu.A = 0xC0;
    mem[0xFF80] = 0xE0; // LDH ($46),A
    mem[0xFF81] = 0x46;
    mem[0xFF82] = 0x04; // INC B
    cpu.fetch_and_execute();
    EXPECT_EQ(0, graphics[0xFE00]);
    cpu.fetch_and_execute();
    EXPECT_EQ(1, cpu.B);
    EXPECT_EQ(0x91, graphics[0xFE00]);
    mem.tick(635);
    EXPECT_EQ(0, graphics[0xFE9F]);
    mem.tick(1);
    EXPECT_EQ(0x92, mem[0xFE9F]);
}

TEST_F(Sprites, TallModeAloneDoesNotEnableObjects) {
    sprite(0, 0, 0, 1);
    frame(0x84);
    EXPECT_EQ(white, graphics.pixel(0, 8));
}

TEST_F(Sprites, BackgroundScrollWrapsAt256) {
    mem.write(0xFF43, 255);
    graphics[0x981F] = 2;
    graphics[0x8020] = 1;
    graphics[0x8001] = 0x80;
    frame();
    EXPECT_EQ(light, graphics.pixel(0, 0));
    EXPECT_EQ(dark, graphics.pixel(1, 0));
}

constexpr unsigned WY = 0xFF4A, WX = 0xFF4B;
constexpr unsigned windowOn = 0xF1; // Window at 9C00, background at 9800.

class WindowLayer : public Lcd {
protected:
    void SetUp() override {
        mem.write(0xFF47, 0xE4); // Identity palette
        mem.write(WX, 7);
        mem.write(WY, 0);
        graphics[0x9C00] = 1;
        graphics[0x8010] = 0x80; // First pixel of each row is light, dark, black.
        graphics[0x8013] = 0x80;
        graphics[0x8014] = graphics[0x8015] = 0x80;
    }
};

TEST_F(WindowLayer, PositionIsIndependentOfBackgroundScroll) {
    mem.write(0xFF42, 17);
    mem.write(0xFF43, 9);
    mem.write(WX, 19);
    mem.write(WY, 5);
    graphics[0x9C01] = 1;
    graphics[0x9C20] = 1;
    mem.write(LCDC, windowOn);
    mem.tick(14 * line);
    EXPECT_EQ(white, graphics.pixel(12, 4));
    EXPECT_EQ(white, graphics.pixel(11, 5));
    EXPECT_EQ(light, graphics.pixel(12, 5));
    EXPECT_EQ(light, graphics.pixel(20, 5));
    EXPECT_EQ(light, graphics.pixel(12, 13));
}

TEST_F(WindowLayer, ClipsAtBothEdgesAndPausesWhenOffscreen) {
    graphics[0x8010] = 0x01;
    mem.write(WX, 0); // Only the last column of the first tile is visible.
    mem.write(LCDC, windowOn);
    mem.tick(line);
    EXPECT_EQ(light, graphics.pixel(0, 0));
    mem.write(WX, 167);
    mem.tick(line);
    EXPECT_EQ(white, graphics.pixel(159, 1));
    mem.write(WX, 166);
    mem.tick(line);
    EXPECT_EQ(white, graphics.pixel(158, 2));
    EXPECT_EQ(dark, graphics.pixel(159, 2));
}

TEST_F(WindowLayer, DisabledLinesDoNotConsumeWindowRows) {
    mem.write(LCDC, windowOn);
    mem.tick(line);
    mem.write(LCDC, windowOn & ~0x20);
    mem.tick(6 * line);
    mem.write(LCDC, windowOn);
    mem.tick(line);
    mem.write(LCDC, windowOn & ~1);
    mem.tick(line);
    mem.write(LCDC, windowOn);
    mem.tick(line);
    EXPECT_EQ(white, graphics.pixel(0, 1));
    EXPECT_EQ(dark, graphics.pixel(0, 7));
    EXPECT_EQ(white, graphics.pixel(0, 8));
    EXPECT_EQ(black, graphics.pixel(0, 9));
}

TEST_F(WindowLayer, AlternateMapAndSignedTileNumbersUseBackgroundPalette) {
    graphics[0x9800] = 0xFF; // Signed tile -1 starts at 8FF0.
    graphics[0x8FF0] = 0x80;
    mem.write(0xFF47, 0x0C);
    mem.write(LCDC, 0xA9); // Window at 9800, background at 9C00.
    mem.tick(line);
    EXPECT_EQ(black, graphics.pixel(0, 0));
}

TEST_F(WindowLayer, ColorZeroReplacesBackgroundAndControlsSpritePriority) {
    graphics[0x8000] = 0x60; // Nonzero background behind window colors 0, 0.
    graphics[0x8020] = graphics[0x8021] = 0xC0;
    graphics[0xFE00] = 16;
    graphics[0xFE01] = 8;
    graphics[0xFE02] = 2;
    graphics[0xFE03] = 0x80; // Behind nonzero background or window colors
    mem.write(0xFF48, 0xE4);
    mem.write(LCDC, windowOn | 2);
    mem.tick(line);
    EXPECT_EQ(light, graphics.pixel(0, 0));
    EXPECT_EQ(black, graphics.pixel(1, 0));
    EXPECT_EQ(white, graphics.pixel(2, 0));
}

TEST_F(WindowLayer, WyMatchLatchesUntilNextFrame) {
    mem.write(LCDC, windowOn);
    mem.tick(line);
    mem.write(WY, 2);
    mem.tick(line);
    EXPECT_EQ(dark, graphics.pixel(0, 1));
    mem.tick(155 * line); // Through line 2 of the next frame
    EXPECT_EQ(white, graphics.pixel(0, 0));
    EXPECT_EQ(light, graphics.pixel(0, 2));
}

TEST_F(WindowLayer, LcdRestartResetsWindowPosition) {
    mem.write(LCDC, windowOn);
    mem.tick(3 * line);
    mem.write(LCDC, 0);
    mem.write(LCDC, windowOn);
    mem.tick(line);
    EXPECT_EQ(light, graphics.pixel(0, 0));
}
} // namespace
