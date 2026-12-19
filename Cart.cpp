#include "Cart.h"
#include <algorithm>
#include <cstdint>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <stdexcept>
#include <iostream>
#include <iomanip>  

namespace gbemu {

namespace {
constexpr unsigned romBankSize = 0x4000;
constexpr unsigned ramBankSize = 0x2000;

// The bundled Tic-Tac-Toe polls STAT only once before each sprite write.
// If it catches the end of HBlank, mode 2 discards the write. Run a
// two-phase wait on the emulated CPU so OAM access rules stay intact.
void fixTicTacToeOamWait(std::vector<unsigned char> &image) {
    if (image.size() != 0x8000 || image[0x14E] != 0xAA || image[0x14F] != 0xCD)
        return;
    // Identify this specific revision by FNV-1a over the entire image.
    std::uint32_t hash = 2166136261u;
    for (auto byte : image) hash = (hash ^ byte) * 16777619u;
    if (hash != 0x2B2A6F1Bu) return;

    // Use unused space in the loaded copy. With the LCD off, OAM is
    // already accessible and waiting for a mode transition would hang.
    const unsigned char wait[] = {
        0xF0, 0x40, 0x87, 0xD0,             // LDH A,(LCDC); ADD A,A; RET NC
        0xF0, 0x41, 0xE6, 2, 0x28, 0xFA,   // Loop until STAT bit 1 is set
        0xF0, 0x41, 0xE6, 2, 0x20, 0xFA,   // Loop until HBlank begins
        0xC9                                // RET
    };
    std::copy_n(wait, sizeof(wait), image.begin() + 0x3000);
    const unsigned char call[] = {0xCD, 0x00, 0x30, 0, 0, 0}; // CALL $3000, three NOPs
    for (unsigned offset : {0x04B5, 0x04BD, 0x04D2, 0x04E8})
        std::copy_n(call, sizeof(call), image.begin() + offset);
}

// Close and check the new file before replacing the last good save.
template <class Writer>
void replaceSave(const std::string &path, Writer write) {
    const auto temporary = path + ".tmp";
    std::ofstream out(temporary, std::ios::binary);
    write(out);
    out.close();
    if (!out) throw std::runtime_error("Cannot write save: " + temporary);
    std::filesystem::rename(temporary, path);
}

unsigned ramSize(unsigned code) {
    switch (code) {
        case 1: return 0x800;
        case 2: return ramBankSize;
        case 3: return 4 * ramBankSize;
        case 4: return 16 * ramBankSize;
        case 5: return 8 * ramBankSize;
        default: return 0;
    }
}
}

void Cartridge::load_rom(const std::string &filename, LoadMode mode) {
    std::ifstream file(filename, std::ios::binary | std::ios::ate);
    if (!file) throw std::runtime_error("Cannot open ROM: " + filename);
    const std::streamoff bytes = file.tellg();
    if (bytes < 2 * romBankSize || bytes > 8 * 1024 * 1024 || bytes % romBankSize)
        throw std::runtime_error("Invalid ROM file size: " + filename);

    // Commit the new image and mapper together only after a complete read.
    std::vector<unsigned char> image(bytes);
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(image.data()), bytes))
        throw std::runtime_error("Cannot read ROM: " + filename);

    if (mode == LoadMode::Compatible) fixTicTacToeOamWait(image);
    const unsigned type = image[0x147];
    const bool mbc1 = type >= 1 && type <= 3;
    const bool mbc3 = type >= 0x0F && type <= 0x13;
    const bool mbc5 = type >= 0x19 && type <= 0x1E;
    const bool timer = type == 0x0F || type == 0x10;
    const bool plainRam = type == 8 || type == 9;
    const bool hasRam = type == 2 || type == 3 || plainRam ||
                        type == 0x10 || type == 0x12 || type == 0x13 ||
                        (mbc5 && type != 0x19 && type != 0x1C);
    const bool battery = type == 3 || type == 9 || type == 0x10 || type == 0x13 ||
                         type == 0x1B || type == 0x1E;
    if ((mbc1 || mbc3 || mbc5) &&
        (image[0x148] > (mbc5 ? 8 : 6) || bytes != (2u << image[0x148]) * romBankSize))
        throw std::runtime_error("Banked ROM size disagrees with header: " + filename);
    if (hasRam && image[0x149] > (mbc5 ? 5 : 3))
        throw std::runtime_error("Unsupported cartridge RAM size: " + filename);

    std::vector<unsigned char> ram(hasRam ? ramSize(image[0x149]) : 0);
    std::string ramFile, rtcFile;
    std::optional<Mbc3Clock> clock;
    saveBattery();
    if (battery && !ram.empty()) {
        ramFile = std::filesystem::path(filename).replace_extension(".sav").string();
        if (std::filesystem::exists(ramFile)) {
            if (std::filesystem::equivalent(filename, ramFile))
                throw std::runtime_error("Save path matches ROM: " + filename);
            std::ifstream input(ramFile, std::ios::binary | std::ios::ate);
            if (!input || input.tellg() != std::streamoff(ram.size()) ||
                !input.seekg(0).read(reinterpret_cast<char*>(ram.data()), ram.size()))
                throw std::runtime_error("Unreadable or wrong-sized save: " + ramFile);
        }
    }
    bool newClock = false;
    if (timer) {
        clock.emplace(now());
        rtcFile = std::filesystem::path(filename).replace_extension(".rtc").string();
        newClock = !std::filesystem::exists(rtcFile);
        if (!newClock) {
            std::ifstream input(rtcFile);
            clock->load(input, now());
        }
    }

    d_rom.swap(image);
    d_ram.swap(ram);
    savePath.swap(ramFile);
    clockPath.swap(rtcFile);
    rtc = clock;
    clockDirty = newClock;
    mapper = mbc5 ? Mapper::Mbc5 : mbc3 ? Mapper::Mbc3 : mbc1 ? Mapper::Mbc1 : Mapper::Plain;
    ramEnabled = plainRam;
    lowBank = 1;
    upperBank = 0;
    advanced = false;
}

void Cartridge::saveBattery() {
    if (ramDirty) {
        replaceSave(savePath, [&](std::ostream &out) {
            out.write(reinterpret_cast<const char*>(d_ram.data()), d_ram.size());
        });
        ramDirty = false;
    }
    if (clockDirty) {
        replaceSave(clockPath, [&](std::ostream &out) { rtc->save(out); });
        clockDirty = false;
    }
}

unsigned Cartridge::romOffset(unsigned address) const {
    if (mapper == Mapper::Plain) return address;
    unsigned bank = address < romBankSize ? 0 : lowBank;
    if (mapper == Mapper::Mbc1 && (address >= romBankSize || advanced))
        bank |= upperBank << 5;
    // Only connected ROM address lines reach the chip.
    bank &= (d_rom.size() / romBankSize) - 1;
    return bank * romBankSize + address % romBankSize;
}

unsigned Cartridge::ramOffset(unsigned address) const {
    const bool banked = mapper == Mapper::Mbc3 || mapper == Mapper::Mbc5 || (advanced && d_ram.size() > ramBankSize);
    return (banked ? upperBank : 0) * ramBankSize + address - 0xA000;
}

unsigned char& Cartridge::mappedByte(unsigned short address) {
    if (address < 0x8000) {
        const unsigned offset = romOffset(address);
        if (offset < d_rom.size()) return d_rom[offset];
    } else if (address >= 0xA000 && address < 0xC000 && ramEnabled) {
        if (rtc && upperBank >= 8 && upperBank <= 12) return rtc->read(upperBank);
        const unsigned offset = ramOffset(address);
        if (offset < d_ram.size()) return d_ram[offset];
    }
    openBus = 0xFF;
    return openBus;
}

void Cartridge::write(unsigned short address, unsigned char value) {
    if (address >= 0xA000 && address < 0xC000) {
        if (!ramEnabled) return;
        if (rtc && upperBank >= 8 && upperBank <= 12) {
            rtc->write(upperBank, value, now());
            clockDirty = true;
            return;
        }
        const unsigned offset = ramOffset(address);
        if (offset < d_ram.size() && d_ram[offset] != value) {
            d_ram[offset] = value;
            ramDirty = !savePath.empty();
        }
        return;
    }
    if (mapper == Mapper::Plain || address >= 0x8000) return;
    if (address < 0x2000) {
        ramEnabled = (value & 0x0F) == 0x0A;
    } else if (mapper == Mapper::Mbc5) {
        if (address < 0x3000) lowBank = (lowBank & 0x100) | value;
        else if (address < 0x4000) lowBank = (lowBank & 255) | ((value & 1) << 8);
        else if (address < 0x6000) upperBank = value & (get_type() >= 0x1C ? 7 : 15);
    } else if (address < 0x4000) {
        lowBank = value & (mapper == Mapper::Mbc3 ? 0x7F : 0x1F);
        if (!lowBank) lowBank = 1;
    } else if (address < 0x6000) {
        upperBank = mapper == Mapper::Mbc3 ? value : value & 3;
    } else if (mapper == Mapper::Mbc1) {
        advanced = value & 1;
    } else if (rtc) {
        rtc->latch(value, now());
    }
}

unsigned char& Cartridge::operator[](unsigned int i) {
    return d_rom.at(i);
}

const unsigned char& Cartridge::operator[](unsigned int i) const {
    return d_rom.at(i);
}

bool Cartridge::check_graphic() const {
    unsigned char expected[] = 
        {0xce, 0xed, 0x66, 0x66, 0xcc, 0x0d, 0x00, 0x0b, 0x03, 0x73, 0x00, 0x83, 
         0x00, 0x0c, 0x00, 0x0d, 0x00, 0x08, 0x11, 0x1f, 0x88, 0x89, 0x00, 0x0e, 
         0xdc, 0xcc, 0x6e, 0xe6, 0xdd, 0xdd, 0xd9, 0x99, 0xbb, 0xbb, 0x67, 0x63, 
         0x6e, 0x0e, 0xec, 0xcc, 0xdd, 0xdc, 0x99, 0x9f, 0xbb, 0xb9, 0x33, 0x3e};

    // TODO: Find a logging library...
    std::cout << "Checking Nintendo Graphic: \n";

    for (int i = 0x0104; i <= 0x0133 ; i++) {
        if ((*this)[i]  != expected[i - 0x0104]) {
            return false;  
        }
        std::cout << std::setfill('0') << std::setw(2) << std::hex
                  << (short) ((unsigned char) ((*this)[i])) << " ";
    }

    std::cout << "\nPass!\n" << std::flush;
    return true;
}

std::string Cartridge::get_title() const {
    std::stringstream title;
    for (int i = 0x0134; i <= 0x0142 ; i++) {
        title << ((*this)[i]);
    }
    return title.str();
}

bool Cartridge::is_color() const {
    return d_rom.size() > 0x143 && (d_rom[0x143] & 0x80);
}

unsigned char Cartridge::get_type() const {
    return (*this)[0x0147];
}

unsigned char Cartridge::get_rom_size_code() const {
    return (*this)[0x0148];
}

unsigned char Cartridge::get_ram_size_code() const {
    return (*this)[0x0149];
}

}  // Close Namespace gbemu

// TODO: Pull Out into tests
/*
int main() {
    Cartridge c;
    c.load_rom("/users/ejfs1g10/Downloads/Pokemon Red/Pokemon Red.gb");
    c.check_graphic();
    cout << "Game title: " << c.get_title() << endl;
    cout << "Is Colour: " << c.is_color() << endl;
    cout << "Cart Type: " << hex << (int) c.get_type() << endl;
    cout << "ROM Size Code: " << hex << (int) c.get_rom_size_code() << endl;
    cout << "RAM Size Code: " << hex << (int) c.get_ram_size_code() << endl;
    return 0;
}
*/
