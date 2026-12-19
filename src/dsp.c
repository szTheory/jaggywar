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

/* The variant descriptor carries what differs between the DSP and the GPU: the
 * local-RAM window and its MMULT matrix window, the D_END status address, the
 * work-step quantum, the flag bit positions and the fault processor. The two
 * per-variant opcode tables below carry the instruction rules. The descriptor is
 * static const and never stored in an instance, so jw_risc stays all uint32_t. */
typedef struct jw_risc_variant {
    uint32_t fault_processor;
    uint32_t ram_base, ram_words;
    uint32_t matrix_words;
    uint32_t end_address;
    uint32_t instructions_per_step;
    uint32_t flags_result_mask;
    uint32_t flags_imask_bit, flags_regpage_bit;
    uint32_t flags_enable_bit, flags_latch_clear_bit;
    uint32_t flags_int_ena_first, flags_int_clr_first;
    uint32_t flags_accepted_mask;
    uint32_t condition_mask;
    uint64_t illegal_in_slot;
    uint32_t has_sound_interrupt;
    /* The variant's own register block: a store or load inside its 0x100 bytes
     * is a register access, and the other variant's block is not. */
    uint32_t register_base;
    uint32_t flags_address, ctrl_address, pc_address;
    uint32_t flags_store_mask;
    uint32_t requires_pc_write;
} jw_risc_variant;

/* MOVEI, IMULTN, MOVE PC, JR and JUMP may not run in a delay slot (p.40). */
#define JW_RISC_ILLEGAL_IN_SLOT (UINT64_C(1) << 18 | UINT64_C(1) << 38 | UINT64_C(1) << 51 | \
    UINT64_C(1) << 52 | UINT64_C(1) << 53 | UINT64_C(1) << 54)

/* The GPU subset's illegal delay-slot instructions: MOVEI, MOVE PC, JR and JUMP
 * (p.40). IMULTN and MMULT are outside the subset and fault through the table
 * before the slot rule can matter. */
#define JW_GPU_ILLEGAL_IN_SLOT (UINT64_C(1) << 38 | UINT64_C(1) << 51 | \
    UINT64_C(1) << 52 | UINT64_C(1) << 53)

static const jw_risc_variant jw_risc_dsp_variant = {
    JW_PROCESSOR_DSP, JW_DSP_RAM_BASE, JW_DSP_RAM_WORDS,
    /* The matrix operands stay in the low 4K of local RAM (p.141). */
    UINT32_C(1024),
    JW_DSP_END_ADDRESS, JW_DSP_INSTRUCTIONS_PER_STEP,
    0x7u, 3u, 14u, 5u, 10u,
    4u, 9u,
    JW_DSP_FLAGS_MASK,
    JW_DSP_CONDITIONS,
    JW_RISC_ILLEGAL_IN_SLOT,
    1u,
    JW_DSP_FLAGS_ADDRESS, JW_DSP_FLAGS_ADDRESS, JW_DSP_CTRL_ADDRESS, JW_DSP_PC_ADDRESS,
    JW_DSP_FLAGS_MASK, 0u
};

static const jw_risc_variant jw_risc_gpu_variant = {
    JW_PROCESSOR_GPU, JW_GPU_RAM_BASE, JW_GPU_RAM_WORDS,
    /* The GPU's whole local RAM is its low 4K. */
    UINT32_C(1024),
    JW_GPU_END_ADDRESS, JW_GPU_INSTRUCTIONS_PER_STEP,
    0x7u, 3u, 14u,
    /* The DSP-only enable and latch-clear bits are unused on the GPU; the
     * writer's GPU branch reads INT_ENA0-4 and INT_CLR0-4 instead. */
    0u, 0u,
    4u, 9u,
    /* The GPU layout names INT_ENA0-4 (4-8), INT_CLR0-4 (9-13) and DMAEN (15). */
    UINT32_C(0x7fff),
    JW_DSP_CONDITIONS,
    /* The GPU's illegal-in-slot set: MOVEI, MOVE PC, JR and JUMP (p.40). The
     * MAC and MMULT entries in the DSP's set are outside the GPU subset and
     * fault through the table first. */
    JW_GPU_ILLEGAL_IN_SLOT,
    0u,
    JW_GPU_REG_BASE, JW_GPU_FLAGS_ADDRESS, JW_GPU_CTRL_ADDRESS, JW_GPU_PC_ADDRESS,
    /* The GPU's G_FLAGS accepts Z/C/N, IMASK and REGPAGE. The INT_ENA, INT_CLR
     * and DMAEN bits fault: GPU interrupts are out of scope. */
    UINT32_C(0x400f), 1u
};

static const jw_risc_variant *risc_variant_for(uint32_t variant)
{
    return variant == JW_RISC_GPU ? &jw_risc_gpu_variant : &jw_risc_dsp_variant;
}

/* The declarative columns of the per-variant opcode table live in
 * machine_internal.h. Shared rows keep executing through the one switch below;
 * these name the rule each row carries so the table states the difference
 * instead of hiding it in code. */

typedef struct jw_risc_op {
    const char *name;
    uint32_t handler;
    uint32_t flags_rule;
    uint32_t reg1_rule;
    uint32_t immediate_rule;
} jw_risc_op;

/* One row per opcode number, generated into both variant tables from this
 * single list. The handler column is the subset statement: a shared row
 * executes through the one switch below, and any other id faults as that
 * variant before an operand is read. The GPU implements exactly 0, 1, 2, 3, 4,
 * 6, 7, 8, 9, 10, 11, 12, 13, 23, 24, 25, 29, 30, 31, 34, 35, 36, 37, 38, 39,
 * 41, 45, 47, 51, 52, 53 and 57; every other GPU row is unimplemented. The six collisions (32, 33, 42, 48, 62 and 63) name a
 * different instruction per variant and are unimplemented on the GPU. The
 * GPU-only rows carry their documented rules (JagDox table); shared rows carry
 * the rules of the existing switch. */
#define JW_RISC_OPCODES(X) \
    X(0, "ADD", JW_RISC_HANDLER_SHARED, "ADD", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(1, "ADDC", JW_RISC_HANDLER_SHARED, "ADDC", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(2, "ADDQ", JW_RISC_HANDLER_SHARED, "ADDQ", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_QUICK_1_32, IMM_QUICK_1_32) \
    X(3, "ADDQT", JW_RISC_HANDLER_SHARED, "ADDQT", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_QUICK_1_32, IMM_QUICK_1_32) \
    X(4, "SUB", JW_RISC_HANDLER_SHARED, "SUB", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(5, "SUBC", JW_RISC_HANDLER_SHARED, "SUBC", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(6, "SUBQ", JW_RISC_HANDLER_SHARED, "SUBQ", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_QUICK_1_32, IMM_QUICK_1_32) \
    X(7, "SUBQT", JW_RISC_HANDLER_SHARED, "SUBQT", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_QUICK_1_32, IMM_QUICK_1_32) \
    X(8, "NEG", JW_RISC_HANDLER_SHARED, "NEG", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_ZERO, IMM_NONE) \
    X(9, "AND", JW_RISC_HANDLER_SHARED, "AND", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(10, "OR", JW_RISC_HANDLER_SHARED, "OR", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(11, "XOR", JW_RISC_HANDLER_SHARED, "XOR", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(12, "NOT", JW_RISC_HANDLER_SHARED, "NOT", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_ZERO, IMM_NONE) \
    X(13, "BTST", JW_RISC_HANDLER_SHARED, "BTST", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(14, "BSET", JW_RISC_HANDLER_SHARED, "BSET", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(15, "BCLR", JW_RISC_HANDLER_SHARED, "BCLR", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(16, "MULT", JW_RISC_HANDLER_SHARED, "MULT", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(17, "IMULT", JW_RISC_HANDLER_SHARED, "IMULT", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(18, "IMULTN", JW_RISC_HANDLER_SHARED, "IMULTN", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(19, "RESMAC", JW_RISC_HANDLER_SHARED, "RESMAC", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_ZERO, IMM_NONE) \
    X(20, "IMACN", JW_RISC_HANDLER_SHARED, "IMACN", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(21, "DIV", JW_RISC_HANDLER_SHARED, "DIV", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(22, "ABS", JW_RISC_HANDLER_SHARED, "ABS", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_RESULT, R1_ZERO, IMM_NONE) \
    X(23, "SH", JW_RISC_HANDLER_SHARED, "SH", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(24, "SHLQ", JW_RISC_HANDLER_SHARED, "SHLQ", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_QUICK_1_32, IMM_QUICK_1_32) \
    X(25, "SHRQ", JW_RISC_HANDLER_SHARED, "SHRQ", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_QUICK_1_32, IMM_QUICK_1_32) \
    X(26, "SHA", JW_RISC_HANDLER_SHARED, "SHA", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(27, "SHARQ", JW_RISC_HANDLER_SHARED, "SHARQ", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_RESULT, R1_QUICK_1_32, IMM_QUICK_1_32) \
    X(28, "ROR", JW_RISC_HANDLER_SHARED, "ROR", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(29, "RORQ", JW_RISC_HANDLER_SHARED, "RORQ", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_QUICK_1_32, IMM_QUICK_1_32) \
    X(30, "CMP", JW_RISC_HANDLER_SHARED, "CMP", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(31, "CMPQ", JW_RISC_HANDLER_SHARED, "CMPQ", JW_RISC_HANDLER_SHARED, FLAG_RESULT, R1_SIGNED_5, IMM_SIGNED_5) \
    X(32, "SUBQMOD", JW_RISC_HANDLER_SHARED, "SAT8", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_Z_ONLY, R1_ZERO, IMM_NONE) \
    X(33, "SAT16S", JW_RISC_HANDLER_SHARED, "SAT16", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_Z_ONLY, R1_ZERO, IMM_NONE) \
    X(34, "MOVE", JW_RISC_HANDLER_SHARED, "MOVE", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(35, "MOVEQ", JW_RISC_HANDLER_SHARED, "MOVEQ", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_OFFSET, IMM_NONE) \
    X(36, "MOVETA", JW_RISC_HANDLER_SHARED, "MOVETA", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(37, "MOVEFA", JW_RISC_HANDLER_SHARED, "MOVEFA", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(38, "MOVEI", JW_RISC_HANDLER_SHARED, "MOVEI", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_ZERO, IMM_TWO_WORDS_LOW_FIRST) \
    X(39, "LOADB", JW_RISC_HANDLER_SHARED, "LOADB", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(40, "LOADW", JW_RISC_HANDLER_SHARED, "LOADW", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(41, "LOAD", JW_RISC_HANDLER_SHARED, "LOAD", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(42, "SAT32S", JW_RISC_HANDLER_SHARED, "LOADP", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_POINTER, IMM_NONE) \
    X(43, "LOAD (R14+n)", JW_RISC_HANDLER_SHARED, "LOAD (R14+n)", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_OFFSET, IMM_NONE) \
    X(44, "LOAD (R15+n)", JW_RISC_HANDLER_SHARED, "LOAD (R15+n)", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_OFFSET, IMM_NONE) \
    X(45, "STOREB", JW_RISC_HANDLER_SHARED, "STOREB", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(46, "STOREW", JW_RISC_HANDLER_SHARED, "STOREW", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(47, "STORE", JW_RISC_HANDLER_SHARED, "STORE", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(48, "MIRROR", JW_RISC_HANDLER_SHARED, "STOREP", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_POINTER, IMM_NONE) \
    X(49, "STORE (R14+n)", JW_RISC_HANDLER_SHARED, "STORE (R14+n)", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_OFFSET, IMM_NONE) \
    X(50, "STORE (R15+n)", JW_RISC_HANDLER_SHARED, "STORE (R15+n)", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_OFFSET, IMM_NONE) \
    X(51, "MOVE PC", JW_RISC_HANDLER_SHARED, "MOVE PC", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_ZERO, IMM_NONE) \
    X(52, "JUMP", JW_RISC_HANDLER_SHARED, "JUMP", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(53, "JR", JW_RISC_HANDLER_SHARED, "JR", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_SIGNED_5, IMM_SIGNED_5) \
    X(54, "MMULT", JW_RISC_HANDLER_SHARED, "MMULT", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(55, "MTOI", JW_RISC_HANDLER_SHARED, "MTOI", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(56, "NORMI", JW_RISC_HANDLER_SHARED, "NORMI", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_RESULT, R1_SOURCE, IMM_NONE) \
    X(57, "NOP", JW_RISC_HANDLER_SHARED, "NOP", JW_RISC_HANDLER_SHARED, FLAG_UNCHANGED, R1_ZERO, IMM_NONE) \
    X(58, "LOAD (R14+Rs)", JW_RISC_HANDLER_SHARED, "LOAD (R14+Rs)", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(59, "LOAD (R15+Rs)", JW_RISC_HANDLER_SHARED, "LOAD (R15+Rs)", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(60, "STORE (R14+Rs)", JW_RISC_HANDLER_SHARED, "STORE (R14+Rs)", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(61, "STORE (R15+Rs)", JW_RISC_HANDLER_SHARED, "STORE (R15+Rs)", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_SOURCE, IMM_NONE) \
    X(62, "none", JW_RISC_HANDLER_SHARED, "SAT24", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_Z_ONLY, R1_ZERO, IMM_NONE) \
    X(63, "ADDQMOD", JW_RISC_HANDLER_SHARED, "PACK/UNPACK", JW_RISC_HANDLER_UNIMPLEMENTED, FLAG_UNCHANGED, R1_SUBOP_0_1, IMM_NONE)

static const jw_risc_op dsp_ops[64] = {
#define JW_RISC_DSP_ROW(opcode, dsp_name, dsp_handler, gpu_name, gpu_handler, flag_rule, reg1_rule, imm_rule) \
    [opcode] = { dsp_name, dsp_handler, flag_rule, reg1_rule, imm_rule },
    JW_RISC_OPCODES(JW_RISC_DSP_ROW)
#undef JW_RISC_DSP_ROW
};

static const jw_risc_op gpu_ops[64] = {
#define JW_RISC_GPU_ROW(opcode, dsp_name, dsp_handler, gpu_name, gpu_handler, flag_rule, reg1_rule, imm_rule) \
    [opcode] = { gpu_name, gpu_handler, flag_rule, reg1_rule, imm_rule },
    JW_RISC_OPCODES(JW_RISC_GPU_ROW)
#undef JW_RISC_GPU_ROW
};

/* The one variant lookup of the step. No instruction case body consults the
 * variant; only this and the row dispatch do. */
static const jw_risc_op *risc_op_for(uint32_t variant, uint32_t opcode)
{
    return variant == JW_RISC_GPU ? &gpu_ops[opcode] : &dsp_ops[opcode];
}

const char *jw_risc_op_name(uint32_t variant, uint32_t opcode)
{
    return risc_op_for(variant, opcode)->name;
}

uint32_t jw_risc_op_handler(uint32_t variant, uint32_t opcode)
{
    return risc_op_for(variant, opcode)->handler;
}

/* The declarative rule a row carries. The emulator does not branch on these
 * yet; the seam test reads them so the table cannot drift silently. */
uint32_t jw_risc_op_rule(uint32_t variant, uint32_t opcode, uint32_t column)
{
    const jw_risc_op *row = risc_op_for(variant, opcode);
    switch (column) {
    case JW_RISC_RULE_REG1: return row->reg1_rule;
    case JW_RISC_RULE_IMMEDIATE: return row->immediate_rule;
    default: return row->flags_rule;
    }
}

static int risc_fault(jw_machine *machine, const jw_risc_variant *v, const jw_risc *p,
                      jw_fault kind, uint32_t address, uint32_t opcode, int opcode_valid)
{
    jw_state *s = &machine->state;
    s->fault = kind;
    s->fault_processor = v->fault_processor;
    s->fault_pc = p->pc;
    s->fault_address = address;
    s->fault_opcode = opcode;
    s->fault_opcode_valid = (uint32_t)opcode_valid;
    return 0;
}

/* The variant's own row. A handler that is not shared faults as that variant
 * before any operand check, so reg1 never changes the fault. Only the fault
 * record changes: the fault helper commits nothing else. */
static int risc_variant_op(jw_machine *machine, jw_risc *p, const jw_risc_op *row,
                           uint32_t pc, uint32_t op)
{
    switch (row->handler) {
    case JW_RISC_HANDLER_UNIMPLEMENTED:
    default:
        return risc_fault(machine, risc_variant_for(p->variant), p,
                          JW_FAULT_UNSUPPORTED_OPCODE, pc, op, 1);
    }
}

/* Whether `address` starts `bytes` bytes of local RAM, `bytes` being a power of
 * two and the required alignment. The subtraction wraps below the base. */
static int local(const jw_risc_variant *v, uint32_t address, uint32_t bytes)
{
    return !(address & (bytes - 1u)) && address - v->ram_base <= 4u * v->ram_words - bytes;
}

/* With BIG_INSTR the word at the lower address is the high half (p.60). */
static uint32_t word_at(const jw_risc *p, uint32_t address)
{
    const jw_risc_variant *v = risc_variant_for(p->variant);
    const uint32_t offset = address - v->ram_base;
    return (p->ram[offset / 4u] >> (offset & 2u ? 0 : 16)) & 0xffffu;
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
static uint64_t accumulator(const jw_risc *p)
{
    return (uint64_t)p->acc_hi << 32 | p->acc;
}

static void set_accumulator(jw_risc *p, uint64_t value)
{
    p->acc = (uint32_t)value;
    p->acc_hi = (uint32_t)(value >> 32) & 0xffu;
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

/* The variant-aware flags writer. One acceptance policy for both variants: a
 * value with any bit outside the variant's accepted mask changes no field, so
 * the GPU's DMAEN (bit 15) is refused by its 0x7fff mask while the DSP keeps
 * its own refusal in the store path. Inside the mask the bits named by the
 * variant's layout apply: Z/C/N, IMASK and REGPAGE on both; DSP bit 5 is the
 * sound enable and bit 10 its latch clear, while GPU bits 4-8 are INT_ENA0-4
 * and bits 9-13 INT_CLR0-4. IMASK can only be cleared here, and only a set
 * clear bit drops a latch. The manual warns that a flags write takes effect
 * late in the pipeline; applying it at once is emulator policy. */
void jw_risc_write_flags(jw_risc *p, uint32_t value)
{
    const jw_risc_variant *v = risc_variant_for(p->variant);
    if (value & ~v->flags_accepted_mask) return;
    p->flags = value & v->flags_result_mask;
    if (!(value & (UINT32_C(1) << v->flags_imask_bit))) p->imask = 0;
    p->regpage = value & (UINT32_C(1) << v->flags_regpage_bit) ? 1u : 0u;
    if (p->variant == JW_RISC_GPU) {
        for (unsigned i = 0; i < 5u; ++i) {
            p->int_ena[i] = value & (UINT32_C(1) << (v->flags_int_ena_first + i)) ? 1u : 0u;
            if (value & (UINT32_C(1) << (v->flags_int_clr_first + i))) p->int_latch[i] = 0;
        }
    } else {
        p->enable = value & (UINT32_C(1) << v->flags_enable_bit) ? 1u : 0u;
        if (value & (UINT32_C(1) << v->flags_latch_clear_bit)) p->latch = 0;
    }
}

/* Interrupt entry (pp.38-39): push the last executed address, set IMASK and
 * jump to the vector. pc - 2 is that address in sequence and after MOVEI. After
 * a taken jump it is the target minus 2, which is emulator policy, chosen so
 * that the handler's add of 2 returns to the target. The manuals say the
 * interrupt corrupts R30, so no handler may rely on it; leaving it unchanged is
 * emulator policy. */
static int enter_interrupt(jw_machine *machine, const jw_risc_variant *v, jw_risc *p)
{
    const uint32_t stack = p->r[31] - 4u;
    if (!local(v, stack, 4)) return risc_fault(machine, v, p, JW_FAULT_ADDRESS, stack, 0, 0);
    p->ram[(stack - v->ram_base) / 4u] = p->pc - 2u;
    p->r[31] = stack;
    p->imask = 1;
    /* A program cannot place its instructions around an interrupt, so entry
     * forgets the load or store before it: emulator policy. */
    p->last_ls = 0;
    p->pc = JW_DSP_SOUND_VECTOR;
    return 1;
}

int jw_risc_step(jw_machine *machine, jw_risc *p)
{
    const jw_risc_variant *v = risc_variant_for(p->variant);
    const uint32_t pc = p->pc;
    uint32_t op, opcode, reg1, reg2, next, result, address;
    uint32_t *r, *alt;
    int carry;
    uint32_t access = 0;

    if ((p->data_org & JW_DSP_BIG_INSTR) != JW_DSP_BIG_INSTR)
        return risc_fault(machine, v, p, JW_FAULT_STATUS, v->end_address, 0, 0);
    /* Checked before entry, so that a bad value is never pushed. */
    if (!local(v, pc, 2)) return risc_fault(machine, v, p, JW_FAULT_ADDRESS, pc, 0, 0);
    /* Taken between instructions, never before a pending delay slot or inside a
     * multiply-accumulate group. The sound interrupt is the DSP's; the GPU's
     * interrupt route is Phase 42. */
    if (v->has_sound_interrupt && p->latch && p->enable && !p->imask && !p->slot && !p->mac)
        return enter_interrupt(machine, v, p);
    /* IMASK forces bank 0; otherwise REGPAGE chooses (pp.42-43). Interrupt
     * entry above always uses bank 0. A change takes effect with the next
     * instruction; modeling no pipeline delay is emulator policy. */
    r = p->imask || !p->regpage ? p->r : p->bank1;
    alt = r == p->r ? p->bank1 : p->r;
    op = word_at(p, pc);
    opcode = op >> 10; reg1 = (op >> 5) & 31u; reg2 = op & 31u;
    next = pc + 2u;
    /* One row per step from the per-variant table. A row that is not shared is
     * the variant's own instruction and faults as that variant. No instruction
     * case body below consults the variant. */
    {
        const jw_risc_op *row = risc_op_for(p->variant, opcode);
        if (row->handler != JW_RISC_HANDLER_SHARED)
            return risc_variant_op(machine, p, row, pc, op);
    }
    /* The manual forbids a jump after a jump, MOVEI after a jump, MOVE PC in a
     * delay slot and the multiply-accumulate group in one (pp.39-40). Refusing
     * all of them after a jump that was not taken too is emulator policy. The
     * set is the variant descriptor's, not the DSP's. */
    if (p->slot && ((UINT64_C(1) << opcode) & v->illegal_in_slot)) goto unsupported;

    /* IMULTN and IMACN are atomic with the next instruction. The Technical
     * Reference Manual allows IMACN or RESMAC there (p.40), the amended
     * Software Reference V10 (p.48) only IMACN after IMULTN; following the
     * former is emulator policy, and so is faulting on any other sequence. */
    if (p->mac && opcode != OP_IMACN && opcode != OP_RESMAC) goto unsupported;

    switch (opcode) {
    case OP_ADD:
    case OP_ADDC: {
        const uint64_t sum = (uint64_t)r[reg2] + r[reg1] +
            (opcode == OP_ADDC && p->flags & DSP_C ? 1u : 0u);
        result = (uint32_t)sum;
        p->flags = result_flags(result, sum >> 32 != 0);
        r[reg2] = result;
        break;
    }
    case OP_SUB:
    case OP_SUBC:
    case OP_CMP: {
        /* SUBC's borrow is taken wider than 32 bits, so that FFFFFFFF with a
         * carry in still borrows (p.108). */
        const uint32_t borrow = opcode == OP_SUBC && p->flags & DSP_C ? 1u : 0u;
        result = r[reg2] - r[reg1] - borrow;
        p->flags = result_flags(result, (uint64_t)r[reg2] < (uint64_t)r[reg1] + borrow);
        if (opcode != OP_CMP) r[reg2] = result;
        break;
    }
    case OP_CMPQ: {
        /* The field is -16 to 15 (p.102). */
        const uint32_t n = (reg1 ^ 16u) - 16u;
        p->flags = result_flags(r[reg2] - n, n > r[reg2]);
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
            p->flags = result_flags(result, add ? result < value : n > value);
        r[reg2] = result;
        break;
    }
    case OP_NEG:
        if (reg1) goto unsupported;
        result = 0u - r[reg2];
        p->flags = result_flags(result, r[reg2] != 0);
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
        p->flags = result_flags(result, both >> 31 != 0);
        r[reg2] = result;
        break;
    }
    case OP_NOT:
        if (reg1) goto unsupported;
        /* C unless the operand was 0 (V10 p.98; TRM leaves it undefined). */
        result = ~r[reg2];
        p->flags = result_flags(result, r[reg2] != 0);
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
            p->flags = (value & bit ? 0u : DSP_Z) |
                ((value & bit) >> 31 ? DSP_N | DSP_C : 0u);
            break;
        }
        result = opcode == OP_BSET ? value | bit : value & ~bit;
        p->flags = result_flags(result, (opcode == OP_BSET ? value & bit : value) >> 31 != 0);
        r[reg2] = result;
        break;
    }
    case OP_ABS: {
        /* 80000000 stays, with N and C set (p.44). */
        const uint32_t negative = r[reg2] >> 31;
        if (reg1) goto unsupported;
        result = negative ? 0u - r[reg2] : r[reg2];
        p->flags = result_flags(result, (int)negative);
        r[reg2] = result;
        break;
    }
    case OP_SH:
    case OP_SHA:
        result = shifted(r[reg2], r[reg1], opcode == OP_SHA, &carry);
        p->flags = result_flags(result, carry);
        r[reg2] = result;
        break;
    case OP_SHLQ:
    case OP_SHRQ:
    case OP_SHARQ: {
        /* SHLQ encodes 32 minus the count (p.107). For the right shifts,
         * reading a field of 0 as 32 is emulator policy. */
        const uint32_t n = opcode == OP_SHLQ ? 0u - (32u - reg1) : reg1 ? reg1 : 32u;
        result = shifted(r[reg2], n, opcode == OP_SHARQ, &carry);
        p->flags = result_flags(result, carry);
        r[reg2] = result;
        break;
    }
    case OP_ROR:
    case OP_RORQ: {
        /* The count is the low 5 bits of the register, or 1 to 32 (p.106).
         * Reading a field of 0 as 32 is emulator policy. */
        const uint32_t n = (opcode == OP_ROR ? r[reg1] : reg1) & 31u, value = r[reg2];
        result = n ? value >> n | value << (32u - n) : value;
        p->flags = result_flags(result, value >> 31 != 0);
        r[reg2] = result;
        break;
    }
    case OP_MIRROR:
        if (reg1) goto unsupported;
        result = 0;
        for (unsigned bit = 0; bit < 32u; ++bit) result |= (r[reg2] >> bit & 1u) << (31u - bit);
        /* Neither manual defines C; clearing it is emulator policy. */
        p->flags = result_flags(result, 0);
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
        if (reg1 || p->slot) goto unsupported;
        r[reg2] = pc;
        break;
    case OP_MTOI: {
        /* Mantissa and sign of an IEEE single (p.104). Including the implicit
         * bit and negating are emulator policy. C follows the amended Software
         * Reference V10 (p.97). */
        const uint32_t magnitude = (r[reg1] & 0x7fffffu) | 0x800000u;
        result = r[reg1] >> 31 ? 0u - magnitude : magnitude;
        p->flags = result_flags(result, result >> 31 != 0);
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
        p->flags = result_flags(result, value < 0x10u);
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
        result = (value & p->mod) | (sum & ~p->mod);
        p->flags = result_flags(result, add ? sum < value : n > value);
        r[reg2] = result;
        break;
    }
    case OP_MULT:
        /* Unsigned 16 by 16. TRM leaves C undefined; the amended Software
         * Reference V10 (p.97) sets it when the result is not 0. The
         * accumulator is left alone by MULT and IMULT: emulator policy. */
        result = (r[reg1] & 0xffffu) * (r[reg2] & 0xffffu);
        p->flags = result_flags(result, result != 0);
        r[reg2] = result;
        break;
    case OP_IMULT:
        /* C is bit 31 of the old destination (V10 p.93). */
        result = product(r[reg1], r[reg2]);
        p->flags = result_flags(result, r[reg2] >> 31 != 0);
        r[reg2] = result;
        break;
    case OP_IMULTN:
        result = product(r[reg1], r[reg2]);
        set_accumulator(p, sign_extended(result));
        p->flags = result_flags(result, r[reg2] >> 31 != 0);
        p->mac = 1;
        break;
    case OP_IMACN:
        if (!p->mac) goto unsupported;
        set_accumulator(p, accumulator(p) + sign_extended(product(r[reg1], r[reg2])));
        break;
    case OP_RESMAC:
        if (!p->mac || reg1) goto unsupported;
        r[reg2] = p->acc;
        p->mac = 0;
        break;
    case OP_SAT16S:
        /* -32768 to 32767, N cleared (p.106). Clearing C, which the manual
         * leaves undefined, is emulator policy here and in SAT32S. */
        if (reg1) goto unsupported;
        result = r[reg2];
        if (result + 0x8000u > 0xffffu) result = result >> 31 ? 0xffff8000u : 0x7fffu;
        p->flags = result ? 0u : DSP_Z;
        r[reg2] = result;
        break;
    case OP_SAT32S: {
        /* The accumulator's top 8 bits above the register, clamped to signed
         * 32 bits; the accumulator stays (pp.99, 106). */
        if (reg1) goto unsupported;
        const uint32_t sign = r[reg2] >> 31 ? 0xffu : 0u;
        result = r[reg2];
        if (p->acc_hi != sign) result = p->acc_hi & 0x80u ? 0x80000000u : 0x7fffffffu;
        p->flags = result_flags(result, 0);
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
        const uint32_t width = p->mtxc & 15u, stride = p->mtxc & 16u ? width : 1u;
        const uint32_t first = p->mtxa / 4u;
        uint32_t term = 0;
        uint64_t sum = 0;
        if (p->slot || p->last_ls || width < 3u || reg1 + (width - 1u) / 2u > 31u)
            goto unsupported;
        /* The matrix stays in the low 4K (p.141). Bound the element index, not
         * the formed address: a large D_MTXA can wrap the address back inside
         * the window, and the second loop would then index local RAM out of
         * bounds. The address is formed only for the fault record. */
        for (uint32_t k = 0; k < width; ++k) {
            const uint32_t element = first + k * stride;
            if (element >= v->matrix_words) {
                address = v->ram_base + 4u * element;
                goto bad_address;
            }
        }
        for (uint32_t k = 0; k < width; ++k) {
            term = product(p->bank1[reg1 + k / 2u] >> (k & 1u ? 16 : 0),
                           p->ram[first + k * stride]);
            sum += sign_extended(term);
        }
        set_accumulator(p, sum);
        result = (uint32_t)sum;
        /* The low half wrapped below the last term if that addition carried. */
        p->flags = result_flags(result, result < term);
        r[reg2] = result;
        break;
    }
    case OP_DIV: {
        /* Unsigned, 32 by 32 or with D_DIVCTRL bit 0 in 16.16, flags unchanged
         * (pp.42, 61, 102). Finishing at once, keeping the true remainder and
         * refusing a quotient over 32 bits are emulator policy. */
        const uint32_t divisor = r[reg1];
        if (!divisor) return risc_fault(machine, v, p, JW_FAULT_DIVIDE_BY_ZERO, pc, op, 1);
        const uint64_t dividend = (uint64_t)r[reg2] << (p->divctrl ? 16 : 0);
        const uint64_t quotient = dividend / divisor;
        if (quotient >> 32) goto unsupported;
        p->remain = (uint32_t)(dividend % divisor);
        r[reg2] = (uint32_t)quotient;
        break;
    }
    case OP_MOVEQ:
        r[reg2] = reg1;
        break;
    case OP_MOVEI:
        if (reg1) goto unsupported;
        if (!local(v, pc + 2u, 2) || !local(v, pc + 4u, 2))
            return risc_fault(machine, v, p, JW_FAULT_ADDRESS, pc, op, 1);
        /* Low word first, whatever D_END says (p.60, p.110). */
        r[reg2] = word_at(p, pc + 2u) | word_at(p, pc + 4u) << 16;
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
        if (local(v, aligned, 4)) {
            /* Local RAM is 32 bits wide at every width (TRM pp.103, 107; the
             * GPU local-memory long-only rule on p.37 applies through p.98).
             * Neither manual defines the low two address bits, so ignoring
             * them is emulator policy, as the pinned reference does with
             * DSPReadLong(RM & ~3). */
            uint32_t *word = &p->ram[(aligned - v->ram_base) / 4u];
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
            if (address - v->register_base < 0x100u && address == v->flags_address)
                /* The clear bit reads 0. */
                r[reg2] = p->flags | (p->imask ? DSP_IMASK : 0u) |
                    (p->enable ? DSP_ENABLE : 0u) | (p->regpage ? DSP_REGPAGE : 0u);
            else if (address - v->register_base < 0x100u && address == JW_DSP_DIVIDE_ADDRESS)
                r[reg2] = p->remain;
            else if (address - v->register_base < 0x100u && address == JW_DSP_MACHI_ADDRESS)
                /* The top 8 bits, sign-extended (p.111). */
                r[reg2] = p->acc_hi & 0x80u ? p->acc_hi | 0xffffff00u : p->acc_hi;
            else goto bad_address;
        } else if (address == v->ctrl_address && !r[reg2]) {
            /* The GPU clears GPUGO by this store. The 68000's measured zero
             * write while running is accepted by the device path and clears the
             * same execution state. Stopping at once, dropping a pending jump
             * and clearing the program counter are emulator policy; on the
             * hardware the counter is corrupted (p.110). A stop also clears
             * the fresh-G_PC flag, so a later start needs a new G_PC. */
            p->go = p->pc = p->slot = p->target = p->last_ls = 0;
            p->pc_set = 0;
            return 1;
        } else if (address - v->register_base < 0x100u && address == v->flags_address) {
            /* Refusing the other interrupt sources and DMAEN is emulator
             * policy. */
            if (r[reg2] & ~v->flags_store_mask) goto bad_address;
            jw_risc_write_flags(p, r[reg2]);
        } else if (address - v->register_base < 0x100u && address == JW_DSP_MTXC_ADDRESS) {
            /* Refusing the values these registers do not define is emulator
             * policy. */
            if (r[reg2] & ~UINT32_C(0x1f)) goto bad_address;
            p->mtxc = r[reg2];
        } else if (address - v->register_base < 0x100u && address == JW_DSP_MTXA_ADDRESS) {
            /* A long in the low 4K of local RAM (p.141), as an offset or a full
             * address. */
            const uint32_t offset = r[reg2] >= JW_DSP_RAM_BASE ? r[reg2] - JW_DSP_RAM_BASE : r[reg2];
            if (offset & ~UINT32_C(0xffc)) goto bad_address;
            p->mtxa = offset;
        } else if (address - v->register_base < 0x100u && address == JW_DSP_MOD_ADDRESS) {
            p->mod = r[reg2];
        } else if (address - v->register_base < 0x100u && address == JW_DSP_DIVIDE_ADDRESS) {
            /* Bit 0 (p.61; the DSP page 111 prints bit 1). */
            if (r[reg2] > 1u) goto bad_address;
            p->divctrl = r[reg2];
        } else if (address - v->register_base < 0x100u &&
                   (address == JW_LTXD_ADDRESS || address == JW_RTXD_ADDRESS) &&
                   jw_devices_writable(machine, address, 4, r[reg2]))
            jw_devices_write(machine, &machine->state, address, 4, r[reg2]);
        else goto bad_address;
        break;
    }
    case OP_JR:
    case OP_JUMP: {
        if (!(v->condition_mask >> reg2 & 1u)) goto unsupported;
        /* JR takes a signed word offset from the next instruction, JUMP the
         * address in a register. The instruction after either runs before the
         * branch takes effect (pp.39-40). */
        p->target = opcode == OP_JUMP ? r[reg1] : next + 2u * reg1 - (reg1 & 16u ? 64u : 0u);
        p->slot = condition_holds(reg2, p->flags) ? 2u : 1u;
        p->last_ls = 0;
        p->pc = next;
        return 1;
    }
    case OP_NOP:
        if (reg1 || reg2) goto unsupported;
        break;
    default:
        goto unsupported;
    }
    p->pc = p->slot == 2u ? p->target : next;
    /* A handler returns with its D_FLAGS store in a delay slot, so an access
     * there does not hold back an MMULT: emulator policy. */
    p->last_ls = p->slot ? 0u : access;
    p->slot = 0;
    return 1;
unsupported:
    return risc_fault(machine, v, p, JW_FAULT_UNSUPPORTED_OPCODE, pc, op, 1);
bad_address:
    return risc_fault(machine, v, p, JW_FAULT_ADDRESS, address, op, 1);
}

int jw_risc_run(jw_machine *machine, jw_risc *p)
{
    const jw_risc_variant *v = risc_variant_for(p->variant);
    /* A GPU start needs a fresh G_PC; the DSP has no such condition. Gate on
     * GO so the fault stays attached to a start: a stopped instance runs
     * nothing and faults nothing. The check is here, not in the step, so
     * jw_risc_step stays a single instruction for the seam tests. */
    if (p->go && v->requires_pc_write && !p->pc_set)
        return risc_fault(machine, v, p, JW_FAULT_STATUS, v->pc_address, 0, 0);
    for (unsigned n = 0; n < v->instructions_per_step && p->go; ++n)
        if (!jw_risc_step(machine, p)) return 0;
    return 1;
}
