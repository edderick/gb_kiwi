#include "Gba.h"
#include "Save.h"
#include <algorithm>
#include <string_view>

namespace gbemu {
Gba::Gba(const std::string &path) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f || f.tellg() < 192 || f.tellg() > 0x2000000)
        throw std::runtime_error("Invalid or unreadable GBA ROM: " + path);
    rom.resize(f.tellg());
    if (!f.seekg(0).read(reinterpret_cast<char *>(rom.data()),rom.size()))
        throw std::runtime_error("Cannot read GBA ROM");
    std::string_view data(reinterpret_cast<char *>(rom.data()),rom.size());
    auto tag = [&](const char *s) { return data.find(s) != data.npos; };
    flash = tag("FLASH1M_V") || tag("FLASH512_V") || tag("FLASH_V");
    eeprom = tag("EEPROM_V");
    save.resize(eeprom ? 512 : flash ? (tag("FLASH1M_V") ? 131072 : 65536) : 32768,255);
    savePath = std::filesystem::path(path).replace_extension(".sav").string();
    if (std::filesystem::exists(savePath)) {
        auto size = std::filesystem::file_size(savePath);
        if (eeprom && size == 8192) save.resize(size);
        std::ifstream in(savePath,std::ios::binary);
        if (size != save.size() || !in.read(reinterpret_cast<char *>(save.data()),size))
            throw std::runtime_error("Incompatible GBA save: " + savePath);
    }
    r[15] = 0x08000000;
    r[13] = 0x03007F00;
    stacks[2][0] = 0x03007FA0;
    stacks[3][0] = 0x03007FE0;
    port(0,128);
    port(4,4);
    port(0x130,1023);
    port(0x300,1);
    for (auto i : {0x20,0x26,0x30,0x36}) port(i,256);
}

void Gba::saveBattery() {
    if (!dirty) return;
    replaceSave(savePath,[&](std::ostream &out) {
        out.write(reinterpret_cast<char *>(save.data()),save.size());
    });
    dirty = false;
}

void Gba::writeSave(unsigned a, u8 v) {
    if (!flash) {
        save[a & 32767] = v;
        dirty = true;
        return;
    }
    switch (flashState) {
        case 0:
            if (v == 0xF0) flashId = false;
            if (a == 0x5555 && v == 0xAA) flashState = 1;
            return;
        case 1: flashState = a == 0x2AAA && v == 0x55 ? 2 : 0; return;
        case 2:
            if (a == 0x5555) {
                if (v == 0x90 || v == 0xF0) flashId = v == 0x90;
                if (v == 0xA0 || v == 0xB0 || v == 0x80) {
                    flashState = v;
                    return;
                }
            }
            break;
        case 0xB0: if (!a && save.size() > 65536) flashBase = (v&1)*65536; break;
        case 0xA0: save[flashBase+a] &= v; dirty = true; break;
        case 0x80: flashState = a == 0x5555 && v == 0xAA ? 3 : 0; return;
        case 3: flashState = a == 0x2AAA && v == 0x55 ? 4 : 0; return;
        case 4:
            if (v == 0x10 && a == 0x5555) std::fill(save.begin(),save.end(),255);
            else if (v == 0x30) std::fill_n(save.begin()+flashBase+(a&0xF000),4096,255);
            dirty = true;
    }
    flashState = 0;
}

// EEPROM commands are clocked one bit per DMA3 halfword.
void Gba::writeSerial(unsigned bit, unsigned length) {
    if (length == 17 || length == 81) save.resize(8192,255);
    unsigned bits = save.size() == 512 ? 6 : 14;
    serial.push_back(bit&1);
    if (serial.size() < 2 || serial.size() < bits+3+(serial[1] ? 0 : 64)) return;
    unsigned index = 0;
    for (unsigned i=0; i<bits; ++i) index = index*2 + serial[2+i];
    serialBase = index*8 % save.size();
    if (serial[1]) serialOut = 68;
    else {
        for (unsigned i=0; i<64; ++i) {
            auto &v = save[serialBase+i/8];
            v = (v<<1) | serial[2+bits+i];
        }
        dirty = true;
    }
    serial.clear();
}

Gba::u32 Gba::get(const u8 *p, unsigned size) {
    u32 value = *p;
    if (size >= 2) value |= p[1]<<8;
    if (size == 4) value |= (p[2]<<16) | (u32(p[3])<<24);
    return value;
}
void Gba::put(u8 *p, u32 v, unsigned size) {
    for (unsigned i=0; i<size; ++i) p[i] = v >> (i*8);
}

Gba::u8 *Gba::mapped(u32 a) {
    switch (a>>24) {
        case 2: return ewram.data()+(a&0x3FFFF);
        case 3: return iwram.data()+(a&0x7FFF);
        case 4: return a < 0x4000400 ? io.data()+(a&1023) : nullptr;
        case 5: return palette.data()+(a&1023);
        case 6: return vram.data()+(a & ((a&0x18000)==0x18000 ? 0x17FFF : 0x1FFFF));
        case 7: return oam.data()+(a&1023);
        default: return nullptr;
    }
}

Gba::u32 Gba::read(u32 address, unsigned size) {
    u32 a = address & ~(size-1), region = a>>24;
    u32 v = 0;
    if (a == 0x4000084) io[0x84] = sound[0x26] & 0x8F;
    if (auto p = mapped(a)) v = get(p,size);
    else if (region >= 8 && region <= 13) {
        if (eeprom && region == 13 && (rom.size() <= 0x1000000 || a >= 0xDFFFF00)) {
            if (!serialOut) return 1;
            if (--serialOut >= 64) return 0;
            return (save[serialBase+7-serialOut/8] >> (serialOut&7))&1;
        }
        auto i = a & 0x1FFFFFF;
        if (i+size <= rom.size()) v = get(&rom[i],size);
        else for (unsigned j=0; j<size && i+j<rom.size(); ++j) v |= u32(rom[i+j])<<(8*j);
    } else if ((region == 14 || region == 15) && !eeprom) {
        unsigned index = address & 65535;
        v = save[(flashBase+index)%save.size()];
        if (flashId && index < 2)
            v = ((save.size()>65536 ? 0x1362 : 0x1B32) >> (8*index))&255;
        return v * (size == 4 ? 0x01010101 : size == 2 ? 257 : 1);
    }
    unsigned rotate = (address-a)*8;
    return rotate ? (v >> rotate) | (v << (32-rotate)) : v;
}

void Gba::write(u32 address,u32 v,unsigned size) {
    u32 a = address & ~(size-1), region = a>>24;
    if (region == 13 && eeprom) return writeSerial(v,port(0xDC));
    if ((region == 14 || region == 15) && !eeprom) return writeSave(address&65535,v);
    auto p = mapped(a);
    if (!p) return;
    if (region == 4) return writeIo(a&1023,v,size);
    if (size == 1 && region >= 5) {
        if (region == 7 || (region == 6 && p-vram.data() >= ((io[0]&7)<3 ? 0x10000 : 0x14000))) return;
        put(p-(a&1),(v&255)*257);
    } else put(p,v,size);
}

void Gba::keys(unsigned pressed) {
    port(0x130,~pressed & 1023);
    auto control = port(0x132), mask = control & 1023;
    if ((control&0x4000) && (control&0x8000 ? (pressed&mask)==mask : (pressed&mask)!=0))
        irq(0x1000);
}

void Gba::writeIo(unsigned i,u32 v,unsigned size) {
    if (size == 4) {
        writeIo(i,v,2);
        writeIo(i+2,v>>16,2);
        return;
    }
    if (i >= 0xA0 && i < 0xA8) {
        auto &q = fifo[(i-0xA0)/4];
        for (unsigned j=0; j<size && q.size()<32; ++j) q.push_back(v>>(8*j));
        return;
    }
    v &= 0xFFFF;
    unsigned offset = i&~1u, old = port(offset);
    if (size == 1) {
        unsigned shift = (i&1)*8;
        v = (v&255)<<shift;
        if (offset != 0x202) v |= old & ~(255<<shift);
    }
    if (offset == 6 || offset == 0x130) return;
    if (offset == 4) v = (v&0xFF38)|(old&7);
    if (offset == 0x202) v = old & ~v;
    if (i == 0x301 || (i == 0x300 && size == 2)) halted = true;
    if (offset >= 0x100 && offset < 0x110) {
        auto &t = timers[(offset-0x100)/4];
        if (!(offset&2)) {
            t.reload = v;
            if (port(offset+2)&128) return;
        } else if (!(old&128) && (v&128)) {
            t.phase = 0;
            port(offset-2,t.reload);
        }
    }
    port(offset,v);
    if ((offset >= 0x28 && offset <= 0x2E) || (offset >= 0x38 && offset <= 0x3E))
        reloadOrigin(offset);
    if (offset >= 0x60 && offset <= 0x9E) {
        constexpr unsigned regs[] = {16,0,17,18,19,20,0,0,22,23,0,0,24,25,0,0,
                                     26,0,27,28,29,30,0,0,32,33,0,0,34,35,0,0,36,37};
        for (unsigned j=i; j<i+size; ++j) {
            if (j < 0x82 && regs[j-0x60]) audio.write(regs[j-0x60],io[j]);
            if (j == 0x84) audio.write(38,io[j]);
            if (j >= 0x90) sound[j-0x60] = io[j];
        }
        if (offset == 0x82) {
            for (unsigned j=0; j<2; ++j)
                if (v & (0x800 << (4*j))) { fifo[j].clear(); direct[j]=0; }
            port(offset,v&0x77FF);
        }
    }
    if (offset >= 0xBA && offset <= 0xDE && (offset-0xBA)%12 == 0 && (v&0x8000) && !(old&0x8000)) {
        unsigned ch = (offset-0xBA)/12;
        dma[ch].source = get(&io[offset-10],4)&(ch ? 0xFFFFFFF : 0x7FFFFFF);
        dma[ch].dest = get(&io[offset-6],4)&(ch==3 ? 0xFFFFFFF : 0x7FFFFFF);
        if (!(v&0x3000)) transfer(ch);
    }
}

void Gba::transfer(unsigned ch) {
    auto &d = dma[ch];
    if (d.busy) return;
    d.busy = true;
    unsigned i = 0xBA+ch*12, ctl = port(i);
    bool pcm = (ch==1 || ch==2) && (ctl&0x3000)==0x3000;
    unsigned size = pcm || (ctl&1024) ? 4 : 2;
    unsigned limit = ch==3 ? 65536 : 16384;
    unsigned count = pcm ? 4 : port(i-2)&(limit-1);
    if (!count) count = limit;
    auto delta = [size](unsigned mode) { return mode==2 ? 0u : mode==1 ? -size : size; };
    unsigned dstMode = pcm ? 2 : (ctl>>5)&3;
    u32 start = d.dest;
    while (count--) {
        write(d.dest,read(d.source & ~(size-1),size),size);
        d.source += delta((ctl>>7)&3);
        d.dest += delta(dstMode);
    }
    if (dstMode==3) d.dest = start;
    if (ctl&0x4000) irq(256<<ch);
    if (!(ctl&512) || !(ctl&0x3000)) port(i,ctl&0x7FFF);
    d.busy = false;
}

void Gba::trigger(unsigned timing) {
    for (unsigned ch=0; ch<4; ++ch)
        if ((port(0xBA+ch*12)&0xB000) == (0x8000 | (timing<<12))) transfer(ch);
}

void Gba::advanceTimers(unsigned cycles) {
    unsigned carry = 0;
    for (unsigned j=0; j<4; ++j) {
        unsigned i = 0x100+j*4, ctl = io[i+2];
        if (!(ctl&128)) { carry=0; continue; }
        auto &t = timers[j];
        unsigned ticks = carry;
        if (!j || !(ctl&4)) {
            constexpr unsigned divisors[] = {1,64,256,1024};
            t.phase += cycles;
            ticks = t.phase/divisors[ctl&3];
            t.phase %= divisors[ctl&3];
        }
        unsigned value = port(i)+ticks;
        carry = 0;
        if (value >= 65536) {
            unsigned period = 65536-t.reload;
            carry = 1+(value-65536)/period;
            value = t.reload+(value-65536)%period;
            if (ctl&64) irq(8<<j);
            if (j<2 && (io[0x84]&128)) {
                for (unsigned f=0; f<2; ++f) {
                    unsigned route = io[0x83]>>(4*f);
                    if (((route>>2)&1)!=j || !(route&3)) continue;
                    auto &q = fifo[f];
                    for (unsigned k=0; k<carry; ++k) {
                        if (!q.empty()) { direct[f]=std::int8_t(q.front()); q.pop_front(); }
                        if (q.size()<=16)
                            for (unsigned ch : {1,2})
                                if ((port(0xBA+12*ch)&0xB000)==0xB000 && dma[ch].dest==0x40000A0+4*f)
                                    transfer(ch);
                    }
                }
            }
        }
        port(i,value);
    }
}

void Gba::tick(unsigned cycles) {
    while (cycles) {
        unsigned boundary = dot < 1006 ? 1006 : 1232;
        unsigned delta = std::min({cycles,boundary-dot,256u});
        advanceTimers(delta);
        int left=0, right=0;
        if (io[0x84]&128) {
            for (unsigned f=0; f<2; ++f) {
                int sample = direct[f]*((io[0x82]&(4<<f)) ? 128 : 64);
                if (io[0x83]&(1<<(4*f))) right += sample;
                if (io[0x83]&(2<<(4*f))) left += sample;
            }
        }
        audio.setDirect(left,right);
        unsigned elapsed = ((clocks&3)+delta)/4;
        if (elapsed) audio.tick(elapsed);
        clocks += delta;
        cycles -= delta;
        dot += delta;
        if (dot == 1006) {
            if (line < height) {
                render();
                // Step before HBlank DMA so a new reference replaces the
                // next line's origin, including when only one axis changes.
                for (unsigned j=0; j<2; ++j) {
                    origins[j].x += std::int16_t(port(0x22+16*j));
                    origins[j].y += std::int16_t(port(0x26+16*j));
                }
            }
            io[4] |= 2;
            if (io[4]&16) irq(2);
            if (line < height) trigger(2);
        } else if (dot == 1232) {
            dot = 0;
            line = (line+1)%228;
            port(6,line);
            io[4] &= ~6;
            if (line == 227) io[4] &= ~1;
            if (line == height) {
                for (unsigned offset : {0x28,0x2C,0x38,0x3C}) reloadOrigin(offset);
                io[4] |= 1;
                frame = true;
                if (io[4]&8) irq(1);
                trigger(1);
            }
            if (line == io[5]) {
                io[4] |= 4;
                if (io[4]&32) irq(4);
            }
        }
    }
}
} // namespace gbemu
