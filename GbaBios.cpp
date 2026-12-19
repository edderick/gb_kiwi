#include "Gba.h"
#include <algorithm>
#include <cmath>

namespace gbemu {
namespace {
// The IRQ trampoline runs as a host routine. BX LR returns here.
constexpr unsigned irqReturn = 0x138;
}

void Gba::interrupt() {
    auto old = psr;
    status((old & ~63u) | I | 18);
    savedStatus[bank] = old;
    r[14] = r[15]+4;
    r[13] -= 24;
    block(r[13],0x500F,false);
    r[14] = irqReturn;
    branch(read(0x03007FFC));
}

void Gba::step() {
    cost = 1;
    if (r[15] == irqReturn && bank == 2) {
        block(r[13],0x500F,true);
        r[13] += 24;
        auto target = r[14]-4;
        status(savedStatus[bank]);
        branch(target);
        if (waitMask) {
            auto flags = read(0x3007FF8,2);
            if (flags & waitMask) {
                write(0x3007FF8,flags & ~waitMask,2);
                waitMask = 0;
            } else halted = true;
        }
    } else if (port(0x200)&port(0x202)) {
        halted = false;
        if ((io[0x208]&1) && !(psr&I)) interrupt();
    }
    if (halted) return tick(64);
    auto pc = r[15];
    // Approximate sequential cartridge fetches on the 16-bit Game Pak bus.
    if (pc >= 0x8000000) cost += psr&T ? 1 : 3;
    if (psr&T) {
        r[15] += 2;
        thumb(read(pc,2));
    } else {
        r[15] += 4;
        arm(read(pc));
    }
    tick(cost);
}

// High-level replacements for BIOS services. No firmware image is required.
void Gba::swi(unsigned id) {
    auto src = r[0], dst = r[1], param = r[2];
    cost += 8;
    switch (id) {
        case 0: {
            auto entry = iwram[0x7FFA] ? 0x2000000 : 0x8000000;
            std::fill(iwram.begin()+0x7E00,iwram.end(),0);
            status(31);
            r[13] = 0x3007F00;
            branch(entry);
            break;
        }
        case 1:
            port(0,128);
            if (src&1) ewram.fill(0);
            if (src&2) std::fill_n(iwram.begin(),0x7E00,0);
            if (src&4) palette.fill(0);
            if (src&8) vram.fill(0);
            if (src&16) oam.fill(0);
            break;
        case 2: case 3: halted = true; break;
        case 4: case 5: {
            unsigned mask = id==5 ? 1 : dst;
            unsigned flags = read(0x3007FF8,2);
            write(0x3007FF8,flags&~mask,2);
            port(0x208,1);
            if (id==5 || src || !(flags&mask)) {
                waitMask = mask;
                halted = true;
            }
            break;
        }
        case 6: case 7: {
            std::int64_t a = s32(src), b = s32(dst);
            if (id==7) std::swap(a,b);
            auto q = b ? a/b : (a<0 ? 1 : -1);
            r[0] = q;
            r[1] = b ? a%b : a;
            r[3] = std::abs(q);
            break;
        }
        case 8: r[0] = std::sqrt(double(src)); break;
        case 9: r[0] = int(std::atan(std::int16_t(src)/16384.0)*10430.37835); break;
        case 10: r[0] = int(std::atan2(std::int16_t(dst),std::int16_t(src))*10430.37835)&65535; break;
        case 11: case 12: {
            unsigned size = (id==12 || (param&(1<<26))) ? 4 : 2;
            unsigned count = param&0x1FFFFF;
            if (id==12) count = (count+7)&~7u;
            src &= ~(size-1);
            dst &= ~(size-1);
            cost += count*2;
            for (unsigned i=0; i<count; ++i) {
                write(dst,read(src,size),size);
                if (!(param&(1<<24))) src += size;
                dst += size;
            }
            break;
        }
        case 13: r[0] = 0xBAAE187F; break;
        case 14: case 15: {
            bool bg = id==14;
            unsigned stride = bg ? 2 : r[3];
            for (unsigned j=0; j<(param&65535); ++j) {
                auto p = src + (bg ? 12 : 0);
                double angle = read(p+5,1)*0.02454369260617;
                int sx = std::int16_t(read(p,2)), sy = std::int16_t(read(p+2,2));
                int a = sx*std::cos(angle), b = -sx*std::sin(angle);
                int c = sy*std::sin(angle), d = sy*std::cos(angle);
                for (int v : {a,b,c,d}) { write(dst,v,2); dst += stride; }
                if (bg) {
                    u32 x = std::int16_t(read(src+8,2)), y = std::int16_t(read(src+10,2));
                    write(dst,read(src)-a*x-b*y);
                    write(dst+4,read(src+4)-c*x-d*y);
                    dst += 8;
                }
                src += bg ? 20 : 8;
            }
            break;
        }
        case 0x11: case 0x12: case 0x14: case 0x15: {
            unsigned length = read(src)>>8;
            src += 4;
            // Buffer the decoded stream so overlapping LZ references work
            // even when the destination only accepts halfword writes.
            std::vector<u8> bytes;
            bytes.reserve(length+1);
            auto next = [&]() { return read(src++,1); };
            while (bytes.size()<length) {
                auto flags = next();
                if (id >= 0x14) {
                    unsigned count = (flags&127)+((flags&128) ? 3 : 1);
                    auto v = flags&128 ? next() : 0;
                    while (count-- && bytes.size()<length) bytes.push_back(flags&128 ? v : next());
                } else {
                    for (unsigned bit=128; bit && bytes.size()<length; bit>>=1) {
                        if (!(flags&bit)) bytes.push_back(next());
                        else {
                            unsigned first = next();
                            unsigned distance = 1+((first&15)<<8)+next();
                            if (distance>bytes.size()) return;
                            unsigned count = (first>>4)+3;
                            while (count-- && bytes.size()<length)
                                bytes.push_back(bytes[bytes.size()-distance]);
                        }
                    }
                }
            }
            unsigned size = id==0x12 || id==0x15 ? 2 : 1;
            bytes.push_back(0);
            for (unsigned i=0; i<length; i+=size) write(dst+i,get(&bytes[i],size),size);
            cost += length;
            break;
        }
    }
}
} // namespace gbemu
