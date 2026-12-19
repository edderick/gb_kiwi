#include <gtest/gtest.h>
#include "../Gba.h"
#include <filesystem>
#include <fstream>
#include <memory>

namespace {
class Advance : public testing::Test {
protected:
    const std::string path = std::string(TEST_ROM_PATH) + ".advance.gba";
    const std::string save = std::string(TEST_ROM_PATH) + ".advance.sav";
    std::unique_ptr<gbemu::Gba> machine;

    void load(std::initializer_list<unsigned> words = {}, const char *tag = "") {
        std::ofstream f(path, std::ios::binary);
        for (auto word : words)
            for (int j = 0; j < 4; ++j) f.put(char(word >> (8*j)));
        f.seekp(0xC0);
        f << tag << '\0';
        f.close();
        machine = std::make_unique<gbemu::Gba>(path);
    }
    void TearDown() override {
        machine.reset();
        std::filesystem::remove(path);
        std::filesystem::remove(save);
    }
};

TEST_F(Advance, ArmBranchesToThumbAndUsesStackAndConditionalFlags) {
    load({0xE3A00006, 0xE2801003, 0xE28F2001, 0xE12FFF12,
          0xB4034348, 0xBC0C2000, 0xD1002A36, 0xE7FE2463});
    for (int i=0; i<14; ++i) machine->step();
    EXPECT_EQ(54, machine->reg(2));
    EXPECT_EQ(9, machine->reg(3));
    EXPECT_EQ(99, machine->reg(4));
    EXPECT_EQ(0x03007F00, machine->reg(13));
}

TEST_F(Advance, ArmWritesBitmapAndReadsActiveLowButtons) {
    load({0xE3A00301, 0xE3A01003, 0xE3811C04, 0xE1C010B0,
          0xE3A02406, 0xE3A0301F, 0xE1C230B0, 0xEAFFFFFE});
    for (int i=0; i<8; ++i) machine->step();
    EXPECT_EQ(0x403, machine->read(0x4000000,2));
    machine->tick(280896);
    EXPECT_TRUE(machine->takeFrame());
    EXPECT_EQ(0xFF0000FFu, machine->pixels()[0]);
    machine->keys(0x301);
    EXPECT_EQ(0xFE, machine->read(0x4000130,2) & 1023);
}

TEST_F(Advance, MirroringDmaTimersAndSram) {
    load({}, "SRAM_V");
    auto &m = *machine;
    m.write(0x02000000, 0xABCDEF12);
    EXPECT_EQ(0xABCDEF12, m.read(0x02040000));
    m.write(0x40000D4, 0x02000000);
    m.write(0x40000D8, 0x06000000);
    m.write(0x40000DC, 0xC4000001);
    EXPECT_EQ(0xABCDEF12, m.read(0x06000000));
    EXPECT_NE(0, m.read(0x4000202,2) & 0x800);
    m.write(0x4000100, 0x00C0FFFC);
    m.tick(4);
    EXPECT_NE(0, m.read(0x4000202,2) & 8);
    m.write(0xE000003, 0x42,1);
    m.saveBattery();
    gbemu::Gba reloaded(path);
    EXPECT_EQ(0x42, reloaded.read(0xE000003,1));
}

TEST_F(Advance, TileSpritePriorityAndWindow) {
    load();
    auto &m = *machine;
    m.write(0x4000000,0x3100,2);
    m.write(0x4000008,0x0101,2);
    m.write(0x5000002,31,2);
    m.write(0x5000202,31<<10,2);
    m.write(0x6000000,0x11111111);
    m.write(0x6010000,0x11111111);
    m.write(0x4000040,2,2);
    m.write(0x4000044,160,2);
    m.write(0x4000048,1,2);
    m.write(0x400004A,0x11,2);
    m.tick(1006);
    EXPECT_EQ(0xFF0000FFu,m.pixels()[0]);
    EXPECT_EQ(0x0000FFFFu,m.pixels()[2]);
}

TEST_F(Advance, IndexedPageFlipAndAffineScale) {
    load();
    auto &m = *machine;
    m.write(0x4000000,0x414,2);
    m.write(0x4000020,512,2);
    m.write(0x5000002,992,2);
    m.write(0x600A000,0x00010000);
    m.tick(1006);
    EXPECT_EQ(0x000000FFu,m.pixels()[0]);
    EXPECT_EQ(0x00FF00FFu,m.pixels()[1]);
}

TEST_F(Advance, VblankWaitReturnsThroughUserIrqHandler) {
    load({0xEF050000,0xE3A05042,0xEAFFFFFE});
    auto &m = *machine;
    m.write(0x3007FFC,0x3000000);
    // Acknowledge IF and set the BIOS interrupt flag, then BX LR.
    unsigned pc = 0x3000000;
    for (unsigned word : {0xE3A00301u,0xE2800C02u,0xE3A01001u,0xE1C010B2u,
                          0xE3A00301u,0xE5001008u,0xE12FFF1Eu}) {
        m.write(pc,word);
        pc += 4;
    }
    m.write(0x4000004,8,2);
    m.write(0x4000200,1,2);
    m.step();
    m.step();
    EXPECT_EQ(0,m.reg(5));
    m.tick(1232*160);
    for (int i=0; i<10; ++i) m.step();
    EXPECT_EQ(0x42,m.reg(5));
    EXPECT_EQ(0,m.read(0x4000202,2));
    EXPECT_EQ(0,m.read(0x3007FF8));
}

TEST_F(Advance, TimerFeedsDirectSoundRightOnly) {
    load();
    auto &m = *machine;
    m.write(0x4000084,128,2);
    m.write(0x4000082,0x104,2);
    m.write(0x40000A0,0x40404040);
    m.write(0x4000100,0x0080FF00);
    m.tick(1024);
    const auto &samples = m.apu().buffer();
    ASSERT_GE(samples.size(),2u);
    EXPECT_EQ(0,samples[0]);
    EXPECT_EQ(8192,samples[1]);
}

TEST_F(Advance, ThumbCallsAndReturnsToArm) {
    // ADD r0,pc,#5 / ADD lr,pc,#4 / BX r0 / Thumb MOV, BX lr.
    load({0xE28F0005,0xE28FE004,0xE12FFF10,0x4770210A,0xE2812001});
    for (int i=0;i<6;++i) machine->step();
    EXPECT_EQ(11,machine->reg(2));
}

TEST_F(Advance, RepeatedTimerOverflowCascades) {
    load();
    auto &m = *machine;
    m.write(0x4000104,0x00840000);
    m.write(0x4000100,0x0080FFFC);
    m.tick(13);
    EXPECT_EQ(3,m.read(0x4000104,2));
    EXPECT_EQ(0xFFFD,m.read(0x4000100,2));
}

TEST_F(Advance, FlashBankSwitchAndSectorErase) {
    load({},"FLASH1M_V");
    auto &m = *machine;
    auto command = [&](unsigned cmd) {
        m.write(0xE005555,0xAA,1);
        m.write(0xE002AAA,0x55,1);
        m.write(0xE005555,cmd,1);
    };
    command(0xB0);
    m.write(0xE000000,1,1);
    command(0xA0);
    m.write(0xE002001,0x45,1);
    m.saveBattery();
    gbemu::Gba copy(path);
    EXPECT_EQ(255,copy.read(0xE002001,1));
    EXPECT_EQ(0x45,m.read(0xE002001,1));
    command(0x80);
    m.write(0xE005555,0xAA,1);
    m.write(0xE002AAA,0x55,1);
    m.write(0xE002000,0x30,1);
    EXPECT_EQ(255,m.read(0xE002001,1));
    std::ifstream in(save,std::ios::binary);
    EXPECT_EQ(0x45,in.seekg(0x12001).get());
}

TEST_F(Advance, EepromDmaSerialRoundTrip) {
    load({},"EEPROM_V");
    auto &m = *machine;
    auto issue = [&](bool read) {
        unsigned a = 0x2000000;
        auto send = [&](unsigned bit) { m.write(a,bit&1,2); a+=2; };
        send(1);
        send(read);
        for (int i=13; i>=0; --i) send(513>>i);
        if (!read) for (int i=63; i>=0; --i) send(0xCAFEBABEDEADBEEFULL>>i);
        send(0);
        m.write(0x40000D4,0x2000000);
        m.write(0x40000D8,0xD000000);
        m.write(0x40000DC,0x80000000 | (read ? 17 : 81));
    };
    issue(false);
    issue(true);
    m.write(0x40000D4,0xD000000);
    m.write(0x40000D8,0x2000000);
    m.write(0x40000DC,0x80000044);
    std::uint64_t value = 0;
    for (int i=0; i<64; ++i) value = (value<<1)|m.read(0x2000008+2*i,2);
    EXPECT_EQ(0xCAFEBABEDEADBEEFULL,value);
    m.saveBattery();
    EXPECT_EQ(8192,std::filesystem::file_size(save));
}

TEST_F(Advance, InteractiveRomPollsKeypadAcrossFrames) {
    // Branch past a GBA header, configure BG2 in mode 3 and repeatedly
    // fill the first pixel red when A is down, green otherwise.
    std::ofstream out(path,std::ios::binary);
    auto emit = [&](unsigned op) {
        for (int i=0; i<4; ++i) out.put(char(op>>(8*i)));
    };
    emit(0xEA00002E);
    out.seekp(0xB2);
    out.put(char(0x96));
    out.seekp(0xC0);
    for (unsigned op : {0xE3A00301u,0xE3A01003u,0xE3811C04u,0xE1C010B0u,
                        0xE3A02406u,0xE2800C01u,0xE1D033B0u,0xE3130001u,
                        0x03A0401Fu,0x13A04E3Eu,0xE1C240B0u,0xEAFFFFF9u}) emit(op);
    out.close();
    gbemu::Gba m(path);
    auto frame = [&]() {
        for (int j=0; j<100000 && !m.takeFrame(); ++j) m.step();
        return m.pixels()[0];
    };
    EXPECT_EQ(0x00FF00FFu,frame());
    m.keys(1);
    EXPECT_EQ(0xFF0000FFu,frame());
    m.keys(0);
    EXPECT_EQ(0x00FF00FFu,frame());
}

TEST_F(Advance, SoundStatusReflectsChannelAndMasterEnable) {
    load();
    auto &m = *machine;
    m.write(0x4000084,0x80,2);
    m.write(0x4000062,0xF080,2);
    m.write(0x4000064,0x8000,2);
    EXPECT_EQ(0x81,m.read(0x4000084,1));
    m.write(0x4000084,0,1);
    EXPECT_EQ(0,m.read(0x4000084,1));
}

TEST_F(Advance, BiosDecompressesOverlappingBackReferenceToVram) {
    load({0xE3A00402,0xE3A01406,0xEF120000});
    auto &m = *machine;
    m.write(0x2000000,0x810);
    m.write(0x2000004,0x30424120);
    m.write(0x2000008,1);
    for (int i=0;i<3;++i) m.step();
    EXPECT_EQ(0x42414241,m.read(0x6000000));
    EXPECT_EQ(0x42414241,m.read(0x6000004));
}

TEST_F(Advance, HblankDmaReplacesAffineOriginForNextRoadScanline) {
    load();
    auto &m = *machine;
    m.write(0x4000000,0x401,2); // Mode 1, BG2
    m.write(0x400000C,0x0100,2); // Map at 0x800, tile zero
    m.write(0x5000002,31,2);
    m.write(0x5000004,992,2);
    m.write(0x6000000,1,2);
    m.write(0x6000012,2,2); // Green at (2,2)
    // Four words per HBlank, reloading the destination at BG2PA.
    m.write(0x2000000,0x01000100);
    m.write(0x2000004,0x01000000);
    m.write(0x2000008,2<<8);
    m.write(0x200000C,2<<8);
    m.write(0x40000B0,0x2000000);
    m.write(0x40000B4,0x4000020);
    m.write(0x40000B8,0xA6600004);
    m.tick(1232+1006);
    EXPECT_EQ(0xFF0000FFu,m.pixels()[0]);
    EXPECT_EQ(0x00FF00FFu,m.pixels()[m.width]);
}

TEST_F(Advance, AffineStepsAccumulateAndReloadAtFrameStart) {
    load();
    auto &m = *machine;
    m.write(0x4000000,0x403,2);
    m.write(0x6000000,31,2);
    m.write(0x6000000+480,992,2);
    m.write(0x6000000+1440,31<<10,2);
    m.tick(1006);
    m.write(0x4000026,512,2);
    m.tick(2*1232);
    EXPECT_EQ(0x00FF00FFu,m.pixels()[m.width]);
    EXPECT_EQ(0x0000FFFFu,m.pixels()[2*m.width]);
    m.write(0x6000000,992,2);
    m.tick(226*1232);
    EXPECT_EQ(0x00FF00FFu,m.pixels()[0]);
}
} // namespace
