#include "machine_internal.h"

/* JERRY DSP interpreter. Page numbers refer to the Atari Jaguar Technical
 * Reference Manual rev. 8. An instruction word is opcode<<10 | reg1<<5 | reg2
 * (p.100). Each instruction is checked before any DSP state changes, so a
 * faulting one changes nothing. */

/* BIG_INSTR in both halves of D_END (pp.109-110). */
#define JW_DSP_BIG_INSTR UINT32_C(0x00040004)
/* Where the sound (I2S) interrupt, source 1, enters (pp.38-39). */
#define JW_DSP_SOUND_VECTOR (JW_DSP_RAM_BASE + UINT32_C(0x10))

enum { DSP_Z = 1, DSP_C = 2, DSP_N = 4 };
/* The other D_FLAGS bits that are modeled (pp.108-109). */
enum { DSP_IMASK = 8, DSP_ENABLE = 32, DSP_CLEAR_LATCH = 0x400 };
enum {
    OP_ADD = 0, OP_ADDQ = 2, OP_SUBQ = 6, OP_BSET = 14, OP_BCLR = 15, OP_IMULTN = 18,
    OP_RESMAC = 19, OP_IMACN = 20, OP_MOVEQ = 35, OP_MOVEI = 38,
    OP_LOAD = 41, OP_STORE = 47, OP_JUMP = 52, OP_JR = 53, OP_NOP = 57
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

/* IMASK can only be cleared here, and only a set clear bit drops the latch. The
 * manual warns that a flags write takes effect late in the pipeline; applying
 * it at once is emulator policy. */
static void write_flags(jw_dsp *d, uint32_t value)
{
    d->flags = value & (DSP_Z | DSP_C | DSP_N);
    if (!(value & DSP_IMASK)) d->imask = 0;
    d->enable = value & DSP_ENABLE ? 1u : 0u;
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
    d->pc = JW_DSP_SOUND_VECTOR;
    return 1;
}

static int dsp_step(jw_machine *machine)
{
    jw_dsp *d = &machine->dsp;
    const uint32_t pc = d->pc;
    uint32_t op, opcode, reg1, reg2, next, result, address;

    if ((d->data_org & JW_DSP_BIG_INSTR) != JW_DSP_BIG_INSTR)
        return dsp_fault(machine, JW_FAULT_STATUS, JW_DSP_END_ADDRESS, 0, 0);
    /* Checked before entry, so that a bad value is never pushed. */
    if (!local(pc, 2)) return dsp_fault(machine, JW_FAULT_ADDRESS, pc, 0, 0);
    /* Taken between instructions, never before a pending delay slot or inside a
     * multiply-accumulate group. */
    if (d->latch && d->enable && !d->imask && !d->slot && !d->mac) return enter_interrupt(machine);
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
        result = d->r[reg2] + d->r[reg1];
        d->flags = result_flags(result, result < d->r[reg1]);
        d->r[reg2] = result;
        break;
    case OP_ADDQ:
    case OP_SUBQ: {
        /* The immediate is 1 to 32 (p.101). Reading an encoded 0 as 32 is
         * assumed; the manual does not state the encoding. */
        const uint32_t n = reg1 ? reg1 : 32u, value = d->r[reg2];
        result = opcode == OP_ADDQ ? value + n : value - n;
        d->flags = result_flags(result, opcode == OP_ADDQ ? result < value : n > value);
        d->r[reg2] = result;
        break;
    }
    case OP_BSET:
    case OP_BCLR: {
        /* The first field is the bit number. The manual leaves C undefined
         * after these; clearing it is emulator policy. */
        const uint32_t bit = UINT32_C(1) << reg1;
        result = opcode == OP_BSET ? d->r[reg2] | bit : d->r[reg2] & ~bit;
        d->flags = result_flags(result, 0);
        d->r[reg2] = result;
        break;
    }
    case OP_IMULTN:
        d->acc = product(d->r[reg1], d->r[reg2]);
        /* The manual leaves C undefined; clearing it is emulator policy. */
        d->flags = result_flags(d->acc, 0);
        d->mac = 1;
        break;
    case OP_IMACN:
        if (!d->mac) goto unsupported;
        d->acc += product(d->r[reg1], d->r[reg2]);
        break;
    case OP_RESMAC:
        if (!d->mac || reg1) goto unsupported;
        d->r[reg2] = d->acc;
        d->mac = 0;
        break;
    case OP_MOVEQ:
        d->r[reg2] = reg1;
        break;
    case OP_MOVEI:
        if (reg1) goto unsupported;
        if (!local(pc + 2u, 2) || !local(pc + 4u, 2))
            return dsp_fault(machine, JW_FAULT_ADDRESS, pc, op, 1);
        /* Low word first, whatever D_END says (p.60, p.110). */
        d->r[reg2] = word_at(d, pc + 2u) | word_at(d, pc + 4u) << 16;
        next = pc + 6u;
        break;
    case OP_LOAD:
        address = d->r[reg1];
        if (local(address, 4)) d->r[reg2] = d->ram[(address - JW_DSP_RAM_BASE) / 4u];
        else if (address == JW_DSP_FLAGS_ADDRESS) /* The clear bit reads 0. */
            d->r[reg2] = d->flags | (d->imask ? DSP_IMASK : 0u) | (d->enable ? DSP_ENABLE : 0u);
        else goto bad_address;
        break;
    case OP_STORE: /* reg1 holds the address, reg2 the data. */
        address = d->r[reg1];
        if (local(address, 4)) d->ram[(address - JW_DSP_RAM_BASE) / 4u] = d->r[reg2];
        else if (address == JW_DSP_CTRL_ADDRESS && !d->r[reg2]) {
            /* The DSP stops itself. Stopping at once, dropping a pending jump
             * and clearing the program counter are emulator policy; on the
             * hardware the counter is corrupted (p.110). */
            d->go = d->pc = d->slot = d->target = 0;
            return 1;
        } else if (address == JW_DSP_FLAGS_ADDRESS) {
            /* Refusing the other interrupt sources and REGPAGE is emulator
             * policy. */
            if (d->r[reg2] & ~JW_DSP_FLAGS_MASK) goto bad_address;
            write_flags(d, d->r[reg2]);
        } else if ((address == JW_LTXD_ADDRESS || address == JW_RTXD_ADDRESS) &&
                   jw_devices_writable(machine, address, 4, d->r[reg2]))
            jw_devices_write(machine, &machine->state, address, 4, d->r[reg2]);
        else goto bad_address;
        break;
    case OP_JR:
    case OP_JUMP: {
        if (!(JW_DSP_CONDITIONS >> reg2 & 1u)) goto unsupported;
        /* JR takes a signed word offset from the next instruction, JUMP the
         * address in a register. The instruction after either runs before the
         * branch takes effect (pp.39-40). */
        d->target = opcode == OP_JUMP ? d->r[reg1] : next + 2u * reg1 - (reg1 & 16u ? 64u : 0u);
        d->slot = condition_holds(reg2, d->flags) ? 2u : 1u;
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
