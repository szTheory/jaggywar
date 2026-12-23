/* Profile 4 (guest-visible exceptions): the profile surface, its lifecycle
 * across profiles, and the identity differential showing that profile 4 runs
 * every exception-free program exactly as profile 2 does.
 *
 * Default mode (no arguments) checks the surface, the lifecycle, the
 * hand-derived exception rows and the delivery failures.
 * --expect-wrong, --wrong-vector and --partial-commit are negative controls of
 * the exception rows (also --wrong-chk-flags and --wrong-refusal); each must exit 1 with its marker.
 * --wrong-stack, --wrong-privilege and --misclassify-privileged are controls of the user-mode rows
 * and of the privileged-word predicate; --wrong-pc is a control of the line-A row and
 * --wrong-interrupt-stack of the interrupt rows.
 * --identity CATCH COLORCARD runs the differential over two guest envelopes.
 * --expect-wrong-identity CATCH COLORCARD corrupts the profile 4 copy and must
 * exit 1 with the marker identity_mismatch (a negative control). */
#include "jaggywar/jaggywar.h"
#include "cpu_exceptions.h"
#include "opcode_classes.h"
#include "legality.h"

static void put32(uint8_t *p, uint32_t n)
{ p[0] = (uint8_t)(n >> 24); p[1] = (uint8_t)(n >> 16); p[2] = (uint8_t)(n >> 8); p[3] = (uint8_t)n; }
static void put16(uint8_t *p, uint32_t n)
{ p[0] = (uint8_t)(n >> 8); p[1] = (uint8_t)n; }
static void put32le(uint8_t *p, uint32_t n)
{ p[0] = (uint8_t)n; p[1] = (uint8_t)(n >> 8); p[2] = (uint8_t)(n >> 16); p[3] = (uint8_t)(n >> 24); }

/* MOVEQ #5,D0 then STOP #$2700, as an envelope naming `profile`. */
#define SMALL_BYTES 38u
static void small_envelope(uint8_t *bytes, uint32_t profile)
{
    memset(bytes, 0, SMALL_BYTES);
    memcpy(bytes, "JGD1", 4);
    put16(bytes + 4, 1); put16(bytes + 6, 32);
    put32(bytes + 8, profile); put32(bytes + 12, 0x1000);
    put32(bytes + 16, 0x1000); put32(bytes + 20, 0x200000);
    put32(bytes + 24, 6);
    put16(bytes + 32, 0x7005); put16(bytes + 34, 0x4e72); put16(bytes + 36, 0x2700);
}

static int surface(void)
{
    jw_profile profile;
    jw_machine *machine = NULL;
    jw_state state;
    uint8_t image[SMALL_BYTES];
    jw_advance_result result;
    jw_input input = {{0, 0}};
    jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS};

    CHECK(JW_API_VERSION == 3);
    CHECK(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS == 4);
    CHECK(JW_FAULT_NONE == 0 && JW_FAULT_UNSUPPORTED_OPCODE == 1 && JW_FAULT_ADDRESS == 2 &&
          JW_FAULT_STATUS == 3 && JW_FAULT_DEVICE == 4 && JW_FAULT_DIVIDE_BY_ZERO == 5);
    CHECK(JW_FAULT_EXCEPTION_DELIVERY == 6);

    CHECK(jw_profile_query(4, &profile) == JW_OK);
    CHECK(profile.profile_id == 4);
    CHECK(strcmp(profile.name, "jaggywar-development-direct-load-exceptions") == 0);
    CHECK(profile.max_video_width == 160 && profile.max_video_height == 120);
    CHECK(profile.execution_available == 1 && profile.video_available == 1 && profile.audio_available == 1);
    CHECK(jw_profile_query(6, &profile) == JW_UNSUPPORTED_PROFILE);

    CHECK(jw_machine_create(&config, &machine) == JW_OK && machine);
    CHECK(jw_machine_inspect(machine, &state) == JW_OK && state.inactive_sp == 0);
    small_envelope(image, 4);
    CHECK(jw_machine_load(machine, image, sizeof(image)) == JW_OK);
    CHECK(jw_machine_inspect(machine, &state) == JW_OK && state.inactive_sp == 0);
    CHECK(jw_machine_advance(machine, 10, &input, &result) == JW_OK);
    CHECK(jw_machine_inspect(machine, &state) == JW_OK);
    CHECK(state.d[0] == 5 && state.stopped == 1 && state.fault == JW_FAULT_NONE && state.inactive_sp == 0);
    CHECK(jw_machine_reset(machine) == JW_OK);
    CHECK(jw_machine_inspect(machine, &state) == JW_OK && state.inactive_sp == 0 && state.d[0] == 0);
    jw_machine_destroy(machine);

    /* The same program behaves the same on profile 2. */
    {
        jw_machine *two = NULL, *four = NULL;
        jw_config c2 = {JW_API_VERSION, 2}, c4 = {JW_API_VERSION, 4};
        jw_advance_result r2, r4;
        CHECK(jw_machine_create(&c2, &two) == JW_OK && jw_machine_create(&c4, &four) == JW_OK);
        small_envelope(image, 2);
        CHECK(jw_machine_load(two, image, sizeof(image)) == JW_OK);
        small_envelope(image, 4);
        CHECK(jw_machine_load(four, image, sizeof(image)) == JW_OK);
        CHECK(jw_machine_advance(two, 10, &input, &r2) == JW_OK);
        CHECK(jw_machine_advance(four, 10, &input, &r4) == JW_OK);
        CHECK(r2.stop_reason == r4.stop_reason && r2.actual_steps == r4.actual_steps &&
              r2.retired_instructions == r4.retired_instructions);
        /* Every machine field, device output and RAM byte matches once the
         * profile id of a scratch copy is set to the other profile. */
        {
            jw_machine *scratch = malloc(sizeof(*scratch));
            CHECK(scratch);
            memcpy(scratch, four, sizeof(*scratch));
            scratch->profile_id = 2;
            CHECK(same_machine(two, scratch));
            scratch->state.inactive_sp = 1;
            CHECK(!same_machine(two, scratch));
            free(scratch);
        }
        jw_machine_destroy(two);
        jw_machine_destroy(four);
    }
    return 0;
}

/* A profile 4 instance refuses envelopes naming profiles 1 to 3, and instances
 * of profiles 1 to 3 refuse an envelope naming profile 4. Every cross pair of
 * the four profiles is refused. */
static int lifecycle(void)
{
    uint32_t instance, named;
    uint8_t image[SMALL_BYTES];
    for (instance = 1; instance <= 4; ++instance) {
        for (named = 1; named <= 4; ++named) {
            jw_machine *machine = NULL;
            jw_state state;
            jw_config config = {JW_API_VERSION, instance};
            jw_status status;
            CHECK(jw_machine_create(&config, &machine) == JW_OK);
            small_envelope(image, named);
            status = jw_machine_load(machine, image, sizeof(image));
            if (named == instance) {
                CHECK(status == JW_OK);
                CHECK(jw_machine_inspect(machine, &state) == JW_OK && state.content == JW_LOADED);
            } else {
                CHECK(status == JW_UNSUPPORTED_PROFILE);
                CHECK(jw_machine_inspect(machine, &state) == JW_OK && state.content != JW_LOADED);
            }
            jw_machine_destroy(machine);
        }
    }
    return 0;
}

/* The identity differential. */
typedef struct {
    jw_machine *two, *four, *scratch;
} pair;

static int same_output(const jw_advance_result *a, const jw_advance_result *b)
{
    size_t y;
    if (a->status != b->status || a->stop_reason != b->stop_reason || a->actual_steps != b->actual_steps ||
        a->retired_instructions != b->retired_instructions || a->interrupt_entries != b->interrupt_entries ||
        a->idle_ticks != b->idle_ticks || a->virtual_ticks != b->virtual_ticks) return 0;
    if (a->video.valid != b->video.valid) return 0;
    if (a->video.valid) {
        if (a->video.width != b->video.width || a->video.height != b->video.height ||
            a->video.stride_pixels != b->video.stride_pixels || a->video.field_index != b->video.field_index ||
            a->video.interlaced != b->video.interlaced || a->video.format != b->video.format) return 0;
        for (y = 0; y < a->video.height; ++y)
            if (memcmp(a->video.pixels + y * a->video.stride_pixels, b->video.pixels + y * b->video.stride_pixels,
                       a->video.width * sizeof(uint32_t))) return 0;
    }
    if (a->audio.valid != b->audio.valid) return 0;
    if (a->audio.valid) {
        if (a->audio.frames != b->audio.frames || a->audio.channels != b->audio.channels ||
            a->audio.sample_rate != b->audio.sample_rate || a->audio.format != b->audio.format) return 0;
        if (a->audio.frames &&
            memcmp(a->audio.samples, b->audio.samples, a->audio.frames * a->audio.channels * sizeof(int16_t))) return 0;
    }
    return 1;
}

static int read_file(const char *path, uint8_t *bytes, size_t capacity, size_t *size)
{
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    *size = fread(bytes, 1, capacity, file);
    if (ferror(file) || !feof(file)) { fclose(file); return 0; }
    return fclose(file) == 0 && *size > 32;
}

/* Returns 0 when the pair stays equal for the whole schedule. A mismatch prints
 * identity_mismatch with the chunk index. inject_after names a chunk after which
 * one RAM byte of the profile 4 instance is flipped (negative control), or is
 * zero for none. */
static int run_identity(const char *path, unsigned inject_after)
{
    static const uint32_t schedule[] = {1, 7, 100, 4096};
    static const uint32_t presses[] = {0, JW_PAD_A, JW_PAD_LEFT, 0, JW_PAD_RIGHT | JW_PAD_B, JW_PAD_A | JW_PAD_RIGHT, 0, JW_PAD_UP};
    uint8_t *image = malloc((size_t)JW_MAX_CONTENT_BYTES + 1), *patched = malloc((size_t)JW_MAX_CONTENT_BYTES + 1);
    size_t size;
    pair p = {0};
    uint64_t total = 0;
    unsigned chunk = 0;
    jw_config c2 = {JW_API_VERSION, 2}, c4 = {JW_API_VERSION, 4};
    CHECK(image && patched);
    CHECK(read_file(path, image, (size_t)JW_MAX_CONTENT_BYTES + 1, &size));
    memcpy(patched, image, size);
    put32(patched + 8, 4);
    CHECK(jw_machine_create(&c2, &p.two) == JW_OK && jw_machine_create(&c4, &p.four) == JW_OK);
    p.scratch = malloc(sizeof(*p.scratch));
    CHECK(p.scratch);
    CHECK(jw_machine_load(p.two, image, size) == JW_OK);
    CHECK(jw_machine_load(p.four, patched, size) == JW_OK);
    while (total < 1000000u) {
        jw_input input;
        jw_advance_result r2, r4;
        uint32_t steps = schedule[chunk % 4];
        input.pads[0] = presses[(chunk / 4) % 8];
        input.pads[1] = presses[(chunk / 4 + 3) % 8];
        (void)jw_machine_advance(p.two, steps, &input, &r2);
        (void)jw_machine_advance(p.four, steps, &input, &r4);
        memcpy(p.scratch, p.four, sizeof(*p.scratch));
        p.scratch->profile_id = 2;
        if (!same_output(&r2, &r4) || !same_machine(p.two, p.scratch)) {
            fprintf(stderr, "identity_mismatch chunk=%u steps=%llu\n", chunk, (unsigned long long)total);
            return 1;
        }
        total += r2.actual_steps;
        ++chunk;
        if (r2.actual_steps == 0) break;
        if (inject_after && chunk == inject_after) p.four->ram[0x1ff000] ^= 1u;
    }
    CHECK(chunk > 8 && total > 0);
    printf("identity_ok chunks=%u steps=%llu\n", chunk, (unsigned long long)total);
    jw_machine_destroy(p.two);
    jw_machine_destroy(p.four);
    free(p.scratch);
    free(image);
    free(patched);
    return 0;
}

/* The hand-derived exception rows and the delivery failures, on profile 4. */
static int exception_rows(jw_machine *m, jw_machine *other)
{
    size_t i;
    for (i = 0; i < sizeof(xrows)/sizeof(xrows[0]); ++i)
        if (run_xrow(m, other, &xrows[i], 4)) { fprintf(stderr, "row \"%s\"\n", xrows[i].name); return 1; }
    for (i = 0; i < sizeof(xfails)/sizeof(xfails[0]); ++i)
        if (run_xfail(m, other, &xfails[i], 4)) { fprintf(stderr, "failure \"%s\"\n", xfails[i].name); return 1; }
    return run_refusals(m, other);
}

/* AERR-01 end to end on profile 5: the measured odd MOVEM.L d16(A4) long read
 * delivers the 14-byte group-0 frame and the handler discards the extra eight
 * bytes and RTEs to the stacked PC. Instruction at $1000: MOVEM.L d16(A4),regs
 * with displacement 1 and mask D1; A4 $1800, so the effective address is
 * $1801 and the first transfer is refused. The decode has consumed both
 * extension words, so the stacked PC is $1006 (first word + 6). The frame at
 * $8000-14 = $7FF2, in MC68000UM Fig. 6-7 memory order: status word $0015
 * (R/W=1 read, I/N=0, FC=5 supervisor), access address $00001801, instruction
 * register $4CEC, stacked SR $2700, stacked PC $00001006. The handler at $2000
 * is ADDQ.L #8,SP then RTE, which resumes at $1006 (MOVEQ #5,D0). D1 keeps its
 * base value: the refused transfer set no register. */
static int aerr_tracer(void)
{
    static const uint16_t words[3] = {0x4cec, 0x0001, 0x0002};
    static const uint8_t frame[14] = {0x00, 0x15, 0x00, 0x00, 0x18, 0x01, 0x4c, 0xec,
                                      0x27, 0x00, 0x00, 0x00, 0x10, 0x06};
    jw_machine *m = NULL;
    jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_advance_result result;
    CHECK(jw_machine_create(&config, &m) == JW_OK);
    set_up(m, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, words, 3, 0x2700);
    *register_field(&m->state, A4) = 0x1800;
    m->state.sp = 0x8000;
    store(m, 0x0c, 4, 0x2000);          /* vector 3 slot */
    store(m, 0x2000, 2, 0x508f);        /* ADDQ.L #8,SP */
    store(m, 0x2002, 2, 0x4e73);        /* RTE */
    store(m, 0x1006, 2, 0x7005);        /* MOVEQ #5,D0 */
    CHECK(jw_machine_advance(m, 1, &pressed, &result) == JW_OK && result.retired_instructions == 1);
    CHECK(m->state.fault == JW_FAULT_NONE && m->state.pc == 0x2000 && m->state.sp == 0x7ff2 &&
          m->state.sr == 0x2700);
    CHECK(!memcmp(m->ram + 0x7ff2, frame, sizeof(frame)));
    CHECK(jw_machine_advance(m, 3, &pressed, &result) == JW_OK && result.retired_instructions == 3);
    CHECK(m->state.fault == JW_FAULT_NONE && m->state.pc == 0x1008 && m->state.sp == 0x8000);
    CHECK(m->state.d[0] == 5 && m->state.d[1] == base_d[1]);
    printf("aerr tracer: odd MOVEM.L read delivers 14 bytes, resumes at %x with D0 %u\n",
           (unsigned)m->state.pc, (unsigned)m->state.d[0]);
    jw_machine_destroy(m);
    return 0;
}


/* The AERR-01 field and edge rows on profile 5, then TRAP #3 on the same
 * profile to prove a non-vector-3 exception keeps its six-byte frame. */
static int run_aerr_rows(jw_machine *m, jw_machine *other)
{
    size_t i;
    for (i = 0; i < sizeof(aerr_rows)/sizeof(aerr_rows[0]); ++i)
        if (run_aerr_row(m, other, &aerr_rows[i])) {
            fprintf(stderr, "aerr row \"%s\"\n", aerr_rows[i].name);
            return 1;
        }
    for (i = 0; i < sizeof(aerr_fails)/sizeof(aerr_fails[0]); ++i)
        if (run_aerr_fail(m, other, &aerr_fails[i])) {
            fprintf(stderr, "aerr failure \"%s\"\n", aerr_fails[i].name);
            return 1;
        }
    if (run_xrow(m, other, &xrows[0], JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM)) {
        fprintf(stderr, "aerr: TRAP #3 six-byte frame on profile 5\n");
        return 1;
    }
    return 0;
}

/* Standard FNV-1a 64, the same change detector the accepted-set ratchet uses. */
#define JW_FNV1A64_OFFSET 14695981039346656037ull
#define JW_FNV1A64_PRIME 1099511628211ull
static uint64_t fnv1a64(const uint8_t *bytes, size_t length)
{
    uint64_t hash = JW_FNV1A64_OFFSET;
    size_t i;
    for (i = 0; i < length; ++i) { hash ^= bytes[i]; hash *= JW_FNV1A64_PRIME; }
    return hash;
}

/* The fault record and the state it left, as 29 little-endian uint32_t fields:
 * fault, fault_processor, fault_pc, fault_address, fault_opcode,
 * fault_opcode_valid, pc, sp, inactive_sp, sr, d[0..7], a[0..6], stopped,
 * total_steps, retired_instructions, interrupt_entries. The `wrong` flag flips
 * the low byte of the serialized fault_address so a control can prove the
 * comparison is able to fail. */
static uint64_t fault_record_digest(const jw_state *s, int wrong)
{
    uint8_t buf[29 * 4];
    uint32_t field[29];
    unsigned i, k = 0;
    field[0] = (uint32_t)s->fault; field[1] = s->fault_processor; field[2] = s->fault_pc;
    field[3] = s->fault_address; field[4] = s->fault_opcode; field[5] = s->fault_opcode_valid;
    field[6] = s->pc; field[7] = s->sp; field[8] = s->inactive_sp; field[9] = s->sr;
    for (i = 0; i < 8; ++i) field[10 + i] = s->d[i];
    for (i = 0; i < 7; ++i) field[18 + i] = s->a[i];
    field[25] = s->stopped; field[26] = (uint32_t)s->total_steps;
    field[27] = (uint32_t)s->retired_instructions; field[28] = (uint32_t)s->interrupt_entries;
    for (i = 0; i < 29; ++i) { put32le(buf + k, field[i]); k += 4; }
    if (wrong) buf[12] ^= 1u;
    return fnv1a64(buf, sizeof(buf));
}

/* One odd access on a machine created with the profile-4 config and then set
 * up for `profile` must keep the pre-change fault record. Profile 1 has no
 * development decode, so it runs the absolute-long form. */
static int digest_case(jw_machine *m, uint32_t profile, uint64_t *digest)
{
    static const uint16_t read[1] = {0x2010};                       /* MOVE.L (A0),D0 */
    static const uint16_t read_long[3] = {0x2039, 0x0000, 0x1801};  /* MOVE.L 0x1801.L,D0 */
    jw_advance_result result;
    if (profile == 1) set_up(m, profile, read_long, 3, 0x2700);
    else {
        set_up(m, profile, read, 1, 0x2700);
        *register_field(&m->state, A0) = 0x1801;
    }
    CHECK(jw_machine_advance(m, 1, &pressed, &result) == JW_GUEST_FAULT && !result.actual_steps);
    CHECK(m->state.fault == JW_FAULT_ADDRESS && m->state.fault_address == 0x1801 &&
          m->state.fault_opcode == (profile == 1 ? 0x2039u : 0x2010u) && m->state.fault_opcode_valid == 1);
    *digest = fault_record_digest(&m->state, 0);
    return 0;
}

/* Profiles 1-4 stay byte-identical: the odd access keeps JW_FAULT_ADDRESS and
 * the fault record matches a digest captured from the pre-change tree at HEAD
 * 0586e5f, before any Plan 62-01 src/ change, with exactly this serialization.
 * The Plan 62-01 conversion is gated on profile id 5, so these records must not
 * move. The accepted-set ratchets (2,733 / 31,798 / 31,798 / 32,359) are the
 * independent byte-identity evidence for the corpus; the control
 * --wrong-aerr-digest flips one serialized byte and must fail. */
static int aerr_digest(jw_machine *m)
{
    static const uint64_t pinned[4] = {0xf9736191805b4566ull, 0x8bbf00e78a82231eull,
                                       0x8bbf00e78a82231eull, 0x8bbf00e78a82231eull};
    uint32_t profile;
    for (profile = 1; profile <= 4; ++profile) {
        uint64_t digest = 0;
        if (digest_case(m, profile, &digest)) { fprintf(stderr, "aerr digest profile %u\n", (unsigned)profile); return 1; }
        if (digest != pinned[profile - 1]) {
            fprintf(stderr, "aerr digest profile %u: %016llx\n", (unsigned)profile, (unsigned long long)digest);
            return 1;
        }
    }
    printf("aerr digest: profiles 1-4 match the pre-change fault records\n");
    return 0;
}

/* Determinism across reset, replay and work-step partition. The program is
 * loaded from a JGD1 image, not set_up: jw_machine_reset clears RAM and restores
 * only the loaded payload, so a set_up machine has no program after a reset and
 * a reset/replay assertion on it would be vacuous. The program installs vector
 * slot 3 inside the loaded image (the slot itself is not in the payload, so a
 * reset zeroes it and the program reinstalls it), reads an odd long, and the
 * handler discards the eight extra group-0 bytes and RTEs to the stacked PC.
 *   0x1000 MOVE.L #0x1100,0xC.L   0x23fc 00001100 0000000c
 *   0x100a LEA 0x1801.L,A0        0x41f9 00001801
 *   0x1010 MOVE.L (A0),D1         0x2210   (the faulting read; stacked PC 0x1012)
 *   0x1012 MOVEQ #5,D0            0x7005
 *   0x1014 STOP #$2700            0x4e72 2700
 *   0x1100 ADDQ.L #8,SP; RTE      0x508f 4e73 */
#define AERR_DET_PAYLOAD 0x104u
static void aerr_det_envelope(uint8_t *bytes)
{
    memset(bytes, 0, 32 + AERR_DET_PAYLOAD);
    memcpy(bytes, "JGD1", 4);
    put16(bytes + 4, 1); put16(bytes + 6, 32);
    put32(bytes + 8, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    put32(bytes + 12, 0x1000); put32(bytes + 16, 0x1000); put32(bytes + 20, 0x200000);
    put32(bytes + 24, AERR_DET_PAYLOAD);
    put16(bytes + 32 + 0x00, 0x23fc);
    put32(bytes + 32 + 0x02, 0x00001100);
    put32(bytes + 32 + 0x06, 0x0000000c);
    put16(bytes + 32 + 0x0a, 0x41f9);
    put32(bytes + 32 + 0x0c, 0x00001801);
    put16(bytes + 32 + 0x10, 0x2210);
    put16(bytes + 32 + 0x12, 0x7005);
    put16(bytes + 32 + 0x14, 0x4e72);
    put16(bytes + 32 + 0x16, 0x2700);
    put16(bytes + 32 + 0x100, 0x508f);
    put16(bytes + 32 + 0x102, 0x4e73);
}

/* Load the image and run to the STOP in chunks of `chunk` steps. */
static int aerr_det_load(jw_machine *m)
{
    uint8_t image[32 + AERR_DET_PAYLOAD];
    aerr_det_envelope(image);
    CHECK(jw_machine_load(m, image, sizeof(image)) == JW_OK);
    return 0;
}

static int aerr_det_advance(jw_machine *m, uint32_t chunk)
{
    jw_input input = {{0, 0}};
    jw_advance_result result;
    unsigned rounds = 0;
    do {
        CHECK(jw_machine_advance(m, chunk, &input, &result) == JW_OK);
        CHECK(++rounds < 1000000u);
    } while (result.stop_reason != JW_STOP_WAITING);
    return 0;
}

static int aerr_det_run(jw_machine *m, uint32_t chunk)
{
    CHECK(!aerr_det_load(m));
    return aerr_det_advance(m, chunk);
}

static int aerr_determinism(void)
{
    static const uint32_t chunks[] = {1, 17, 257, 1000000};
    jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_machine *whole = NULL, *m = NULL;
    size_t i;
    CHECK(jw_machine_create(&config, &whole) == JW_OK && jw_machine_create(&config, &m) == JW_OK);
    CHECK(!aerr_det_run(whole, 1000000));
    CHECK(whole->state.fault == JW_FAULT_NONE && whole->state.d[0] == 5 && whole->state.d[1] == 0 &&
          whole->state.a[0] == 0x1801 && whole->state.stopped == 1 && whole->state.pc == 0x1018 &&
          whole->state.sp == 0x200000);
    for (i = 0; i < sizeof(chunks)/sizeof(chunks[0]); ++i) {
        CHECK(!aerr_det_run(m, chunks[i]));
        CHECK(same_machine(m, whole));
        /* A reset clears RAM but restores the loaded payload, so the replay
         * (with no reload) reinstalls slot 3 and reaches the same machine. */
        if (chunks[i] == 257) {
            CHECK(jw_machine_reset(m) == JW_OK);
            CHECK(!aerr_det_advance(m, 257));
            CHECK(same_machine(m, whole));
        }
    }
    printf("aerr determinism: chunks 1, 17, 257 and 1000000 and a reset replay all reach the same machine\n");
    jw_machine_destroy(whole);
    jw_machine_destroy(m);
    return 0;
}

/* AERR-02 end to end on profile 5. Program A: the measured odd long write is
 * delivered, the handler discards the eight extra group-0 bytes and RTEs to the
 * stacked PC, and the aborted write commits no memory or register effect. The
 * manual's RTE pops only the six-byte SR + PC frame (MC68000UM section 6.3.9.1),
 * so a handler that does not need the group-0 fields discards them and resumes.
 * Program B: the handler repairs the base register and rewrites the stacked PC
 * so the faulting instruction re-executes. The emulator does not complete or
 * retry the aborted access on its own; the handler chose to re-execute. */
static int aerr_programs(jw_machine *m)
{
    jw_advance_result result;
    /* Program A: MOVE.L D0,(A0) at $1000 with A0 odd; MOVEQ #5,D0 at $1002;
     * STOP #$2700 at $1004. The STOP makes the run terminate: without it the
     * resumed MOVEQ would fall through zeroed RAM to the handler at $1100,
     * whose RTE would pop a zero status register and fault. */
    {
        static const uint16_t words[4] = {0x2080, 0x7005, 0x4e72, 0x2700};
        set_up(m, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, words, 4, 0x2700);
        *register_field(&m->state, A0) = 0x1801;
        *register_field(&m->state, D0) = 0xcafebabe;
        m->state.sp = 0x8000;
        store(m, 0x0c, 4, 0x1100);      /* vector 3 slot */
        store(m, 0x1100, 2, 0x508f);    /* ADDQ.L #8,SP */
        store(m, 0x1102, 2, 0x4e73);    /* RTE */
        CHECK(jw_machine_advance(m, 1, &pressed, &result) == JW_OK && result.retired_instructions == 1);
        CHECK(m->state.fault == JW_FAULT_NONE && m->state.pc == 0x1100 && m->state.sp == 0x7ff2);
        CHECK(jw_machine_advance(m, 10, &pressed, &result) == JW_OK);
        CHECK(m->state.fault == JW_FAULT_NONE && m->state.pc == 0x1008 && m->state.stopped == 1);
        CHECK(m->state.d[0] == 5 && m->state.sp == 0x8000);
        CHECK(!m->ram[0x1800] && !m->ram[0x1801] && !m->ram[0x1802] && !m->ram[0x1803]);
    }
    /* Program B: MOVE.L (A0),D1 at $1000 with A0 odd; STOP #$2700 at $1002.
     * The handler LEA 0x1800.L,A0 repairs the base, ADDQ.L #8,SP discards the
     * eight extra bytes, MOVE.L #0x1000,2(SP) redirects the stacked PC to the
     * faulting instruction, and RTE re-executes it deliberately at the even
     * address. */
    {
        static const uint16_t words[4] = {0x2210, 0x4e72, 0x2700, 0};
        set_up(m, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, words, 4, 0x2700);
        *register_field(&m->state, A0) = 0x1801;
        m->state.sp = 0x8000;
        store(m, 0x1800, 4, 0xdeadbeef);
        store(m, 0x0c, 4, 0x1100);      /* vector 3 slot */
        store(m, 0x1100, 2, 0x41f9);    /* LEA 0x1800.L,A0 */
        store(m, 0x1102, 4, 0x00001800);
        store(m, 0x1106, 2, 0x508f);    /* ADDQ.L #8,SP */
        store(m, 0x1108, 2, 0x2f7c);    /* MOVE.L #0x1000,2(SP) */
        store(m, 0x110a, 4, 0x00001000);
        store(m, 0x110e, 2, 0x0002);
        store(m, 0x1110, 2, 0x4e73);    /* RTE */
        CHECK(jw_machine_advance(m, 1, &pressed, &result) == JW_OK && result.retired_instructions == 1);
        CHECK(m->state.fault == JW_FAULT_NONE && m->state.pc == 0x1100 && m->state.sp == 0x7ff2);
        CHECK(jw_machine_advance(m, 10, &pressed, &result) == JW_OK);
        CHECK(m->state.fault == JW_FAULT_NONE && m->state.pc == 0x1006 && m->state.stopped == 1);
        CHECK(m->state.d[1] == 0xdeadbeef && m->state.sp == 0x8000);
    }
    /* Bounded loop: MOVE.L (A0),D1 at $1000 re-faults, the handler discards the
     * eight extra bytes and RTEs to the stacked PC, and BRA.S at $1002 jumps
     * back, so the loop never terminates on its own. The per-call step budget
     * bounds it: 100 retired instructions then JW_STOP_BUDGET, no fault and no
     * host hang. */
    {
        static const uint16_t words[2] = {0x2210, 0x60fc};
        set_up(m, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, words, 2, 0x2700);
        *register_field(&m->state, A0) = 0x1801;
        m->state.sp = 0x200000;
        store(m, 0x0c, 4, 0x1100);      /* vector 3 slot */
        store(m, 0x1100, 2, 0x508f);    /* ADDQ.L #8,SP */
        store(m, 0x1102, 2, 0x4e73);    /* RTE */
        CHECK(jw_machine_advance(m, 100, &pressed, &result) == JW_OK);
        CHECK(result.stop_reason == JW_STOP_BUDGET && result.retired_instructions == 100);
        CHECK(m->state.fault == JW_FAULT_NONE);
        /* A fresh setup with a one-step budget stops after the single delivery
         * with no fault and no hang. */
        set_up(m, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, words, 2, 0x2700);
        *register_field(&m->state, A0) = 0x1801;
        m->state.sp = 0x200000;
        store(m, 0x0c, 4, 0x1100);
        store(m, 0x1100, 2, 0x508f);
        store(m, 0x1102, 2, 0x4e73);
        CHECK(jw_machine_advance(m, 1, &pressed, &result) == JW_OK);
        CHECK(result.retired_instructions == 1 && m->state.fault == JW_FAULT_NONE);
    }
    printf("aerr programs: discard-and-resume, repair-and-redirect and the bounded loop all stop cleanly\n");
    return 0;
}

/* User and supervisor mode end to end: a program drops to user mode, traps twice
 * and returns through RTE, and the same program run in chunks of 1 and of 17
 * steps ends in the same machine. The program, at $1000:
 *   movea.w #$7000,a1 ; move a1,usp ; andi #$dfff,sr          (to user mode)
 *   moveq #7,d0 ; trap #1 ; addq.w #1,d0 ; trap #2           (user code)
 * with the TRAP #1 handler at $1040 (addq.w #3,d0 ; rte) and the TRAP #2
 * handler at $1050 (stop #$2700), both installed in the vector table by the
 * test. D0 ends as 7 + 3 + 1 = 11. Each TRAP pushes its frame on the supervisor
 * stack that started at $200000, so the second frame is at $1FFFFA: SR $0700
 * (user mode, mask 7, no flags) and PC $1012. */
#define PROGRAM_BYTES 0x58u
static void program_envelope(uint8_t *bytes)
{
    static const uint16_t user[] = {0x327c, 0x7000, 0x4e61, 0x027c, 0xdfff, 0x7007, 0x4e41, 0x5240, 0x4e42};
    size_t i;
    memset(bytes, 0, 32 + PROGRAM_BYTES);
    memcpy(bytes, "JGD1", 4);
    put16(bytes + 4, 1); put16(bytes + 6, 32);
    put32(bytes + 8, 4); put32(bytes + 12, 0x1000);
    put32(bytes + 16, 0x1000); put32(bytes + 20, 0x200000);
    put32(bytes + 24, PROGRAM_BYTES);
    for (i = 0; i < sizeof(user) / sizeof(user[0]); ++i) put16(bytes + 32 + 2 * i, user[i]);
    put16(bytes + 32 + 0x40, 0x5640); put16(bytes + 32 + 0x42, 0x4e73);
    put16(bytes + 32 + 0x50, 0x4e72); put16(bytes + 32 + 0x52, 0x2700);
}

static int run_program(jw_machine *m, uint32_t chunk)
{
    uint8_t image[32 + PROGRAM_BYTES];
    jw_input input = {{0, 0}};
    jw_advance_result result;
    uint32_t rounds = 0;
    program_envelope(image);
    CHECK(jw_machine_load(m, image, sizeof(image)) == JW_OK);
    put32(m->ram + 0x84, 0x1040);
    put32(m->ram + 0x88, 0x1050);
    do {
        CHECK(jw_machine_advance(m, chunk, &input, &result) == JW_OK);
    } while (result.stop_reason != JW_STOP_WAITING && ++rounds < 200);
    CHECK(rounds < 200);
    return 0;
}

static int tracer(void)
{
    static const uint8_t frame[6] = {0x07, 0x00, 0x00, 0x00, 0x10, 0x12};
    jw_machine *a = NULL, *b = NULL;
    jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS};
    CHECK(jw_machine_create(&config, &a) == JW_OK && jw_machine_create(&config, &b) == JW_OK);
    CHECK(!run_program(a, 1) && !run_program(b, 17));
    CHECK(same_machine(a, b));
    CHECK(a->state.fault == JW_FAULT_NONE && a->state.stopped == 1);
    CHECK(a->state.d[0] == 11 && a->state.sr == 0x2700 && a->state.pc == 0x1054);
    CHECK(a->state.sp == 0x1ffffa && a->state.inactive_sp == 0x7000);
    CHECK(a->state.a[1] == 0x7000 && !memcmp(a->ram + 0x1ffffa, frame, 6));
    CHECK(a->state.retired_instructions == 10 && a->state.total_steps == 10);
    jw_machine_destroy(a);
    jw_machine_destroy(b);
    printf("user mode program: 10 instructions, D0 11, stacks %x and %x, same in chunks of 1 and 17\n",
           (unsigned)0x1ffffa, (unsigned)0x7000);
    return 0;
}

/* The privileged-word predicate against the independent table over every word. */
static int predicate_agreement(void)
{
    uint32_t w, from_predicate = 0, from_table = 0;
    for (w = 0; w < 65536u; ++w) {
        const int p = jw_word_privileged((uint16_t)w) != 0;
        const int t = jw_classify_opcode((uint16_t)w) == JW_CLASS_PRIVILEGED;
        from_predicate += (uint32_t)p; from_table += (uint32_t)t;
        if (p != t) {
            fprintf(stderr, "privilege_mismatch word=%04x predicate=%d table=%d\n", (unsigned)w, p, t);
            return 1;
        }
    }
    CHECK(from_predicate == 75 && from_table == 75);
    printf("privileged words: %u by the predicate, %u by the table, agreement on all 65536 words\n",
           (unsigned)from_predicate, (unsigned)from_table);
    return 0;
}

/* Every privileged word of the table, in user mode, raises vector 8 with the
 * address of the instruction stacked and changes nothing else (the operand
 * words are zero, so an instruction that wrongly ran would show). */
static int privilege_matrix(jw_machine *m, jw_machine *other)
{
    uint32_t w, count = 0;
    for (w = 0; w < 65536u; ++w) {
        xrow row = {0};
        if (jw_classify_opcode((uint16_t)w) != JW_CLASS_PRIVILEGED) continue;
        row.name = "privileged word in user mode";
        row.words[0] = (uint16_t)w; row.sr = 0x0004; row.a7 = 0x7000; row.slot = 0x20; row.handler = 0x2000;
        row.frame = 0x8ffa;
        row.bytes[1] = 0x04; row.bytes[4] = 0x10;
        row.sr_after = 0x2004; row.pc_after = 0x2000; row.a7_after = 0x8ffa;
        row.inactive = 0x9000; row.inactive_after = 0x7000;
        if (run_xrow(m, other, &row, 4)) { fprintf(stderr, "word %04x\n", (unsigned)w); return 1; }
        ++count;
    }
    CHECK(count == 75);
    printf("%u privileged words raise vector 8 in user mode\n", (unsigned)count);
    return 0;
}

/* MOVE from SR is not privileged: every one of its words, in user mode, retires
 * without an exception, leaves the status register and both stacks alone (A7
 * only moves for the (A7)+ and -(A7) forms) and stores the status word. */
static int move_from_sr_matrix(jw_machine *m)
{
    uint32_t w, count = 0;
    for (w = 0; w < 65536u; ++w) {
        const uint16_t words[1] = {(uint16_t)w};
        const uint32_t mode = (w >> 3) & 7u, reg = w & 7u;
        const uint32_t extension = mode == 5 || mode == 6 ? 1u : mode == 7 ? 1u + reg : 0u;
        jw_advance_result result;
        if (strcmp(jw_classify_mnemonic((uint16_t)w), "MOVE from SR")) continue;
        set_up(m, 4, words, 1, 0x0004);
        m->state.sp = 0x7000; m->state.inactive_sp = 0x9000;
        store(m, 0x20, 4, 0x2000);
        CHECK(jw_machine_advance(m, 1, &pressed, &result) == JW_OK && result.retired_instructions == 1);
        CHECK(m->state.fault == JW_FAULT_NONE && m->state.pc == 0x1002 + 2 * extension);
        CHECK(m->state.sr == 0x0004 && m->state.inactive_sp == 0x9000 && !m->state.stopped);
        CHECK(m->state.sp == (mode == 3 && reg == 7 ? 0x7002u : mode == 4 && reg == 7 ? 0x6ffeu : 0x7000u));
        if (mode == 0) CHECK((m->state.d[reg] & 0xffff) == 4);
        ++count;
    }
    CHECK(count == 50);
    printf("%u MOVE from SR words execute in user mode\n", (unsigned)count);
    return 0;
}

/* Interrupts. A timer interrupt is vector 64 (slot $100): on this profile it
 * enters supervisor mode through the same entry as an exception, so one taken in
 * user mode pushes its frame on the supervisor stack, and a failed entry is the
 * delivery fault with nothing else changed. The mask is then raised to 2. Each
 * value is written out from the manual's rules (frame: status register word at
 * the lower address, then the program counter; the interrupted PC is $1000). */
typedef struct {
    const char *name;
    uint32_t sr, a7, inactive, handler;
    int stopped;
    uint32_t frame;
    uint8_t bytes[6];
    uint32_t sr_after, a7_after, inactive_after;
} irow;
typedef struct {
    const char *name;
    uint32_t sr, a7, inactive, handler;
    jw_fault fault;
    uint32_t address;
} ifail;

static const irow irows[] = {
    /* User mode (SR $0000, user pointer $7000, supervisor pointer $9000): the frame
     * goes below $9000 at $8FFA holding SR $0000 and PC $1000; S is set and the
     * mask raised to 2, so SR is $2200; the pointers trade places. */
    {"interrupt in user mode", 0x0000, 0x7000, 0x9000, 0x3000, 0,
     0x8ffa, {0x00, 0x00, 0x00, 0x00, 0x10, 0x00}, 0x2200, 0x8ffa, 0x7000},
    /* Supervisor mode (SR $2000, pointer $8000): the frame is at $7FFA with SR
     * $2000; the user pointer $7000 is left alone. */
    {"interrupt in supervisor mode", 0x2000, 0x8000, 0x7000, 0x3000, 0,
     0x7ffa, {0x20, 0x00, 0x00, 0x00, 0x10, 0x00}, 0x2200, 0x7ffa, 0x7000},
    /* A stopped user-mode machine wakes with the same result. */
    {"interrupt wakes a stopped user mode", 0x0000, 0x7000, 0x9000, 0x3000, 1,
     0x8ffa, {0x00, 0x00, 0x00, 0x00, 0x10, 0x00}, 0x2200, 0x8ffa, 0x7000},
    /* Condition codes ride along: SR $2015 stacks as 20 15 and stays $2215. */
    {"interrupt keeps the condition codes", 0x2015, 0x8000, 0x7000, 0x3000, 0,
     0x7ffa, {0x20, 0x15, 0x00, 0x00, 0x10, 0x00}, 0x2215, 0x7ffa, 0x7000},
    /* Mask 1 still admits the interrupt; the stacked SR keeps it and the new mask
     * is 2: $0100 in user mode becomes $2200. */
    {"interrupt at mask 1 in user mode", 0x0100, 0x7000, 0x9000, 0x3000, 0,
     0x8ffa, {0x01, 0x00, 0x00, 0x00, 0x10, 0x00}, 0x2200, 0x8ffa, 0x7000},
};
static const ifail ifails[] = {
    {"user mode, odd supervisor pointer", 0x0000, 0x7000, 0x9001, 0x3000, JW_FAULT_EXCEPTION_DELIVERY, 0x9001},
    {"user mode, odd handler", 0x0000, 0x7000, 0x9000, 0x3001, JW_FAULT_EXCEPTION_DELIVERY, 0x3001},
    {"supervisor mode, pointer below 6", 0x2000, 4, 0x7000, 0x3000, JW_FAULT_EXCEPTION_DELIVERY, 4},
    {"supervisor mode, odd pointer", 0x2000, 0x8001, 0x7000, 0x3000, JW_FAULT_EXCEPTION_DELIVERY, 0x8001},
};

static void interrupt_setup(jw_machine *m, uint32_t profile, uint32_t sr, uint32_t a7, uint32_t inactive,
                            uint32_t handler, int stopped)
{
    static const uint16_t nop[1] = {0x4e71};
    set_up(m, profile, nop, 1, sr);
    m->state.sp = a7; m->state.inactive_sp = inactive;
    store(m, 0x100, 4, handler);
    m->state.tom.enabled = m->state.tom.pending = 1;
    m->state.tom.priority_restored = 1;
    m->state.stopped = (uint32_t)stopped;
}

static int run_irow(jw_machine *m, jw_machine *expected, const irow *r, uint32_t profile)
{
    jw_advance_result result;
    interrupt_setup(m, profile, r->sr, r->a7, r->inactive, r->handler, r->stopped);
    memcpy(expected, m, sizeof(*expected));
    memcpy(expected->ram + r->frame, r->bytes, 6);
    expected->state.sr = r->sr_after; expected->state.pc = r->handler;
    expected->state.sp = r->a7_after; expected->state.inactive_sp = r->inactive_after;
    expected->state.stopped = 0; expected->state.tom.priority_restored = 0;
    memcpy(expected->state.pads, pressed.pads, sizeof(expected->state.pads));
    ++expected->state.interrupt_entries; ++expected->state.total_steps; ++expected->state.virtual_ticks;
    CHECK(jw_machine_advance(m, 1, &pressed, &result) == JW_OK);
    CHECK(result.interrupt_entries == 1 && result.retired_instructions == 0);
    CHECK(same_machine(m, expected));
    return 0;
}

static int interrupt_rows(jw_machine *m, jw_machine *other)
{
    size_t i;
    uint32_t profile;
    for (i = 0; i < sizeof(irows)/sizeof(irows[0]); ++i)
        if (run_irow(m, other, &irows[i], 4)) { fprintf(stderr, "interrupt row \"%s\"\n", irows[i].name); return 1; }
    for (i = 0; i < sizeof(ifails)/sizeof(ifails[0]); ++i) {
        const ifail *f = &ifails[i];
        interrupt_setup(m, 4, f->sr, f->a7, f->inactive, f->handler, 0);
        if (failed_atomic(m, other, f->fault) || m->state.fault_address != f->address ||
            m->state.fault_opcode_valid != 0 || m->state.interrupt_entries != 0) {
            fprintf(stderr, "interrupt failure \"%s\"\n", f->name);
            return 1;
        }
    }
    /* Profiles 1 to 3 keep the existing entry: a supervisor interrupt is the same
     * frame, and a stack pointer below 6 is the address fault. */
    for (profile = 1; profile <= 3; ++profile) {
        if (run_irow(m, other, &irows[1], profile)) { fprintf(stderr, "interrupt profile %lu\n", (unsigned long)profile); return 1; }
        interrupt_setup(m, profile, 0x2000, 4, 0x7000, 0x3000, 0);
        if (failed_atomic(m, other, JW_FAULT_ADDRESS) || m->state.fault_address != 4) {
            fprintf(stderr, "interrupt failure profile %lu\n", (unsigned long)profile);
            return 1;
        }
    }
    return 0;
}

/* A row of the profile 4 form tables carries FORM_VECTOR exactly when the first
 * word of some hand row of this file matches it. */
static int vector_flags(void)
{
    unsigned i, r, rows = 0;
    for (r = 0; r < 2; ++r) {
        const breadth_form *table = r ? p4_class_rows : p4_added_rows;
        const unsigned count = r ? P4_CLASS_ROWS : P4_ADDED_ROWS;
        for (i = 0; i < count; ++i) {
            size_t k;
            int executed = 0;
            for (k = 0; k < sizeof(xrows)/sizeof(xrows[0]); ++k)
                if ((xrows[k].words[0] & table[i].mask) == table[i].value) executed = 1;
            if (executed != ((table[i].flags & FORM_VECTOR) != 0)) {
                fprintf(stderr, "vector_flag: row \"%s\" is %s by a hand row\n", table[i].name,
                        executed ? "executed" : "not executed");
                return 1;
            }
            ++rows;
        }
    }
    printf("%u profile 4 form rows: vector flags agree with the hand rows\n", rows);
    return 0;
}

/* Negative controls. Each runs a deliberately wrong expectation through the same
 * runner and must see it rejected; the process then exits 1 with the marker. */
static const aerr_row *find_aerr_row(const char *name)
{
    size_t i;
    for (i = 0; i < sizeof(aerr_rows)/sizeof(aerr_rows[0]); ++i)
        if (!strcmp(aerr_rows[i].name, name)) return &aerr_rows[i];
    return NULL;
}

static int control(const char *mode, jw_machine *m, jw_machine *other)
{
    xrow wrong = xrows[0];
    if (!strcmp(mode, "--expect-wrong")) {
        wrong.bytes[5] ^= 1u;                 /* the stacked PC low byte */
    } else if (!strcmp(mode, "--wrong-vector")) {
        wrong = xrows[0];
        wrong.words[0] = 0x4e44;              /* TRAP #4 ... */
        wrong.slot = 0x94;                    /* ... claimed to use the slot of TRAP #5 */
    } else if (!strcmp(mode, "--wrong-chk-flags")) {
        size_t i;
        for (i = 0; strcmp(xrows[i].name, "chk below zero"); ++i) CHECK(i < sizeof(xrows)/sizeof(xrows[0]));
        wrong = xrows[i];
        wrong.bytes[1] |= 4u;                 /* a Z flag the instruction must not set */
    } else if (!strcmp(mode, "--wrong-stack")) {
        /* The frame of a trap from user mode is on the supervisor stack. */
        const xrow *user = find_xrow("trap #1 from user mode");
        CHECK(user);
        wrong = *user;
        wrong.frame = 0x6ffa; wrong.a7_after = 0x6ffa;
    } else if (!strcmp(mode, "--wrong-privilege")) {
        /* MOVE from SR is not privileged: claiming a violation must fail. */
        wrong = *find_xrow("move d0 to sr in user mode");
        wrong.name = "move from sr in user mode"; wrong.words[0] = 0x40c0;
    } else if (!strcmp(mode, "--wrong-interrupt-stack")) {
        /* An interrupt taken in user mode pushes on the supervisor stack. */
        irow bad = irows[0];
        bad.frame = 0x6ffa; bad.a7_after = 0x6ffa;
        if (run_irow(m, other, &bad, 4)) {
            fprintf(stderr, "wrong_expectation\n");
            return 1;
        }
        return 0;
    } else if (!strcmp(mode, "--wrong-pc")) {
        /* A line-A exception stacks the address of the word, not the next one. */
        wrong = *find_xrow("line-a");
        wrong.bytes[5] = 0x02;
    } else if (!strcmp(mode, "--misclassify-privileged")) {
        jw_classify_flip(0x4e73);
        return predicate_agreement();
    } else if (!strcmp(mode, "--wrong-refusal")) {
        wrong.name = "trap #3 delivered on profile 2";
        if (run_xrow(m, other, &wrong, 2)) {     /* profile 2 has no exceptions */
            fprintf(stderr, "wrong_expectation\n");
            return 1;
        }
        return 0;
    } else if (!strcmp(mode, "--partial-commit")) {
        /* A delivery that wrote its frame but left A7 unmoved must not compare
         * equal to the complete result, and a failed delivery that wrote its
         * frame must not compare equal to the untouched machine. */
        const xfail *f = &xfails[4];
        CHECK(!run_xrow(m, other, &xrows[0], 4));
        m->state.sp = xrows[0].a7;
        if (same_machine(m, other)) return 0;
        xrow_setup(m, 4, f->words, f->sr, f->a7, f->slot, f->handler, f->regs, f->ram);
        CHECK(!failed_atomic(m, other, f->fault));
        m->ram[0x7ffa] = 0x27;
        if (same_machine(m, other)) return 0;
        fprintf(stderr, "not_atomic\n");
        return 1;
    } else if (!strcmp(mode, "--wrong-aerr-digest")) {
        /* The digest comparison itself must be able to fail: the profile-4 case
         * with one serialized byte flipped cannot equal the pinned record. */
        uint64_t digest = 0;
        if (digest_case(m, 4, &digest)) return 0;
        if (digest != 0x8bbf00e78a82231eull) return 0;
        if (fault_record_digest(&m->state, 1) != 0x8bbf00e78a82231eull) {
            fprintf(stderr, "wrong_expectation\n");
            return 1;
        }
        return 0;
    } else if (!strncmp(mode, "--wrong-aerr-", 13)) {
        /* A deliberately wrong profile-5 row built from the measured odd long
         * MOVEM read must be rejected by the same runner the real row uses. */
        const aerr_row *measured = find_aerr_row("odd long movem read");
        aerr_row bad;
        CHECK(measured);
        bad = *measured;
        if (!strcmp(mode, "--wrong-aerr-pc")) {
            bad.bytes[13] = 0x02;             /* the next instruction, not first word + 6 */
        } else if (!strcmp(mode, "--wrong-aerr-vector")) {
            bad.slot = 0x08; bad.handler = 0x3000; bad.pc_after = 0x3000;   /* vector 2 */
        } else if (!strcmp(mode, "--wrong-aerr-status")) {
            bad.bytes[1] = 0x11;              /* R/W=1 and FC=1: a supervisor read claimed as a user read */
        } else if (!strcmp(mode, "--wrong-aerr-offset4")) {
            bad.bytes[13] = 0x04;             /* first word + 4 */
        } else if (!strcmp(mode, "--wrong-aerr-offset8")) {
            bad.bytes[13] = 0x08;             /* first word + 8 */
        } else return 2;
        if (run_aerr_row(m, other, &bad)) {
            fprintf(stderr, "wrong_expectation\n");
            return 1;
        }
        return 0;
    } else return 2;
    if (run_xrow(m, other, &wrong, 4)) {
        fprintf(stderr, "wrong_expectation\n");
        return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    jw_machine *m = NULL, *other = malloc(sizeof(*other));
    jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS};
    int status;
    CHECK(other && jw_machine_create(&config, &m) == JW_OK);
    if (argc == 1) status = surface() || lifecycle() || exception_rows(m, other) || aerr_tracer() ||
                 run_aerr_rows(m, other) || aerr_programs(m) || aerr_digest(m) || aerr_determinism() ||
                 tracer() || predicate_agreement() ||
                 privilege_matrix(m, other) || move_from_sr_matrix(m) || interrupt_rows(m, other) ||
                 vector_flags();
    else if (argc == 4 && !strcmp(argv[1], "--identity"))
        status = run_identity(argv[2], 0) || run_identity(argv[3], 0);
    else if (argc == 4 && !strcmp(argv[1], "--expect-wrong-identity"))
        status = run_identity(argv[2], 1);
    else if (argc == 2 && (status = control(argv[1], m, other)) != 2) {
        /* a control: 1 when the wrong expectation was rejected */
    } else {
        fprintf(stderr, "usage: jw-test-exceptions [--expect-wrong | --wrong-vector | --partial-commit | --wrong-chk-flags | --wrong-refusal | --wrong-stack | --wrong-privilege | --wrong-pc | --wrong-interrupt-stack | --wrong-aerr-pc | --wrong-aerr-vector | --wrong-aerr-status | --wrong-aerr-offset4 | --wrong-aerr-offset8 | --wrong-aerr-digest | --misclassify-privileged | --identity CATCH COLORCARD | --expect-wrong-identity CATCH COLORCARD]\n");
        status = 2;
    }
    jw_machine_destroy(m);
    free(other);
    return status;
}
