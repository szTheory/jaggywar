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
 * Profile 4 (the exceptions profile) is run over all 65,536 words in supervisor
 * and in user mode against the same table: an illegal word must raise vector 4,
 * a line-A word 10, a line-F word 11 and a privileged word in user mode 8, each
 * with the address of the word stacked; a legal or privileged word must never
 * raise those, and may raise only the data-dependent vectors (5, 6, 7, 32 to 47);
 * a legal word the decoder does not implement still faults unchanged. Profile 4
 * accepts every word profile 2 accepts and a counted set more, each covered by
 * a row of p4_added_rows.
 *
 * usage: jw-test-opcode-classes [--flip-class | --drop-evidence | --misclassify |
 *                                --grow-profile1 | --p4-flip-class |
 *                                --p4-drop-evidence | --p4-misclassify |
 *                                --p4-wrong-vector | --p4-drop-class-row |
 *                                --ratchet-mutate | --statement summary|forms|ratchet]
 * The flags other than --statement are negative controls and must exit 1. */
#include "opcode_classes.h"
#include "cpu_rows.h"
#include "cpu_pairs.h"
#include "cpu_breadth.h"
#include "cpu_exceptions.h"
#include <time.h>

/* The accepted-set ratchet packs the measured uint8_t[65536] set one bit per
 * word. Task 2 includes the generated fixture, which defines these too; the
 * guards keep the emitter buildable before that header exists. */
#ifndef JW_RATCHET_WORDS
#define JW_RATCHET_WORDS 65536u
#endif
#ifndef JW_RATCHET_BYTES
#define JW_RATCHET_BYTES 8192u
#endif

/* Standard FNV-1a 64 constants, defined once so the emitter and the checker
 * cannot disagree. The digest is a change detector, not accuracy evidence. */
#define JW_FNV1A64_OFFSET 14695981039346656037ull
#define JW_FNV1A64_PRIME 1099511628211ull

/* The generated expected set. */
#include "expected_accepted_sets.h"

/* The committed ratchet has exactly one row per profile 1, 2, 3 and 4. Profile 6
 * shares profile 4's exceptions-enabled set, so it is asserted against row 3 and
 * must never add a fifth row. */
_Static_assert(sizeof jw_expected_accepted / sizeof jw_expected_accepted[0] == 4,
               "expected accepted set must have exactly four rows: profiles 1, 2, 3 and 4");

/* The declared slice delta: the reviewed words by which the measured set may
 * differ from the committed expected set, one list per profile (profile order 1
 * to 4). It is hand-maintained test data, not generated, so regenerating the
 * expected set never rewrites it. Phase 50 regenerated the expected set to the
 * measured 1,952-word slice and reset this delta to empty; the maximum stays at
 * the transient size so the reviewed list remains representable (D-08). */
#define JW_DECLARED_DELTA_MAX 1952u
static const unsigned jw_declared_delta_count[4] = {0u, 0u, 0u, 0u};
static const uint16_t jw_declared_delta_words[4][JW_DECLARED_DELTA_MAX] = {
    {0}, {0}, {0}, {0},
};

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
    /* The user stack and the supervisor stack of the user-mode run of profile 4. */
    regions[region_count++] = (region){0x7000u - 128u, 256u};
    regions[region_count++] = (region){0x9000u - 128u, 256u};
}

/* The state fields that must not change when a word is refused. The fault record
 * is checked separately. */
static int state_same(const jw_state *a, const jw_state *b)
{
    return a->content == b->content && a->load_address == b->load_address &&
        a->payload_bytes == b->payload_bytes && a->entry_address == b->entry_address &&
        a->initial_stack == b->initial_stack && a->pc == b->pc && a->sp == b->sp &&
        a->inactive_sp == b->inactive_sp &&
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
        a->devices.audio_restart == b->devices.audio_restart &&
        !memcmp(&a->dsp, &b->dsp, sizeof(a->dsp)) &&
        !memcmp(&a->gpu, &b->gpu, sizeof(a->gpu));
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

/* A refused word leaves the machine as it was apart from the fault record: the
 * state fields, the small devices, the watched RAM regions and, at the
 * checkpoint words, the whole machine. Puts the snapshot back as it found it. */
static int refused_unchanged(jw_machine *m, jw_machine *snapshot, jw_machine *before, uint32_t profile,
                             uint32_t word, int full, profile_result *out)
{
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
        fprintf(stderr, "unsupported_changed: profile=%lu word=%04x\n", (unsigned long)profile, (unsigned)word);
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
    return 0;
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
        if (unsupported && refused_unchanged(m, snapshot, before, profile, word, full, out)) return 1;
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


/* ---- Profile 4: guest-visible exceptions ----------------------------------- */

/* Outcome of one word: a vector number, or one of the codes below. */
enum { OUT_RETIRED = -1, OUT_UNSUPPORTED = -2, OUT_OTHER_FAULT = -3 };
static const unsigned p4_vectors[] = {4, 5, 6, 7, 8, 10, 11,
    32, 33, 34, 35, 36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, 47};
#define P4_VECTORS ((unsigned)(sizeof(p4_vectors)/sizeof(p4_vectors[0])))

/* Every handler address is distinct, even, inside RAM and far from anything a
 * legal word of the run can jump to, so the program counter names the vector. */
static uint32_t p4_handler(unsigned vector) { return 0x5000u + 8u * vector; }

typedef struct {
    int16_t outcome[2][65536];            /* [mode][word]; mode 0 supervisor, 1 user */
    unsigned retired[2], unsupported[2], other_fault[2], dirty[2], full_compares[2];
    unsigned vector_count[2][64];
    uint8_t accepted[65536];              /* legal or privileged, not refused in supervisor mode */
} p4_result;
static p4_result p4;

/* The controls that fail on the class table need only a few words to show it. */
static int p4_subset;
static int p4_in_run(uint32_t word)
{
    static const uint16_t words[] = {0x4afc, 0x4e71, 0xa000, 0xf000, 0x0000, 0xffff};
    unsigned i;
    if (!p4_subset) return 1;
    for (i = 0; i < sizeof(words)/sizeof(words[0]); ++i) if (words[i] == word) return 1;
    return 0;
}
static unsigned p4_modes = 2;             /* a control runs supervisor mode only */
static unsigned p4_line_a_vector = 10;    /* a control expects another number */

static void prepare4(jw_machine *m, unsigned mode)
{
    static const uint16_t zero[1] = {0};
    unsigned i;
    set_up(m, 4, zero, 1, mode ? 0x0000u : 0x2700u);
    for (i = 0; i < 8; ++i) m->state.d[i] = 2u * (i + 1);
    for (i = 0; i < 7; ++i) m->state.a[i] = area_base(i);
    m->state.sp = mode ? 0x7000u : 0x8000u;
    m->state.inactive_sp = mode ? 0x9000u : 0x7000u;
    m->state.pc = 0x1000;
    for (i = 0; i < P4_VECTORS; ++i) store(m, 4u * p4_vectors[i], 4, p4_handler(p4_vectors[i]));
}

/* The vector the machine entered, or -1 if the program counter is at no handler.
 * A found vector must come with its frame on the supervisor stack: the status
 * register as it stood (the condition codes only may differ for the data-
 * dependent vectors) and the program counter (the word's own address for vectors
 * 4, 8, 10 and 11), supervisor mode with T clear, and the other stack pointer
 * holding the user pointer. Returns -2 for a malformed frame. */
static int p4_entered(const jw_machine *m, unsigned mode, uint32_t word)
{
    unsigned i;
    const uint32_t sr = mode ? 0x0000u : 0x2700u;
    /* The operand of a CHK or DIV through A7 may move the stack pointer in use by
     * a word before the frame is pushed: in supervisor mode the frame is
     * therefore pushed there, in user mode on the untouched supervisor stack. */
    const uint32_t supervisor_sp = mode ? 0x9000u : m->state.sp + 6u;
    const uint32_t other_sp = m->state.inactive_sp;
    int vector = -1;
    for (i = 0; i < P4_VECTORS; ++i)
        if (m->state.pc == p4_handler(p4_vectors[i])) vector = (int)p4_vectors[i];
    if (vector < 0) return -1;
    if (m->state.sp > sizeof(m->ram) - 6u) {
        fprintf(stderr, "p4_frame: word=%04x mode=%u vector=%d sp=%x outside RAM\n",
                (unsigned)word, mode, vector, (unsigned)m->state.sp);
        return -2;
    }
    {
        const uint8_t *frame = m->ram + m->state.sp;
        const uint32_t stacked_sr = ((uint32_t)frame[0] << 8) | frame[1];
        const uint32_t stacked_pc = ((uint32_t)frame[2] << 24) | ((uint32_t)frame[3] << 16) |
                                    ((uint32_t)frame[4] << 8) | frame[5];
        const int fixed = vector == 4 || vector == 8 || vector == 10 || vector == 11;
        if ((mode ? m->state.sp != supervisor_sp - 6u : (supervisor_sp < 0x7ffcu || supervisor_sp > 0x8004u)) ||
            other_sp < 0x6ffcu || other_sp > 0x7004u || (!mode && other_sp != 0x7000u) ||
            m->state.sr != (stacked_sr | 0x2000u) || (m->state.sr & 0x8000u) || m->state.stopped) {
            fprintf(stderr, "p4_frame: word=%04x mode=%u vector=%d sp=%x sr=%x\n", (unsigned)word, mode, vector,
                    (unsigned)m->state.sp, (unsigned)m->state.sr);
            return -2;
        }
        if (fixed ? (stacked_sr != sr || stacked_pc != 0x1000u)
                  : ((stacked_sr & ~0x1fu) != (sr & ~0x1fu) || stacked_pc <= 0x1000u || stacked_pc > 0x1010u)) {
            fprintf(stderr, "p4_frame: word=%04x mode=%u vector=%d stacked sr=%x pc=%x\n", (unsigned)word, mode,
                    vector, (unsigned)stacked_sr, (unsigned)stacked_pc);
            return -2;
        }
    }
    return vector;
}

static int run_mode4(jw_machine *m, jw_machine *snapshot, jw_machine *before, unsigned mode)
{
    uint32_t word;
    profile_result scratch;
    memset(&scratch, 0, sizeof(scratch));
    prepare4(m, mode);
    memcpy(snapshot, m, sizeof(*snapshot));
    for (word = 0; word < 65536u; ++word) {
        jw_advance_result result;
        const int full = checkpoint(word);
        int16_t outcome;
        if (!p4_in_run(word)) continue;
        memcpy(&m->state, &snapshot->state, sizeof(jw_state));
        store(m, 0x1000, 2, word);
        jw_machine_advance(m, 1, &pressed, &result);
        if (result.status == JW_OK) {
            const int vector = p4_entered(m, mode, word);
            if (vector == -2) return 1;
            if (vector >= 0 && result.retired_instructions != 1) { fprintf(stderr, "p4_frame: word=%04x not one step\n", (unsigned)word); return 1; }
            outcome = (int16_t)(vector >= 0 ? vector : OUT_RETIRED);
            if (vector >= 0) ++p4.vector_count[mode][vector]; else ++p4.retired[mode];
        } else if (result.status == JW_GUEST_FAULT) {
            if (m->state.fault == JW_FAULT_UNSUPPORTED_OPCODE) {
                outcome = OUT_UNSUPPORTED; ++p4.unsupported[mode];
                if (refused_unchanged(m, snapshot, before, 4, word, full, &scratch)) return 1;
                p4.full_compares[mode] += full ? 1u : 0u;
            } else { outcome = OUT_OTHER_FAULT; ++p4.other_fault[mode]; }
        } else {
            fprintf(stderr, "step_status: profile=4 word=%04x status=%d\n", (unsigned)word, (int)result.status);
            return 1;
        }
        p4.outcome[mode][word] = outcome;
        memcpy(&m->state, &snapshot->state, sizeof(jw_state));
        restore_regions(m, snapshot);
        if (full) {
            if (!same_machine(m, snapshot)) { ++p4.dirty[mode]; memcpy(m, snapshot, sizeof(*m)); }
        }
    }
    return 0;
}

/* The outcome of every word against the class table. Marker: p4_class_mismatch. */
static int p4_check_classes(void)
{
    uint32_t word;
    unsigned mode, user_privileged = 0, illegal = 0, line_a = 0, line_f = 0;
    for (word = 0; word < 65536u; ++word) {
        const jw_opcode_class c = jw_classify_opcode((uint16_t)word);
        if (!p4_in_run(word)) continue;
        for (mode = 0; mode < p4_modes; ++mode) {
            const int o = p4.outcome[mode][word];
            int expected = -100;             /* a vector, or -100 for the free cases */
            if (c == JW_CLASS_ILLEGAL) expected = 4;
            else if (c == JW_CLASS_LINE_A) expected = (int)p4_line_a_vector;
            else if (c == JW_CLASS_LINE_F) expected = 11;
            else if (c == JW_CLASS_PRIVILEGED && mode == 1) expected = 8;
            if (expected != -100) {
                if (o != expected) {
                    fprintf(stderr, "p4_class_mismatch: word=%04x class=%s mode=%u expected vector %d got %d\n",
                            (unsigned)word, jw_class_name(c), mode, expected, o);
                    return 1;
                }
            } else if (c == JW_CLASS_PRIVILEGED) {
                if (o != OUT_RETIRED && o != OUT_UNSUPPORTED) {
                    fprintf(stderr, "p4_class_mismatch: word=%04x privileged in supervisor mode got %d\n", (unsigned)word, o);
                    return 1;
                }
            } else if (o == 4 || o == 8 || o == 10 || o == 11) {
                fprintf(stderr, "p4_class_mismatch: word=%04x legal word raised vector %d in mode %u\n", (unsigned)word, o, mode);
                return 1;
            }
        }
        /* A legal word that is not implemented is refused the same way in both modes. */
        if (p4_modes == 2 && c == JW_CLASS_LEGAL && (p4.outcome[0][word] == OUT_UNSUPPORTED) != (p4.outcome[1][word] == OUT_UNSUPPORTED)) {
            fprintf(stderr, "p4_class_mismatch: word=%04x refused in one mode only\n", (unsigned)word);
            return 1;
        }
        illegal += c == JW_CLASS_ILLEGAL; line_a += c == JW_CLASS_LINE_A; line_f += c == JW_CLASS_LINE_F;
        user_privileged += p4_modes == 2 && c == JW_CLASS_PRIVILEGED && p4.outcome[1][word] == 8;
    }
    printf("p4 vectors: illegal=%u->4 line-A=%u->%u line-F=%u->11 privileged_in_user_mode=%u->8 (both modes)\n",
           illegal, line_a, p4_line_a_vector, line_f, user_privileged);
    return 0;
}

static int p4_row_matches(const breadth_form *row, uint32_t word) { return (word & row->mask) == row->value; }

/* Words profile 4 accepts beyond profile 2 and the rows that cover them. The
 * rows of p4_added_rows hold exactly the added words; p4_class_rows hold the
 * words the exception classes change or refuse, and never an added word. */
static int p4_check_evidence(const uint8_t *accepted2, int drop_first_row, int drop_class_row,
                             unsigned *added_out, unsigned *accepted4_out)
{
    uint32_t word;
    unsigned i, added = 0, accepted4 = 0, class_first = drop_class_row ? 1u : 0u;
    static unsigned row_hits[64], class_hits[16];
    memset(row_hits, 0, sizeof(row_hits));
    memset(class_hits, 0, sizeof(class_hits));
    for (word = 0; word < 65536u; ++word) {
        const jw_opcode_class c = jw_classify_opcode((uint16_t)word);
        const int is_added = p4.accepted[word] && !accepted2[word];
        unsigned matches = 0, class_matches = 0;
        accepted4 += p4.accepted[word];
        if (accepted2[word] && !p4.accepted[word]) {
            fprintf(stderr, "p4_lost_word: word=%04x accepted by profile 2 but not by profile 4\n", (unsigned)word);
            return 1;
        }
        for (i = drop_first_row ? 1u : 0u; i < P4_ADDED_ROWS; ++i)
            if (p4_row_matches(&p4_added_rows[i], word)) {
                ++matches;
                if (is_added) ++row_hits[i];
                else if (accepted2[word]) {
                    fprintf(stderr, "p4_row_overlaps_profile2: %s matches word %04x\n", p4_added_rows[i].name, (unsigned)word);
                    return 1;
                }
            }
        for (i = class_first; i < P4_CLASS_ROWS; ++i)
            if (p4_row_matches(&p4_class_rows[i], word)) {
                ++class_matches;
                ++class_hits[i];
                if (is_added) {
                    fprintf(stderr, "p4_class_row_overlaps_added: %s matches word %04x\n", p4_class_rows[i].name, (unsigned)word);
                    return 1;
                }
            }
        if (is_added) {
            ++added;
            if (!matches) {
                fprintf(stderr, "accepted_uncovered: word=%04x (%s) has no profile 4 evidence row\n", (unsigned)word,
                        jw_classify_mnemonic((uint16_t)word));
                return 1;
            }
            if (matches > 1) {
                fprintf(stderr, "p4_row_overlap: word=%04x matches %u rows\n", (unsigned)word, matches);
                return 1;
            }
        }
        /* Every word an exception class changes needs a class row: line-A and
         * line-F words, every privileged word that is not an added form, and
         * TRAPV, whose V-set case is the one legal word that raises vector 7
         * outside the added forms. */
        if (!class_matches && (c == JW_CLASS_LINE_A || c == JW_CLASS_LINE_F ||
                               (c == JW_CLASS_PRIVILEGED && !is_added) || word == 0x4e76u)) {
            fprintf(stderr, "p4_class_uncovered: word=%04x (%s) has no class row\n", (unsigned)word,
                    jw_classify_mnemonic((uint16_t)word));
            return 1;
        }
    }
    for (i = drop_first_row ? 1u : 0u; i < P4_ADDED_ROWS; ++i)
        if (!row_hits[i]) {
            fprintf(stderr, "dead_row: %s (%04x/%04x) matches no added word\n", p4_added_rows[i].name,
                    (unsigned)p4_added_rows[i].mask, (unsigned)p4_added_rows[i].value);
            return 1;
        }
    for (i = class_first; i < P4_CLASS_ROWS; ++i)
        if (!class_hits[i]) {
            fprintf(stderr, "dead_row: class row %s matches no word\n", p4_class_rows[i].name);
            return 1;
        }
    printf("p4_class_rows=%u\n", P4_CLASS_ROWS - class_first);
    *added_out = added;
    *accepted4_out = accepted4;
    return 0;
}

/* The number of words the committed expected profile 4 set holds beyond the
 * expected profile 2 set. Derived from the generated header, so regenerating the
 * expected set updates this figure instead of leaving a hand-edited copy. */
static unsigned expected_added_count(void)
{
    unsigned word, added = 0;
    for (word = 0; word < JW_RATCHET_WORDS; ++word) {
        const unsigned byte = word >> 3, bit = 1u << (word & 7u);
        if ((jw_expected_accepted[3][byte] & bit) && !(jw_expected_accepted[1][byte] & bit))
            ++added;
    }
    return added;
}

/* Runs profile 4 in both modes and checks it against the table and the evidence
 * rows. control: 0 none, 1 flip an illegal word's class, 2 misclassify an
 * accepted legal word, 3 expect line-A to use vector 11, 4 drop an evidence row,
 * 5 drop a class row. */
static int run_profile4(jw_machine *m, jw_machine *snapshot, jw_machine *before, const uint8_t *accepted2,
                        int control, unsigned *accepted4_out)
{
    uint32_t word;
    unsigned mode, added = 0, accepted4 = 0, v;
    clock_t started = clock();
    memset(&p4, 0, sizeof(p4));
    if (control == 1) jw_classify_flip(0x4afc);
    if (control == 2) jw_classify_flip(0x4e71);   /* NOP, a legal word every profile runs */
    if (control == 3) p4_line_a_vector = 11;
    if (control) p4_modes = 1;
    if (control && control <= 3) p4_subset = 1;
    for (mode = 0; mode < p4_modes; ++mode)
        if (run_mode4(m, snapshot, before, mode)) return 1;
    for (word = 0; word < 65536u; ++word) {
        const jw_opcode_class c = jw_classify_opcode((uint16_t)word);
        p4.accepted[word] = (uint8_t)((c == JW_CLASS_LEGAL || c == JW_CLASS_PRIVILEGED) &&
                                      p4.outcome[0][word] != OUT_UNSUPPORTED);
    }
    if (p4_check_classes()) return 1;
    if (p4_check_evidence(accepted2, control == 4, control == 5, &added, &accepted4)) return 1;
    {
        const unsigned expected_added = expected_added_count();
        unsigned accepted2_count = 0;
        for (word = 0; word < 65536u; ++word) accepted2_count += accepted2[word];
        printf("accepted4: profile4=%u profile2=%u added=%u\n", accepted4, accepted2_count, added);
        if (added != expected_added || accepted4 != accepted2_count + expected_added) {
            fprintf(stderr, "p4_added_count: profile 4 accepts %u words beyond profile 2, expected %u\n", added,
                    expected_added);
            return 1;
        }
    }
    for (mode = 0; mode < p4_modes; ++mode) {
        unsigned traps = 0, total = 0;
        for (v = 0; v < 64; ++v) { total += p4.vector_count[mode][v]; if (v >= 32 && v < 48) traps += p4.vector_count[mode][v]; }
        printf("outcomes: p4 %s retired=%u exceptions=%u (v4=%u v5=%u v6=%u v7=%u v8=%u v10=%u v11=%u v32-47=%u) other_fault=%u unsupported=%u dirty_words=%u\n",
               mode ? "user" : "supervisor", p4.retired[mode], total, p4.vector_count[mode][4], p4.vector_count[mode][5],
               p4.vector_count[mode][6], p4.vector_count[mode][7], p4.vector_count[mode][8], p4.vector_count[mode][10],
               p4.vector_count[mode][11], traps, p4.other_fault[mode], p4.unsupported[mode], p4.dirty[mode]);
    }
    printf("p4_elapsed_ms=%ld\n", (long)((clock()-started)*1000/CLOCKS_PER_SEC));
    *accepted4_out = accepted4;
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

/* ---- Accepted-set ratchet --------------------------------------------- */

/* The measured arrays hold one byte per word. The committed fixture packs the
 * same set one bit per word, so comparison and digest cover the exact
 * representation the header records. The destination is zeroed first so a
 * reused buffer never ORs stale bits from another profile. */
static void pack_bitmap(const uint8_t *accepted, uint8_t out[JW_RATCHET_BYTES])
{
    uint32_t word;
    memset(out, 0, JW_RATCHET_BYTES);
    for (word = 0; word < JW_RATCHET_WORDS; ++word)
        if (accepted[word]) out[word >> 3] |= (uint8_t)(1u << (word & 7u));
}

static uint64_t fnv1a64(const uint8_t *bytes, size_t length)
{
    uint64_t hash = JW_FNV1A64_OFFSET;
    size_t i;
    for (i = 0; i < length; ++i) {
        hash ^= bytes[i];
        hash *= JW_FNV1A64_PRIME;
    }
    return hash;
}

/* The generated expected-set header. Emitted by --statement ratchet and pasted
 * into tests/expected_accepted_sets.h; never typed from memory. */
static void print_ratchet(const uint8_t *a1, const uint8_t *a2, const uint8_t *a3, const uint8_t *a4)
{
    static uint8_t packed[4][JW_RATCHET_BYTES];
    const uint8_t *sets[4];
    uint64_t digest[4];
    unsigned profile, offset, i;

    sets[0] = a1; sets[1] = a2; sets[2] = a3; sets[3] = a4;
    for (profile = 0; profile < 4; ++profile) {
        pack_bitmap(sets[profile], packed[profile]);
        digest[profile] = fnv1a64(packed[profile], JW_RATCHET_BYTES);
    }
    printf("/* Generated by `jw-test-opcode-classes --statement ratchet` from the measured\n"
           " * accepted set of profiles 1, 2, 3 and 4. Do not hand-edit; regenerate with the\n"
           " * command above and review the diff. One bit per opcode word: bit (word & 7) of\n"
           " * byte (word >> 3). */\n");
    printf("#ifndef JW_TEST_EXPECTED_ACCEPTED_SETS_H\n#define JW_TEST_EXPECTED_ACCEPTED_SETS_H\n");
    printf("#include <stdint.h>\n\n");
    printf("#define JW_RATCHET_WORDS 65536u\n#define JW_RATCHET_BYTES 8192u\n\n");
    printf("static const uint8_t jw_expected_accepted[4][JW_RATCHET_BYTES] = {\n");
    for (profile = 0; profile < 4; ++profile) {
        printf("    {\n");
        for (offset = 0; offset < JW_RATCHET_BYTES; offset += 16u) {
            printf("        ");
            for (i = 0; i < 16u && offset + i < JW_RATCHET_BYTES; ++i)
                printf("0x%02x,", (unsigned)packed[profile][offset + i]);
            printf("\n");
        }
        printf("    },\n");
    }
    printf("};\n\n");
    printf("static const uint64_t jw_expected_digest[4] = {\n");
    for (profile = 0; profile < 4; ++profile)
        printf("    0x%016llxull,\n", (unsigned long long)digest[profile]);
    printf("};\n\n");
    printf("#endif\n");
}

/* Compare the packed measured set to the committed expected set. Marker:
 * ratchet_mismatch. Returns 0 when each committed expected bitmap matches its
 * digest and the measured XOR expected for a profile equals that profile's
 * declared delta; the differing words print in ascending order. An empty
 * declared delta with an empty difference is valid, not missing data. */
/* Flat row pointers keep the const conversion legal before C2X: a pointer to an
 * array of bytes cannot be converted to a pointer to an array of const bytes
 * under -Werror=pedantic, but a pointer to a byte can. The caller passes the
 * first row of its 4xJW_RATCHET_BYTES block (measured and expected) or its
 * 4xJW_DECLARED_DELTA_MAX block (declared_words); the rows stay contiguous. */
static int ratchet_check(const uint8_t *measured, const uint8_t *expected,
                         const uint64_t *expected_digest,
                         const unsigned *declared_count,
                         const uint16_t *declared_words)
{
    static uint16_t words[JW_RATCHET_WORDS];
    unsigned profile, byte, bit;
    int failed = 0;
    for (profile = 0; profile < 4; ++profile) {
        unsigned added = 0, removed = 0, differences = 0, i;
        const uint8_t *measured_profile = measured + (size_t)profile * JW_RATCHET_BYTES;
        const uint8_t *expected_profile = expected + (size_t)profile * JW_RATCHET_BYTES;
        const uint16_t *declared_profile = declared_words + (size_t)profile * JW_DECLARED_DELTA_MAX;
        const uint64_t digest = fnv1a64(expected_profile, JW_RATCHET_BYTES);
        int delta_matches;
        for (byte = 0; byte < JW_RATCHET_BYTES; ++byte) {
            const uint8_t diff = (uint8_t)(measured_profile[byte] ^ expected_profile[byte]);
            for (bit = 0; bit < 8u; ++bit)
                if (diff & (1u << bit)) {
                    const uint32_t word = byte * 8u + bit;
                    words[differences++] = (uint16_t)word;
                    if (expected_profile[byte] & (1u << bit)) ++removed; else ++added;
                }
        }
        printf("ratchet: profile=%u added=%u removed=%u digest=0x%016llx expected=0x%016llx delta=%u\n",
               profile + 1, added, removed, (unsigned long long)digest,
               (unsigned long long)expected_digest[profile], declared_count[profile]);
        if (digest != expected_digest[profile]) {
            fprintf(stderr, "ratchet_mismatch: profile=%u digest=0x%016llx expected=0x%016llx\n",
                    profile + 1, (unsigned long long)digest,
                    (unsigned long long)expected_digest[profile]);
            failed = 1;
        }
        delta_matches = differences == declared_count[profile];
        for (i = 0; delta_matches && i < differences; ++i)
            if (words[i] != declared_profile[i]) delta_matches = 0;
        if (!delta_matches) {
            for (i = 0; i < differences; ++i) {
                const uint32_t word = words[i];
                fprintf(stderr, "ratchet_mismatch: profile=%u word=0x%04x expected=%u measured=%u\n",
                        profile + 1, (unsigned)word,
                        (unsigned)((expected_profile[word >> 3] >> (word & 7u)) & 1u),
                        (unsigned)((measured_profile[word >> 3] >> (word & 7u)) & 1u));
            }
            failed = 1;
        }
    }
    return failed;
}

static int compare_names(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

/* The block for docs/supported.md. Every figure comes from the tables and the
 * measured accepted set. */
/* The sorted names of the legal or privileged words a set does not accept. */
static unsigned unimplemented_names(const uint8_t *accepted, const char **names)
{
    unsigned name_count = 0, i;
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
    return name_count;
}

static void print_summary(unsigned accepted1, unsigned accepted2, unsigned privileged, unsigned unimplemented,
                          const uint8_t *accepted, const uint8_t *accepted4)
{
    const char *names[512], *names4[512];
    unsigned name_count = unimplemented_names(accepted, names), name_count4 = unimplemented_names(accepted4, names4);
    unsigned i, flagged_rows = 0, corpus = 0, vector = 0, other = 0, count4 = 0, privileged4 = 0, unimplemented4 = 0;
    uint32_t word;
    for (word = 0; word < 65536u; ++word) {
        const jw_opcode_class c = jw_classify_opcode((uint16_t)word);
        count4 += accepted4[word];
        privileged4 += accepted4[word] && c == JW_CLASS_PRIVILEGED;
        unimplemented4 += (c == JW_CLASS_LEGAL || c == JW_CLASS_PRIVILEGED) && !accepted4[word];
    }
    for (i = 0; i < evidence_count; ++i)
        if (evidence_rows[i].kind != KIND_PAIR) {
            ++other;
            if (evidence_rows[i].flags & FORM_CORPUS) ++corpus;
            if (evidence_rows[i].flags & FORM_VECTOR) ++vector;
        }
    flagged_rows = other;
    /* grouped() rotates eight buffers: no more than eight calls per printf. */
    printf("The partial CPU decoder accepts %s of the %s opcode words on profiles 2 and 3 (%s legal and %s privileged), %s on profile 1",
           grouped(accepted2), grouped(65536u), grouped(accepted2 - privileged), grouped(privileged), grouped(accepted1));
    printf(" and %s on profile 4 (%s legal and %s privileged), which is %s more than profiles 2 and 3.\n",
           grouped(count4), grouped(count4 - privileged4), grouped(privileged4), grouped(count4 - accepted2));
    printf("The Programmer's Reference Manual defines %s further legal or privileged words for the plain MC68000 that profiles 2 and 3 do not accept; they are unimplemented and fault there, and profile 4 implements %s of them.\n",
           grouped(unimplemented), grouped(count4 - accepted2));
    printf("The other %s words are illegal (%s), line-A (%s) or line-F (%s) and fault too on profiles 1 to 3.\n",
           grouped(class_counts[JW_CLASS_ILLEGAL] + class_counts[JW_CLASS_LINE_A] + class_counts[JW_CLASS_LINE_F]),
           grouped(class_counts[JW_CLASS_ILLEGAL]), grouped(class_counts[JW_CLASS_LINE_A]),
           grouped(class_counts[JW_CLASS_LINE_F]));
    printf("On profiles 1 to 3 every word that is not accepted faults with `JW_FAULT_UNSUPPORTED_OPCODE` and changes nothing but the fault record.\n\n");
    printf("On profile 4 the %s illegal words raise vector 4, the %s line-A words vector 10 and the %s line-F words vector 11, and in user mode each of the %s privileged words raises vector 8.\n",
           grouped(class_counts[JW_CLASS_ILLEGAL]), grouped(class_counts[JW_CLASS_LINE_A]),
           grouped(class_counts[JW_CLASS_LINE_F]), grouped(class_counts[JW_CLASS_PRIVILEGED]));
    printf("The %s legal or privileged words it does not accept in supervisor mode, RESET among them, still fault with `JW_FAULT_UNSUPPORTED_OPCODE` and change nothing but the fault record.\n",
           grouped(unimplemented4));
    printf("The %s words it adds are covered by %s form rows of `tests/cpu_exceptions.h` besides %s rows for the exception classes, and each added word matches exactly one form row.\n\n",
           grouped(count4 - accepted2), grouped(P4_ADDED_ROWS), grouped(P4_CLASS_ROWS));
    printf("The accepted set is covered by %s form rows: %s pairs of `tests/cpu_pairs.h` and %s further rows, of which %s carry a pinned corpus case and %s a hand-derived vector.\n",
           grouped(evidence_count), grouped((unsigned)PAIRS), grouped(flagged_rows), grouped(corpus), grouped(vector));
    printf("Every accepted word matches a row, every row matches an accepted word, and the classification is the manual-derived table described under Opcode classification in the native contract.\n\n");
    printf("Not-implemented instructions, meaning manual instruction names with at least one legal or privileged word that is not accepted (an instruction listed here may still be partly implemented): ");
    for (i = 0; i < name_count; ++i) printf("%s%s", i ? ", " : "", names[i]);
    printf(".\n\n");
    printf("Not-implemented instructions on profile 4, by the same definition: ");
    for (i = 0; i < name_count4; ++i) printf("%s%s", i ? ", " : "", names4[i]);
    printf(".\n");
}

/* The block for docs/native-contract.md: one list line per leading name, with its
 * distinct operand forms in order of first appearance. */
static void print_forms(void)
{
    const char *leads[MAX_EVIDENCE + 64], *row_names[MAX_EVIDENCE + 64];
    char names[MAX_EVIDENCE + 64][48];
    unsigned lead_count = 0, i, j, k, row_count = 0;
    /* The forms of profiles 2 and 3 come first; the forms only profile 4 takes follow. */
    for (i = 0; i < evidence_count; ++i) row_names[row_count++] = evidence_rows[i].name;
    for (i = 0; i < P4_ADDED_ROWS; ++i) row_names[row_count++] = p4_added_rows[i].name;
    for (i = 0; i < row_count; ++i) {
        const char *name = row_names[i], *space = strchr(name, ' ');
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
        const char *seen[MAX_EVIDENCE + 64];
        printf("- `%s`", leads[j]);
        for (i = 0; i < row_count; ++i) {
            const char *name = row_names[i], *space = strchr(name, ' ');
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

/* The set of words profile 4 accepts in supervisor mode, without the checks and
 * the report of run_profile4 (the generated statements print only the statement). */
static int p4_accepted_set(jw_machine *m, jw_machine *snapshot, jw_machine *before, uint8_t *accepted)
{
    uint32_t word;
    memset(&p4, 0, sizeof(p4));
    p4_modes = 1;
    if (run_mode4(m, snapshot, before, 0)) return 1;
    for (word = 0; word < 65536u; ++word) {
        const jw_opcode_class c = jw_classify_opcode((uint16_t)word);
        accepted[word] = (uint8_t)((c == JW_CLASS_LEGAL || c == JW_CLASS_PRIVILEGED) &&
                                   p4.outcome[0][word] != OUT_UNSUPPORTED);
    }
    return 0;
}

/* The set of words profile 6 accepts, measured by a minimal supervisor-mode sweep.
 * Profile 6 is exceptions-enabled like profile 4, so this mirrors prepare4 without
 * the vector handlers: the sweep only classifies acceptance, not frame delivery. */
static void prepare6(jw_machine *m)
{
    static const uint16_t zero[1] = {0};
    unsigned i;
    set_up(m, 6, zero, 1, 0x2700);
    for (i = 0; i < 8; ++i) m->state.d[i] = 2u * (i + 1);
    for (i = 0; i < 7; ++i) m->state.a[i] = area_base(i);
    m->state.sp = 0x8000;
    m->state.pc = 0x1000;
}

/* One step per word over real RAM, restored from the snapshot each time. A word is
 * accepted when the class table calls it legal or privileged and it did not fault
 * as unsupported; illegal, line-A and line-F words raise a vector and retire, so
 * the class mask is what excludes them, exactly as p4_accepted_set does. */
static int run_profile6_accept(jw_machine *m, jw_machine *snapshot, uint8_t *accepted)
{
    uint32_t word;
    memset(accepted, 0, 65536u);
    prepare6(m);
    memcpy(snapshot, m, sizeof(*snapshot));
    for (word = 0; word < 65536u; ++word) {
        jw_advance_result result;
        const jw_opcode_class c = jw_classify_opcode((uint16_t)word);
        int unsupported;
        memcpy(&m->state, &snapshot->state, sizeof(jw_state));
        store(m, 0x1000, 2, word);
        jw_machine_advance(m, 1, &pressed, &result);
        if (result.status == JW_OK) unsupported = 0;
        else if (result.status == JW_GUEST_FAULT)
            unsupported = m->state.fault == JW_FAULT_UNSUPPORTED_OPCODE;
        else {
            fprintf(stderr, "profile6_step_status: word=%04x status=%d\n",
                    (unsigned)word, (int)result.status);
            return 1;
        }
        accepted[word] = (uint8_t)((c == JW_CLASS_LEGAL || c == JW_CLASS_PRIVILEGED) && !unsupported);
        memcpy(&m->state, &snapshot->state, sizeof(jw_state));
        restore_regions(m, snapshot);
    }
    return 0;
}

/* ---- Agreement -------------------------------------------------------- */

static int run_agreement(int drop_evidence, int misclassify, int grow_profile1, int p4_control,
                         int ratchet_mutate, const char *statement)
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
    /* A profile 4 control needs at most the profile 2 set to compare against; the
     * controls that fail on the class table need none. */
    for (profile = 1; profile <= 3; ++profile) {
        if (p4_control && (profile != 2 || p4_control <= 3)) continue;
        if (run_profile(m, snapshot, before, profile, &results[profile])) return 1;
    }
    if (p4_control) memcpy(&results[3], &results[2], sizeof(results[3]));
    for (word = 0; word < 65536u; ++word)
        if (results[2].accepted[word] != results[3].accepted[word]) {
            fprintf(stderr, "profile_mismatch: word=%04x profiles 2 and 3 disagree\n", (unsigned)word);
            return 1;
        }
    /* The profile 1 to 3 controls do not need the profile 4 run: it has its own. */
    if (!statement && (p4_control || !(drop_evidence || misclassify || grow_profile1))) {
        unsigned accepted4 = 0;
        const int status = run_profile4(m, snapshot, before, results[2].accepted, p4_control, &accepted4);
        if (status) return status;
        (void)accepted4;
        if (p4_control) return 0;     /* the control was not rejected */
        {
            static uint8_t packed[4][JW_RATCHET_BYTES];
            pack_bitmap(results[1].accepted, packed[0]);
            pack_bitmap(results[2].accepted, packed[1]);
            pack_bitmap(results[3].accepted, packed[2]);
            pack_bitmap(p4.accepted, packed[3]);
            if (ratchet_mutate) {
                /* A planted difference between measured and expected: the empty
                 * declared delta must reject it, and the same difference must
                 * pass once declared, so the allowance is proven reachable. */
                uint8_t expected[4][JW_RATCHET_BYTES];
                unsigned declared_zero[4] = {0u, 0u, 0u, 0u};
                unsigned declared_one[4] = {1u, 0u, 0u, 0u};
                uint16_t declared_word[4][JW_DECLARED_DELTA_MAX] = {{0}, {0}, {0}, {0}};
                memcpy(expected, jw_expected_accepted, sizeof(expected));
                packed[0][0] ^= 1u;       /* word 0x0000 of profile 1 now differs */
                if (!ratchet_check(packed[0], expected[0], jw_expected_digest, declared_zero, declared_word[0])) {
                    fprintf(stderr, "ratchet_mutate: the empty declared delta accepted a planted difference\n");
                    return 1;
                }
                if (ratchet_check(packed[0], expected[0], jw_expected_digest, declared_one, declared_word[0])) {
                    fprintf(stderr, "ratchet_mutate: a matching declared delta was rejected\n");
                    return 1;
                }
                return 1;                 /* the empty delta was rejected: the control passes */
            }
            /* The default path only: a control that skips a profile must never
             * compare a partial or stale bitmap. */
            if (!drop_evidence && !misclassify && !grow_profile1) {
                if (ratchet_check(packed[0], jw_expected_accepted[0], jw_expected_digest,
                                  jw_declared_delta_count, jw_declared_delta_words[0])) return 1;
                /* Profile 6 shares profile 4's exceptions-enabled decode set. Assert
                 * the measured sweep against profile 4's committed row and digest
                 * rather than adding a fifth bitmap; the emitter stays four-row. */
                {
                    static uint8_t accepted6[65536], packed6[JW_RATCHET_BYTES];
                    if (run_profile6_accept(m, snapshot, accepted6)) return 1;
                    pack_bitmap(accepted6, packed6);
                    if (memcmp(packed6, jw_expected_accepted[3], JW_RATCHET_BYTES) != 0) {
                        fprintf(stderr, "profile6_ratchet: packed set differs from profile 4\n");
                        return 1;
                    }
                    if (fnv1a64(packed6, JW_RATCHET_BYTES) != jw_expected_digest[3]) {
                        fprintf(stderr, "profile6_ratchet: digest differs from profile 4\n");
                        return 1;
                    }
                }
            }
        }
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
        if (!strcmp(statement, "summary")) {
            static uint8_t accepted4[65536];
            if (p4_accepted_set(m, snapshot, before, accepted4)) return 1;
            print_summary(accepted1, accepted2, privileged_accepted, unimplemented, results[2].accepted, accepted4);
        }
        else if (!strcmp(statement, "ratchet")) {
            static uint8_t accepted4[65536];
            if (p4_accepted_set(m, snapshot, before, accepted4)) return 1;
            print_ratchet(results[1].accepted, results[2].accepted, results[3].accepted, accepted4);
        }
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
    int flip = 0, drop = 0, mis = 0, grow = 0, p4_control = 0, ratchet_mutate = 0;
    const char *statement = NULL;
    if (argc > 3) { fprintf(stderr, "usage\n"); return 2; }
    if (argc >= 2) {
        if (!strcmp(argv[1], "--flip-class")) flip = 1;
        else if (!strcmp(argv[1], "--drop-evidence")) drop = 1;
        else if (!strcmp(argv[1], "--misclassify")) mis = 1;
        else if (!strcmp(argv[1], "--grow-profile1")) grow = 1;
        else if (!strcmp(argv[1], "--p4-flip-class")) p4_control = 1;
        else if (!strcmp(argv[1], "--p4-misclassify")) p4_control = 2;
        else if (!strcmp(argv[1], "--p4-wrong-vector")) p4_control = 3;
        else if (!strcmp(argv[1], "--p4-drop-evidence")) p4_control = 4;
        else if (!strcmp(argv[1], "--p4-drop-class-row")) p4_control = 5;
        else if (!strcmp(argv[1], "--ratchet-mutate")) ratchet_mutate = 1;
        else if (!strcmp(argv[1], "--statement") && argc == 3) statement = argv[2];
        else { fprintf(stderr, "usage\n"); return 2; }
    }
    if (statement && strcmp(statement, "summary") && strcmp(statement, "forms") && strcmp(statement, "ratchet")) {
        fprintf(stderr, "usage: --statement summary|forms|ratchet\n");
        return 2;
    }
    if (flip) jw_classify_flip(spots[0].word);
    if (class_mode()) return 1;
    (void)xrows; (void)xfails; (void)xrefusals; (void)xillegal; (void)xmove_sr_refused;
    return run_agreement(drop, mis, grow, p4_control, ratchet_mutate, statement);
}
