/* Hand-derived vectors for the instruction forms added by the integer breadth
 * work, run on profiles 1 to 3 over real RAM. Expected values come from the
 * Motorola M68000 Family Programmer's Reference Manual (M68000PRM) section 4
 * (instruction details); each group cites its section and none of them is
 * taken from the decoder. Profiles 2 and 3 must produce the stated change and
 * no other; the diagnostic profile refuses the form and changes nothing.
 * A coverage loop then requires a row for every vector form of the form table.
 *
 * usage: jw-test-cpu-breadth [--expect-wrong | --drop-form]
 * Both flags are negative controls and must exit 1. */
#include "cpu_rows.h"
#include "cpu_breadth.h"

/* Every base register starts as set in cpu_rows.h; the condition codes start
 * from 0x271f (X N Z V C all set) unless a row says otherwise, so each effect
 * on a flag is visible. */
static const row rows[] = {
    /* EXT, PRM section 4: sign-extend the low byte of Dn to a word (EXT.W) or the
     * low word to a long (EXT.L). N and Z come from the sized result, V and C are
     * cleared and X is not affected. */
    {.name = "ext.w D0, negative byte keeps the upper word", .diagnostic = OPCODE,
     .words = {0x4880}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs = {{D0, 0x11223380}}, .regs_after = {{D0, 0x1122ff80}}},
    {.name = "ext.w D0, positive byte", .diagnostic = OPCODE,
     .words = {0x4880}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs = {{D0, 0x1122337f}}, .regs_after = {{D0, 0x1122007f}}},
    {.name = "ext.w D0, zero byte sets Z from the word although the upper word is nonzero", .diagnostic = OPCODE,
     .words = {0x4880}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs = {{D0, 0x11223300}}, .regs_after = {{D0, 0x11220000}}},
    {.name = "ext.w D0 keeps X clear and clears V and C", .diagnostic = OPCODE,
     .words = {0x4880}, .sr = 0x270f, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs = {{D0, 0x11223380}}, .regs_after = {{D0, 0x1122ff80}}},
    {.name = "ext.w D7 ignores bit 15 of the source word", .diagnostic = OPCODE,
     .words = {0x4887}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs_after = {{D7, 0}}},
    {.name = "ext.w D6 leaves a set bit 31 and sets Z from the word", .diagnostic = OPCODE,
     .words = {0x4886}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002},
    {.name = "ext.l D1, negative word", .diagnostic = OPCODE,
     .words = {0x48c1}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs = {{D1, 0x55668000}}, .regs_after = {{D1, 0xffff8000}}},
    {.name = "ext.l D1, positive word", .diagnostic = OPCODE,
     .words = {0x48c1}, .sr = 0x271f, .sr_after = 0x2710, .pc_after = 0x1002,
     .regs = {{D1, 0x55667fff}}, .regs_after = {{D1, 0x00007fff}}},
    {.name = "ext.l D1, zero word sets Z", .diagnostic = OPCODE,
     .words = {0x48c1}, .sr = 0x271f, .sr_after = 0x2714, .pc_after = 0x1002,
     .regs = {{D1, 0x55660000}}, .regs_after = {{D1, 0}}},
    {.name = "ext.l D4 keeps X clear", .diagnostic = OPCODE,
     .words = {0x48c4}, .sr = 0x2700, .sr_after = 0x2708, .pc_after = 0x1002,
     .regs_after = {{D4, 0xffffff00}}},
    {.name = "ext.l D7", .diagnostic = OPCODE,
     .words = {0x48c7}, .sr = 0x271f, .sr_after = 0x2718, .pc_after = 0x1002,
     .regs_after = {{D7, 0xffff8000}}},
};

/* Near misses that must fault in every profile: EXT accepts only the register
 * form, so the other effective-address codes of these opcodes stay refused (the
 * address-register code is invalid and the memory codes belong to MOVEM). */
static const uint16_t unlisted[] = {
    0x4888, 0x48c8,                 /* An codes of EXT.W and EXT.L */
    0x48a8, 0x48e8, 0x48d0, 0x4890, /* MOVEM d16(An) and (An) forms */
};

/* A part-way failure commits nothing and reports the first failing address. */
static const failure failures[] = {
    {.name = "ext.w whose successor is outside RAM", .words = {0x4880}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
    {.name = "ext.l whose successor is outside RAM", .words = {0x48c0}, .pc = 0x1ffffe,
     .fault = JW_FAULT_ADDRESS, .address = 0x200000},
};

/* --expect-wrong and --drop-form are negative controls; each must exit 1. */
int main(int argc, char **argv)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
    jw_machine *m = NULL, *other = malloc(sizeof(*other));
    uint32_t profile;
    size_t i, j;
    int covered[BREADTH_FORMS] = {0};
    int expect_wrong = argc == 2 && !strcmp(argv[1], "--expect-wrong");
    int drop_form = argc == 2 && !strcmp(argv[1], "--drop-form");
    int dropped = -1;
    CHECK(argc == 1 || expect_wrong || drop_form);
    CHECK(other && jw_machine_create(&config, &m) == JW_OK);
    for (j = 0; drop_form && j < BREADTH_FORMS; ++j)
        if ((breadth_forms[j].flags & FORM_VECTOR) && !(breadth_forms[j].flags & FORM_PENDING)) {
            dropped = (int)j;
            break;
        }
    CHECK(!drop_form || dropped >= 0);
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]); ++i) {
        row checked = rows[i];
        if (drop_form && breadth_matches(&breadth_forms[dropped], checked.words[0])) continue;
        if (expect_wrong && !i) ++checked.regs_after[0].value;
        for (profile = 1; profile <= 3; ++profile)
            if (run_row(m, other, &checked, profile)) {
                if (expect_wrong && !i) fprintf(stderr, "wrong_expectation\n");
                fprintf(stderr, "row \"%s\" profile %lu: fault=%lu at %08lx pc=%08lx sr=%04lx\n", checked.name,
                        (unsigned long)profile, (unsigned long)m->state.fault,
                        (unsigned long)m->state.fault_address, (unsigned long)m->state.pc,
                        (unsigned long)m->state.sr);
                return 1;
            }
        for (j = 0; j < BREADTH_FORMS; ++j)
            covered[j] |= breadth_matches(&breadth_forms[j], checked.words[0]);
    }
    for (j = 0; j < BREADTH_FORMS; ++j)
        if ((breadth_forms[j].flags & FORM_VECTOR) && !(breadth_forms[j].flags & FORM_PENDING) && !covered[j]) {
            fprintf(stderr, "form_uncovered %s\n", breadth_forms[j].name);
            return 1;
        }
    for (i = 0; i < sizeof(unlisted)/sizeof(unlisted[0]); ++i)
        for (profile = 1; profile <= 3; ++profile) {
            set_up(m, profile, &unlisted[i], 1, 0x271f);
            if (failed_atomic(m, other, JW_FAULT_UNSUPPORTED_OPCODE)) {
                fprintf(stderr, "unlisted %04x profile %lu\n", (unsigned)unlisted[i], (unsigned long)profile);
                return 1;
            }
        }
    for (profile = 2; profile <= 3; ++profile)
        for (i = 0; i < sizeof(failures)/sizeof(failures[0]); ++i)
            if (run_failure(m, other, &failures[i], profile)) {
                fprintf(stderr, "failure \"%s\" profile %lu: fault=%lu at %08lx\n", failures[i].name,
                        (unsigned long)profile, (unsigned long)m->state.fault,
                        (unsigned long)m->state.fault_address);
                return 1;
            }
    jw_machine_destroy(m);
    free(other);
    return 0;
}
