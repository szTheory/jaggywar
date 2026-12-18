#include "cpu.h"
#include "machine_internal.h"

/* JERRY DSP interpreter. Page numbers refer to the Atari Jaguar Technical
 * Reference Manual rev. 8. An instruction word is opcode<<10 | reg1<<5 | reg2
 * (p.100). Each instruction is checked before any DSP state changes, so a
 * faulting one changes nothing. */

/* BIG_INSTR in both halves of D_END (pp.109-110). */
#define JW_DSP_BIG_INSTR UINT32_C(0x00040004)
/* Where the sound (I2S) interrupt, source 1, enters (pp.38-39). */
#define JW_DSP_SOUND_VECTOR (JW_DSP_RAM_BASE + UINT32_C(0x10))

/* Registers only the DSP's own loads and stores reach (pp.109, 111). */
#define JW_DSP_MTXC_ADDRESS UINT32_C(0xf1a104)
#define JW_DSP_MTXA_ADDRESS UINT32_C(0xf1a108)
#define JW_DSP_MOD_ADDRESS UINT32_C(0xf1a118)
/* D_DIVCTRL when written and D_REMAIN when read. */
#define JW_DSP_DIVIDE_ADDRESS UINT32_C(0xf1a11c)
#define JW_DSP_MACHI_ADDRESS UINT32_C(0xf1a120)

enum { DSP_Z = 1, DSP_C = 2, DSP_N = 4 };
/* The other D_FLAGS bits that are modeled (pp.108-109). */
enum { DSP_IMASK = 8, DSP_ENABLE = 32, DSP_CLEAR_LATCH = 0x400, DSP_REGPAGE = 0x4000 };
enum {
    OP_ADD = 0, OP_ADDC = 1, OP_ADDQ = 2, OP_ADDQT = 3, OP_SUB = 4, OP_SUBC = 5, OP_SUBQ = 6,
    OP_SUBQT = 7, OP_NEG = 8, OP_AND = 9, OP_OR = 10, OP_XOR = 11, OP_NOT = 12, OP_BTST = 13,
    OP_BSET = 14, OP_BCLR = 15, OP_MULT = 16, OP_IMULT = 17, OP_DIV = 21, OP_SUBQMOD = 32,
    OP_SAT16S = 33, OP_SAT32S = 42, OP_ADDQMOD = 63, OP_IMULTN = 18, OP_RESMAC = 19, OP_IMACN = 20, OP_ABS = 22,
    OP_SH = 23, OP_SHLQ = 24, OP_SHRQ = 25, OP_SHA = 26, OP_SHARQ = 27, OP_ROR = 28,
    OP_RORQ = 29, OP_CMP = 30, OP_CMPQ = 31, OP_MOVE = 34, OP_MOVEQ = 35, OP_MOVETA = 36,
    OP_MOVEFA = 37, OP_MOVEI = 38, OP_MIRROR = 48, OP_MOVE_PC = 51, OP_MTOI = 55,
    OP_MMULT = 54, OP_NORMI = 56,
    OP_JUMP = 52, OP_JR = 53, OP_NOP = 57
};
/* Loads and stores (pp.103, 107). 14 and 15 name the base register, N an
 * immediate offset and R a register offset. */
enum {
    OP_LOADB = 39, OP_LOADW = 40, OP_LOAD = 41, OP_LOAD_14N = 43, OP_LOAD_15N = 44,
    OP_STOREB = 45, OP_STOREW = 46, OP_STORE = 47, OP_STORE_14N = 49, OP_STORE_15N = 50,
    OP_LOAD_14R = 58, OP_LOAD_15R = 59, OP_STORE_14R = 60, OP_STORE_15R = 61
};
/* The condition codes the manual defines; it reserves the others (p.41). */
#define JW_DSP_CONDITIONS UINT32_C(0x87700777)

static int dsp_fault(jw_machine *machine, jw_fault kind, uint32_t address, uint32_t opcode, int opcode_valid)
{
    jw_state *s = &machine->state;
    s->fault = kind;
    s->fault_processor = JW_PROCESSOR_DSP;
    s->fault_pc = machine->dsp.pc;
    s->fault_address = address;
    s->fault_opcode = opcode;
    s->fault_opcode_valid = (uint32_t)opcode_valid;
    return 0;
}

/* Whether `address` starts `bytes` bytes of local RAM, `bytes` being a power of
 * two and the required alignment. The subtraction wraps below the base. */
static int local(uint32_t address, uint32_t bytes)
{
    return !(address & (bytes - 1u)) && address - JW_DSP_RAM_BASE <= 4u * JW_DSP_RAM_WORDS - bytes;
}

/* With BIG_INSTR the word at the lower address is the high half (p.60). */
static uint32_t word_at(const jw_dsp *dsp, uint32_t address)
{
    const uint32_t offset = address - JW_DSP_RAM_BASE;
    return (dsp->ram[offset / 4u] >> (offset & 2u ? 0 : 16)) & 0xffffu;
}

static uint32_t result_flags(uint32_t result, int carry)
{
    return (result ? 0u : DSP_Z) | (carry ? DSP_C : 0u) | (result >> 31 ? DSP_N : 0u);
}

/* A shift by a signed count, positive to the right (p.106). The carry is bit 0
 * of the old value going right and bit 31 going left, and 32 or more either way
 * shifts everything out. An arithmetic right shift that far leaving only sign
 * bits, and a count of 0 counting as a right shift, are emulator policy. No C
 * shift here reaches 32. */
static uint32_t shifted(uint32_t value, uint32_t count, int arithmetic, int *carry)
{
    if (count >> 31) {
        count = 0u - count;
        *carry = (int)(value >> 31);
        return count < 32u ? value << count : 0u;
    }
    const uint32_t sign = arithmetic && value >> 31 ? UINT32_MAX : 0u;
    *carry = (int)(value & 1u);
    if (count >= 32u) return sign;
    return value >> count | (sign & ~(UINT32_MAX >> count));
}

/* Condition bits (pp.40-41): 0 requires Z clear, 1 Z set, 2 the selected flag
 * clear, 3 set; 4 selects N in place of C. Every set bit must hold. */
static int condition_holds(uint32_t condition, uint32_t flags)
{
    const uint32_t selected = flags & (condition & 16u ? DSP_N : DSP_C);
    return !((condition & 1u) && (flags & DSP_Z)) && !((condition & 2u) && !(flags & DSP_Z)) &&
        !((condition & 4u) && selected) && !((condition & 8u) && !selected);
}

/* The signed product of the low 16 bits of two registers, in unsigned
 * arithmetic so that nothing overflows. */
static uint32_t product(uint32_t a, uint32_t b)
{
    return (((a & 0xffffu) ^ 0x8000u) - 0x8000u) * (((b & 0xffffu) ^ 0x8000u) - 0x8000u);
}

/* The 40-bit accumulator in the low bits of 64, so that adding wraps without
 * overflowing (p.99). */
static uint64_t accumulator(const jw_dsp *d)
{
    return (uint64_t)d->acc_hi << 32 | d->acc;
}

static void set_accumulator(jw_dsp *d, uint64_t value)
{
    d->acc = (uint32_t)value;
    d->acc_hi = (uint32_t)(value >> 32) & 0xffu;
}

static uint64_t sign_extended(uint32_t value)
{
    return value >> 31 ? UINT64_C(0xffffffff00000000) | value : value;
}

/* The byte address of a load or store. The immediate counts long words (p.103);
 * reading a field of 0 as 32 is emulator policy. The sums wrap at 32 bits. */
static uint32_t data_address(const uint32_t *r, uint32_t opcode, uint32_t reg1)
{
    const uint32_t offset = 4u * (reg1 ? reg1 : 32u);
    switch (opcode) {
    case OP_LOAD_14N:
    case OP_STORE_14N: return r[14] + offset;
    case OP_LOAD_15N:
    case OP_STORE_15N: return r[15] + offset;
    case OP_LOAD_14R:
    case OP_STORE_14R: return r[14] + r[reg1];
    case OP_LOAD_15R:
    case OP_STORE_15R: return r[15] + r[reg1];
    default: return r[reg1];
    }
}

/* IMASK can only be cleared here, and only a set clear bit drops the latch. The
 * manual warns that a flags write takes effect late in the pipeline; applying
 * it at once is emulator policy. */
static void write_flags(jw_dsp *d, uint32_t value)
{
    d->flags = value & (DSP_Z | DSP_C | DSP_N);
    if (!(value & DSP_IMASK)) d->imask = 0;
    d->enable = value & DSP_ENABLE ? 1u : 0u;
    d->regpage = value & DSP_REGPAGE ? 1u : 0u;
    if (value & DSP_CLEAR_LATCH) d->latch = 0;
}

/* Interrupt entry (pp.38-39): push the last executed address, set IMASK and
 * jump to the vector. pc - 2 is that address in sequence and after MOVEI. After
 * a taken jump it is the target minus 2, which is emulator policy, chosen so
 * that the handler's add of 2 returns to the target. The manuals say the
 * interrupt corrupts R30, so no handler may rely on it; leaving it unchanged is
 * emulator policy. */
static int enter_interrupt(jw_machine *machine)
{
    jw_dsp *d = &machine->dsp;
    const uint32_t stack = d->r[31] - 4u;
    if (!local(stack, 4)) return dsp_fault(machine, JW_FAULT_ADDRESS, stack, 0, 0);
    d->ram[(stack - JW_DSP_RAM_BASE) / 4u] = d->pc - 2u;
    d->r[31] = stack;
    d->imask = 1;
    /* A program cannot place its instructions around an interrupt, so entry
     * forgets the load or store before it: emulator policy. */
    d->last_ls = 0;
    d->pc = JW_DSP_SOUND_VECTOR;
    return 1;
}

static int dsp_step(jw_machine *machine)
{
    jw_dsp *d = &machine->dsp;
    const uint32_t pc = d->pc;
    uint32_t op, opcode, reg1, reg2, next, result, address;
    uint32_t *r, *alt;
    int carry;
    uint32_t access = 0;

    if ((d->data_org & JW_DSP_BIG_INSTR) != JW_DSP_BIG_INSTR)
        return dsp_fault(machine, JW_FAULT_STATUS, JW_DSP_END_ADDRESS, 0, 0);
    /* Checked before entry, so that a bad value is never pushed. */
    if (!local(pc, 2)) return dsp_fault(machine, JW_FAULT_ADDRESS, pc, 0, 0);
    /* Taken between instructions, never before a pending delay slot or inside a
     * multiply-accumulate group. */
    if (d->latch && d->enable && !d->imask && !d->slot && !d->mac) return enter_interrupt(machine);
    /* IMASK forces bank 0; otherwise REGPAGE chooses (pp.42-43). Interrupt
     * entry above always uses bank 0. A change takes effect with the next
     * instruction; modeling no pipeline delay is emulator policy. */
    r = d->imask || !d->regpage ? d->r : d->bank1;
    alt = r == d->r ? d->bank1 : d->r;
    op = word_at(d, pc);
    opcode = op >> 10; reg1 = (op >> 5) & 31u; reg2 = op & 31u;
    next = pc + 2u;
    /* The manual forbids a jump after a jump, and MOVEI after a jump
     * (pp.39-40). Refusing both after a jump that was not taken too is emulator
     * policy. */
    if (d->slot && (opcode == OP_JR || opcode == OP_JUMP || opcode == OP_MOVEI)) goto unsupported;
    /* A group opened in a delay slot would continue at the jump target.
     * Refusing that is emulator policy. */
    if (d->slot && opcode == OP_IMULTN) goto unsupported;

    /* IMULTN and IMACN are atomic with the next instruction. The Technical
     * Reference Manual allows IMACN or RESMAC there (p.40), the amended
     * Software Reference V10 (p.48) only IMACN after IMULTN; following the
     * former is emulator policy, and so is faulting on any other sequence. */
    if (d->mac && opcode != OP_IMACN && opcode != OP_RESMAC) goto unsupported;

    switch (opcode) {
    case OP_ADD:
    case OP_ADDC: {
        const uint64_t sum = (uint64_t)r[reg2] + r[reg1] +
            (opcode == OP_ADDC && d->flags & DSP_C ? 1u : 0u);
        result = (uint32_t)sum;
        d->flags = result_flags(result, sum >> 32 != 0);
        r[reg2] = result;
        break;
    }
    case OP_SUB:
    case OP_SUBC:
    case OP_CMP: {
        /* SUBC's borrow is taken wider than 32 bits, so that FFFFFFFF with a
         * carry in still borrows (p.108). */
        const uint32_t borrow = opcode == OP_SUBC && d->flags & DSP_C ? 1u : 0u;
        result = r[reg2] - r[reg1] - borrow;
        d->flags = result_flags(result, (uint64_t)r[reg2] < (uint64_t)r[reg1] + borrow);
        if (opcode != OP_CMP) r[reg2] = result;
        break;
    }
    case OP_CMPQ: {
        /* The field is -16 to 15 (p.102). */
        const uint32_t n = (reg1 ^ 16u) - 16u;
        d->flags = result_flags(r[reg2] - n, n > r[reg2]);
        break;
    }
    case OP_ADDQ:
    case OP_ADDQT:
    case OP_SUBQ:
    case OP_SUBQT: {
        /* The immediate is 1 to 32 (p.101). Reading an encoded 0 as 32 is
         * assumed; the manual does not state the encoding. The T forms keep the
         * flags. */
        const uint32_t n = reg1 ? reg1 : 32u, value = r[reg2];
        const int add = opcode == OP_ADDQ || opcode == OP_ADDQT;
        result = add ? value + n : value - n;
        if (opcode == OP_ADDQ || opcode == OP_SUBQ)
            d->flags = result_flags(result, add ? result < value : n > value);
        r[reg2] = result;
        break;
    }
    case OP_NEG:
        if (reg1) goto unsupported;
        result = 0u - r[reg2];
        d->flags = result_flags(result, r[reg2] != 0);
        r[reg2] = result;
        break;
    case OP_AND:
    case OP_OR:
    case OP_XOR: {
        /* TRM leaves C undefined; the amended Software Reference V10
         * (pp.91, 98, 104) gives bit 31 of both operands. */
        const uint32_t both = r[reg1] & r[reg2];
        result = opcode == OP_AND ? both
            : opcode == OP_OR ? r[reg2] | r[reg1] : r[reg2] ^ r[reg1];
        d->flags = result_flags(result, both >> 31 != 0);
        r[reg2] = result;
        break;
    }
    case OP_NOT:
        if (reg1) goto unsupported;
        /* C unless the operand was 0 (V10 p.98; TRM leaves it undefined). */
        result = ~r[reg2];
        d->flags = result_flags(result, r[reg2] != 0);
        r[reg2] = result;
        break;
    case OP_BTST:
    case OP_BSET:
    case OP_BCLR: {
        /* The first field is the bit number. TRM leaves C, and for BTST N,
         * undefined. V10 (pp.91-92) prints (1<<n) & dst.31 for BSET and BTST,
         * read here as bit 31 of the mask and of the register, and dst.31 for
         * BCLR. */
        const uint32_t bit = UINT32_C(1) << reg1, value = r[reg2];
        if (opcode == OP_BTST) {
            d->flags = (value & bit ? 0u : DSP_Z) |
                ((value & bit) >> 31 ? DSP_N | DSP_C : 0u);
            break;
        }
        result = opcode == OP_BSET ? value | bit : value & ~bit;
        d->flags = result_flags(result, (opcode == OP_BSET ? value & bit : value) >> 31 != 0);
        r[reg2] = result;
        break;
    }
    case OP_ABS: {
        /* 80000000 stays, with N and C set (p.44). */
        const uint32_t negative = r[reg2] >> 31;
        if (reg1) goto unsupported;
        result = negative ? 0u - r[reg2] : r[reg2];
        d->flags = result_flags(result, (int)negative);
        r[reg2] = result;
        break;
    }
    case OP_SH:
    case OP_SHA:
        result = shifted(r[reg2], r[reg1], opcode == OP_SHA, &carry);
        d->flags = result_flags(result, carry);
        r[reg2] = result;
        break;
    case OP_SHLQ:
    case OP_SHRQ:
    case OP_SHARQ: {
        /* SHLQ encodes 32 minus the count (p.107). For the right shifts,
         * reading a field of 0 as 32 is emulator policy. */
        const uint32_t n = opcode == OP_SHLQ ? 0u - (32u - reg1) : reg1 ? reg1 : 32u;
        result = shifted(r[reg2], n, opcode == OP_SHARQ, &carry);
        d->flags = result_flags(result, carry);
        r[reg2] = result;
        break;
    }
    case OP_ROR:
    case OP_RORQ: {
        /* The count is the low 5 bits of the register, or 1 to 32 (p.106).
         * Reading a field of 0 as 32 is emulator policy. */
        const uint32_t n = (opcode == OP_ROR ? r[reg1] : reg1) & 31u, value = r[reg2];
        result = n ? value >> n | value << (32u - n) : value;
        d->flags = result_flags(result, value >> 31 != 0);
        r[reg2] = result;
        break;
    }
    case OP_MIRROR:
        if (reg1) goto unsupported;
        result = 0;
        for (unsigned bit = 0; bit < 32u; ++bit) result |= (r[reg2] >> bit & 1u) << (31u - bit);
        /* Neither manual defines C; clearing it is emulator policy. */
        d->flags = result_flags(result, 0);
        r[reg2] = result;
        break;
    case OP_MOVE:
        r[reg2] = r[reg1];
        break;
    case OP_MOVETA:
        alt[reg2] = r[reg1];
        break;
    case OP_MOVEFA:
        r[reg2] = alt[reg1];
        break;
    case OP_MOVE_PC:
        /* This instruction's own address (p.104). Refusing it in a delay slot,
         * where the manual calls the value unreliable for a jump (p.40), is
         * emulator policy. */
        if (reg1 || d->slot) goto unsupported;
        r[reg2] = pc;
        break;
    case OP_MTOI: {
        /* Mantissa and sign of an IEEE single (p.104). Including the implicit
         * bit and negating are emulator policy. C follows the amended Software
         * Reference V10 (p.97). */
        const uint32_t magnitude = (r[reg1] & 0x7fffffu) | 0x800000u;
        result = r[reg1] >> 31 ? 0u - magnitude : magnitude;
        d->flags = result_flags(result, result >> 31 != 0);
        r[reg2] = result;
        break;
    }
    case OP_NORMI: {
        /* The index of the highest set bit minus 23; the value, and refusing 0,
         * are emulator policy. C follows the amended Software Reference V10
         * (p.98), which marks it doubtful. */
        const uint32_t value = r[reg1];
        uint32_t top = 0;
        if (!value) goto unsupported;
        while (value >> top >> 1) ++top;
        result = top - 23u;
        d->flags = result_flags(result, value < 0x10u);
        r[reg2] = result;
        break;
    }
    case OP_ADDQMOD:
    case OP_SUBQMOD: {
        /* Bits set in D_MOD keep their value; the carry or borrow is taken
         * before the mask (pp.99, 101, 108). Reading a field of 0 as 32 is
         * emulator policy. */
        const uint32_t n = reg1 ? reg1 : 32u, value = r[reg2];
        const int add = opcode == OP_ADDQMOD;
        const uint32_t sum = add ? value + n : value - n;
        result = (value & d->mod) | (sum & ~d->mod);
        d->flags = result_flags(result, add ? sum < value : n > value);
        r[reg2] = result;
        break;
    }
    case OP_MULT:
        /* Unsigned 16 by 16. TRM leaves C undefined; the amended Software
         * Reference V10 (p.97) sets it when the result is not 0. The
         * accumulator is left alone by MULT and IMULT: emulator policy. */
        result = (r[reg1] & 0xffffu) * (r[reg2] & 0xffffu);
        d->flags = result_flags(result, result != 0);
        r[reg2] = result;
        break;
    case OP_IMULT:
        /* C is bit 31 of the old destination (V10 p.93). */
        result = product(r[reg1], r[reg2]);
        d->flags = result_flags(result, r[reg2] >> 31 != 0);
        r[reg2] = result;
        break;
    case OP_IMULTN:
        result = product(r[reg1], r[reg2]);
        set_accumulator(d, sign_extended(result));
        d->flags = result_flags(result, r[reg2] >> 31 != 0);
        d->mac = 1;
        break;
    case OP_IMACN:
        if (!d->mac) goto unsupported;
        set_accumulator(d, accumulator(d) + sign_extended(product(r[reg1], r[reg2])));
        break;
    case OP_RESMAC:
        if (!d->mac || reg1) goto unsupported;
        r[reg2] = d->acc;
        d->mac = 0;
        break;
    case OP_SAT16S:
        /* -32768 to 32767, N cleared (p.106). Clearing C, which the manual
         * leaves undefined, is emulator policy here and in SAT32S. */
        if (reg1) goto unsupported;
        result = r[reg2];
        if (result + 0x8000u > 0xffffu) result = result >> 31 ? 0xffff8000u : 0x7fffu;
        d->flags = result ? 0u : DSP_Z;
        r[reg2] = result;
        break;
    case OP_SAT32S: {
        /* The accumulator's top 8 bits above the register, clamped to signed
         * 32 bits; the accumulator stays (pp.99, 106). */
        if (reg1) goto unsupported;
        const uint32_t sign = r[reg2] >> 31 ? 0xffu : 0u;
        result = r[reg2];
        if (d->acc_hi != sign) result = d->acc_hi & 0x80u ? 0x80000000u : 0x7fffffffu;
        d->flags = result_flags(result, 0);
        r[reg2] = result;
        break;
    }
    case OP_MMULT: {
        /* IMULTN, IMACN and RESMAC over D_MTXC bits 0-3 elements (pp.42, 109):
         * one set in bank 1 from reg1 up, two to a register, the other in local
         * RAM from D_MTXA, along a row or with bit 4 down a column. The packing,
         * a RAM element being the low half of a long, and C being the carry of
         * the last 32-bit addition are emulator policy, as is running it as one
         * instruction. It may not follow a load or store (p.42); refusing that,
         * and a delay slot, is emulator policy, and so is not counting a load or
         * store run in a delay slot or before an interrupt entry. */
        const uint32_t width = d->mtxc & 15u, stride = d->mtxc & 16u ? width : 1u;
        const uint32_t first = d->mtxa / 4u;
        uint32_t term = 0;
        uint64_t sum = 0;
        if (d->slot || d->last_ls || width < 3u || reg1 + (width - 1u) / 2u > 31u)
            goto unsupported;
        /* The matrix stays in the low 4K (p.141). */
        for (uint32_t k = 0; k < width; ++k) {
            address = JW_DSP_RAM_BASE + 4u * (first + k * stride);
            if (address >= JW_DSP_RAM_BASE + UINT32_C(0x1000)) goto bad_address;
        }
        for (uint32_t k = 0; k < width; ++k) {
            term = product(d->bank1[reg1 + k / 2u] >> (k & 1u ? 16 : 0),
                           d->ram[first + k * stride]);
            sum += sign_extended(term);
        }
        set_accumulator(d, sum);
        result = (uint32_t)sum;
        /* The low half wrapped below the last term if that addition carried. */
        d->flags = result_flags(result, result < term);
        r[reg2] = result;
        break;
    }
    case OP_DIV: {
        /* Unsigned, 32 by 32 or with D_DIVCTRL bit 0 in 16.16, flags unchanged
         * (pp.42, 61, 102). Finishing at once, keeping the true remainder and
         * refusing a quotient over 32 bits are emulator policy. */
        const uint32_t divisor = r[reg1];
        if (!divisor) return dsp_fault(machine, JW_FAULT_DIVIDE_BY_ZERO, pc, op, 1);
        const uint64_t dividend = (uint64_t)r[reg2] << (d->divctrl ? 16 : 0);
        const uint64_t quotient = dividend / divisor;
        if (quotient >> 32) goto unsupported;
        d->remain = (uint32_t)(dividend % divisor);
        r[reg2] = (uint32_t)quotient;
        break;
    }
    case OP_MOVEQ:
        r[reg2] = reg1;
        break;
    case OP_MOVEI:
        if (reg1) goto unsupported;
        if (!local(pc + 2u, 2) || !local(pc + 4u, 2))
            return dsp_fault(machine, JW_FAULT_ADDRESS, pc, op, 1);
        /* Low word first, whatever D_END says (p.60, p.110). */
        r[reg2] = word_at(d, pc + 2u) | word_at(d, pc + 4u) << 16;
        next = pc + 6u;
        break;
    case OP_LOADB:
    case OP_LOADW:
    case OP_LOAD:
    case OP_LOAD_14N:
    case OP_LOAD_15N:
    case OP_LOAD_14R:
    case OP_LOAD_15R:
    case OP_STOREB:
    case OP_STOREW:
    case OP_STORE:
    case OP_STORE_14N:
    case OP_STORE_15N:
    case OP_STORE_14R:
    case OP_STORE_15R: {
        /* reg2 is the loaded or stored register in every form. */
        access = 1;
        const int store = opcode == OP_STOREB || opcode == OP_STOREW || opcode == OP_STORE ||
            opcode == OP_STORE_14N || opcode == OP_STORE_15N ||
            opcode == OP_STORE_14R || opcode == OP_STORE_15R;
        const uint32_t width = opcode == OP_LOADB || opcode == OP_STOREB ? 1u
            : opcode == OP_LOADW || opcode == OP_STOREW ? 2u : 4u;
        address = data_address(r, opcode, reg1);
        const uint32_t aligned = address & ~3u;
        if (local(aligned, 4)) {
            /* Local RAM is 32 bits wide at every width (TRM pp.103, 107; the
             * GPU local-memory long-only rule on p.37 applies through p.98).
             * Neither manual defines the low two address bits, so ignoring
             * them is emulator policy, as the pinned reference does with
             * DSPReadLong(RM & ~3). */
            uint32_t *word = &d->ram[(aligned - JW_DSP_RAM_BASE) / 4u];
            if (store) *word = r[reg2];
            else r[reg2] = *word;
        } else if (!(address & (width - 1u)) &&
                   (store ? mem_extent(address, width) : mem_read_extent(machine, address, width))) {
            /* Main DRAM, and for a load the cartridge. No DRAM mirrors are
             * modeled. */
            if (store) mem_write(machine, address, width, r[reg2]);
            else r[reg2] = mem_read(machine, address, width);
        } else if (width != 4u) {
            /* The registers take long accesses only: emulator policy. */
            goto bad_address;
        } else if (!store) {
            if (address == JW_DSP_FLAGS_ADDRESS)
                /* The clear bit reads 0. */
                r[reg2] = d->flags | (d->imask ? DSP_IMASK : 0u) |
                    (d->enable ? DSP_ENABLE : 0u) | (d->regpage ? DSP_REGPAGE : 0u);
            else if (address == JW_DSP_DIVIDE_ADDRESS)
                r[reg2] = d->remain;
            else if (address == JW_DSP_MACHI_ADDRESS)
                /* The top 8 bits, sign-extended (p.111). */
                r[reg2] = d->acc_hi & 0x80u ? d->acc_hi | 0xffffff00u : d->acc_hi;
            else goto bad_address;
        } else if (address == JW_DSP_CTRL_ADDRESS && !r[reg2]) {
            /* The DSP stops itself. Stopping at once, dropping a pending jump
             * and clearing the program counter are emulator policy; on the
             * hardware the counter is corrupted (p.110). */
            d->go = d->pc = d->slot = d->target = d->last_ls = 0;
            return 1;
        } else if (address == JW_DSP_FLAGS_ADDRESS) {
            /* Refusing the other interrupt sources and DMAEN is emulator
             * policy. */
            if (r[reg2] & ~JW_DSP_FLAGS_MASK) goto bad_address;
            write_flags(d, r[reg2]);
        } else if (address == JW_DSP_MTXC_ADDRESS) {
            /* Refusing the values these registers do not define is emulator
             * policy. */
            if (r[reg2] & ~UINT32_C(0x1f)) goto bad_address;
            d->mtxc = r[reg2];
        } else if (address == JW_DSP_MTXA_ADDRESS) {
            /* A long in the low 4K of local RAM (p.141), as an offset or a full
             * address. */
            const uint32_t offset = r[reg2] >= JW_DSP_RAM_BASE ? r[reg2] - JW_DSP_RAM_BASE : r[reg2];
            if (offset & ~UINT32_C(0xffc)) goto bad_address;
            d->mtxa = offset;
        } else if (address == JW_DSP_MOD_ADDRESS) {
            d->mod = r[reg2];
        } else if (address == JW_DSP_DIVIDE_ADDRESS) {
            /* Bit 0 (p.61; the DSP page 111 prints bit 1). */
            if (r[reg2] > 1u) goto bad_address;
            d->divctrl = r[reg2];
        } else if ((address == JW_LTXD_ADDRESS || address == JW_RTXD_ADDRESS) &&
                   jw_devices_writable(machine, address, 4, r[reg2]))
            jw_devices_write(machine, &machine->state, address, 4, r[reg2]);
        else goto bad_address;
        break;
    }
    case OP_JR:
    case OP_JUMP: {
        if (!(JW_DSP_CONDITIONS >> reg2 & 1u)) goto unsupported;
        /* JR takes a signed word offset from the next instruction, JUMP the
         * address in a register. The instruction after either runs before the
         * branch takes effect (pp.39-40). */
        d->target = opcode == OP_JUMP ? r[reg1] : next + 2u * reg1 - (reg1 & 16u ? 64u : 0u);
        d->slot = condition_holds(reg2, d->flags) ? 2u : 1u;
        d->last_ls = 0;
        d->pc = next;
        return 1;
    }
    case OP_NOP:
        if (reg1 || reg2) goto unsupported;
        break;
    default:
        goto unsupported;
    }
    d->pc = d->slot == 2u ? d->target : next;
    /* A handler returns with its D_FLAGS store in a delay slot, so an access
     * there does not hold back an MMULT: emulator policy. */
    d->last_ls = d->slot ? 0u : access;
    d->slot = 0;
    return 1;
unsupported:
    return dsp_fault(machine, JW_FAULT_UNSUPPORTED_OPCODE, pc, op, 1);
bad_address:
    return dsp_fault(machine, JW_FAULT_ADDRESS, address, op, 1);
}

int jw_dsp_run(jw_machine *machine)
{
    for (unsigned n = 0; n < JW_DSP_INSTRUCTIONS_PER_STEP && machine->dsp.go; ++n)
        if (!dsp_step(machine)) return 0;
    return 1;
}
