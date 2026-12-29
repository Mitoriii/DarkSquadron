/* Star Wars: Dark Squadron - interpreter for code the game loads at run time.
 *
 * Model files carry a small x86 routine (Factor 5's shader parameter code)
 * which the game calls straight out of its heap, so it was never in the .xbe
 * and has no translation. These routines are short, position independent and
 * use a narrow slice of the instruction set: that slice is interpreted here.
 * Calls they make go through the normal dispatcher, back into translated code.
 *
 * An opcode outside the slice is reported by address and the routine is
 * abandoned; nothing is guessed. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "recomp/gen/recomp_types.h"
#define eax g_eax               /* RECOMP_ICALL_SAFE_CC names it */

typedef union { float f[4]; uint32_t u[4]; } Xmm;

typedef struct {
    uint32_t r[8];              /* eax ecx edx ebx esp ebp esi edi */
    Xmm x[8];
    uint32_t res, a, b;         /* last flag-setting result and operands */
    int cf, of;
} Cpu;

static void load_regs(Cpu *c)
{
    c->r[0] = g_eax; c->r[1] = g_ecx; c->r[2] = g_edx; c->r[3] = g_ebx;
    c->r[4] = g_esp; c->r[6] = g_esi; c->r[7] = g_edi;
}
static void store_regs(const Cpu *c)
{
    g_eax = c->r[0]; g_ecx = c->r[1]; g_edx = c->r[2]; g_ebx = c->r[3];
    g_esp = c->r[4]; g_esi = c->r[6]; g_edi = c->r[7];
}

static int cond(const Cpu *c, int cc)
{
    int zf = c->res == 0, sf = (int32_t)c->res < 0, r, k;
    uint8_t p = (uint8_t)c->res;
    switch (cc >> 1) {
    case 0: r = c->of; break;
    case 1: r = c->cf; break;
    case 2: r = zf; break;
    case 3: r = c->cf || zf; break;
    case 4: r = sf; break;
    case 5: for (k = 0, r = 1; k < 8; k++) r ^= (p >> k) & 1; break;
    case 6: r = sf != c->of; break;
    default: r = zf || sf != c->of; break;
    }
    return (cc & 1) ? !r : r;
}

/* add or adc sbb and sub xor cmp, 32-bit */
static uint32_t alu(Cpu *c, int op, uint32_t a, uint32_t b)
{
    uint32_t r; int ci = c->cf;
    switch (op) {
    case 0: case 2:
        if (op == 0) ci = 0;
        r = a + b + ci;
        c->cf = ((uint64_t)a + b + ci) >> 32 != 0;
        c->of = (int)(((a ^ r) & (b ^ r)) >> 31);
        break;
    case 3: case 5: case 7:
        if (op != 3) ci = 0;
        r = a - b - ci;
        c->cf = (uint64_t)a < (uint64_t)b + ci;
        c->of = (int)(((a ^ b) & (a ^ r)) >> 31);
        break;
    case 1: r = a | b; c->cf = c->of = 0; break;
    case 4: r = a & b; c->cf = c->of = 0; break;
    default: r = a ^ b; c->cf = c->of = 0; break;
    }
    c->res = r;
    return op == 7 ? a : r;
}

typedef struct { int reg, rm, is_reg; uint32_t ea; } ModRM;

static ModRM modrm(Cpu *c, uint32_t *ip)
{
    uint8_t m = MEM8((*ip)++), mod = m >> 6;
    ModRM o; uint32_t ea = 0;
    o.reg = (m >> 3) & 7; o.rm = m & 7; o.is_reg = mod == 3; o.ea = 0;
    if (o.is_reg)
        return o;
    if (o.rm == 4) {
        uint8_t s = MEM8((*ip)++); int base = s & 7, idx = (s >> 3) & 7;
        if (base == 5 && mod == 0) { ea = MEM32(*ip); *ip += 4; }
        else ea = c->r[base];
        if (idx != 4) ea += c->r[idx] << (s >> 6);
    } else if (o.rm == 5 && mod == 0) {
        ea = MEM32(*ip); *ip += 4;
    } else {
        ea = c->r[o.rm];
    }
    if (mod == 1) ea += (uint32_t)(int32_t)(int8_t)MEM8((*ip)++);
    else if (mod == 2) { ea += MEM32(*ip); *ip += 4; }
    o.ea = ea;
    return o;
}
static uint32_t rd(Cpu *c, const ModRM *m) { return m->is_reg ? c->r[m->rm] : MEM32(m->ea); }
static void wr(Cpu *c, const ModRM *m, uint32_t v)
{
    if (m->is_reg) c->r[m->rm] = v; else MEM32(m->ea) = v;
}
static Xmm rdx(Cpu *c, const ModRM *m)
{
    Xmm v; int k;
    if (m->is_reg) return c->x[m->rm];
    for (k = 0; k < 4; k++) v.u[k] = MEM32(m->ea + 4u * k);
    return v;
}
static float fop(int op, float a, float b)
{
    switch (op) {
    case 0x51: return sqrtf(b);
    case 0x52: return 1.0f / sqrtf(b);
    case 0x53: return 1.0f / b;
    case 0x58: return a + b;
    case 0x59: return a * b;
    case 0x5C: return a - b;
    case 0x5D: return a < b ? a : b;
    case 0x5E: return a / b;
    default:   return a > b ? a : b;           /* 0x5F */
    }
}

static void guest_call(Cpu *c, uint32_t target, uint32_t next)
{
    c->r[4] -= 4; MEM32(c->r[4]) = next;
    store_regs(c);
    g_ebp = g_seh_ebp = c->r[5];
    { uint32_t saved = c->r[4] + 4; RECOMP_ICALL_SAFE_CC(target, saved); }
    load_regs(c);
}

/* Run the routine at `va`; the return address is on the guest stack, as at any
 * translated function's entry. 1 when it returned, 0 when it holds something
 * this does not know (reported; the caller unwinds the call). */
int ds_interp(uint32_t va)
{
    Cpu c; uint32_t ip = va, entry_sp = g_esp, start = va, sb = g_ebx, ss = g_esi, sd = g_edi; int steps, op, rep, k;
    ModRM m; uint32_t v;

    /* Guest RAM only, on something that can be a routine's first byte. */
    /* The same RAM is also mapped at 0x80000000 (contiguous memory): the
     * animation decoders of player craft models live there. */
    if ((va & 0x7FFFFFFFu) < 0x00A53000u || (va & 0x7FFFFFFFu) >= 0x08000000u)
        return 0;
    memset(&c, 0, sizeof c);
    load_regs(&c);
    c.r[5] = g_ebp;

    for (steps = 0; steps < 10000000; steps++) {
        start = ip; rep = 0;
        op = MEM8(ip++);
        if (op == 0xF3) { rep = 1; op = MEM8(ip++); }
        if (op < 0x40 && ((op & 7) == 1 || (op & 7) == 3)) {
            m = modrm(&c, &ip);
            if ((op & 7) == 1) { v = alu(&c, op >> 3, rd(&c, &m), c.r[m.reg]); if (op >> 3 != 7) wr(&c, &m, v); }
            else c.r[m.reg] = alu(&c, op >> 3, c.r[m.reg], rd(&c, &m));
        } else if (op < 0x40 && (op & 7) == 5) {
            c.r[0] = alu(&c, op >> 3, c.r[0], MEM32(ip)); ip += 4;
        } else if (op >= 0x40 && op < 0x50) {
            int cf = c.cf; k = op & 7;
            c.r[k] = alu(&c, op < 0x48 ? 0 : 5, c.r[k], 1); c.cf = cf;
        } else if (op >= 0x50 && op < 0x58) {
            v = c.r[op & 7]; c.r[4] -= 4; MEM32(c.r[4]) = v;
        } else if (op >= 0x58 && op < 0x60) {
            v = MEM32(c.r[4]); c.r[4] += 4; c.r[op & 7] = v;
        } else if (op >= 0x70 && op < 0x80) {
            int32_t d = (int8_t)MEM8(ip++); if (cond(&c, op & 15)) ip += d;
        } else if (op >= 0xB8 && op < 0xC0) {
            c.r[op & 7] = MEM32(ip); ip += 4;
        } else switch (op) {
        case 0x68: v = MEM32(ip); ip += 4; c.r[4] -= 4; MEM32(c.r[4]) = v; break;
        case 0x6A: v = (uint32_t)(int32_t)(int8_t)MEM8(ip++); c.r[4] -= 4; MEM32(c.r[4]) = v; break;
        case 0x81: case 0x83:
            m = modrm(&c, &ip);
            if (op == 0x81) { v = MEM32(ip); ip += 4; } else v = (uint32_t)(int32_t)(int8_t)MEM8(ip++);
            v = alu(&c, m.reg, rd(&c, &m), v); if (m.reg != 7) wr(&c, &m, v);
            break;
        case 0x85: m = modrm(&c, &ip); alu(&c, 4, rd(&c, &m), c.r[m.reg]); break;
        case 0x89: m = modrm(&c, &ip); wr(&c, &m, c.r[m.reg]); break;
        case 0x8B: m = modrm(&c, &ip); c.r[m.reg] = rd(&c, &m); break;
        case 0x8D: m = modrm(&c, &ip); if (m.is_reg) goto bad; c.r[m.reg] = m.ea; break;
        case 0x90: break;
        case 0xC1: case 0xD1: {
            uint32_t a, n;
            m = modrm(&c, &ip); a = rd(&c, &m); n = op == 0xC1 ? MEM8(ip++) & 31 : 1;
            if (m.reg < 4) goto bad;
            if (!n) break;
            if (m.reg == 7) { c.cf = (int)(((int32_t)a >> (n - 1)) & 1); a = (uint32_t)((int32_t)a >> n); }
            else if (m.reg == 5) { c.cf = (a >> (n - 1)) & 1; a >>= n; }
            else { c.cf = (a >> (32 - n)) & 1; a <<= n; }
            c.of = 0; c.res = a; wr(&c, &m, a);
            break;
        }
        case 0xC2: case 0xC3:
            v = op == 0xC2 ? MEM16(ip) : 0;
            c.r[4] += 4 + v;
            if (c.r[4] != entry_sp + 4 + v)
                fprintf(stderr, "  [INTERP] routine %08X returned with esp off by %d\n", va, (int)(c.r[4] - entry_sp - 4 - v));
            store_regs(&c);
            return 1;
        case 0xC7: m = modrm(&c, &ip); if (m.reg) goto bad; v = MEM32(ip); ip += 4; wr(&c, &m, v); break;
        case 0xE8: v = MEM32(ip); ip += 4; guest_call(&c, ip + v, ip); break;
        case 0xE9: v = MEM32(ip); ip += 4 + v; break;
        case 0xEB: v = (uint32_t)(int32_t)(int8_t)MEM8(ip++); ip += v; break;
        case 0xFF:
            m = modrm(&c, &ip);
            if (m.reg == 2) { v = rd(&c, &m); guest_call(&c, v, ip); }
            else if (m.reg == 6) { v = rd(&c, &m); c.r[4] -= 4; MEM32(c.r[4]) = v; }
            else if (m.reg < 2) { int cf = c.cf; wr(&c, &m, alu(&c, m.reg ? 5 : 0, rd(&c, &m), 1)); c.cf = cf; }
            else goto bad;
            break;
        case 0x0F:
            op = MEM8(ip++);
            if (op >= 0x80 && op < 0x90) { v = MEM32(ip); ip += 4; if (cond(&c, op & 15)) ip += v; break; }
            m = modrm(&c, &ip);
            if (op == 0xAF) { c.r[m.reg] = (uint32_t)((int32_t)c.r[m.reg] * (int32_t)rd(&c, &m)); break; }
            if (op == 0xB6 && !m.is_reg) { c.r[m.reg] = MEM8(m.ea); break; }
            if (op == 0xB7) { c.r[m.reg] = m.is_reg ? c.r[m.rm] & 0xFFFF : MEM16(m.ea); break; }
            if (op == 0x10 && rep) {
                if (m.is_reg) c.x[m.reg].u[0] = c.x[m.rm].u[0];
                else { memset(&c.x[m.reg], 0, 16); c.x[m.reg].u[0] = MEM32(m.ea); }
            } else if (op == 0x11 && rep) {
                if (m.is_reg) c.x[m.rm].u[0] = c.x[m.reg].u[0]; else MEM32(m.ea) = c.x[m.reg].u[0];
            } else if (op == 0x10 || op == 0x28) {
                c.x[m.reg] = rdx(&c, &m);
            } else if (op == 0x11 || op == 0x29 || op == 0x2B) {
                if (m.is_reg) c.x[m.rm] = c.x[m.reg];
                else for (k = 0; k < 4; k++) MEM32(m.ea + 4u * k) = c.x[m.reg].u[k];
            } else if ((op >= 0x51 && op <= 0x53) || op == 0x58 || op == 0x59 || (op >= 0x5C && op <= 0x5F)) {
                Xmm s;
                if (rep && !m.is_reg) { memset(&s, 0, sizeof s); s.u[0] = MEM32(m.ea); } else s = rdx(&c, &m);
                for (k = 0; k < (rep ? 1 : 4); k++) c.x[m.reg].f[k] = fop(op, c.x[m.reg].f[k], s.f[k]);
            } else if (op == 0x57 && !rep) {
                Xmm s = rdx(&c, &m); for (k = 0; k < 4; k++) c.x[m.reg].u[k] ^= s.u[k];
            } else if (op == 0x54 && !rep) {
                Xmm s = rdx(&c, &m); for (k = 0; k < 4; k++) c.x[m.reg].u[k] &= s.u[k];
            } else if (op == 0xC6 && !rep) {
                Xmm s = rdx(&c, &m), d = c.x[m.reg]; int i = MEM8(ip++);
                c.x[m.reg].u[0] = d.u[i & 3]; c.x[m.reg].u[1] = d.u[(i >> 2) & 3];
                c.x[m.reg].u[2] = s.u[(i >> 4) & 3]; c.x[m.reg].u[3] = s.u[(i >> 6) & 3];
            } else goto bad;
            break;
        default: goto bad;
        }
    }
bad:
    {
        static int said;
        if (said++ < 20) {
            fprintf(stderr, "  [INTERP] routine %08X: unknown code at %08X:", va, start);
            for (k = 0; k < 12; k++) fprintf(stderr, " %02X", MEM8(start + k));
            fprintf(stderr, "\n"); fflush(stderr);
        }
    }
    /* Undo what the partial run did to the callee-saved registers. */
    g_esp = entry_sp; g_ebx = sb; g_esi = ss; g_edi = sd;
    return 0;
}
