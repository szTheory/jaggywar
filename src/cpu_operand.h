/* Operand engine of the development profile: the small helpers the register,
 * stack and effective-address shaped instruction forms share. Everything is
 * static inline and includes only cpu.h. A helper that can fail returns 0 and
 * stores the first failing address; the caller then returns -1 and the candidate
 * state is discarded, so nothing is committed. Reads can use RAM or the
 * diagnostic cartridge map. Writes require RAM. Device reads go through an
 * explicit jw_bus_read. The effective-address resolver at the end handles the
 * twelve encodings of the manual (PRM section 2). */
#ifndef JW_CPU_OPERAND_H
#define JW_CPU_OPERAND_H
#include "cpu.h"

static inline uint32_t jw_op_sign8(uint32_t value)
{
    value &= 255;
    return value & 0x80 ? value | UINT32_C(0xffffff00) : value;
}
static inline uint32_t jw_op_sign16(uint32_t value)
{
    value &= 65535;
    return value & 0x8000 ? value | UINT32_C(0xffff0000) : value;
}
static inline uint32_t *jw_op_an(jw_state *s, uint32_t n) { return n == 7 ? &s->sp : &s->a[n]; }
static inline uint32_t jw_op_mask(uint32_t size)
{ return size == 1 ? UINT32_C(0xff) : size == 2 ? UINT32_C(0xffff) : UINT32_MAX; }
/* A byte step on A7 is 2, so the stack stays even. */
static inline uint32_t jw_op_step(uint32_t size, uint32_t reg)
{ return size == 1 && reg == 7 ? 2u : size; }
/* -(An): the register is decremented first and the new value is the address. */
static inline uint32_t jw_op_predecrement(jw_state *s, uint32_t reg, uint32_t size)
{
    uint32_t *a = jw_op_an(s, reg);
    *a -= jw_op_step(size, reg);
    return *a;
}
/* Read 1, 2 or 4 bytes of mapped memory. A refusal records the access kind and
 * width so the machine step can tell it from a refused instruction fetch. */
static inline int jw_op_read(const jw_machine *m, jw_writes *writes, uint32_t address, uint32_t size,
                             uint32_t *value, uint32_t *fault)
{
    if (!mem_read_extent(m, address, size)) {
        writes->access = JW_ACCESS_READ; writes->access_width = size;
        *fault = address; return 0;
    }
    *value = mem_read(m, address, size);
    return 1;
}
/* Stage one write after validating its target; a full staging list is refused
 * rather than overrun. A refusal records the access kind and width. */
static inline int jw_op_write(jw_writes *writes, uint32_t address, uint32_t size,
                              uint32_t value, uint32_t *fault)
{
    if (!mem_extent(address, size) || writes->count >= JW_MAX_WRITES) {
        writes->access = JW_ACCESS_WRITE; writes->access_width = size;
        *fault = address; return 0;
    }
    jw_writes_add(writes, address, size, value);
    return 1;
}
/* The condition codes of ADDX and SUBX at `size`. `b` is the source and `a` the
 * destination operand; X is the old extend flag. X and C take the carry or
 * borrow; Z is cleared by a nonzero result and otherwise unchanged. */
static inline uint32_t jw_op_extended(jw_state *s, uint32_t a, uint32_t b, uint32_t size, int subtract)
{
    const uint32_t mask = jw_op_mask(size), sign = (mask >> 1) + 1, x = (s->sr >> 4) & 1;
    uint64_t wide;
    uint32_t result, carry, overflow;
    a &= mask; b &= mask;
    wide = subtract ? (uint64_t)a - b - x : (uint64_t)a + b + x;
    result = (uint32_t)wide & mask;
    carry = subtract ? (uint64_t)b + x > a : wide > mask;
    overflow = (subtract ? (a ^ b) & (a ^ result) : ~(a ^ b) & (a ^ result)) & sign;
    s->sr = (s->sr & ~UINT32_C(31)) | (carry ? 17u : 0u) | (result & sign ? 8u : 0u) |
            (overflow ? 2u : 0u) | ((s->sr & 4) && !result ? 4u : 0u);
    return result;
}
/* ABCD and SBCD on packed BCD bytes. The manual defines the result, C, X and Z
 * for valid digits. For invalid digits, and for N and V, which the manual lists
 * as Undefined, this follows the corpus: the binary sum or difference `binary`
 * is corrected by 6 when the low digit carries or borrows and by 0x60 when the
 * binary result passes 0x99 (ABCD) or goes below zero (SBCD), the decision on
 * the high digit being made on the uncorrected binary value. N is bit 7 of the
 * result; V is set by bit 7 of the result against bit 7 of the uncorrected
 * binary value (~binary & result for ABCD, binary & ~result for SBCD). */
static inline uint32_t jw_op_decimal(jw_state *s, uint32_t a, uint32_t b, int subtract)
{
    const int32_t x = (int32_t)((s->sr >> 4) & 1);
    int32_t binary, corrected;
    uint32_t result, carry, overflow;
    a &= 255; b &= 255;
    if (subtract) {
        binary = (int32_t)a - (int32_t)b - x;
        corrected = binary - ((int32_t)(a & 15) - (int32_t)(b & 15) - x < 0 ? 6 : 0);
        carry = corrected < 0;
        if (binary < 0) corrected -= 0x60;
        result = (uint32_t)corrected & 255;
        overflow = ((uint32_t)binary & ~result) & 0x80;
    } else {
        binary = (int32_t)(a + b) + x;
        corrected = binary + ((a & 15) + (b & 15) + (uint32_t)x > 9 ? 6 : 0);
        carry = binary > 0x99;
        if (carry) corrected += 0x60;
        result = (uint32_t)corrected & 255;
        overflow = (~(uint32_t)binary & result) & 0x80;
    }
    s->sr = (s->sr & ~UINT32_C(31)) | (carry ? 17u : 0u) | (result & 0x80 ? 8u : 0u) |
            (overflow ? 2u : 0u) | ((s->sr & 4) && !result ? 4u : 0u);
    return result;
}
/* The eight shifts and rotates of the manual (PRM ASL, ASR, LSL, LSR, ROL, ROR,
 * ROXL, ROXR) on one operand of `size` bytes. `type` is the operation field of
 * the opcode (0 arithmetic, 1 logical, 2 rotate through X, 3 rotate) and `count`
 * the already reduced shift count (0 to 63). Every operand is unsigned and no
 * host shift is ever by the operand width or more: counts at or above the size
 * use the manual's closed forms, rotates use the count modulo the size (modulo
 * size plus one through X, on a 64-bit value that holds X above the operand).
 * Count 0 leaves the operand, clears C and V and keeps X; ROXL and ROXR then
 * give C the value of X. Otherwise C is the last bit shifted out and X takes it,
 * except ROL and ROR, which leave X alone. V is set only by ASL, when the most
 * significant bit changes at any time during the shift. N and Z come from the
 * result. Returns the result limited to the operand size. */
static inline uint32_t jw_op_shift(jw_state *s, uint32_t value, uint32_t count, uint32_t type, int left,
                                   uint32_t size)
{
    const uint32_t mask = jw_op_mask(size), bits = size * 8, sign = (mask >> 1) + 1;
    const uint32_t x = (s->sr >> 4) & 1;
    uint32_t result = value & mask, carry = 0, overflow = 0, extend = x;
    value &= mask;
    if (!count) {
        carry = type == 2 ? x : 0;
    } else if (type == 2) {
        const uint64_t period = (uint64_t)bits + 1, full = (UINT64_C(1) << period) - 1;
        const uint32_t n = count % (uint32_t)period;
        const uint64_t ext = ((uint64_t)x << bits) | value;
        const uint64_t rotated = left ? ((ext << n) | (ext >> (period - n))) & full
                                      : ((ext >> n) | (ext << (period - n))) & full;
        result = (uint32_t)rotated & mask;
        extend = carry = (uint32_t)(rotated >> bits) & 1;
    } else if (type == 3) {
        const uint32_t n = count % bits;
        result = !n ? value : left ? ((value << n) | (value >> (bits - n))) & mask
                                   : ((value >> n) | (value << (bits - n))) & mask;
        carry = left ? result & 1 : (result & sign) != 0;
    } else if (left) {
        if (count < bits) {
            const uint64_t field = value >> (bits - 1 - count), ones = (UINT64_C(1) << (count + 1)) - 1;
            result = (value << count) & mask;
            carry = (value >> (bits - count)) & 1;
            overflow = type == 0 && field != 0 && field != ones;
        } else {
            result = 0;
            carry = count == bits ? value & 1 : 0;
            overflow = type == 0 && value != 0;
        }
        extend = carry;
    } else {
        const uint32_t negative = (value & sign) != 0;
        if (count < bits) {
            result = value >> count;
            if (type == 0 && negative) result |= mask & ~(mask >> count);
            carry = (value >> (count - 1)) & 1;
        } else {
            result = type == 0 && negative ? mask : 0;
            carry = type == 0 || count == bits ? negative : 0;
        }
        extend = carry;
    }
    s->sr = (s->sr & ~UINT32_C(31)) | (extend ? 16u : 0u) | (result & sign ? 8u : 0u) | (!result ? 4u : 0u) |
            (overflow ? 2u : 0u) | (carry ? 1u : 0u);
    return result;
}
/* The index value of a brief extension word: Xn is a data or address register
 * (bit 15), taken as a sign-extended word unless bit 11 selects the long;
 * bits 10-8 are ignored on the MC68000. The result is the signed 8-bit
 * displacement plus the index. */
static inline uint32_t jw_op_brief(jw_state *s, uint32_t extension)
{
    const uint32_t n = (extension >> 12) & 7;
    uint32_t x = extension & 0x8000 ? *jw_op_an(s, n) : s->d[n];
    if (!(extension & 0x800)) x = jw_op_sign16(x);
    return x + jw_op_sign8(extension);
}

/* The twelve effective-address encodings as bit positions of an allowed mask. */
enum { JW_EA_DN, JW_EA_AN, JW_EA_IND, JW_EA_POST, JW_EA_PRE, JW_EA_DISP, JW_EA_INDEX,
       JW_EA_ABSW, JW_EA_ABSL, JW_EA_PCDISP, JW_EA_PCINDEX, JW_EA_IMM };
#define JW_EA_MASK(index) (UINT32_C(1) << (index))
/* The manual's groups: data (no An), memory alterable, data alterable. */
#define JW_EA_DATA (JW_EA_MASK(JW_EA_DN) | JW_EA_MASK(JW_EA_IND) | JW_EA_MASK(JW_EA_POST) | \
                    JW_EA_MASK(JW_EA_PRE) | JW_EA_MASK(JW_EA_DISP) | JW_EA_MASK(JW_EA_INDEX) | \
                    JW_EA_MASK(JW_EA_ABSW) | JW_EA_MASK(JW_EA_ABSL) | JW_EA_MASK(JW_EA_PCDISP) | \
                    JW_EA_MASK(JW_EA_PCINDEX) | JW_EA_MASK(JW_EA_IMM))
#define JW_EA_MEMORY_ALTERABLE (JW_EA_MASK(JW_EA_IND) | JW_EA_MASK(JW_EA_POST) | JW_EA_MASK(JW_EA_PRE) | \
                                JW_EA_MASK(JW_EA_DISP) | JW_EA_MASK(JW_EA_INDEX) | JW_EA_MASK(JW_EA_ABSW) | \
                                JW_EA_MASK(JW_EA_ABSL))
#define JW_EA_DATA_ALTERABLE (JW_EA_MEMORY_ALTERABLE | JW_EA_MASK(JW_EA_DN))
/* Control modes, the only targets of JMP: no register direct, no (An)+, -(An) or
 * immediate. */
#define JW_EA_CONTROL (JW_EA_MASK(JW_EA_IND) | JW_EA_MASK(JW_EA_DISP) | JW_EA_MASK(JW_EA_INDEX) | \
                       JW_EA_MASK(JW_EA_ABSW) | JW_EA_MASK(JW_EA_ABSL) | JW_EA_MASK(JW_EA_PCDISP) | \
                       JW_EA_MASK(JW_EA_PCINDEX))

typedef enum { JW_OPERAND_DN, JW_OPERAND_AN, JW_OPERAND_MEMORY, JW_OPERAND_IMMEDIATE } jw_operand_kind;
typedef struct {
    jw_operand_kind kind;
    uint32_t reg;       /* register number of a register operand */
    uint32_t address;   /* memory address of a memory operand */
    uint32_t value;     /* an immediate, already limited to the operand size */
} jw_operand;

/* Fetch one extension word at the candidate PC; `base` is its own address. */
static inline int jw_op_extension(const jw_machine *m, jw_state *s, uint32_t *word, uint32_t *base,
                                  uint32_t *fault)
{
    if (!mem_read_extent(m, s->pc, 2)) { *fault = s->pc; return 0; }
    *base = s->pc;
    *word = mem_read(m, s->pc, 2);
    s->pc += 2;
    return 1;
}

/* Whether the manual allows the encoding named by a mode and register field. */
static inline int jw_op_allows(uint32_t mode, uint32_t reg, uint32_t allowed)
{
    const uint32_t index = mode < 7 ? mode : 7 + reg;
    return index <= JW_EA_IMM && (allowed >> index & 1);
}

/* Resolve one operand of `size` bytes. The mode field and, for mode 7, the
 * register field select the encoding; `allowed` is a mask of JW_EA_MASK bits.
 * Returns 1 and fills `out`, 0 when the manual does not allow the encoding for
 * the instruction (nothing consumed), or -1 after storing the first failing
 * address in `fault`. Extension words are consumed from the candidate PC in
 * manual order, so the source is resolved before the destination. An (An)+ or
 * -(An) update is applied to the candidate register (a byte step on A7 is 2);
 * a PC-relative base is the address of its own extension word; an immediate
 * takes one word for a byte or word (the low byte for a byte) and two for a
 * long. The machine is never mutated. */
static inline int jw_op_resolve(const jw_machine *m, jw_state *s, uint32_t mode, uint32_t reg,
                                uint32_t size, uint32_t allowed, jw_operand *out, uint32_t *fault)
{
    const uint32_t index = mode < 7 ? mode : 7 + reg;
    uint32_t extension, base;
    if (!jw_op_allows(mode, reg, allowed)) return 0;
    out->kind = JW_OPERAND_MEMORY;
    out->reg = reg;
    out->value = 0;
    switch (index) {
    case JW_EA_DN: out->kind = JW_OPERAND_DN; return 1;
    case JW_EA_AN: out->kind = JW_OPERAND_AN; return 1;
    case JW_EA_IND: out->address = *jw_op_an(s, reg); return 1;
    case JW_EA_POST:
        out->address = *jw_op_an(s, reg);
        *jw_op_an(s, reg) += jw_op_step(size, reg);
        return 1;
    case JW_EA_PRE: out->address = jw_op_predecrement(s, reg, size); return 1;
    case JW_EA_DISP:
        if (!jw_op_extension(m, s, &extension, &base, fault)) return -1;
        out->address = *jw_op_an(s, reg) + jw_op_sign16(extension);
        return 1;
    case JW_EA_INDEX:
        if (!jw_op_extension(m, s, &extension, &base, fault)) return -1;
        out->address = *jw_op_an(s, reg) + jw_op_brief(s, extension);
        return 1;
    case JW_EA_ABSW:
        if (!jw_op_extension(m, s, &extension, &base, fault)) return -1;
        out->address = jw_op_sign16(extension);
        return 1;
    case JW_EA_ABSL:
        if (!mem_read_extent(m, s->pc, 4)) { *fault = s->pc; return -1; }
        out->address = mem_read(m, s->pc, 4);
        s->pc += 4;
        return 1;
    case JW_EA_PCDISP:
        if (!jw_op_extension(m, s, &extension, &base, fault)) return -1;
        out->address = base + jw_op_sign16(extension);
        return 1;
    case JW_EA_PCINDEX:
        if (!jw_op_extension(m, s, &extension, &base, fault)) return -1;
        out->address = base + jw_op_brief(s, extension);
        return 1;
    default:
        out->kind = JW_OPERAND_IMMEDIATE;
        if (size == 4) {
            if (!mem_read_extent(m, s->pc, 4)) { *fault = s->pc; return -1; }
            out->value = mem_read(m, s->pc, 4);
            s->pc += 4;
        } else {
            if (!jw_op_extension(m, s, &extension, &base, fault)) return -1;
            out->value = extension & jw_op_mask(size);
        }
        return 1;
    }
}
#endif
