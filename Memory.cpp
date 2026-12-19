#include "Memory.h"
#include <algorithm>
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
    d_graphics->cgb = cartridge->is_color();
    if (!isColor()) return;
    // Enter native mode after the CGB bootstrap. No external CGB BIOS required.
    d_IO_Ports[0x50] = 1;
    d_IO_Ports[0x02] = 0x7C;
    d_IO_Ports[0x04] = 0x1E;
    d_IO_Ports[0x56] = 0x3E; // No incoming infrared light
    d_IO_Ports[0x0F] = 0xE1;
    d_IO_Ports[0x4D] = 0x7E;
    d_IO_Ports[0x4F] = 0xFE;
    d_IO_Ports[0x55] = 0xFF;
    d_IO_Ports[0x68] = d_IO_Ports[0x6A] = 0xC0;
    d_IO_Ports[0x6C] = 0xFE;
    std::fill_n(d_graphics->paletteRam[0], 64, 0xFF);
    d_IO_Ports[0x70] = 0xF8;
    write(0xFF26, 0x80);
    write(0xFF24, 0x77);
    write(0xFF25, 0xF3);
    write(0xFF47, 0xFC);
    write(0xFF40, 0x91);
}

bool Memory::bootMapped() const {
    return d_IO_Ports[0x50] == 0;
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
    if (dmaBlocks(i)) return blockedRead = 0xFF;
    return mapped(i);
}

bool Memory::dmaBlocks(unsigned address) const {
    if (dmaClock >= dmaDuration) return false;
    if (!isColor()) return address < 0xFF80 || address == 0xFFFF;
    // CGB has independent cartridge, video and internal memory buses.
    if (address >= 0xFE00) return address < 0xFF00;
    auto bus = [](unsigned addr) {
        if (addr >= 0xC000) return 2;
        if (addr >= 0x8000 && addr < 0xA000) return 1;
        return 0;
    };
    return bus(address) == bus(unsigned(d_graphics->d_DMA_addr) << 8);
}

unsigned char& Memory::mapped(unsigned i) {
    if (i < 0x0100 && bootMapped()) {
        //Bootstrapping ROM 
        return d_bootstrap[i];
    } else if (i < 0x8000 || (i >= 0xA000 && i < 0xC000)) {
        return d_cartridge->mappedByte(i);

    } else if ((i >= 0x8000) && (i < 0xA000)) {
        // Video RAM is inaccessible during pixel transfer.
        if ((d_graphics->d_LCDC_status & 3) == 3) return blockedRead = 0xFF;
        return (*d_graphics)[i];

    } else if (i >= 0xC000 && i < 0xFE00) {
        // Echo RAM uses the same bank selection as C000-DDFF.
        const unsigned bank = (i & 0x1000) ? wramBank : 0;
        return d_main_mem[bank * 0x1000 + (i & 0xFFF)];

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
    if (!isColor() && (i == 0xFF4D || i == 0xFF4F || (i >= 0xFF51 && i <= 0xFF56) ||
                       (i >= 0xFF68 && i <= 0xFF6C) || i == 0xFF70))
        return blockedRead = 0xFF;
    if (i >= 0xFF51 && i <= 0xFF54) return blockedRead = 0xFF;
    if (i == 0xFF69 || i == 0xFF6B) {
        if ((d_graphics->d_LCDC_status & 3) == 3) return blockedRead = 0xFF;
        return d_graphics->paletteRam[i == 0xFF6B][d_IO_Ports[i - 0xFF01] & 63];
    }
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
    // Direct opcode tests also use powered-down sound registers as raw storage.
    if ((address < 0x8000 && !d_cartridge->hasBankController()) ||
        (address >= 0xFF10 && address < 0xFF26 && !(d_IO_Ports[0x26] & 0x80))) {
        get(address) = value;
        return;
    }
    write(address, value);
}

void Memory::write(unsigned short address, unsigned char value) {
    if (address == 0xFF46) {
        d_graphics->d_DMA_addr = value;
        dmaClock = 0;
        return;
    }
    if (dmaBlocks(address)) return;
    if (address < 0x8000 || (address >= 0xA000 && address < 0xC000)) {
        d_cartridge->write(address, value);
        return;
    }
    if (address >= 0xFF10 && address <= 0xFF26) {
        audio.write(address - 0xFF00, value);
        return;
    }
    if (isColor()) {
        if (address == 0xFF02) {
            value |= 0x7C;
            serialClocks = (value & 0x81) == 0x81 ? ((value & 2) ? 128 : 4096) : 0;
        }
        if (address == 0xFF56) value |= 0x3E;
        if (address == 0xFF4D) value = 0x7E | (doubleSpeed ? 0x80 : 0) | (value & 1);
        if (address == 0xFF50) return;
        if (address >= 0xFF51 && address <= 0xFF54) {
            d_IO_Ports[address - 0xFF00] = value;
            return;
        }
        if (address == 0xFF55) {
            startVideoDma(value);
            return;
        }
        if (address == 0xFF68 || address == 0xFF6A) value |= 0x40;
        if (address == 0xFF69 || address == 0xFF6B) {
            auto &index = d_IO_Ports[address - 0xFF01];
            if ((d_graphics->d_LCDC_status & 3) != 3)
                d_graphics->paletteRam[address == 0xFF6B][index & 63] = value;
            if (index & 0x80) index = 0xC0 | ((index + 1) & 63);
            return;
        }
        if (address == 0xFF6C) {
            d_graphics->coordinatePriority = value & 1;
            value |= 0xFE;
        }
        if (address == 0xFF4F) {
            d_graphics->vramBank = value & 1;
            value |= 0xFE;
        }
        if (address == 0xFF70) {
            wramBank = value & 7;
            if (!wramBank) wramBank = 1;
            value |= 0xF8;
        }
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

void Memory::startVideoDma(unsigned control) {
    if (vdma.blocks && vdma.hblank) {
        if (!(control & 0x80)) {
            d_IO_Ports[0x55] |= 0x80;
            vdma = {};
        }
        return;
    }
    vdma.source = (d_IO_Ports[0x51] << 8) | (d_IO_Ports[0x52] & 0xF0);
    vdma.destination = ((d_IO_Ports[0x53] & 0x1F) << 8) | (d_IO_Ports[0x54] & 0xF0);
    vdma.blocks = (control & 0x7F) + 1;
    vdma.hblank = (control & 0x80) && (d_graphics->d_LCDC & 0x80);
    if (!vdma.hblank) vdma.blockDots = 32;
    d_IO_Ports[0x55] = control & 0x7F;
}

void Memory::transferByte() {
    const auto source = vdma.source++;
    const bool readable = source < 0x8000 || (source >= 0xA000 && source < 0xE000);
    (*d_graphics)[0x8000 + vdma.destination] = readable ? mapped(source) : 0xFF;
    vdma.destination = (vdma.destination + 1) & 0x1FFF;
}

void Memory::stepVideo(unsigned cycles, bool halted) {
    // One LCD dot is two CPU clocks in double speed, including split ticks.
    if (doubleSpeed) {
        cycles += halfDot;
        halfDot = cycles & 1;
        cycles >>= 1;
    }
    dots += cycles;
    audio.tick(cycles);
    // Only split at dot granularity while a VRAM transfer is pending.
    while (cycles && vdma.blocks) {
        const unsigned before = d_graphics->d_LCDC_status & 3;
        interruptFlags() |= d_graphics->step(1);
        --cycles;
        if (vdma.blockDots) {
            if (!(--vdma.blockDots & 1)) transferByte();
            if (!vdma.blockDots) {
                --vdma.blocks;
                d_IO_Ports[0x55] = vdma.blocks ? vdma.blocks - 1 : 0xFF;
                if (vdma.blocks && !vdma.hblank) vdma.blockDots = 32;
            }
        } else if (!halted && before == 3 && !(d_graphics->d_LCDC_status & 3)) {
            vdma.blockDots = 32;
        }
    }
    if (cycles) interruptFlags() |= d_graphics->step(cycles);
}

unsigned Memory::switchSpeed() {
    if (!isColor() || !(d_IO_Ports[0x4D] & 1)) return 0;
    // STOP resets DIV and pauses the CPU for 2050 machine cycles.
    dividerLow = d_IO_Ports[4] = 0;
    constexpr unsigned delay = 8200;
    stepVideo(delay, true);
    doubleSpeed = !doubleSpeed;
    d_IO_Ports[0x4D] = doubleSpeed ? 0xFE : 0x7E;
    return delay;
}

void Memory::advanceDisplay(unsigned cycles, bool halted) {
    // Interleave OAM writes with LCD transitions, even for multi-line ticks.
    while (cycles && dmaClock < dmaDuration) {
        const unsigned remaining = 4 - dmaClock % 4;
        const unsigned delta = cycles < remaining ? cycles : remaining;
        stepVideo(delta, halted);
        dmaClock += delta;
        cycles -= delta;
        if (dmaClock % 4) continue;

        const unsigned index = dmaClock / 4 - 1;
        unsigned page = d_graphics->d_DMA_addr;
        if (page >= 0xE0) page -= 0x20; // Mirrored work RAM
        const unsigned source = (page << 8) + index;
        // DMA bypasses the CPU's VRAM and OAM access gates.
        (*d_graphics)[0xFE00 + index] = (page >= 0x80 && page < 0xA0)
            ? (*d_graphics)[source] : mapped(source);
    }
    if (cycles) stepVideo(cycles, halted);
}

void Memory::tick(unsigned cycles, bool halted) {
    advanceDisplay(cycles, halted);
    if (serialClocks) {
        serialClocks -= std::min(cycles, serialClocks);
        if (!serialClocks) {
            d_IO_Ports[1] = 0xFF; // Open serial input
            d_IO_Ports[2] &= 0x7F;
            interruptFlags() |= 8;
        }
    }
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
