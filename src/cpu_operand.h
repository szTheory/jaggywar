/* Operand engine core of the development profile: the small helpers the
 * register and stack shaped instruction forms share. Everything is static
 * inline and includes only cpu.h. A helper that can fail returns 0 and stores
 * the first failing address; the caller then returns -1 and the candidate
 * state is discarded, so nothing is committed. All guest memory accesses of
 * these helpers require RAM (mem_extent): the new forms never touch a device.
 * Forms formerly in cpu.c keep their own code and are not rewritten here. */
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
/* Read 1, 2 or 4 bytes of RAM. */
static inline int jw_op_read(const jw_machine *m, uint32_t address, uint32_t size,
                             uint32_t *value, uint32_t *fault)
{
    if (!mem_extent(address, size)) { *fault = address; return 0; }
    *value = mem_read(m, address, size);
    return 1;
}
/* Stage one write after validating its target; a full staging list is refused
 * rather than overrun. */
static inline int jw_op_write(jw_writes *writes, uint32_t address, uint32_t size,
                              uint32_t value, uint32_t *fault)
{
    if (!mem_extent(address, size) || writes->count >= JW_MAX_WRITES) { *fault = address; return 0; }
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
#endif
