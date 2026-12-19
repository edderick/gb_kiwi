#include "Gba.h"
#include <algorithm>

namespace gbemu {
namespace {
unsigned countBits(unsigned bits) {
    unsigned count = 0;
    for (; bits; bits &= bits - 1) ++count;
    return count;
}
}

void Gba::status(u32 value) {
    unsigned next = 0;
    switch (value & 31) {
        case 17: next = 1; break; // FIQ
        case 18: next = 2; break; // IRQ
        case 19: next = 3; break; // supervisor
        case 23: next = 4; break; // abort
        case 27: next = 5; break; // undefined
    }
    if (next != bank) {
        if (bank == 1 || next == 1)
            for (unsigned i=0; i<5; ++i) std::swap(fiq[i], r[8+i]);
        for (unsigned i=0; i<2; ++i) {
            stacks[bank][i] = r[13+i];
            r[13+i] = stacks[next][i];
        }
        bank = next;
    }
    psr = value;
}

void Gba::branch(u32 target, bool exchange) {
    if (exchange) psr = (psr & ~T) | ((target & 1) ? T : 0);
    r[15] = target & ((psr & T) ? ~1u : ~3u);
    cost += 2;
}

bool Gba::condition(unsigned code) const {
    bool equal = psr & Z, carry = psr & C;
    bool ge = bool(psr & N) == bool(psr & V);
    bool result;
    switch (code >> 1) {
        case 0: result = equal; break;
        case 1: result = carry; break;
        case 2: result = psr & N; break;
        case 3: result = psr & V; break;
        case 4: result = carry && !equal; break;
        case 5: result = ge; break;
        case 6: result = ge && !equal; break;
        default: result = true;
    }
    return result != bool(code & 1);
}

void Gba::nz(u32 value) {
    psr = (psr & ~(N|Z)) | (value & N) | (value ? 0 : Z);
}

Gba::u32 Gba::add(u32 a, u32 b, bool carry, bool flags) {
    u64 sum = u64(a) + b + carry;
    if (flags) {
        nz(sum);
        psr = (psr & ~(V|C)) | (sum >> 32 ? C : 0)
            | ((~(a ^ b) & (a ^ u32(sum)) & N) >> 3);
    }
    return sum;
}

Gba::u32 Gba::shift(u32 v, unsigned kind, unsigned n, bool immediate, bool flags) {
    bool carry = psr & C;
    if (!n && (!immediate || !kind)) return v;
    if (!n && kind == 3) { // RRX
        if (flags) psr = (psr & ~C) | ((v & 1) ? C : 0);
        return (v >> 1) | (carry ? N : 0);
    }
    if (!n) n = 32;
    switch (kind) {
        case 0:
            carry = n <= 32 && ((v >> (32-n)) & 1);
            v = n < 32 ? v << n : 0;
            break;
        case 1:
            carry = n <= 32 && ((v >> (n-1)) & 1);
            v = n < 32 ? v >> n : 0;
            break;
        case 2:
            carry = (v >> (std::min(n,32u)-1)) & 1;
            v = s32(v) >> std::min(n,31u);
            break;
        default:
            n &= 31;
            if (n) v = (v >> n) | (v << (32-n));
            carry = v & N;
    }
    if (flags) psr = (psr & ~C) | (carry ? C : 0);
    return v;
}

Gba::u32 Gba::alu(unsigned op, u32 a, u32 b, bool flags) {
    u32 v;
    switch (op) {
        case 0: case 8: v = a & b; break;
        case 1: case 9: v = a ^ b; break;
        case 2: case 10: return add(a, ~b, true, flags);
        case 3: return add(b, ~a, true, flags);
        case 4: case 11: return add(a, b, false, flags);
        case 5: return add(a, b, psr & C, flags);
        case 6: return add(a, ~b, psr & C, flags);
        case 7: return add(b, ~a, psr & C, flags);
        case 12: v = a | b; break;
        case 13: v = b; break;
        case 14: v = a & ~b; break;
        default: v = ~b;
    }
    if (flags) nz(v);
    return v;
}

void Gba::block(u32 start, unsigned list, bool load) {
    for (unsigned i=0; i<16; ++i) {
        if (!(list & (1u << i))) continue;
        if (!load) write(start, operand(i) + (i == 15 ? 4 : 0));
        else if (i == 15) branch(read(start & ~3u));
        else r[i] = read(start & ~3u);
        start += 4;
        ++cost;
    }
}

void Gba::arm(u32 op) {
    if (!condition(op >> 28)) return;
    unsigned d = (op >> 12) & 15, n = (op >> 16) & 15;
    unsigned m = op & 15, s = (op >> 8) & 15;
    bool load = op & (1<<20), writeback = op & (1<<21);
    bool byte = op & (1<<22), up = op & (1<<23), pre = op & (1<<24);
    bool immediate = op & (1<<25);
    u32 base = operand(n), src = operand(m);
    if ((op & 0x0FFFFFF0) == 0x012FFF10) return branch(src,true);
    if ((op & 0x0F000000) == 0x0F000000) return swi((op >> 16) & 255);
    if ((op & 0x0E000000) == 0x0A000000) {
        if (pre) r[14] = r[15];
        return branch(operand(15) + (s32(op << 8) >> 6));
    }
    if ((op & 0x0E000000) == 0x08000000) {
        unsigned list = op & 65535;
        unsigned bytes = list ? countBits(list)*4 : 64;
        if (!list) list = 0x8000;
        u32 end = up ? base + bytes : base - bytes;
        block((up ? base : end) + (pre == up ? 4 : 0), list, load);
        if (writeback && !(load && (list & (1<<n)))) r[n] = end;
        if (byte && load && (list & 0x8000)) status(savedStatus[bank]);
        return;
    }
    if ((op & 0x0FBF0FFF) == 0x010F0000) {
        r[d] = byte ? savedStatus[bank] : psr;
        return;
    }
    if ((op & 0x0DB0F000) == 0x0120F000) {
        u32 mask = (n & 8 ? 0xF0000000u : 0) | (n & 1 ? 255 : 0);
        u32 v = immediate ? shift(op & 255,3,s*2,false,false) : src;
        if (byte) savedStatus[bank] = (savedStatus[bank] & ~mask) | (v & mask);
        else status((psr & ~mask) | (v & mask));
        return;
    }
    if ((op & 0x0FC000F0) == 0x00000090) {
        r[n] = src * r[s] + (writeback ? r[d] : 0);
        if (load) nz(r[n]);
        cost += 2;
        return;
    }
    if ((op & 0x0F8000F0) == 0x00800090) {
        u64 v = byte ? u64(std::int64_t(s32(src))*s32(r[s])) : u64(src)*r[s];
        if (writeback) v += (u64(r[n]) << 32) | r[d];
        r[n] = v >> 32;
        r[d] = v;
        if (load) nz(r[n] | unsigned(r[d] != 0));
        cost += 3;
        return;
    }
    if ((op & 0x0FB00FF0) == 0x01000090) {
        auto v = read(base,byte ? 1 : 4);
        write(base,src,byte ? 1 : 4);
        r[d] = v;
        cost += 3;
        return;
    }
    bool half = (op & 0x0E000090) == 0x90;
    if (half || (op & 0x0C000000) == 0x04000000) {
        unsigned kind = (op >> 5) & 3;
        u32 offset = half ? (byte ? s*16 + m : src)
            : immediate ? shift(src,kind,(op>>7)&31,true,false) : op & 4095;
        u32 end = up ? base + offset : base - offset;
        u32 address = pre ? end : base;
        unsigned size = half ? (kind == 2 ? 1 : 2) : (byte ? 1 : 4);
        if (load) {
            u32 value = read(address,size);
            if (half && kind >= 2)
                value = (kind == 2 || (address & 1)) ? std::int8_t(value) : std::int16_t(value);
            if (d == 15) branch(value);
            else r[d] = value;
        } else write(address,operand(d) + (d == 15 ? 4 : 0),size);
        if ((!pre || writeback) && !(load && n == d)) r[n] = end;
        cost += load ? 2 : 1;
        return;
    }
    if (op & 0x0C000000) return;
    unsigned code = (op >> 21) & 15;
    bool logical = load && (code < 2 || code == 8 || code == 9 || code >= 12);
    bool regShift = op & 16;
    if (!immediate && regShift) {
        if (m == 15) src += 4;
        if (n == 15) base += 4;
        ++cost;
    }
    u32 b = immediate ? shift(op & 255,3,s*2,false,logical)
        : shift(src,(op>>5)&3,regShift ? r[s]&255 : (op>>7)&31,!regShift,logical);
    u32 result = alu(code,base,b,load);
    if (code >= 8 && code <= 11) return;
    if (d == 15) {
        if (load && bank) status(savedStatus[bank]);
        branch(result);
    } else r[d] = result;
}

void Gba::thumb(u16 op) {
    unsigned d = op & 7, s = (op >> 3) & 7, n = (op >> 6) & 7;
    unsigned k = (op >> 8) & 7, imm = op & 255, offset = (op >> 6) & 31;
    if (op < 0x1800) {
        r[d] = shift(r[s],op>>11,offset,true,true);
        nz(r[d]);
    } else if (op < 0x2000) {
        r[d] = alu(op & 512 ? 2 : 4,r[s],op & 1024 ? n : r[n],true);
    } else if (op < 0x4000) {
        constexpr unsigned codes[] = {13,10,4,2};
        auto code = codes[(op>>11)&3];
        u32 value = alu(code,r[k],imm,true);
        if (code != 10) r[k] = value;
    } else if (op < 0x4400) {
        unsigned code = offset & 15;
        if ((code >= 2 && code <= 4) || code == 7) {
            r[d] = shift(r[d],code == 7 ? 3 : code-2,r[s]&255,false,true);
            nz(r[d]);
            ++cost;
        } else if (code == 13) {
            r[d] *= r[s];
            nz(r[d]);
            cost += 2;
        } else if (code == 9) r[d] = add(0,~r[s],true,true);
        else {
            u32 value = alu(code,r[d],r[s],true);
            if (code != 8 && code != 10 && code != 11) r[d] = value;
        }
    } else if (op < 0x4800) {
        k &= 3; // High-register instructions have a two-bit opcode.
        d |= (op>>4)&8;
        auto value = operand((op>>3)&15);
        if (k == 3) return branch(value,true);
        if (k == 1) alu(10,operand(d),value,true);
        else {
            if (!k) value += operand(d);
            if (d == 15) branch(value);
            else r[d] = value;
        }
    } else if (op < 0x5000) {
        r[k] = read((operand(15)&~3u) + imm*4);
        cost += 2;
    } else if (op < 0xA000) {
        unsigned code = (op>>9)&7;
        unsigned size = 4;
        bool load = op & 2048;
        u32 address;
        if (op < 0x6000) {
            constexpr unsigned sizes[] = {4,2,1,1,4,2,1,2};
            size = sizes[code];
            load = code >= 3;
            address = r[s]+r[n];
        } else if (op < 0x9000) {
            size = op >= 0x8000 ? 2 : op & 4096 ? 1 : 4;
            address = r[s] + size*offset;
        } else {
            address = r[13]+4*imm;
            d = k;
        }
        if (load) {
            auto v = read(address,size);
            if (op < 0x6000 && (code == 3 || code == 7))
                v = (code == 3 || (address & 1)) ? std::int8_t(v) : std::int16_t(v);
            r[d] = v;
        } else write(address,r[d],size);
        cost += load ? 2 : 1;
    } else if (op < 0xB000) r[k] = (op & 2048 ? r[13] : operand(15)&~3u) + imm*4;
    else if (op < 0xB100) r[13] += (op & 128 ? -4 : 4)*int(op&127);
    else if (op < 0xC000) {
        bool pop = op & 2048;
        unsigned list = imm | (op & 256 ? 1 << (pop ? 15 : 14) : 0);
        if (!pop) r[13] -= 4*countBits(list);
        block(r[13],list,pop);
        if (pop) r[13] += 4*countBits(list);
    } else if (op < 0xD000) {
        bool load = op & 2048;
        block(r[k],imm,load);
        if (!(load && (imm & (1<<k)))) r[k] += countBits(imm)*4;
    } else if (op < 0xE000) {
        if ((op>>8) == 0xDF) swi(imm);
        else if (condition((op>>8)&15)) branch(operand(15)+std::int8_t(imm)*2);
    } else if (op < 0xE800) branch(operand(15)+(s32(u32(op)<<21)>>20));
    else if (op < 0xF800) r[14] = operand(15)+(s32(u32(op)<<21)>>9);
    else {
        auto target = r[14]+(op&2047)*2;
        r[14] = r[15]|1;
        branch(target);
    }
}
} // namespace gbemu
