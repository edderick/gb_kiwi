#ifndef MEMORY_H
#define MEMORY_H

#include "Apu.h"
#include "Cart.h"
#include "Bootstrap.h"
#include "Graphics.h"

namespace gbemu {

class Memory {
    private:
        // PRIVATE DATA
        unsigned char d_interrupt_enable_register = 0;
        unsigned char dividerLow = 0;
        unsigned reloadDelay = 0;
        unsigned serialClocks = 0;
        static constexpr unsigned dmaDuration = 160 * 4;
        unsigned dmaClock = dmaDuration;
        unsigned long long dots = 0;
        bool doubleSpeed = false;
        unsigned halfDot = 0;
        struct VideoDma {
            unsigned source{}, destination{}, blocks{}, blockDots{};
            bool hblank{};
        } vdma;
        void startVideoDma(unsigned control);
        void stepVideo(unsigned cycles, bool halted);
        void transferByte();
        unsigned char d_unused[0xFF00 - 0xFEA0]; // Placeholder...
        unsigned char blockedRead = 0xFF;
        unsigned char d_NONE; // Placeholder...
        unsigned char d_main_mem[8 * 0x1000]{};
        unsigned wramBank = 1;
        unsigned char d_hi_mem[0xFFFF - 0xFF80]{};
        //TODO: Pull these out into actual classes
        unsigned char d_IO_Ports[0xFF80 - 0xFF00];

        Apu audio{d_IO_Ports};
        Bootstrap d_bootstrap;
        Cartridge *d_cartridge;
        IGraphics *d_graphics;

    private:
        // PRIVATE ACCESSORS
        unsigned char& handle_IO(unsigned int i);
        bool bootMapped() const;
        unsigned char& mapped(unsigned address);
        bool dmaBlocks(unsigned address) const;
        void advanceDisplay(unsigned cycles, bool halted);

    private:
        // NOT IMPLEMENTED
        Memory(const Memory&);           // = delete
        Memory operator=(const Memory&); // = delete

    public:
        // CREATORS
        Memory(Cartridge *cartridge, IGraphics *graphics);

    public:
        // PUBLIC ACCESSORS
        unsigned char& get(unsigned int);
        const unsigned char& get(unsigned int) const;
        unsigned char& operator[](unsigned int);
        const unsigned char& operator[](unsigned int) const;

        void write(unsigned short address, unsigned char value);
        void writeOperand(unsigned short address, unsigned char value);
        bool isColor() const { return d_graphics->cgb; }
        unsigned long long baseClocks() const { return dots; }
        bool dmaStalling() const { return vdma.blockDots != 0; }
        unsigned switchSpeed();
        void tick(unsigned cycles, bool halted = false);
        Apu &apu() { return audio; }
        bool buttonPressed() const;
        // Interrupt arbitration uses internal signals even when DMA owns the bus.
        unsigned char &interruptFlags() { return d_IO_Ports[0x0F]; }
        unsigned char pendingInterrupts() const {
            return d_IO_Ports[0x0F] & d_interrupt_enable_register & 0x1F;
        }

        //TODO: extract class (Keypad?)
        unsigned char d_p1; 

        int col{};

        bool up{};
        bool down{};
        bool left{};
        bool right{};
        bool start{};
        bool select{};
        bool a{};
        bool b{};

};

} // Close Namespace gbemu

#endif
