#include "Memory.h"
#include <iostream>
#include <iomanip> 
#include <string>

namespace gbemu {

Memory::Memory(Cartridge *cartridge,
               IGraphics *graphics)
: d_IO_Ports()
, d_cartridge(cartridge)
, d_graphics(graphics)
, d_p1(0xFF)
{
}

bool Memory::is_DMG() const {
    return this->get(0xFF50) == 0x00;
}

const unsigned char& Memory::operator[](unsigned int i) const {
    return this->get(i);
}

unsigned char& Memory::operator[](unsigned int i) {
    return this->get(i);
}

const unsigned char& Memory::get(unsigned int i) const {
    return (const_cast<Memory*>(this))->get(i);
}

unsigned char& Memory::get(unsigned int i) {
    i &= 0xFFFF;
    if (i < 0x0100 && is_DMG()) {
        //Bootstrapping ROM 
        return d_bootstrap[i];
    } else if (i < 0x8000 || (i >= 0xA000 && i < 0xC000)) {
        return d_cartridge->mappedByte(i);

    } else if ((i >= 0x8000) && (i < 0xA000)) {
        // Video RAM is inaccessible during pixel transfer.
        if ((d_graphics->d_LCDC_status & 3) == 3) return blockedRead = 0xFF;
        return (*d_graphics)[i];

    } else if ((i >= 0xC000) && (i < 0xE000)) {
        //Internal RAM
        return d_main_mem[i - 0xC000];

    } else if ((i >= 0xE000) && (i < 0xFE00)) {
        //Echo of Internal RAM
        return d_main_mem[i - 0xE000];

    } else if ((i >= 0xFE00) && (i < 0xFEA0)) {
        // OAM is inaccessible during both search and transfer.
        if (d_graphics->d_LCDC_status & 2) return blockedRead = 0xFF;
        return (*d_graphics)[i];

    } else if ((i >= 0xFEA0) && (i < 0xFF00)) {
        //*** UNUSED ***
        return d_unused[i - 0xFEA0];

    } else if ((i >= 0xFF00) && (i < 0xFF4C)) {
        //I/O Ports
        return handle_IO(i);

    } else if ((i >= 0xFF4C) && (i < 0xFF80)) {
        //*** UNUSED?? ***
        return handle_IO(i);

    } else if ((i >= 0xFF80) && (i < 0xFFFF)) {
        //Internal RAM 
        return d_hi_mem[i - 0xFF80];

    } else if (i == 0xFFFF) {
        // Interrupt Enable Register
        return d_interrupt_enable_register;

    } else { 
        //Some  kind of error? 
        return d_NONE;
    }
}

unsigned char& Memory::handle_IO(unsigned int i) {
    switch (i) {
        case 0xFF40: // LCDC
            return d_graphics->d_LCDC;
        case 0xFF41: // LCDC Status
            return d_graphics->d_LCDC_status;
        case 0xFF42: // Scroll Y
            return d_graphics->d_scroll_y;
        case 0xFF43: // Scroll X
            return d_graphics->d_scroll_x;
        case 0xFF44: // Line Y
            return d_graphics->d_line_y;
        case 0xFF45: // Line Y Compare 
            return d_graphics->d_line_y_cmp;
        case 0xFF46: // DMA Start address
            return d_graphics->d_DMA_addr;
        case 0xFF47: // BG & Window Pallete Data
            return d_graphics->d_bgp;
        case 0xFF48: // Object Pallette 0 Data
            return d_graphics->d_obp0;
        case 0xFF49: // Object Pallette 1 Data
            return d_graphics->d_obp1;
        case 0xFF4A: // Window Y
            return d_graphics->d_window_y;
        case 0xFF4B: // Window X
            return d_graphics->d_window_x;
    }

    if (i == 0xFF00) {
        // Selection lines and button inputs are active low.
        d_p1 |= 0xCF;
        if (!(d_p1 & 0x10))
            d_p1 &= ~(right | (left << 1) | (up << 2) | (down << 3));
        if (!(d_p1 & 0x20))
            d_p1 &= ~(a | (b << 1) | (select << 2) | (start << 3));
        return d_p1;
    }
    return d_IO_Ports[i - 0xFF00];
}

bool Memory::buttonPressed() const {
    return up || down || left || right || start || select || a || b;
}

// Direct opcode execution also supports mutable, flat instruction images.
// Mapper registers must always receive writes, even without a fetch.
void Memory::writeOperand(unsigned short address, unsigned char value) {
    if (address < 0x8000 && !d_cartridge->hasBankController()) {
        get(address) = value;
        return;
    }
    write(address, value);
}

void Memory::write(unsigned short address, unsigned char value) {
    if (address < 0x8000 || (address >= 0xA000 && address < 0xC000)) {
        d_cartridge->write(address, value);
        return;
    }
    if (address == 0xFF04) {
        dividerLow = 0;
        value = 0;
    }
    if (address == 0xFF05) reloadDelay = 0;
    if (address == 0xFF44) return; // LY is driven by the display
    if (address == 0xFF41) value &= 0x78;
    get(address) = value;
    if (address == 0xFF40 || address == 0xFF41 || address == 0xFF45)
        d_IO_Ports[0x0F] |= d_graphics->step(0);
}

void Memory::tick(unsigned cycles) {
    d_IO_Ports[0x0F] |= d_graphics->step(cycles);
    // TAC selects a falling edge of the internal divider.
    static const unsigned periods[] = {1024, 16, 64, 256};
    auto &div = d_IO_Ports[4];
    auto &tima = d_IO_Ports[5];
    const auto tac = d_IO_Ports[7];
    const unsigned period = periods[tac & 3];
    while (cycles--) {
        if (reloadDelay && --reloadDelay == 0) {
            tima = d_IO_Ports[6];
            d_IO_Ports[0x0F] |= 0x04;
        }
        if (++dividerLow == 0) ++div;
        unsigned counter = (div << 8) | dividerLow;
        if ((tac & 4) && (counter & (period - 1)) == 0 && ++tima == 0)
            reloadDelay = 4;
    }
}

} // Close Namespace gbemu

// TODO: Pull out into tests
/*
int main(){
    Memory m;
    m.cartridge.load_rom("/users/ejfs1g10/Downloads/Pokemon Red/Pokemon Red.gb");
    
    //unsigned char c = m[0];
    //cout << setfill('0') << setw(2) << hex << (unsigned int) c; 

    return 0;
}
*/
