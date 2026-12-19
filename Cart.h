#ifndef CART_H
#define CART_H

#include <string> 
#include <vector>

namespace gbemu {

class Cartridge {
    private:
        // PRIVATE DATA
        std::vector<unsigned char> d_rom;
        std::vector<unsigned char> d_ram;
        bool mbc1 = false;
        bool ramEnabled = false;
        bool advanced = false;
        unsigned lowBank = 1;
        unsigned upperBank = 0;
        unsigned char openBus = 0xFF;

        unsigned romOffset(unsigned address) const;
        unsigned ramOffset(unsigned address) const;

    public:
        // PUBLIC ACCESSORS
        // Physical ROM access for headers and image inspection.
        unsigned int size() const;
        bool hasBankController() const { return mbc1; }
        unsigned char& operator[](unsigned int i);
        const unsigned char& operator[](unsigned int i) const;

        bool check_graphic() const;
        std::string get_title() const;
        bool is_color() const;

        unsigned char get_type() const;
        unsigned char get_rom_size_code() const;
        unsigned char get_ram_size_code() const;

    public:
        // PUBLIC MANIPULATORS
        // CPU addresses go through the mapper, including writes to ROM space.
        unsigned char& mappedByte(unsigned short address);
        void write(unsigned short address, unsigned char value);
        enum class LoadMode { Compatible, Original };
        void load_rom(const std::string &filename, LoadMode mode = LoadMode::Compatible);
};

// ===========================================================================
//                      Inline function definitions
// ===========================================================================

inline
unsigned int Cartridge::size() const {
    return d_rom.size();
}

} // Close Namespace gbemu

#endif
