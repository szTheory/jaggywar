/* Opcode classification and decoder agreement test.
 *
 * Class mode checks the manual-derived table of tests/opcode_classes.c against
 * hand-authored words and the five-class counts. Agreement mode runs one
 * instruction step for each of the 65,536 words on profiles 1, 2 and 3 over real
 * RAM and requires:
 *   - every word the decoder accepts is legal or privileged in the table;
 *   - every word that faults as unsupported leaves the machine unchanged apart
 *     from the fault record (illegal, line-A and line-F words always do);
 *   - two subset checks, not set equality: every word profiles 2 or 3 accept is
 *     matched by an evidence row, and every evidence row matches an accepted
 *     word;
 *   - profile 1 accepts exactly the words of the legacy rows.
 * "Unimplemented" is derived: legal or privileged words that profiles 2 and 3 do
 * not accept.
 *
 * usage: jw-test-opcode-classes [--flip-class | --drop-evidence | --misclassify |
 *                                --grow-profile1 | --statement summary|forms]
 * The flags other than --statement are negative controls and must exit 1. */
#include "opcode_classes.h"
#include "cpu_rows.h"
#include "cpu_pairs.h"
#include "cpu_breadth.h"
#include <time.h>

typedef struct { uint16_t word; jw_opcode_class expected; const char *cite; } spot;
#define L JW_CLASS_LEGAL
#define P JW_CLASS_PRIVILEGED
#define X JW_CLASS_ILLEGAL
#define LA JW_CLASS_LINE_A
#define LF JW_CLASS_LINE_F

/* Authored from the manual pages named in each row (PRM = M68000PRM), not by
 * running the rules. */
static const spot spots[] = {
    {0x4e71, L, "NOP, PRM 4-147"},
    {0x4afc, X, "ILLEGAL traps as an illegal word, PRM 4-107"},
    {0x4e72, P, "STOP, PRM 6-85"},
    {0x4e73, P, "RTE, PRM 6-84"},
    {0x4e70, P, "RESET, PRM 6-83"},
    {0x4e60, P, "MOVE An,USP, PRM 6-21"},
    {0x4e68, P, "MOVE USP,An, PRM 6-21"},
    {0x4e6f, P, "MOVE USP,A7, PRM 6-21"},
    {0x007c, P, "ORI to SR, PRM 6-27"},
    {0x027c, P, "ANDI to SR, PRM 6-2"},
    {0x0a7c, P, "EORI to SR, PRM 6-10"},
    {0x003c, L, "ORI to CCR, PRM 4-153"},
    {0x023c, L, "ANDI to CCR, PRM 4-20"},
    {0x0a3c, L, "EORI to CCR, PRM 4-104"},
    {0x46c0, P, "MOVE D0,SR, PRM 6-19"},
    {0x46fc, P, "MOVE #imm,SR, data modes include immediate, PRM 6-19"},
    {0x46c8, X, "MOVE A0,SR, address register is not a data mode, PRM 6-19"},
    {0x40c0, L, "MOVE SR,D0 is not privileged on the MC68000, PRM 4-125"},
    {0x40c8, X, "MOVE SR,A0, destination must be data alterable, PRM 4-125"},
    {0x42c0, X, "MOVE CCR,D0 exists only on MC68010 and later, PRM 4-122"},
    {0x44c0, L, "MOVE D0,CCR, PRM 4-123"},
    {0x44fc, L, "MOVE #imm,CCR, PRM 4-123"},
    {0x4e7a, X, "MOVEC, MC68010 and later, PRM 6-22"},
    {0x4e7b, X, "MOVEC, MC68010 and later, PRM 6-22"},
    {0x0e10, X, "MOVES, MC68010 and later, PRM 6-24"},
    {0x4e74, X, "RTD, MC68010 and later, PRM 4-166"},
    {0x4848, X, "BKPT, MC68010 and later, PRM 4-53"},
    {0x4e40, L, "TRAP #0, PRM 4-188"},
    {0x4e4f, L, "TRAP #15, PRM 4-188"},
    {0x4e76, L, "TRAPV, PRM 4-191"},
    {0x4e75, L, "RTS, PRM 4-169"},
    {0x4e77, L, "RTR, PRM 4-168"},
    {0x4e50, L, "LINK A0, PRM 4-111"},
    {0x4e58, L, "UNLK A0, PRM 4-194"},
    {0x4808, X, "LINK.L is MC68020 and later; mode 001 is not data alterable for NBCD, PRM 4-111"},
    {0x0108, L, "MOVEP.W (d16,A0),D0, PRM 4-131"},
    {0x01c8, L, "MOVEP.L D0,(d16,A0), PRM 4-131"},
    {0x4880, L, "EXT.W D0, PRM 4-106"},
    {0x48c0, L, "EXT.L D0, PRM 4-106"},
    {0x49c0, X, "EXTB.L D0, MC68020 and later, PRM 4-106"},
    {0x4c00, X, "MULU.L, MC68020 and later, PRM 4-139"},
    {0x4c40, X, "DIVU.L, MC68020 and later, PRM 4-97"},
    {0xe8c0, X, "BFTST group of MC68020 and later, PRM 4-51"},
    {0xe8d0, X, "BFTST (A0), MC68020 and later, PRM 4-51"},
    {0xd100, L, "ADDX.B D0,D0, PRM 4-13"},
    {0xd108, L, "ADDX.B -(A0),-(A0), PRM 4-13"},
    {0xd1c0, L, "ADDA.L D0,A0, PRM 4-7"},
    {0x9100, L, "SUBX.B D0,D0, PRM 4-184"},
    {0xc100, L, "ABCD D0,D0, PRM 4-3"},
    {0xc108, L, "ABCD -(A0),-(A0), PRM 4-3"},
    {0x8100, L, "SBCD D0,D0, PRM 4-171"},
    {0x8140, X, "PACK, MC68020 and later, PRM 4-157"},
    {0x8180, X, "UNPK, MC68020 and later, PRM 4-196"},
    {0xc140, L, "EXG D0,D0, PRM 4-105"},
    {0xc148, L, "EXG A0,A0, PRM 4-105"},
    {0xc188, L, "EXG D0,A0, PRM 4-105"},
    {0xc180, X, "AND D0,D0 is not an encoding: the memory form needs a memory alterable destination, PRM 4-15"},
    {0xb108, L, "CMPM.B (A0)+,(A0)+, PRM 4-81"},
    {0xb100, L, "EOR.B D0,D0, PRM 4-100"},
    {0x1040, X, "MOVEA.B does not exist, PRM 4-119"},
    {0x1048, X, "byte move with an address register operand, PRM 4-116"},
    {0x1208, X, "MOVE.B A0,D1, byte source cannot be an address register, PRM 4-116"},
    {0x3040, L, "MOVEA.W D0,A0, PRM 4-119"},
    {0x2248, L, "MOVEA.L A0,A1, PRM 4-119"},
    {0x1200, L, "MOVE.B D0,D1, PRM 4-116"},
    {0x1e3c, L, "MOVE.B #imm,D7, PRM 4-116"},
    {0x33c0, L, "MOVE.W D0,(xxx).L, PRM 4-116"},
    {0x20bc, L, "MOVE.L #imm,(A0), PRM 4-116"},
    {0x35c0, X, "MOVE.W D0,(d16,PC): PC-relative destinations do not apply, PRM 4-116"},
    {0x39c0, X, "MOVE.W D0,#imm: immediate is not a destination, PRM 4-116"},
    {0x7000, L, "MOVEQ #0,D0, PRM 4-134"},
    {0x7100, X, "MOVEQ with bit 8 set is not an MC68000 encoding, PRM 4-134"},
    {0x50c8, L, "DBT D0,disp (mode 001 of the Scc field is DBcc), PRM 4-90"},
    {0x50fc, X, "Scc #imm is TRAPcc on MC68020 and later, PRM 4-172 and 4-189"},
    {0x51c0, L, "SF D0, PRM 4-172"},
    {0x5008, X, "ADDQ.B #8,A0: no byte on address registers, PRM 4-11"},
    {0x5048, L, "ADDQ.W #8,A0, PRM 4-11"},
    {0x5108, X, "SUBQ.B #8,A0: no byte on address registers, PRM 4-181"},
    {0x503a, X, "ADDQ.B into PC-relative: not alterable, PRM 4-11"},
    {0x6000, L, "BRA, PRM 4-25"},
    {0x61ff, L, "BSR, PRM 4-59"},
    {0x6eff, L, "BGT, PRM 4-25"},
    {0xe000, L, "ASR.B #8,D0, PRM 4-22"},
    {0xe180, L, "ASL.L #8,D0, PRM 4-22"},
    {0xe0d0, L, "ASR.W (A0), PRM 4-22"},
    {0xe0c0, X, "ASR.W D0: the memory form needs a memory alterable operand, PRM 4-22"},
    {0xe1c0, X, "ASL.W D0, same, PRM 4-22"},
    {0x0101, L, "BTST D0,D1, PRM 4-62"},
    {0x013c, L, "BTST D0,#imm: the dynamic test accepts immediate, PRM 4-62"},
    {0x017c, X, "BCHG D0,#imm: not data alterable, PRM 4-28"},
    {0x083c, X, "BTST #n,#imm: the static test does not accept immediate, PRM 4-63"},
    {0x0839, L, "BTST #n,(xxx).L, PRM 4-63"},
    {0x083a, L, "BTST #n,(d16,PC), PRM 4-63"},
    {0x08ba, X, "BCLR #n,(d16,PC): not alterable, PRM 4-31"},
    {0x0c7a, X, "CMPI.W #,(d16,PC): PC-relative does not apply to MC68000, PRM 4-79"},
    {0x0088, X, "ORI.L #,A0: not data alterable, PRM 4-153"},
    {0x0ad0, X, "CAS, MC68020 and later, PRM 4-65"},
    {0x0640, L, "ADDI.W #,D0, PRM 4-9"},
    {0x4100, X, "CHK.L, MC68020 and later, PRM 4-69"},
    {0x4180, L, "CHK.W D0,D0, PRM 4-69"},
    {0x41d0, L, "LEA (A0),A0, PRM 4-110"},
    {0x41c0, X, "LEA D0,A0: not a control mode, PRM 4-110"},
    {0x4ed0, L, "JMP (A0), PRM 4-108"},
    {0x4ed8, X, "JMP (A0)+: not a control mode, PRM 4-108"},
    {0x4eb9, L, "JSR (xxx).L, PRM 4-109"},
    {0x4a48, X, "TST.W A0: address register direct is MC68020 and later, PRM 4-192"},
    {0x4a7a, X, "TST.W (d16,PC): PC-relative does not apply to MC68000, PRM 4-192"},
    {0x4ac0, L, "TAS D0, PRM 4-186"},
    {0x4850, L, "PEA (A0), PRM 4-159"},
    {0x4840, L, "SWAP D0, PRM 4-185"},
    {0x48e7, L, "MOVEM.L regs,-(A7), PRM 4-129"},
    {0x48df, X, "MOVEM.L regs,(A7)+: postincrement is not allowed to memory, PRM 4-129"},
    {0x4cdf, L, "MOVEM.L (A7)+,regs, PRM 4-129"},
    {0x4ce7, X, "MOVEM.L -(A7),regs: predecrement is not allowed from memory, PRM 4-129"},
    {0xc0c0, L, "MULU.W D0,D0, PRM 4-139"},
    {0xc1c0, L, "MULS.W D0,D0, PRM 4-136"},
    {0x80c0, L, "DIVU.W D0,D0, PRM 4-97"},
    {0x81fc, L, "DIVS.W #imm,D0, PRM 4-93"},
    {0x80c8, X, "DIVU.W A0,D0: not a data mode, PRM 4-97"},
    {0xd008, X, "ADD.B A0,D0: no byte on address registers, PRM 4-4"},
    {0xd048, L, "ADD.W A0,D0, PRM 4-4"},
    {0xb008, X, "CMP.B A0,D0, PRM 4-75"},
    {0xb048, L, "CMP.W A0,D0, PRM 4-75"},
    {0xc040, L, "AND.W D0,D0, PRM 4-15"},
    {0xc150, L, "AND.W D0,(A0), PRM 4-15"},
    {0x8000, L, "OR.B D0,D0, PRM 4-150"},
    {0x4200, L, "CLR.B D0, PRM 4-73"},
    {0x4800, L, "NBCD D0, PRM 4-142"},
    {0xa000, LA, "first A-line word, Table 8-2 (8-4)"},
    {0xafff, LA, "last A-line word, Table 8-2 (8-4)"},
    {0xf000, LF, "first F-line word, Table 8-2 (8-4)"},
    {0xffff, LF, "last F-line word, Table 8-2 (8-4)"},
    {0xf200, LF, "coprocessor-interface space is F-line on the MC68000, Table 8-2 (8-4)"},
};
#undef L
#undef P
#undef X
#undef LA
#undef LF
#define SPOTS ((unsigned)(sizeof(spots)/sizeof(spots[0])))

/* Totals over all 65,536 words, derived from the manual rules and then pinned. */
#define COUNT_LEGAL 45740u
#define COUNT_PRIVILEGED 75u
#define COUNT_ILLEGAL 11529u

static unsigned class_counts[JW_CLASS_COUNT];

static int class_mode(void)
{
    unsigned total = 0, i;
    uint32_t word;
    for (i = 0; i < SPOTS; ++i)
        if (jw_classify_opcode(spots[i].word) != spots[i].expected) {
            fprintf(stderr, "class_mismatch: word=%04x expected=%s got=%s (%s)\n",
                    (unsigned)spots[i].word, jw_class_name(spots[i].expected),
                    jw_class_name(jw_classify_opcode(spots[i].word)), spots[i].cite);
            return 1;
        }
    memset(class_counts, 0, sizeof(class_counts));
    for (word = 0; word < 65536u; ++word) ++class_counts[jw_classify_opcode((uint16_t)word)];
    for (i = 0; i < JW_CLASS_COUNT; ++i) total += class_counts[i];
    if (total != 65536u || class_counts[JW_CLASS_LINE_A] != 4096u || class_counts[JW_CLASS_LINE_F] != 4096u) {
        fprintf(stderr, "class_count: total or line classes wrong\n");
        return 1;
    }
    if (class_counts[JW_CLASS_LEGAL] != COUNT_LEGAL || class_counts[JW_CLASS_PRIVILEGED] != COUNT_PRIVILEGED ||
        class_counts[JW_CLASS_ILLEGAL] != COUNT_ILLEGAL) {
        fprintf(stderr, "class_count: pinned counts differ\n");
        return 1;
    }
    return 0;
}

/* ---- Evidence rows ---------------------------------------------------- */

enum { KIND_PAIR, KIND_EXTRA, KIND_LEGACY, KIND_BREADTH };
typedef struct {
    const char *name;
    uint16_t mask, value;
    int kind;
    const pair *from_pair;
    unsigned flags;
} evidence;
#define MAX_EVIDENCE 4096u
static evidence evidence_rows[MAX_EVIDENCE];
static unsigned evidence_count;
static unsigned pending_rows;

static void add_evidence(const char *name, uint16_t mask, uint16_t value, int kind, const pair *from_pair, unsigned flags)
{
    if (flags & FORM_PENDING) { ++pending_rows; return; }
    if (evidence_count < MAX_EVIDENCE) {
        evidence *e = &evidence_rows[evidence_count++];
        e->name = name; e->mask = mask; e->value = value;
        e->kind = kind; e->from_pair = from_pair; e->flags = flags;
    }
}

static void build_evidence(int drop_first_pair, int grow_legacy)
{
    unsigned i;
    evidence_count = 0;
    pending_rows = 0;
    for (i = drop_first_pair ? 1u : 0u; i < PAIRS; ++i)
        add_evidence(pairs[i].name, pairs[i].mask, pairs[i].value, KIND_PAIR, &pairs[i], 0);
    for (i = 0; i < BASELINE_EXTRAS; ++i)
        add_evidence(baseline_extras[i].name, baseline_extras[i].mask, baseline_extras[i].value, KIND_EXTRA, NULL,
                     baseline_extras[i].flags);
    for (i = 0; i < LEGACY_FORMS; ++i)
        add_evidence(legacy_forms[i].name, legacy_forms[i].mask, legacy_forms[i].value, KIND_LEGACY, NULL,
                     legacy_forms[i].flags | FORM_PROFILE1);
    for (i = 0; i < BREADTH_FORMS; ++i)
        add_evidence(breadth_forms[i].name, breadth_forms[i].mask, breadth_forms[i].value, KIND_BREADTH, NULL,
                     breadth_forms[i].flags);
    /* The control row is a legacy row for a word the diagnostic profile faults. */
    if (grow_legacy) add_evidence("control row", 0xffff, 0x4e70, KIND_LEGACY, NULL, FORM_PROFILE1);
}

static int evidence_matches(const evidence *e, uint32_t word)
{
    if (e->from_pair) return pair_matches(e->from_pair, (uint16_t)word);
    return (word & e->mask) == e->value;
}

/* ---- Running every word ------------------------------------------------ */

typedef struct { uint32_t address, length; } region;
static region regions[16];
static unsigned region_count;

static uint32_t area_base(unsigned n) { return 0x2000u + 0x200u * n; }

static void define_regions(void)
{
    unsigned i;
    region_count = 0;
    regions[region_count++] = (region){0x1000u, 16u};
    regions[region_count++] = (region){0u, 16u};
    for (i = 0; i < 7; ++i) regions[region_count++] = (region){area_base(i) - 64u, 128u};
    regions[region_count++] = (region){0x8000u - 128u, 256u};
}

/* The state fields that must not change when a word is refused. The fault record
 * is checked separately. */
static int state_same(const jw_state *a, const jw_state *b)
{
    return a->content == b->content && a->load_address == b->load_address &&
        a->payload_bytes == b->payload_bytes && a->entry_address == b->entry_address &&
        a->initial_stack == b->initial_stack && a->pc == b->pc && a->sp == b->sp &&
        a->total_steps == b->total_steps && !memcmp(a->d, b->d, sizeof(a->d)) &&
        !memcmp(a->a, b->a, sizeof(a->a)) && a->sr == b->sr && a->stopped == b->stopped &&
        a->pads[0] == b->pads[0] && a->pads[1] == b->pads[1] &&
        a->retired_instructions == b->retired_instructions &&
        a->interrupt_entries == b->interrupt_entries && a->idle_ticks == b->idle_ticks &&
        a->virtual_ticks == b->virtual_ticks &&
        a->tom.pit0 == b->tom.pit0 && a->tom.pit1 == b->tom.pit1 && a->tom.pending == b->tom.pending &&
        a->tom.enabled == b->tom.enabled && a->tom.priority_restored == b->tom.priority_restored &&
        a->tom.object_pending == b->tom.object_pending && a->tom.object_enabled == b->tom.object_enabled &&
        a->tom.period == b->tom.period && a->tom.countdown == b->tom.countdown &&
        a->video_olp == b->video_olp && a->video_mode == b->video_mode &&
        a->video_phase == b->video_phase && a->video_fields == b->video_fields &&
        a->audio_mode == b->audio_mode && a->audio_divider == b->audio_divider &&
        a->audio_phase == b->audio_phase && a->audio_pairs == b->audio_pairs;
}
static int small_devices_same(const jw_machine *a, const jw_machine *b)
{
    return a->devices.joystick == b->devices.joystick &&
        !memcmp(a->devices.palette, b->devices.palette, sizeof(a->devices.palette)) &&
        !memcmp(a->devices.tx, b->devices.tx, sizeof(a->devices.tx)) &&
        !memcmp(a->devices.shifter, b->devices.shifter, sizeof(a->devices.shifter)) &&
        !memcmp(a->devices.unconsumed, b->devices.unconsumed, sizeof(a->devices.unconsumed)) &&
        a->devices.audio_restart == b->devices.audio_restart;
}
static int regions_same(const jw_machine *a, const jw_machine *b)
{
    unsigned i;
    for (i = 0; i < region_count; ++i)
        if (memcmp(a->ram + regions[i].address, b->ram + regions[i].address, regions[i].length)) return 0;
    return 1;
}
static void restore_regions(jw_machine *m, const jw_machine *snapshot)
{
    unsigned i;
    for (i = 0; i < region_count; ++i)
        memcpy(m->ram + regions[i].address, snapshot->ram + regions[i].address, regions[i].length);
}

static int checkpoint(uint32_t word)
{
    return (word & 255u) == 0 || (word & 0xfff0) == 0xa000 || (word & 0xfff0) == 0xaff0 ||
           (word & 0xfff0) == 0xf000 || (word & 0xfff0) == 0xfff0;
}

typedef struct {
    uint8_t accepted[65536];
    unsigned retired, other_fault, unsupported, dirty, full_compares;
} profile_result;

static void prepare(jw_machine *m, uint32_t profile)
{
    static const uint16_t zero[1] = {0};
    unsigned i;
    set_up(m, profile, zero, 1, 0x2700);
    for (i = 0; i < 8; ++i) m->state.d[i] = 2u * (i + 1);
    for (i = 0; i < 7; ++i) m->state.a[i] = area_base(i);
    m->state.sp = 0x8000;
    m->state.pc = 0x1000;
}

/* Returns 0 or a failure marker is printed and 1 returned. */
static int run_profile(jw_machine *m, jw_machine *snapshot, jw_machine *before, uint32_t profile,
                       profile_result *out)
{
    uint32_t word;
    memset(out, 0, sizeof(*out));
    prepare(m, profile);
    memcpy(snapshot, m, sizeof(*snapshot));
    for (word = 0; word < 65536u; ++word) {
        jw_advance_result result;
        int full = checkpoint(word), unsupported;
        memcpy(&m->state, &snapshot->state, sizeof(jw_state));
        store(m, 0x1000, 2, word);
        jw_machine_advance(m, 1, &pressed, &result);
        if (result.status == JW_OK) { unsupported = 0; ++out->retired; }
        else if (result.status == JW_GUEST_FAULT) {
            unsupported = m->state.fault == JW_FAULT_UNSUPPORTED_OPCODE;
            if (unsupported) ++out->unsupported; else ++out->other_fault;
        } else {
            fprintf(stderr, "step_status: profile=%lu word=%04x status=%d\n", (unsigned long)profile,
                    (unsigned)word, (int)result.status);
            return 1;
        }
        out->accepted[word] = unsupported ? 0 : 1;
        if (unsupported) {
            jw_state fault_free = m->state;
            if (m->state.fault_opcode != word || !m->state.fault_opcode_valid || m->state.fault_pc != 0x1000u) {
                fprintf(stderr, "fault_record: profile=%lu word=%04x\n", (unsigned long)profile, (unsigned)word);
                return 1;
            }
            fault_free.fault = snapshot->state.fault; fault_free.fault_pc = snapshot->state.fault_pc;
            fault_free.fault_address = snapshot->state.fault_address;
            fault_free.fault_opcode = snapshot->state.fault_opcode;
            fault_free.fault_opcode_valid = snapshot->state.fault_opcode_valid;
            store(snapshot, 0x1000, 2, word);
            if (!state_same(&fault_free, &snapshot->state) || !small_devices_same(m, snapshot) ||
                !regions_same(m, snapshot)) {
                fprintf(stderr, "unsupported_changed: profile=%lu word=%04x\n", (unsigned long)profile,
                        (unsigned)word);
                return 1;
            }
            if (full) {
                memcpy(before, snapshot, sizeof(*before));
                before->state.fault = m->state.fault; before->state.fault_pc = m->state.fault_pc;
                before->state.fault_address = m->state.fault_address;
                before->state.fault_opcode = m->state.fault_opcode;
                before->state.fault_opcode_valid = m->state.fault_opcode_valid;
                ++out->full_compares;
                if (!same_machine(m, before)) {
                    fprintf(stderr, "unsupported_changed: profile=%lu word=%04x (whole machine)\n",
                            (unsigned long)profile, (unsigned)word);
                    return 1;
                }
            }
            store(snapshot, 0x1000, 2, 0);
        }
        /* Put the machine back for the next word. */
        memcpy(&m->state, &snapshot->state, sizeof(jw_state));
        restore_regions(m, snapshot);
        if (full) {
            ++out->full_compares;
            if (!same_machine(m, snapshot)) {
                ++out->dirty;
                memcpy(m, snapshot, sizeof(*m));
            }
        }
    }
    return 0;
}


/* ---- Generated statements --------------------------------------------- */

/* 8897 prints as 8,897. */
static const char *grouped(unsigned value)
{
    static char buffers[8][16];
    static unsigned next;
    char digits[16], *out = buffers[next++ % 8u];
    unsigned length = (unsigned)snprintf(digits, sizeof(digits), "%u", value), i, o = 0;
    for (i = 0; i < length; ++i) {
        if (i && (length - i) % 3u == 0) out[o++] = ',';
        out[o++] = digits[i];
    }
    out[o] = 0;
    return out;
}

static int compare_names(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* The block for docs/supported.md. Every figure comes from the tables and the
 * measured accepted set. */
static void print_summary(unsigned accepted1, unsigned accepted2, unsigned privileged, unsigned unimplemented,
                          const uint8_t *accepted)
{
    const char *names[512];
    unsigned name_count = 0, i, flagged_rows = 0, corpus = 0, vector = 0, other = 0;
    uint32_t word;
    for (word = 0; word < 65536u; ++word) {
        jw_opcode_class c = jw_classify_opcode((uint16_t)word);
        const char *name;
        if ((c != JW_CLASS_LEGAL && c != JW_CLASS_PRIVILEGED) || accepted[word]) continue;
        name = jw_classify_mnemonic((uint16_t)word);
        for (i = 0; i < name_count; ++i) if (!strcmp(names[i], name)) break;
        if (i == name_count && name_count < 512u) names[name_count++] = name;
    }
    qsort(names, name_count, sizeof(names[0]), compare_names);
    for (i = 0; i < evidence_count; ++i)
        if (evidence_rows[i].kind != KIND_PAIR) {
            ++other;
            if (evidence_rows[i].flags & FORM_CORPUS) ++corpus;
            if (evidence_rows[i].flags & FORM_VECTOR) ++vector;
        }
    flagged_rows = other;
    printf("The partial CPU decoder accepts %s of the %s opcode words on profiles 2 and 3 (%s legal and %s privileged) and %s on profile 1.\n",
           grouped(accepted2), grouped(65536u), grouped(accepted2 - privileged), grouped(privileged), grouped(accepted1));
    printf("The Programmer's Reference Manual defines %s further legal or privileged words for the plain MC68000 that no profile accepts; they are unimplemented and fault.\n",
           grouped(unimplemented));
    printf("The other %s words are illegal (%s), line-A (%s) or line-F (%s) and fault too.\n",
           grouped(class_counts[JW_CLASS_ILLEGAL] + class_counts[JW_CLASS_LINE_A] + class_counts[JW_CLASS_LINE_F]),
           grouped(class_counts[JW_CLASS_ILLEGAL]), grouped(class_counts[JW_CLASS_LINE_A]),
           grouped(class_counts[JW_CLASS_LINE_F]));
    printf("Every word that is not accepted faults with `JW_FAULT_UNSUPPORTED_OPCODE` and changes nothing but the fault record.\n\n");
    printf("The accepted set is covered by %s form rows: %s pairs of `tests/cpu_pairs.h` and %s further rows, of which %s carry a pinned corpus case and %s a hand-derived vector.\n",
           grouped(evidence_count), grouped((unsigned)PAIRS), grouped(flagged_rows), grouped(corpus), grouped(vector));
    printf("Every accepted word matches a row, every row matches an accepted word, and the classification is the manual-derived table described under Opcode classification in the native contract.\n\n");
    printf("Not-implemented instructions, meaning manual instruction names with at least one legal or privileged word that is not accepted (an instruction listed here may still be partly implemented): ");
    for (i = 0; i < name_count; ++i) printf("%s%s", i ? ", " : "", names[i]);
    printf(".\n");
}

/* The block for docs/native-contract.md: one list line per leading name, with its
 * distinct operand forms in order of first appearance. */
static void print_forms(void)
{
    const char *leads[MAX_EVIDENCE];
    char names[MAX_EVIDENCE][48];
    unsigned lead_count = 0, i, j, k;
    for (i = 0; i < evidence_count; ++i) {
        const char *name = evidence_rows[i].name, *space = strchr(name, ' ');
        size_t length = space ? (size_t)(space - name) : strlen(name);
        char lead[48];
        if (length >= sizeof(lead)) length = sizeof(lead) - 1;
        memcpy(lead, name, length);
        lead[length] = 0;
        for (j = 0; j < lead_count; ++j) if (!strcmp(names[j], lead)) break;
        if (j == lead_count) {
            memcpy(names[lead_count], lead, length + 1);
            leads[lead_count] = names[lead_count];
            ++lead_count;
        }
    }
    for (j = 0; j < lead_count; ++j) {
        unsigned printed = 0;
        const char *seen[MAX_EVIDENCE];
        printf("- `%s`", leads[j]);
        for (i = 0; i < evidence_count; ++i) {
            const char *name = evidence_rows[i].name, *space = strchr(name, ' ');
            size_t length = space ? (size_t)(space - name) : strlen(name);
            if (strlen(leads[j]) != length || strncmp(name, leads[j], length) || !space) continue;
            for (k = 0; k < printed; ++k) if (!strcmp(seen[k], space + 1)) break;
            if (k < printed) continue;
            seen[printed++] = space + 1;
            printf("%s %s", printed == 1 ? ":" : ";", space + 1);
        }
        printf("\n");
    }
}

/* ---- Agreement -------------------------------------------------------- */

static int run_agreement(int drop_evidence, int misclassify, int grow_profile1, const char *statement)
{
    jw_machine *m = NULL, *snapshot = malloc(sizeof(*snapshot)), *before = malloc(sizeof(*before));
    static profile_result results[4];
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
    uint32_t word, profile;
    unsigned i, accepted2 = 0, accepted1 = 0, unimplemented = 0, privileged_accepted = 0, dead = 0;
    unsigned refused_words = 0, covered_total = 0;
    static uint8_t covered[65536], row_hits[MAX_EVIDENCE];
    static unsigned row_refused[MAX_EVIDENCE];
    clock_t started = clock();
    int flipped = 0;
    if (!snapshot || !before || jw_machine_create(&config, &m) != JW_OK) { fprintf(stderr, "setup_failed\n"); return 1; }
    define_regions();
    for (profile = 1; profile <= 3; ++profile)
        if (run_profile(m, snapshot, before, profile, &results[profile])) return 1;
    for (word = 0; word < 65536u; ++word)
        if (results[2].accepted[word] != results[3].accepted[word]) {
            fprintf(stderr, "profile_mismatch: word=%04x profiles 2 and 3 disagree\n", (unsigned)word);
            return 1;
        }
    if (misclassify) {
        for (word = 0; word < 65536u; ++word)
            if (results[2].accepted[word] && jw_classify_opcode((uint16_t)word) == JW_CLASS_LEGAL) {
                jw_classify_flip((uint16_t)word);
                flipped = 1;
                break;
            }
        if (!flipped) { fprintf(stderr, "control_setup: no accepted legal word\n"); return 2; }
    }
    /* Accepted words must be legal or privileged. */
    for (profile = 1; profile <= 3; ++profile)
        for (word = 0; word < 65536u; ++word) {
            jw_opcode_class c = jw_classify_opcode((uint16_t)word);
            if (results[profile].accepted[word] && c != JW_CLASS_LEGAL && c != JW_CLASS_PRIVILEGED) {
                fprintf(stderr, "accepted_not_legal: profile=%lu word=%04x class=%s\n", (unsigned long)profile,
                        (unsigned)word, jw_class_name(c));
                return 1;
            }
        }
    build_evidence(drop_evidence, grow_profile1);
    for (word = 0; word < 65536u; ++word) {
        for (i = 0; i < evidence_count; ++i)
            if (evidence_matches(&evidence_rows[i], word)) {
                covered[word] = 1;
                if (results[2].accepted[word]) row_hits[i] = 1;
                else ++row_refused[i];
            }
        accepted2 += results[2].accepted[word];
        accepted1 += results[1].accepted[word];
        if (results[2].accepted[word] && !covered[word]) {
            fprintf(stderr, "accepted_uncovered: word=%04x (%s) has no evidence row\n", (unsigned)word,
                    jw_classify_mnemonic((uint16_t)word));
            return 1;
        }
        {
            jw_opcode_class c = jw_classify_opcode((uint16_t)word);
            if ((c == JW_CLASS_LEGAL || c == JW_CLASS_PRIVILEGED) && !results[2].accepted[word]) ++unimplemented;
            if (c == JW_CLASS_PRIVILEGED && results[2].accepted[word]) ++privileged_accepted;
            if (covered[word]) ++covered_total;
        }
    }
    for (i = 0; i < evidence_count; ++i) {
        const evidence *e = &evidence_rows[i];
        if (!row_hits[i]) {
            fprintf(stderr, "dead_row: %s (%04x/%04x) matches no accepted word\n", e->name,
                    (unsigned)e->mask, (unsigned)e->value);
            ++dead;
        }
        refused_words += row_refused[i];
        if (row_refused[i] && !statement) printf("row_refused: %s %04x/%04x words=%u\n", e->name, (unsigned)e->mask, (unsigned)e->value, row_refused[i]);
        if (e->kind == KIND_BREADTH && row_refused[i]) {
            fprintf(stderr, "breadth_row_refused: %s matches %u refused words\n", e->name, row_refused[i]);
            return 1;
        }
    }
    if (dead) return 1;
    /* Profile 1 accepts exactly the words of the legacy rows. */
    for (word = 0; word < 65536u; ++word) {
        int legacy = 0;
        for (i = 0; i < evidence_count; ++i)
            if (evidence_rows[i].kind == KIND_LEGACY && evidence_matches(&evidence_rows[i], word)) { legacy = 1; break; }
        if (legacy != results[1].accepted[word]) {
            if (legacy)
                fprintf(stderr, "profile1_set: word=%04x matches a legacy row but profile 1 refuses it\n", (unsigned)word);
            else
                fprintf(stderr, "profile1_set: word=%04x accepted by profile 1 without a legacy row\n", (unsigned)word);
            return 1;
        }
        if (results[1].accepted[word] && !results[2].accepted[word]) {
            fprintf(stderr, "profile1_set: word=%04x accepted by profile 1 but not by profile 2\n", (unsigned)word);
            return 1;
        }
    }
    (void)covered_total;
    if (statement) {
        if (!strcmp(statement, "summary")) print_summary(accepted1, accepted2, privileged_accepted, unimplemented, results[2].accepted);
        else print_forms();
        jw_machine_destroy(m);
        free(snapshot);
        free(before);
        return 0;
    }
    printf("classes: legal=%u privileged=%u illegal=%u line-A=%u line-F=%u spots=%u\n",
           class_counts[JW_CLASS_LEGAL], class_counts[JW_CLASS_PRIVILEGED], class_counts[JW_CLASS_ILLEGAL],
           class_counts[JW_CLASS_LINE_A], class_counts[JW_CLASS_LINE_F], SPOTS);
    printf("accepted: profile1=%u profile2=%u profile3=%u unimplemented=%u privileged_accepted=%u\n",
           accepted1, accepted2, accepted2, unimplemented, privileged_accepted);
    printf("evidence: rows=%u pending_rows=%u row_words_refused=%u dirty_words=%u full_compares=%u\n",
           evidence_count, pending_rows, refused_words, results[1].dirty + results[2].dirty + results[3].dirty,
           results[1].full_compares + results[2].full_compares + results[3].full_compares);
    printf("outcomes: p2 retired=%u other_fault=%u unsupported=%u\n", results[2].retired,
           results[2].other_fault, results[2].unsupported);
    printf("elapsed_ms=%ld\n", (long)((clock()-started)*1000/CLOCKS_PER_SEC));
    jw_machine_destroy(m);
    free(snapshot);
    free(before);
    return 0;
}

int main(int argc, char **argv)
{
    int flip = 0, drop = 0, mis = 0, grow = 0;
    const char *statement = NULL;
    if (argc > 3) { fprintf(stderr, "usage\n"); return 2; }
    if (argc >= 2) {
        if (!strcmp(argv[1], "--flip-class")) flip = 1;
        else if (!strcmp(argv[1], "--drop-evidence")) drop = 1;
        else if (!strcmp(argv[1], "--misclassify")) mis = 1;
        else if (!strcmp(argv[1], "--grow-profile1")) grow = 1;
        else if (!strcmp(argv[1], "--statement") && argc == 3) statement = argv[2];
        else { fprintf(stderr, "usage\n"); return 2; }
    }
    if (flip) jw_classify_flip(spots[0].word);
    if (class_mode()) return 1;
    return run_agreement(drop, mis, grow, statement);
}
