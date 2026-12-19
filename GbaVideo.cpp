#include "Gba.h"
#include "Controls.h"

namespace gbemu {
namespace {
struct Pixel {
    unsigned colour = 0, layer = 5, rank = 32;
    bool translucent = false;
};

bool inside(unsigned range, unsigned coordinate) {
    unsigned start = range>>8, end = range&255;
    return start <= end ? coordinate >= start && coordinate < end
                        : coordinate >= start || coordinate < end;
}

unsigned blend(unsigned a, unsigned b, unsigned wa, unsigned wb) {
    unsigned result = 0;
    for (unsigned shift : {0,5,10}) {
        unsigned sum = ((a>>shift)&31)*wa + ((b>>shift)&31)*wb;
        result |= std::min(31u,sum>>4)<<shift;
    }
    return result;
}
}

void Gba::reloadOrigin(unsigned offset) {
    auto &origin = origins[(offset-0x28)/16];
    auto &axis = (offset&4) ? origin.y : origin.x;
    // Sign-extend the 28-bit fixed-point reference after either halfword write.
    axis = s32(get(&io[offset&~3u],4)<<4)>>4;
}

void Gba::render() {
    if (line % ((io[0x4C]>>4)+1) == 0)
        std::copy_n(origins,2,mosaicOrigins);
    unsigned display = port(0), mode = display&7;
    auto output = screen.data()+line*width;
    if (display&128) {
        std::fill_n(output,width,0xFFFFFFFF);
        return;
    }
    auto colour = [&](unsigned index) { return get(&palette[index*2]); };
    auto tilePixel = [&](unsigned base, unsigned x, unsigned y, bool wide, unsigned bankIndex) {
        unsigned pos = (y&7)*8+(x&7);
        unsigned addr = base+(wide ? pos : pos/2);
        if (addr >= vram.size()) return 0u;
        unsigned v = vram[addr];
        if (wide) return v;
        v = (v>>((pos&1)*4))&15;
        return v ? v+bankIndex*16 : 0u;
    };

    // Resolve object priority first. Only one OBJ pixel can enter the blender.
    Pixel objects[width];
    bool objectWindow[width]{};
    if (display&0x9000) for (unsigned i=0; i<128; ++i) {
        auto p = &oam[i*8];
        unsigned a = get(p), b = get(p+2), c = get(p+4);
        unsigned shape = a>>14, size = b>>14, effect = (a>>10)&3;
        bool affine = a&256, twice = a&512, wide = a&8192;
        if (shape==3 || (!affine && twice) || effect==3) continue;
        if (!(display & (effect==2 ? 0x8000 : 0x1000))) continue;
        constexpr int sizes[3][4][2] = {
            {{8,8},{16,16},{32,32},{64,64}},
            {{16,8},{32,8},{32,16},{64,32}},
            {{8,16},{8,32},{16,32},{32,64}}
        };
        int w = sizes[shape][size][0], h = sizes[shape][size][1];
        int boxW = w<<twice, boxH = h<<twice;
        int y = (line-a)&255;
        if (y >= boxH) continue;
        int left = b&511;
        if (left >= 256) left -= 512;
        auto matrix = &oam[((b>>9)&31)*32+6];
        auto coeff = [&](unsigned j) { return std::int16_t(get(matrix+j*8)); };
        for (int x=std::max(0,left); x<std::min(int(width),left+boxW); ++x) {
            int u = x-left, v = y;
            if (a&4096) {
                u -= u%((io[0x4D]&15)+1);
                v -= v%((io[0x4D]>>4)+1);
            }
            if (affine) {
                int dx = u-boxW/2, dy = v-boxH/2;
                u = w/2+((coeff(0)*dx+coeff(1)*dy)>>8);
                v = h/2+((coeff(2)*dx+coeff(3)*dy)>>8);
                if (u<0 || u>=w || v<0 || v>=h) continue;
            } else {
                if (b&4096) u = w-1-u;
                if (b&8192) v = h-1-v;
            }
            unsigned stride = display&64 ? w/8*(wide ? 2 : 1) : 32;
            unsigned tile = (c&1023)+(v/8)*stride+(u/8)*(wide ? 2 : 1);
            if (wide && !(display&64)) tile &= ~1u;
            tile &= 1023;
            if (mode>=3 && tile<512) continue;
            unsigned index = tilePixel(0x10000+tile*32,u,v,wide,c>>12);
            if (!index) continue;
            if (effect==2) { objectWindow[x]=true; continue; }
            unsigned rank = ((c>>10)&3)*5;
            if (rank < objects[x].rank)
                objects[x] = {colour(256+index),4,rank,effect==1};
        }
    }

    Pixel top[width], second[width];
    unsigned mask[width];
    for (unsigned x=0; x<width; ++x) {
        mask[x] = 63;
        if (display&0xE000) {
            mask[x] = io[objectWindow[x] ? 0x4B : 0x4A];
            for (int j=1; j>=0; --j)
                if ((display&(8192<<j)) && inside(port(0x40+j*2),x) && inside(port(0x44+j*2),line))
                    mask[x] = io[0x48+j];
        }
        top[x].colour = colour(0);
        if ((mask[x]&16) && objects[x].layer==4) {
            second[x] = top[x];
            top[x] = objects[x];
        }
    }

    for (unsigned bg=0; bg<4; ++bg) {
        if (!(display&(256<<bg)) || mode>5 || (mode==1 && bg==3) ||
            (mode==2 && bg<2) || (mode>=3 && bg!=2)) continue;
        unsigned ctl = port(8+2*bg), size = ctl>>14;
        unsigned rank = (ctl&3)*5+bg+1;
        unsigned chars = ((ctl>>2)&3)*16384, map = ((ctl>>8)&31)*2048;
        unsigned mx = ctl&64 ? (io[0x4C]&15)+1 : 1;
        unsigned my = ctl&64 ? (io[0x4C]>>4)+1 : 1;
        unsigned y = line-line%my;
        bool affine = mode && bg>=2;
        unsigned matrix = bg==3 ? 0x30 : 0x20;
        const auto &origin = (ctl&64 ? mosaicOrigins : origins)[bg==3 ? 1 : 0];
        for (unsigned x=0; x<width; ++x) {
            if (!(mask[x]&(1<<bg)) || rank>=second[x].rank) continue;
            unsigned px = x-x%mx, value;
            if (!affine) {
                unsigned u = (px+port(0x10+4*bg)) & (size&1 ? 511 : 255);
                unsigned v = (y+port(0x12+4*bg)) & (size&2 ? 511 : 255);
                unsigned block = (u>>8)+(v>>8)*(1+(size&1));
                unsigned entry = get(&vram[(map+block*2048+((v>>3)&31)*64+((u>>3)&31)*2)&65535]);
                if (entry&1024) u ^= 7;
                if (entry&2048) v ^= 7;
                bool wide = ctl&128;
                auto index = tilePixel((chars+(entry&1023)*(wide ? 64 : 32))&65535,u,v,wide,entry>>12);
                if (!index) continue;
                value = colour(index);
            } else {
                unsigned u = (origin.x+std::int16_t(port(matrix))*int(px))>>8;
                unsigned v = (origin.y+std::int16_t(port(matrix+4))*int(px))>>8;
                if (mode>=3) {
                    unsigned w = mode==5 ? 160 : 240, h = mode==5 ? 128 : 160;
                    if (u>=w || v>=h) continue;
                    unsigned page = (display&16) && mode!=3 ? 0xA000 : 0;
                    unsigned pos = v*w+u;
                    if (mode==4) {
                        unsigned index = vram[page+pos];
                        if (!index) continue;
                        value = colour(index);
                    } else value = get(&vram[page+2*pos]);
                } else {
                    unsigned side = 128<<size;
                    if (!(ctl&8192) && (u>=side || v>=side)) continue;
                    u &= side-1;
                    v &= side-1;
                    unsigned tile = vram[(map+(v/8)*(side/8)+u/8)&65535];
                    unsigned index = tilePixel((chars+tile*64)&65535,u,v,true,0);
                    if (!index) continue;
                    value = colour(index);
                }
            }
            Pixel pixel{value,bg,rank,false};
            if (rank<top[x].rank) std::swap(pixel,top[x]);
            second[x] = pixel;
        }
    }
    unsigned effect = (io[0x50]>>6), brightness = std::min(16,io[0x54]&31);
    for (unsigned x=0; x<width; ++x) {
        auto a = top[x], b = second[x];
        unsigned value = a.colour;
        bool selected = io[0x50]&(1<<a.layer);
        if (mask[x]&32) {
            if ((a.translucent || (selected && effect==1)) && (io[0x51]&(1<<b.layer)) && a.rank<32)
                value = blend(value,b.colour,std::min(16,io[0x52]&31),std::min(16,io[0x53]&31));
            else if (selected && effect>=2)
                value = blend(value,effect==2 ? 32767 : 0,16-brightness,brightness);
        }
        output[x] = Palette::rgb555(value);
    }
}
} // namespace gbemu
