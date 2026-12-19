#include <gtest/gtest.h>
#include "../cpu.h"

namespace {
using namespace gbemu;

TEST(CgbBoot, DualModeAndExclusiveStartAtCartridgeEntry) {
    Cartridge cart;
    cart.load_rom(TEST_ROM_PATH);
    for (unsigned flag : {0x80, 0xC0}) {
        cart[0x143] = flag;
        EXPECT_TRUE(cart.is_color());
        Graphics lcd(Graphics::Display::Headless);
        CPU cpu(&cart, &lcd);
        EXPECT_EQ(0x100, cpu.PC);
        EXPECT_EQ(0xFFFE, cpu.SP);
        EXPECT_EQ(0x11, cpu.A);
        EXPECT_EQ(0x80, cpu.F);
        EXPECT_TRUE(cpu.flag.Z);
        EXPECT_EQ(0x91, cpu.memory()[0xFF40]);
        EXPECT_NE(0, cpu.memory()[0xFF50]);
    }
}

TEST(CgbBoot, MonochromeRegistersStayUnavailable) {
    Cartridge cart;
    Graphics lcd(Graphics::Display::Headless);
    CPU cpu(&cart, &lcd);
    EXPECT_EQ(0, cpu.PC);
    for (auto address : {0xFF4D, 0xFF4F, 0xFF55, 0xFF68, 0xFF69, 0xFF70}) {
        cpu.memory().write(address, 0);
        EXPECT_EQ(0xFF, cpu.memory()[address]);
    }
}

class Cgb : public testing::Test {
protected:
    Cartridge cart;
    Graphics lcd{Graphics::Display::Headless};
    Cgb() {
        cart.load_rom(TEST_ROM_PATH);
        cart[0x143] = 0xC0;
    }
};

TEST_F(Cgb, WramEchoAndVramBanksAreIndependent) {
    CPU cpu(&cart, &lcd);
    auto &m = cpu.memory();
    m.write(0xFF40, 0);
    m.write(0xC000, 42);
    for (int bank = 1; bank <= 7; ++bank) {
        m.write(0xFF70, bank);
        m.write(0xD123, bank);
    }
    for (int bank = 0; bank <= 7; ++bank) {
        m.write(0xFF70, bank);
        EXPECT_EQ(bank ? bank : 1, m[0xF123]);
        EXPECT_EQ(42, m[0xE000]);
    }
    m.write(0xFF4F, 1);
    m.write(0x8000, 7);
    m.write(0xFF4F, 0);
    EXPECT_EQ(0xFE, m[0xFF4F]);
    EXPECT_EQ(0, m[0x8000]);
    m.write(0xFF4F, 1);
    EXPECT_EQ(7, m[0x8000]);
}

void colour(Memory &m, unsigned port, unsigned index, unsigned rgb) {
    m.write(port, 0x80 | (index * 2));
    m.write(port + 1, rgb & 255);
    m.write(port + 1, rgb >> 8);
}

TEST_F(Cgb, PalettePortsWrapIndependentlyAndBlockedWritesStillIncrement) {
    CPU cpu(&cart, &lcd);
    auto &m = cpu.memory();
    colour(m, 0xFF68, 31, 0x1234);
    colour(m, 0xFF6A, 31, 0x5678);
    EXPECT_EQ(0, m[0xFF68] & 63);
    m.write(0xFF68, 0xBE);
    m.write(0xFF6A, 62);
    EXPECT_EQ(0x34, m[0xFF69]);
    EXPECT_EQ(0x78, m[0xFF6B]);
    m.tick(80);
    m.write(0xFF69, 0);
    EXPECT_EQ(0xFF, m[0xFF69]);
    EXPECT_EQ(63, m[0xFF68] & 63);
    m.tick(172);
    EXPECT_EQ(0x12, m[0xFF69]);
    m.write(0xFF68, 62);
    EXPECT_EQ(0x34, m[0xFF69]);
}

TEST_F(Cgb, BackgroundAndWindowUseBankFlipPaletteAndPreserveRenderedColours) {
    CPU cpu(&cart, &lcd);
    auto &m = cpu.memory();
    m.write(0xFF40, 0);
    colour(m, 0xFF68, 13, 0x001F);
    colour(m, 0xFF68, 6, 0x7C00);
    m.write(0x9800, 1);
    m.write(0x9C00, 2);
    m.write(0x8021, 0x80);
    m.write(0xFF4F, 1);
    m.write(0x9800, 0x6B); // bank 1, palette 3, both flips
    m.write(0x801E, 1);
    m.write(0x9C00, 1);
    m.write(0xFF4B, 15);
    m.write(0xFF40, 0xF0); // bit 0 controls priority, not visibility
    m.tick(252);
    colour(m, 0xFF68, 13, 0);
    EXPECT_EQ(0xFF0000FFu, lcd.pixel(0, 0));
    EXPECT_EQ(0x0000FFFFu, lcd.pixel(8, 0));
}

TEST_F(Cgb, SpritesRespectTilePriorityOamOrderAndMasterPriority) {
    CPU cpu(&cart, &lcd);
    auto &m = cpu.memory();
    m.write(0xFF40, 0);
    colour(m, 0xFF68, 1, 0x001F);
    colour(m, 0xFF6A, 29, 0x03E0);
    colour(m, 0xFF6A, 1, 0x7C00);
    for (int i = 0; i < 2; ++i) {
        m.write(0xFE00 + 4*i, 16);
        m.write(0xFE01 + 4*i, 12 - i);
        m.write(0xFE02 + 4*i, 1);
        m.write(0xFE03 + 4*i, i ? 0 : 0x0F);
    }
    for (int row = 0; row < 3; ++row) {
        m.write(0x8000 + row*2, 0x08);
        m.write(0x8010 + row*2, 0xFF);
    }
    m.write(0xFF4F, 1);
    m.write(0x9800, 0x80);
    for (int row = 0; row < 3; ++row) m.write(0x8010 + row*2, 0xF0);
    m.write(0xFF4F, 0);
    m.write(0xFF40, 0x93);
    m.tick(456);
    EXPECT_EQ(0xFF0000FFu, lcd.pixel(4, 0));
    EXPECT_EQ(0x00FF00FFu, lcd.pixel(5, 0));
    EXPECT_EQ(0x0000FFFFu, lcd.pixel(8, 0));
    m.write(0xFF40, 0x92);
    m.tick(456);
    EXPECT_EQ(0x00FF00FFu, lcd.pixel(4, 1));
    m.write(0xFF6C, 1);
    m.tick(456);
    EXPECT_EQ(0x0000FFFFu, lcd.pixel(4, 2));
}

void switchSpeed(CPU &cpu) {
    auto &m = cpu.memory();
    m.write(0xFF4D, 1);
    cpu.PC = 0xC000;
    m.write(0xC000, 0x10);
    m.write(0xC001, 0);
    EXPECT_EQ(CPU::CONTINUE_EXECUTION, cpu.fetch_and_execute());
    EXPECT_EQ(0xC002, cpu.PC);
}

TEST_F(Cgb, DoubleSpeedKeepsLcdAndAudioAtBaseRate) {
    CPU cpu(&cart, &lcd);
    auto &m = cpu.memory();
    m.write(0xFF40, 0);
    switchSpeed(cpu);
    EXPECT_EQ(0xFE, m[0xFF4D]);
    EXPECT_EQ(0, m[0xFF04]);
    m.apu().clear();
    m.write(0xFF40, 0x91);
    const auto base = m.baseClocks();
    m.tick(911);
    EXPECT_EQ(0, m[0xFF44]);
    m.tick(1);
    EXPECT_EQ(1, m[0xFF44]);
    EXPECT_EQ(3, m[0xFF04]);
    EXPECT_EQ(456, m.baseClocks() - base);
    EXPECT_NEAR(10, int(m.apu().buffer().size()), 2);
    switchSpeed(cpu);
    EXPECT_EQ(0x7E, m[0xFF4D]);
}

void startDma(Memory &m, unsigned control) {
    for (int i = 0; i < 48; ++i) m.write(0xD120 + i, i + 1);
    m.write(0xFF51, 0xD1);
    m.write(0xFF52, 0x2F);
    m.write(0xFF53, 0xE1);
    m.write(0xFF54, 0x3F);
    m.write(0xFF55, control);
}

TEST_F(Cgb, GeneralDmaStallsCpuAndUsesSelectedBanksAtBothSpeeds) {
    for (bool fast : {false, true}) {
        Graphics screen(Graphics::Display::Headless);
        CPU cpu(&cart, &screen);
        auto &m = cpu.memory();
        m.write(0xFF40, 0);
        if (fast) switchSpeed(cpu);
        m.write(0xFF4F, 1);
        m.write(0xFF70, 4);
        startDma(m, 1);
        const auto pc = cpu.PC;
        for (int i = 0; i < (fast ? 32 : 16); ++i) cpu.fetch_and_execute();
        EXPECT_EQ(pc, cpu.PC);
        EXPECT_EQ(0xFF, m[0xFF55]);
        EXPECT_EQ(1, m[0x8130]);
        EXPECT_EQ(32, m[0x814F]);
        m.write(0xFF4F, 0);
        EXPECT_EQ(0, m[0x8130]);
        cpu.fetch_and_execute();
        EXPECT_NE(pc, cpu.PC);
    }
}

TEST_F(Cgb, HblankDmaTransfersOncePerLineAndCanBeCancelled) {
    CPU cpu(&cart, &lcd);
    auto &m = cpu.memory();
    startDma(m, 0x82);
    m.tick(252);
    EXPECT_EQ(2, m[0xFF55]);
    m.tick(32);
    EXPECT_EQ(16, lcd[0x813F]);
    EXPECT_EQ(0, lcd[0x8140]);
    EXPECT_EQ(1, m[0xFF55]);
    m.tick(456);
    EXPECT_EQ(32, lcd[0x814F]);
    m.write(0xFF55, 0);
    EXPECT_EQ(0x80, m[0xFF55]);
    m.tick(456);
    EXPECT_EQ(0, lcd[0x8150]);
}

TEST_F(Cgb, HblankDmaWaitsWhileHaltedThenStallsOnlyForTheBlock) {
    CPU cpu(&cart, &lcd);
    auto &m = cpu.memory();
    cart[0x100] = 0x76;
    cart[0x101] = 0;
    m.write(0xFF0F, 0);
    m.write(0xFFFF, 1);
    startDma(m, 0x80);
    for (int i = 0; i < 114; ++i) cpu.fetch_and_execute();
    EXPECT_EQ(0, lcd[0x8130]);
    EXPECT_EQ(0, m[0xFF55]);
    m.write(0xFF0F, 1);
    cpu.fetch_and_execute();
    m.tick(248);
    const auto pc = cpu.PC;
    for (int i = 0; i < 8; ++i) cpu.fetch_and_execute();
    EXPECT_EQ(pc, cpu.PC);
    EXPECT_EQ(1, lcd[0x8130]);
    EXPECT_EQ(0xFF, m[0xFF55]);
    cpu.fetch_and_execute();
    EXPECT_NE(pc, cpu.PC);
}

TEST_F(Cgb, HblankDmaPausesDuringVblank) {
    CPU cpu(&cart, &lcd);
    auto &m = cpu.memory();
    m.tick(143 * 456);
    startDma(m, 0x81);
    m.tick(11 * 456);
    EXPECT_EQ(0, m[0xFF55]);
    EXPECT_EQ(0, lcd[0x8140]);
    m.tick(284);
    EXPECT_EQ(0xFF, m[0xFF55]);
    EXPECT_EQ(17, lcd[0x8140]);
}

TEST_F(Cgb, OamDmaLeavesTheOtherCpuBusAvailable) {
    CPU cpu(&cart, &lcd);
    auto &m = cpu.memory();
    m.write(0xC000, 0x53);
    cart[0x200] = 0xAB;
    m.write(0xFF46, 0xC0);
    EXPECT_EQ(0xAB, m[0x200]);
    EXPECT_EQ(0xFF, m[0xC000]);
    m.tick(640);
    EXPECT_EQ(0x53, lcd[0xFE00]);
    m.write(0xFF46, 2);
    EXPECT_EQ(0x53, m[0xC000]);
    EXPECT_EQ(0xFF, m[0x200]);
    m.tick(640);
    EXPECT_EQ(0xAB, lcd[0xFE00]);
}

TEST_F(Cgb, FastInternalSerialClockCompletesWithoutALinkPartner) {
    CPU cpu(&cart, &lcd);
    auto &m = cpu.memory();
    m.write(0xFF0F, 0);
    m.write(0xFF01, 0x55);
    m.write(0xFF02, 0x83);
    m.tick(127);
    EXPECT_NE(0, m[0xFF02] & 0x80);
    m.tick(1);
    EXPECT_EQ(0, m[0xFF02] & 0x80);
    EXPECT_EQ(0xFF, m[0xFF01]);
    EXPECT_EQ(8, m[0xFF0F] & 8);
}

TEST_F(Cgb, CartridgeProgramSwitchesSpeedCopiesTilesAndRenders) {
    const unsigned char program[] = {
        0xFE,0x11, 0x20,0xFE,       // Require CGB boot identifier
        0xAF, 0xE0,0x40,            // LCD off
        0x3E,1, 0xE0,0x4D, 0x10,0, // Switch to double speed
        0x3E,0x82, 0xE0,0x68,       // BG palette 0, colour 1
        0x3E,0x1F, 0xE0,0x69,
        0xAF, 0xE0,0x69,
        0x3E,2, 0xE0,0x51,          // Source $0200
        0xAF, 0xE0,0x52, 0xE0,0x53, 0xE0,0x54,
        0xE0,0x55,                  // One block to $8000
        0x3E,0x91, 0xE0,0x40,
        0x18,0xFE
    };
    for (unsigned i = 0; i < sizeof(program); ++i) cart[0x100 + i] = program[i];
    for (int row = 0; row < 8; ++row) cart[0x200 + row * 2] = 0xFF;
    CPU cpu(&cart, &lcd);
    for (int i = 0; i < 15000 && !lcd.takeFrame(); ++i) cpu.fetch_and_execute();
    EXPECT_EQ(0xFE, cpu.memory()[0xFF4D]);
    EXPECT_EQ(0xFF0000FFu, lcd.pixel(159, 143));
    EXPECT_EQ(144, lcd.d_line_y);
    Controls settings;
    settings.selectForCartridge(cart);
    SDL_Event key{};
    key.type = SDL_KEYDOWN;
    key.key.keysym.sym = SDLK_p;
    EXPECT_FALSE(settings.handle(key));
}

#ifdef CGB_ACID2_ROM
TEST(CgbReference, Acid2MatchesReferenceImage) {
    Cartridge cart;
    cart.load_rom(CGB_ACID2_ROM, Cartridge::LoadMode::Original);
    Graphics lcd(Graphics::Display::Headless);
    CPU cpu(&cart, &lcd);
    unsigned frames = 0;
    for (unsigned i = 0; i < 3000000 && frames < 30; ++i) {
        cpu.fetch_and_execute();
        if (lcd.takeFrame()) ++frames;
    }
    ASSERT_EQ(30, frames);
    // FNV-1a over row-major RGB bytes in cgb-acid2 v1.1 img/reference.png.
    Uint32 hash = 2166136261u;
    for (int y = 0; y < 144; ++y) {
        for (int x = 0; x < 160; ++x) {
            const auto rgba = lcd.pixel(x, y);
            for (int shift : {24, 16, 8})
                hash = (hash ^ ((rgba >> shift) & 255)) * 16777619u;
        }
    }
    EXPECT_EQ(0x6B997A62u, hash);
}
#endif
} // namespace
