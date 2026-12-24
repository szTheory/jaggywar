#include "jaggywar/jaggywar.h"
#include "machine_internal.h"
#include "machine_compare.h"
#include "cpu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); return 1; } } while (0)

static int fail_next_allocation;
/* Fail the Nth later jw_test_allocate call: -1 disables the seam, 0 fails now
 * and disables, a positive value decrements. Profile-6 create makes two
 * allocations, so the single-shot flag above cannot reach the cartridge one. */
static int fail_allocation_after = -1;
void *jw_test_allocate(size_t size)
{
    if (fail_next_allocation) { fail_next_allocation = 0; return NULL; }
    if (fail_allocation_after >= 0) {
        if (fail_allocation_after == 0) { fail_allocation_after = -1; return NULL; }
        fail_allocation_after -= 1;
    }
    return calloc(1, size);
}

/* Deep snapshot: a plain struct copy would alias the cartridge pointer, so the
 * bytes are copied into a fresh buffer of the same capacity. */
static int snapshot_machine(const jw_machine *machine, jw_machine **out)
{
    jw_machine *copy;
    *out = NULL;
    if (!machine) return 1;
    copy = malloc(sizeof(*copy));
    if (!copy) return 1;
    memcpy(copy, machine, sizeof(*copy));
    copy->cartridge = NULL;
    if (machine->cartridge) {
        const uint32_t capacity = machine->cartridge_capacity ? machine->cartridge_capacity : 1u;
        copy->cartridge = malloc(capacity);
        if (!copy->cartridge) { free(copy); return 1; }
        memcpy(copy->cartridge, machine->cartridge, capacity);
    }
    *out = copy;
    return 0;
}
static void snapshot_free(jw_machine *snapshot)
{
    if (snapshot) free(snapshot->cartridge);
    free(snapshot);
}

static void put16(uint8_t *p, uint32_t n)
{ p[0] = (uint8_t)(n >> 8); p[1] = (uint8_t)n; }
static void put32(uint8_t *p, uint32_t n)
{ p[0] = (uint8_t)(n >> 24); p[1] = (uint8_t)(n >> 16); p[2] = (uint8_t)(n >> 8); p[3] = (uint8_t)n; }
static void fixture(uint8_t *bytes)
{
    memset(bytes, 0, 34);
    memcpy(bytes, "JGD1", 4);
    put16(bytes + 4, 1); put16(bytes + 6, 32);
    put32(bytes + 8, 1); put32(bytes + 12, 0x1000);
    put32(bytes + 16, 0x1000); put32(bytes + 20, 0x200000);
    put32(bytes + 24, 2);
    bytes[32] = 0x4e; bytes[33] = 0x71;
}
static void audio_fixture(uint8_t *bytes)
{
    static const uint32_t values[] = {0x4000, 0xc000, 0, 5};
    static const uint32_t addresses[] = {0xf1a148, 0xf1a14c, 0xf1a150, 0xf1a154};
    size_t i;
    memset(bytes, 0, 76);
    memcpy(bytes, "JGD1", 4);
    put16(bytes + 4, 1); put16(bytes + 6, 32);
    put32(bytes + 8, 1); put32(bytes + 12, 0x1000);
    put32(bytes + 16, 0x1000); put32(bytes + 20, 0x200000);
    put32(bytes + 24, 44);
    for (i = 0; i < 4; ++i) {
        put16(bytes + 32 + 10 * i, 0x23fc);
        put32(bytes + 34 + 10 * i, values[i]);
        put32(bytes + 38 + 10 * i, addresses[i]);
    }
    put16(bytes + 72, 0x4e72); put16(bytes + 74, 0x2700);
}
static void tom_fixture(uint8_t *bytes)
{
    static const uint16_t words[] = {0x33fc,7,0x00f0,0x0028,0x4e71,
        0x33fc,0,0x00f0,0x0028,0x4e72,0x2700};
    size_t i;
    memset(bytes, 0, 32 + sizeof(words));
    memcpy(bytes, "JGD1", 4);
    put16(bytes + 4, 1); put16(bytes + 6, 32);
    put32(bytes + 8, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    put32(bytes + 12, 0x1000); put32(bytes + 16, 0x1000);
    put32(bytes + 20, 0x200000); put32(bytes + 24, sizeof(words));
    for (i = 0; i < sizeof(words)/sizeof(words[0]); ++i) put16(bytes + 32 + 2*i, words[i]);
}
/* Profile 5 code that sets the DSP program counter and starts it without
 * writing D_END, so the DSP faults before its first fetch. */
static void dsp_fault_fixture(uint8_t *bytes)
{
    static const uint16_t words[] = {0x23fc,0x00f1,0xb000,0x00f1,0xa110,
        0x23fc,0,1,0x00f1,0xa114};
    size_t i;
    tom_fixture(bytes);
    put32(bytes + 24, sizeof(words));
    for (i = 0; i < sizeof(words)/sizeof(words[0]); ++i) put16(bytes + 32 + 2*i, words[i]);
}
static int test_development_loader_boundaries(void)
{
    uint8_t *image = calloc(1, (size_t)JW_MAX_CONTENT_BYTES + 1);
    jw_machine *machine = NULL, *before = malloc(sizeof(*before));
    jw_advance_result result;
    jw_input input = {{0, 0}};
    const int16_t *borrowed_samples;
    const uint32_t *borrowed_periods;
    int16_t saved_samples[2];
    uint32_t saved_period;
    uint32_t profile;
    CHECK(image && before);

    for (profile = JW_PROFILE_DIAGNOSTIC_NTSC; profile <= JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM; ++profile) {
        jw_config config = {JW_API_VERSION, profile};
        size_t length;
        unsigned i;
        struct bad_field { unsigned offset; uint32_t value; unsigned width; size_t size; jw_status expected; };
        const struct bad_field bad[] = {
            {0, 0, 4, 76, JW_UNSUPPORTED_FORMAT},
            {4, 2, 2, 76, JW_UNSUPPORTED_FORMAT},
            {4, 0x0100, 2, 76, JW_UNSUPPORTED_FORMAT},
            {6, 31, 2, 76, JW_MALFORMED_CONTENT},
            {6, 8192, 2, 76, JW_MALFORMED_CONTENT},
            {8, UINT32_MAX, 4, 76, JW_UNSUPPORTED_PROFILE},
            /* Both other profile IDs. */
            {8, profile % JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS + 1u, 4, 76, JW_UNSUPPORTED_PROFILE},
            {8, (profile + 1u) % JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS + 1u, 4, 76, JW_UNSUPPORTED_PROFILE},
            {8, profile << 24, 4, 76, JW_UNSUPPORTED_PROFILE},
            {28, 1, 4, 76, JW_MALFORMED_CONTENT},
            {24, 0, 4, 76, JW_LIMIT_EXCEEDED},
            {24, 1, 4, 76, JW_LIMIT_EXCEEDED},
            {24, 2, 4, 76, JW_MALFORMED_CONTENT},
            {24, 44, 4, 75, JW_MALFORMED_CONTENT},
            {24, 44, 4, 77, JW_MALFORMED_CONTENT},
            {24, 44, 4, 76, JW_OK},
            {24, 65536, 4, 76, JW_MALFORMED_CONTENT},
            {24, 65537, 4, 76, JW_LIMIT_EXCEEDED},
            {24, UINT32_MAX, 4, 76, JW_LIMIT_EXCEEDED},
            {24, 44u << 24, 4, 76, JW_LIMIT_EXCEEDED},
            {12, 0x1001, 4, 76, JW_MALFORMED_CONTENT},
            {12, 0x0ffe, 4, 76, JW_MALFORMED_CONTENT},
            {12, JW_ARENA_BYTES, 4, 76, JW_MALFORMED_CONTENT},
            {12, UINT32_C(0xfffffffe), 4, 76, JW_MALFORMED_CONTENT},
            {12, UINT32_C(0x00100000), 4, 76, JW_MALFORMED_CONTENT},
            {16, 0x1001, 4, 76, JW_MALFORMED_CONTENT},
            {16, 0x0ffe, 4, 76, JW_MALFORMED_CONTENT},
            {16, 0x102c, 4, 76, JW_MALFORMED_CONTENT},
            {20, 0x1002, 4, 76, JW_MALFORMED_CONTENT},
            {20, 0x1005, 4, 76, JW_MALFORMED_CONTENT},
            {20, JW_ARENA_BYTES + 2u, 4, 76, JW_MALFORMED_CONTENT}
        };

        audio_fixture(image);
        put32(image + 8, profile);
        CHECK(jw_machine_create(&config, &machine) == JW_OK);
        CHECK(jw_machine_load(machine, image, 76) == JW_OK);
        CHECK(jw_machine_advance(machine, 68, &input, &result) == JW_OK);
        /* 64 system clocks take 8 work steps on profile 5. */
        CHECK(result.audio.valid && result.audio.frames == 1 &&
              result.audio.frame_periods[0] == (profile == JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM ? 8u : 64u));
        borrowed_samples = result.audio.samples;
        borrowed_periods = result.audio.frame_periods;
        memcpy(saved_samples, borrowed_samples, sizeof(saved_samples));
        saved_period = borrowed_periods[0];
        memcpy(before, machine, sizeof(*before));

#define REFUSED(bytes_, size_, status_) do { \
            CHECK(jw_machine_load(machine, (bytes_), (size_)) == (status_)); \
            CHECK(same_machine(machine, before)); \
            CHECK(result.audio.samples == borrowed_samples && result.audio.frame_periods == borrowed_periods); \
            CHECK(!memcmp(borrowed_samples, saved_samples, sizeof(saved_samples)) && borrowed_periods[0] == saved_period); \
        } while (0)
        for (length = 0; length < 32; ++length)
            REFUSED(image, length, JW_MALFORMED_CONTENT);
        REFUSED(NULL, 0, JW_INVALID_ARGUMENT);
        REFUSED(image, SIZE_MAX, JW_LIMIT_EXCEEDED);
        REFUSED(image, (size_t)JW_MAX_CONTENT_BYTES + 1, JW_LIMIT_EXCEEDED);
        CHECK(jw_machine_load(NULL, image, 76) == JW_INVALID_ARGUMENT);
        CHECK(same_machine(machine, before));
        for (i = 0; i < sizeof(bad)/sizeof(bad[0]); ++i) {
            audio_fixture(image);
            put32(image + 8, profile);
            if (bad[i].width == 2) put16(image + bad[i].offset, bad[i].value);
            else put32(image + bad[i].offset, bad[i].value);
            if (bad[i].expected == JW_OK) {
                CHECK(jw_machine_load(machine, image, bad[i].size) == JW_OK);
                audio_fixture(image);
                put32(image + 8, profile);
                CHECK(jw_machine_load(machine, image, 76) == JW_OK);
                CHECK(jw_machine_advance(machine, 68, &input, &result) == JW_OK);
                borrowed_samples = result.audio.samples;
                borrowed_periods = result.audio.frame_periods;
                memcpy(saved_samples, borrowed_samples, sizeof(saved_samples));
                saved_period = borrowed_periods[0];
                memcpy(before, machine, sizeof(*before));
            } else REFUSED(image, bad[i].size, bad[i].expected);
        }

        /* Odd payload extent leaves an even entry whose instruction word is incomplete. */
        fixture(image); put32(image + 8, profile); put32(image + 24, 3); put32(image + 16, 0x1002);
        REFUSED(image, 35, JW_MALFORMED_CONTENT);
        fixture(image); put32(image + 8, profile); put32(image + 24, 2); put32(image + 12, JW_ARENA_BYTES);
        REFUSED(image, 34, JW_MALFORMED_CONTENT);

        /* Exact documented extrema are accepted, including the arena-end span and minimum stack. */
        fixture(image); put32(image + 8, profile); put32(image + 12, JW_ARENA_BYTES - JW_MAX_PAYLOAD_BYTES);
        put32(image + 16, JW_ARENA_BYTES - JW_MAX_PAYLOAD_BYTES); put32(image + 20, 0x1004);
        put32(image + 24, JW_MAX_PAYLOAD_BYTES); memset(image + 32, 0xa5, JW_MAX_PAYLOAD_BYTES);
        CHECK(jw_machine_load(machine, image, JW_MAX_CONTENT_BYTES) == JW_OK);
        CHECK(machine->state.initial_stack == 0x1004 && machine->ram[JW_ARENA_BYTES - 1] == 0xa5);
        fixture(image); put32(image + 8, profile); put32(image + 12, JW_ARENA_BYTES - 2);
        put32(image + 16, JW_ARENA_BYTES - 2); put32(image + 20, JW_ARENA_BYTES);
        CHECK(jw_machine_load(machine, image, 34) == JW_OK);
        CHECK(machine->state.pc == JW_ARENA_BYTES - 2 && machine->state.sp == JW_ARENA_BYTES);

#undef REFUSED
        jw_machine_destroy(machine);
        machine = NULL;
    }
    free(before);
    free(image);
    return 0;
}
static int test_loader_audio_refusal(void)
{
    uint8_t valid[76], rejected[76];
    jw_config config = {JW_API_VERSION, 1};
    jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_machine *machine = NULL;
    jw_machine *before = malloc(sizeof(*before));
    const int16_t *samples;
    const uint32_t *periods;
    int16_t saved_samples[2];
    uint32_t saved_period;
    CHECK(before != NULL);
    audio_fixture(valid);
    CHECK(jw_machine_create(&config, &machine) == JW_OK);
    CHECK(jw_machine_load(machine, valid, sizeof(valid)) == JW_OK);
    CHECK(jw_machine_advance(machine, 68, &input, &result) == JW_OK);
    CHECK(result.audio.valid && result.audio.frames == 1 && result.audio.frame_periods[0] == 64);
    CHECK(result.audio.samples[0] == 16384 && result.audio.samples[1] == -16384);
    samples = result.audio.samples;
    periods = result.audio.frame_periods;
    memcpy(saved_samples, samples, sizeof(saved_samples));
    saved_period = periods[0];
    memcpy(before, machine, sizeof(*before));

    CHECK(jw_machine_load(machine, NULL, 0) == JW_INVALID_ARGUMENT);
    CHECK(same_machine(machine, before) && !memcmp(samples, saved_samples, sizeof(saved_samples)) && periods[0] == saved_period);

    audio_fixture(rejected);
    CHECK(jw_machine_load(machine, rejected, 33) == JW_MALFORMED_CONTENT);
    CHECK(same_machine(machine, before) && !memcmp(samples, saved_samples, sizeof(saved_samples)) && periods[0] == saved_period);

    audio_fixture(rejected); rejected[0] = 'X';
    CHECK(jw_machine_load(machine, rejected, sizeof(rejected)) == JW_UNSUPPORTED_FORMAT);
    CHECK(same_machine(machine, before) && !memcmp(samples, saved_samples, sizeof(saved_samples)) && periods[0] == saved_period);

    audio_fixture(rejected); put32(rejected + 8, 2);
    CHECK(jw_machine_load(machine, rejected, sizeof(rejected)) == JW_UNSUPPORTED_PROFILE);
    CHECK(same_machine(machine, before) && !memcmp(samples, saved_samples, sizeof(saved_samples)) && periods[0] == saved_period);

    audio_fixture(rejected); put32(rejected + 24, 3);
    CHECK(jw_machine_load(machine, rejected, sizeof(rejected)) == JW_MALFORMED_CONTENT);
    CHECK(same_machine(machine, before) && !memcmp(samples, saved_samples, sizeof(saved_samples)) && periods[0] == saved_period);

    audio_fixture(rejected); put32(rejected + 24, 0);
    CHECK(jw_machine_load(machine, rejected, sizeof(rejected)) == JW_LIMIT_EXCEEDED);
    CHECK(same_machine(machine, before) && !memcmp(samples, saved_samples, sizeof(saved_samples)) && periods[0] == saved_period);

    free(before);
    jw_machine_destroy(machine);
    return test_development_loader_boundaries();
}
static int test_loader(void)
{
    uint8_t bytes[34];
    jw_config config = {JW_API_VERSION, 1};
    jw_machine *machine = NULL;
    jw_state state;
    fixture(bytes);
    CHECK(jw_machine_create(&config, &machine) == JW_OK);
    CHECK(jw_machine_load(machine, bytes, sizeof(bytes)) == JW_OK);
    CHECK(jw_machine_inspect(machine, &state) == JW_OK);
    CHECK(state.content == JW_LOADED && state.pc == 0x1000 && state.sp == 0x200000);
    CHECK(state.payload_bytes == 2 && state.total_steps == 0);
    CHECK(machine->ram[0x1000] == 0x4e && machine->ram[0x1001] == 0x71);
    bytes[32] = 0;
    CHECK(machine->ram[0x1000] == 0x4e && machine->payload[0] == 0x4e);
    machine->ram[0x1000] = 0; machine->ram[0] = 0x5a;
    machine->state.pc = 0x1200; machine->state.total_steps = 99;
    CHECK(jw_machine_reset(machine) == JW_OK);
    CHECK(machine->ram[0] == 0 && machine->ram[0x1000] == 0x4e);
    CHECK(machine->state.pc == 0x1000 && machine->state.total_steps == 0);
    {
        uint8_t *image = calloc(1, (size_t)JW_MAX_CONTENT_BYTES + 1);
        jw_machine *before = malloc(sizeof(*before));
        unsigned mode;
        CHECK(image && before);
        for (mode = 0; mode < 2; ++mode) {
            size_t length, c;
            struct bad_field { unsigned offset; uint32_t value; unsigned width; jw_status expected; };
            static const struct bad_field cases[] = {
                {0, 0, 4, JW_UNSUPPORTED_FORMAT}, {4, 2, 2, JW_UNSUPPORTED_FORMAT},
                {4, 256, 2, JW_UNSUPPORTED_FORMAT}, {6, 31, 2, JW_MALFORMED_CONTENT},
                {6, 8192, 2, JW_MALFORMED_CONTENT}, {8, 0, 4, JW_UNSUPPORTED_PROFILE},
                {8, UINT32_MAX, 4, JW_UNSUPPORTED_PROFILE}, {28, 1, 4, JW_MALFORMED_CONTENT},
                {24, 0, 4, JW_LIMIT_EXCEEDED}, {24, 1, 4, JW_LIMIT_EXCEEDED},
                {24, 65537, 4, JW_LIMIT_EXCEEDED}, {24, UINT32_MAX, 4, JW_LIMIT_EXCEEDED},
                {24, 3, 4, JW_MALFORMED_CONTENT}, {12, 0, 4, JW_MALFORMED_CONTENT},
                {12, 0xffe, 4, JW_MALFORMED_CONTENT}, {12, 0x1001, 4, JW_MALFORMED_CONTENT},
                {12, 0x200000, 4, JW_MALFORMED_CONTENT}, {12, UINT32_MAX-1, 4, JW_MALFORMED_CONTENT},
                {16, 0xffe, 4, JW_MALFORMED_CONTENT}, {16, 0x1001, 4, JW_MALFORMED_CONTENT},
                {16, 0x1002, 4, JW_MALFORMED_CONTENT}, {16, UINT32_MAX-1, 4, JW_MALFORMED_CONTENT},
                {20, 0x1002, 4, JW_MALFORMED_CONTENT}, {20, 0x1005, 4, JW_MALFORMED_CONTENT},
                {20, 0x200002, 4, JW_MALFORMED_CONTENT}, {20, UINT32_MAX, 4, JW_MALFORMED_CONTENT}
            };
            if (mode == 0) {
                jw_machine_destroy(machine);
                CHECK(jw_machine_create(&config, &machine) == JW_OK);
            } else {
                fixture(image);
                CHECK(jw_machine_load(machine, image, 34) == JW_OK);
                machine->ram[0] = 0x77; machine->ram[JW_ARENA_BYTES-1] = 0x88;
                machine->payload[JW_MAX_PAYLOAD_BYTES-1] = 0x99;
                machine->state.pc = 0x1350; machine->state.total_steps = 123;
            }
            memcpy(before, machine, sizeof(*before));
            fixture(image);
            for (length = 0; length < 32; ++length) {
                CHECK(jw_machine_load(machine, image, length) == JW_MALFORMED_CONTENT);
                CHECK(same_machine(machine, before));
            }
            CHECK(jw_machine_load(machine, NULL, 0) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_load(NULL, image, 34) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_load(machine, image, SIZE_MAX) == JW_LIMIT_EXCEEDED);
            CHECK(same_machine(machine, before));
            for (c = 0; c < sizeof(cases)/sizeof(cases[0]); ++c) {
                fixture(image);
                if (cases[c].width == 2) put16(image+cases[c].offset, cases[c].value);
                else put32(image+cases[c].offset, cases[c].value);
                CHECK(jw_machine_load(machine, image, 34) == cases[c].expected);
                CHECK(same_machine(machine, before));
            }
            fixture(image);
            CHECK(jw_machine_load(machine, image, 33) == JW_MALFORMED_CONTENT);
            CHECK(jw_machine_load(machine, image, 35) == JW_MALFORMED_CONTENT);
            image[0] = 0; put32(image+24, UINT32_MAX);
            CHECK(jw_machine_load(machine, image, 34) == JW_UNSUPPORTED_FORMAT);
            CHECK(jw_machine_load(machine, image, (size_t)JW_MAX_CONTENT_BYTES+1) == JW_LIMIT_EXCEEDED);
            CHECK(same_machine(machine, before));
        }
        fixture(image);
        memset(image+32, 0xa5, JW_MAX_PAYLOAD_BYTES);
        put32(image+12, JW_ARENA_BYTES-JW_MAX_PAYLOAD_BYTES);
        put32(image+16, JW_ARENA_BYTES-2);
        put32(image+20, 0x1004);
        put32(image+24, JW_MAX_PAYLOAD_BYTES);
        CHECK(jw_machine_load(machine, image, JW_MAX_CONTENT_BYTES) == JW_OK);
        CHECK(machine->ram[JW_ARENA_BYTES-1] == 0xa5 && machine->state.pc == JW_ARENA_BYTES-2);
        put32(image+12, JW_ARENA_BYTES-JW_MAX_PAYLOAD_BYTES+2);
        CHECK(jw_machine_load(machine, image, JW_MAX_CONTENT_BYTES) == JW_MALFORMED_CONTENT);
        fixture(image); image[32] = 0x70;
        CHECK(jw_machine_load(machine, image, 34) == JW_OK);
        CHECK(machine->ram[0x1000] == 0x70 && machine->ram[JW_ARENA_BYTES-1] == 0);
        CHECK(machine->payload[JW_MAX_PAYLOAD_BYTES-1] == 0);
        free(before); free(image);
    }
    jw_machine_destroy(machine);
    return test_loader_audio_refusal();
}
static int test_api_failures(void)
{
    uint8_t bytes[34];
    jw_machine *machine = NULL;
    jw_config config = {JW_API_VERSION, 1};
    jw_input input = {{0, 0}};
    jw_advance_result result;
    fixture(bytes);
    CHECK(jw_machine_create(&config, &machine) == JW_OK);
    CHECK(jw_machine_load(machine, bytes, sizeof(bytes)) == JW_OK);
    CHECK(jw_machine_advance(machine, 0, &input, &result) == JW_OK);
    CHECK(result.actual_steps == 0 && result.stop_reason == JW_STOP_NO_WORK);
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK);
    CHECK(result.actual_steps == 1 && result.stop_reason == JW_STOP_BUDGET);
    {
        jw_machine *before = malloc(sizeof(*before));
        uint8_t destination[4] = {0x12, 0x34, 0x56, 0x78};
        const uint8_t expected[4] = {0x12, 0x34, 0x56, 0x78};
        unsigned mode, bit, port;
        size_t written = 99;
        CHECK(before != NULL);
        for (mode = 0; mode < 2; ++mode) {
            uint32_t budgets[] = {0, 1, JW_MAX_WORK_STEPS, JW_MAX_WORK_STEPS+1, UINT32_MAX};
            size_t i;
            if (!mode) {
                jw_machine_destroy(machine);
                CHECK(jw_machine_create(&config, &machine) == JW_OK);
            } else CHECK(jw_machine_load(machine, bytes, sizeof(bytes)) == JW_OK);
            machine->ram[17] = 0x5a;
            machine->state.pc = 0x1350; machine->state.total_steps = 123;
            memcpy(before, machine, sizeof(*before));
            for (i = 0; i < sizeof(budgets)/sizeof(budgets[0]); ++i) {
                jw_status status = budgets[i] > JW_MAX_WORK_STEPS ? JW_LIMIT_EXCEEDED :
                    !mode ? JW_NOT_READY : budgets[i] ? JW_GUEST_FAULT : JW_OK;
                memset(&result, 0xa5, sizeof(result));
                CHECK(jw_machine_advance(machine, budgets[i], &input, &result) == status);
                CHECK(result.status == status && result.actual_steps == 0);
                CHECK(!result.video.pixels && !result.video.valid && result.video.format == JW_PIXELS_NONE);
                CHECK(!result.video.width && !result.video.height && !result.video.stride_pixels && !result.video.field_index && !result.video.interlaced);
                CHECK(!result.audio.samples && !result.audio.frames && !result.audio.valid && !result.audio.sample_rate && !result.audio.channels && result.audio.format == JW_AUDIO_NONE);
                if (mode && budgets[i] && budgets[i] <= JW_MAX_WORK_STEPS) {
                    CHECK(machine->state.fault == JW_FAULT_UNSUPPORTED_OPCODE);
                    memcpy(machine, before, sizeof(*before));
                }
                CHECK(same_machine(machine, before));
            }
            CHECK(jw_machine_advance(NULL, 0, &input, &result) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_advance(machine, 0, NULL, &result) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_advance(machine, 0, &input, NULL) == JW_INVALID_ARGUMENT);
            for (port = 0; port < 2; ++port) for (bit = 21; bit < 32; ++bit) {
                input.pads[port] = UINT32_C(1) << bit;
                CHECK(jw_machine_advance(machine, 0, &input, &result) == JW_INVALID_ARGUMENT);
                CHECK(same_machine(machine, before));
                input.pads[port] = 0;
            }
            input.pads[0] = UINT32_MAX;
            CHECK(jw_machine_advance(machine, JW_MAX_WORK_STEPS+1, &input, &result) == JW_LIMIT_EXCEEDED);
            input.pads[0] = JW_PAD_MASK; input.pads[1] = JW_PAD_MASK;
            CHECK(jw_machine_advance(machine, 1, &input, &result) == (mode ? JW_GUEST_FAULT : JW_NOT_READY));
            input.pads[0] = input.pads[1] = 0;
            memcpy(machine, before, sizeof(*before));
            CHECK(jw_machine_media_import(machine, JW_MEDIA_CARTRIDGE, bytes, 34) == JW_UNSUPPORTED);
            CHECK(jw_machine_media_import(machine, JW_MEDIA_CARTRIDGE, NULL, 0) == JW_UNSUPPORTED);
            CHECK(jw_machine_media_import(machine, JW_MEDIA_CARTRIDGE, NULL, 1) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_media_import(machine, (jw_media_kind)0, bytes, 34) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_media_import(NULL, JW_MEDIA_CARTRIDGE, bytes, 34) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_media_import(machine, JW_MEDIA_CARTRIDGE_SAVE, bytes, 34) == JW_UNSUPPORTED);
            written = 99;
            CHECK(jw_machine_media_export(machine, JW_MEDIA_CARTRIDGE_SAVE, destination, 4, &written) == JW_UNSUPPORTED && written == 0);
            CHECK(memcmp(destination, expected, 4) == 0);
            CHECK(jw_machine_media_import(machine, (jw_media_kind)3, bytes, 34) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_media_export(machine, (jw_media_kind)3, destination, 4, &written) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_snapshot_import(machine, bytes, 34) == JW_UNSUPPORTED);
            CHECK(jw_machine_snapshot_import(machine, NULL, 0) == JW_UNSUPPORTED);
            CHECK(jw_machine_snapshot_import(machine, NULL, 1) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_snapshot_import(NULL, bytes, 34) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_media_export(machine, JW_MEDIA_CARTRIDGE, destination, 4, &written) == JW_UNSUPPORTED && written == 0);
            written = 99;
            CHECK(jw_machine_snapshot_export(machine, destination, 4, &written) == JW_UNSUPPORTED && written == 0);
            CHECK(memcmp(destination, expected, 4) == 0);
            CHECK(jw_machine_media_export(machine, JW_MEDIA_CARTRIDGE, NULL, 0, &written) == JW_UNSUPPORTED);
            CHECK(jw_machine_snapshot_export(machine, NULL, 0, &written) == JW_UNSUPPORTED);
            CHECK(jw_machine_media_export(machine, JW_MEDIA_CARTRIDGE, NULL, 1, &written) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_snapshot_export(machine, NULL, 1, &written) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_media_export(machine, (jw_media_kind)0, destination, 4, &written) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_media_export(NULL, JW_MEDIA_CARTRIDGE, destination, 4, &written) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_snapshot_export(NULL, destination, 4, &written) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_media_export(machine, JW_MEDIA_CARTRIDGE, destination, 4, NULL) == JW_INVALID_ARGUMENT);
            CHECK(jw_machine_snapshot_export(machine, destination, 4, NULL) == JW_INVALID_ARGUMENT);
            CHECK(same_machine(machine, before));
        }
        free(before);
    }
    jw_machine_destroy(machine);
    return 0;
}

static int test_cpu_progress(void)
{
    uint8_t bytes[44] = {0}, observed[4] = {0};
    jw_machine *machine = NULL;
    jw_config config = {JW_API_VERSION, 1};
    jw_input input = {{JW_PAD_A, JW_PAD_B}};
    jw_advance_result result;
    jw_state state;
    size_t copied = 99;
    fixture(bytes); put32(bytes+24, 12);
    put16(bytes+32, 0x702a); /* MOVEQ #42,D0 */
    put16(bytes+34, 0x23c0); put32(bytes+36, 0x1800);
    put16(bytes+40, 0x4e72); put16(bytes+42, 0x2700);
    CHECK(jw_machine_create(&config, &machine) == JW_OK);
    CHECK(jw_machine_load(machine, bytes, sizeof(bytes)) == JW_OK);
    CHECK(jw_machine_advance(machine, 20, &input, &result) == JW_OK);
    CHECK(result.actual_steps == 3 && result.retired_instructions == 3 && result.stop_reason == JW_STOP_WAITING);
    CHECK(jw_machine_inspect(machine, &state) == JW_OK);
    CHECK(state.pc == 0x100c && state.sp == 0x200000 && state.sr == 0x2700 && state.d[0] == 42);
    CHECK(state.total_steps == 3 && state.retired_instructions == 3 && state.virtual_ticks == 3);
    CHECK(state.pads[0] == JW_PAD_A && state.pads[1] == JW_PAD_B);
    CHECK(jw_machine_read_ram(machine, 0x1800, observed, 4, &copied) == JW_OK && copied == 4);
    CHECK(observed[0] == 0 && observed[1] == 0 && observed[2] == 0 && observed[3] == 42);
    CHECK(jw_machine_read_ram(machine, JW_ARENA_BYTES-2, observed, 4, &copied) == JW_INVALID_ARGUMENT && copied == 0);
    CHECK(observed[3] == 42);
    CHECK(jw_machine_read_ram(machine, 0xf00050, observed, 2, &copied) == JW_INVALID_ARGUMENT && copied == 0);
    CHECK(jw_machine_read_ram(machine, 0, NULL, 0, &copied) == JW_OK && copied == 0);
    CHECK(jw_machine_read_ram(machine, 0, NULL, 1, &copied) == JW_INVALID_ARGUMENT);
    CHECK(jw_machine_read_ram(NULL, 0, observed, 1, &copied) == JW_INVALID_ARGUMENT);
    CHECK(jw_machine_read_ram(machine, 0, observed, 1, NULL) == JW_INVALID_ARGUMENT);
    CHECK(jw_machine_reset(machine) == JW_OK);
    CHECK(jw_machine_inspect(machine, &state) == JW_OK && !state.stopped && !state.retired_instructions && !state.pads[0]);
    fixture(bytes);
    CHECK(jw_machine_load(machine, bytes, 34) == JW_OK);
    CHECK(jw_machine_advance(machine, 20, &input, &result) == JW_GUEST_FAULT);
    CHECK(result.actual_steps == 1 && result.retired_instructions == 1);
    CHECK(jw_machine_inspect(machine, &state) == JW_OK && state.pc == 0x1002 && state.fault_pc == 0x1002 && state.fault_opcode_valid && state.fault_opcode == 0);
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_GUEST_FAULT && result.actual_steps == 0);
    CHECK(jw_machine_reset(machine) == JW_OK);
    {
        jw_machine *before = malloc(sizeof(*before)); unsigned counter;
        CHECK(before);
        machine->state.total_steps = machine->state.retired_instructions = machine->state.virtual_ticks = UINT64_MAX-1;
        memcpy(before,machine,sizeof(*before));
        CHECK(jw_machine_advance(machine,2,&input,&result)==JW_LIMIT_EXCEEDED && !result.actual_steps && same_machine(machine,before));
        CHECK(jw_machine_advance(machine,1,&input,&result)==JW_OK && result.actual_steps==1);
        CHECK(machine->state.total_steps==UINT64_MAX && machine->state.retired_instructions==UINT64_MAX && machine->state.virtual_ticks==UINT64_MAX);
        memcpy(before,machine,sizeof(*before));
        CHECK(jw_machine_advance(machine,1,&input,&result)==JW_LIMIT_EXCEEDED && !result.actual_steps && same_machine(machine,before));
        CHECK(jw_machine_advance(machine,0,&input,&result)==JW_OK && !result.actual_steps && same_machine(machine,before));
        for(counter=0;counter<5;++counter) {
            CHECK(jw_machine_reset(machine)==JW_OK);
            switch(counter) {
            case 0: machine->state.total_steps=UINT64_MAX; break;
            case 1: machine->state.retired_instructions=UINT64_MAX; break;
            case 2: machine->state.interrupt_entries=UINT64_MAX; break;
            case 3: machine->state.idle_ticks=UINT64_MAX; break;
            default: machine->state.virtual_ticks=UINT64_MAX; break;
            }
            memcpy(before,machine,sizeof(*before));
            CHECK(jw_machine_advance(machine,1,&input,&result)==JW_LIMIT_EXCEEDED && !result.actual_steps && same_machine(machine,before));
        }
        CHECK(jw_machine_read_ram(machine,0,observed,257,&copied)==JW_INVALID_ARGUMENT && !copied);
        free(before);
    }
    jw_machine_destroy(machine);
    return 0;
}

static int test_profile_matching(void)
{
    uint8_t bytes[34];
    jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
    jw_machine *machine = NULL;
    jw_machine *before = malloc(sizeof(*before));
    CHECK(before != NULL);
    fixture(bytes);
    CHECK(jw_machine_create(&config, &machine) == JW_OK);
    CHECK(machine->profile_id == JW_PROFILE_DEVELOPMENT_DIRECT_LOAD);
    memcpy(before, machine, sizeof(*before));
    CHECK(jw_machine_load(machine, bytes, sizeof(bytes)) == JW_UNSUPPORTED_PROFILE);
    CHECK(same_machine(machine, before));
    put32(bytes + 8, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD);
    CHECK(jw_machine_load(machine, bytes, sizeof(bytes)) == JW_OK);
    CHECK(machine->profile_id == JW_PROFILE_DEVELOPMENT_DIRECT_LOAD);
    memcpy(before, machine, sizeof(*before));
    put32(bytes + 8, JW_PROFILE_DIAGNOSTIC_NTSC);
    CHECK(jw_machine_load(machine, bytes, sizeof(bytes)) == JW_UNSUPPORTED_PROFILE);
    CHECK(same_machine(machine, before));
    put32(bytes + 8, UINT32_MAX);
    CHECK(jw_machine_load(machine, bytes, sizeof(bytes)) == JW_UNSUPPORTED_PROFILE);
    CHECK(same_machine(machine, before));
    CHECK(jw_machine_reset(machine) == JW_OK);
    CHECK(machine->profile_id == JW_PROFILE_DEVELOPMENT_DIRECT_LOAD);
    free(before);
    jw_machine_destroy(machine);
    return 0;
}

static int test_tom_profile_lifecycle(void)
{
    uint8_t bytes[64]; jw_machine *tom=NULL,*exceptions=NULL,*before=NULL;
    jw_config c5={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_config c4={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS};
    jw_profile profile; jw_input input={{0,0}}; jw_advance_result result;
    CHECK(jw_profile_query(c5.profile_id,&profile)==JW_OK);
    CHECK(strcmp(profile.name,"jaggywar-development-direct-load-tom")==0);
    CHECK(profile.max_video_width==160 && profile.max_video_height==120);
    CHECK(profile.execution_available && profile.admission_available && profile.input_available && profile.audio_available);
    CHECK(profile.video_available);
    CHECK(profile.media_available==1);
    CHECK(jw_machine_create(&c5,&tom)==JW_OK && jw_machine_create(&c4,&exceptions)==JW_OK);
    before=malloc(sizeof(*before)); CHECK(before);
    tom_fixture(bytes); CHECK(jw_machine_load(tom,bytes,54)==JW_OK);
    CHECK(jw_machine_advance(tom,1,&input,&result)==JW_OK && result.actual_steps==1 && !result.video.valid);
    CHECK(tom->devices.tom_h==1 && tom->devices.tom_v==0 && tom->devices.tom_fields==0);
    memcpy(before,tom,sizeof(*before)); put32(bytes+8,c4.profile_id);
    CHECK(jw_machine_load(tom,bytes,54)==JW_UNSUPPORTED_PROFILE && same_machine(tom,before));
    fixture(bytes); put32(bytes+8,c4.profile_id);
    CHECK(jw_machine_load(exceptions,bytes,34)==JW_OK);
    memcpy(before,exceptions,sizeof(*before)); put32(bytes+8,c5.profile_id);
    CHECK(jw_machine_load(exceptions,bytes,34)==JW_UNSUPPORTED_PROFILE && same_machine(exceptions,before));
    CHECK(jw_machine_reset(tom)==JW_OK && tom->devices.tom_h==0 && tom->devices.tom_v==0 &&
          tom->devices.tom_fields==0 && tom->devices.vi_compare==0 && !tom->devices.vi_pending);
    free(before); jw_machine_destroy(tom); jw_machine_destroy(exceptions); return 0;
}

/* A zeroed raw image with the given big-endian words placed at an offset. */
static uint8_t *raw_image(size_t size, uint32_t offset, const uint16_t *words, size_t count)
{
    uint8_t *image = calloc(1, size);
    size_t i;
    if (!image) return NULL;
    if (offset + 2u*count > size) { free(image); return NULL; }
    for (i = 0; i < count; ++i) put16(image + offset + 2u*i, words[i]);
    return image;
}

/* Authored public fixture: a raw image whose first word at file offset $2000 is
 * distinctive, so a wrong entry or a shifted load cannot hide. File offset 0
 * holds a different authored word, and the two are compared to literals rather
 * than to the machine's own buffer. The bytes are built here, never tracked as a
 * binary file. */
static uint8_t *policy_entry_image(size_t *size)
{
    const size_t n = 0x2100;
    uint8_t *image = calloc(1, n);
    if (!image) return NULL;
    put16(image + 0x0000, 0x4e71);          /* NOP: a different authored word */
    put16(image + 0x2000, 0x203c);          /* MOVE.L #$12345678,D0 */
    put32(image + 0x2002, 0x12345678);
    put16(image + 0x2006, 0x200f);          /* MOVE.L A7,D0: reads the SSP */
    put16(image + 0x2008, 0x4e72);          /* STOP #$2700 */
    put16(image + 0x200a, 0x2700);
    image[n - 1] = 0x5a;                    /* non-zero tail marker */
    *size = n;
    return image;
}

static int test_raw_cartridge_profile(void)
{
    static const uint16_t nops[] = {0x4e71, 0x4e71};
    jw_machine *machine = NULL;
    jw_profile profile;
    jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
    jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_writes writes;
    uint8_t *image;
    uint32_t value = 0;

    CHECK(jw_profile_query(JW_PROFILE_RAW_CARTRIDGE, &profile) == JW_OK);
    CHECK(profile.profile_id == JW_PROFILE_RAW_CARTRIDGE);
    CHECK(strcmp(profile.name, "jaggywar-raw-cartridge-policy-boot") == 0);
    CHECK(profile.max_content_bytes == JW_CARTRIDGE_MAX_BYTES);
    CHECK(profile.max_payload_bytes == 0);
    CHECK(profile.allocation_bytes == sizeof(jw_machine) + (size_t)JW_CARTRIDGE_MAX_BYTES);
    CHECK(profile.media_available == 0 && profile.snapshots_available == 0);
    CHECK(profile.video_available == 0);
    CHECK(profile.max_video_width == 0 && profile.max_video_height == 0);
    CHECK(profile.execution_available == 1 && profile.admission_available == 1);

    CHECK(jw_machine_create(&config, &machine) == JW_OK && machine != NULL);
    CHECK(machine->handoff == NULL && machine->cartridge != NULL);
    image = raw_image(0x2004, 0, nops, 2);
    CHECK(image != NULL);
    put16(image + 0x2000, 0x4e71);
    put16(image + 0x2002, 0x4e71);
    CHECK(jw_machine_load(machine, image, 0x2004) == JW_OK);
    free(image);
    CHECK(machine->state.content == JW_LOADED);
    CHECK(machine->state.load_address == 0 && machine->state.payload_bytes == 0);
    CHECK(machine->state.entry_address == 0x802000 && machine->state.pc == 0x802000);
    CHECK(machine->state.initial_stack == 0x1FFFFC && machine->state.sp == 0x1FFFFC);
    CHECK(machine->state.sr == 0x2700);
    memset(&writes, 0, sizeof(writes));
    CHECK(jw_bus_read(machine, &machine->state, &writes, 0x800000, 2, &value) == 1 && value == 0x4e71);
    CHECK(jw_machine_advance(machine, 2, &input, &result) == JW_OK && result.actual_steps == 2);
    CHECK(machine->state.pc == 0x802004 && machine->state.fault == JW_FAULT_NONE);
    jw_machine_destroy(machine);
    return 0;
}

/* Profile 6's step-0 state is the policy entry: load installs PC, SP and SR
 * from the descriptor entry and stack, zeroes the registers, the RAM and the
 * vector table, and leaves no handoff. A reset reproduces it. */
static int test_policy_entry_state(void)
{
    static const uint16_t nops[] = {0x4e71, 0x4e71};
    jw_machine *machine = NULL, *snapshot = NULL;
    jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
    jw_input input = {{0, 0}};
    jw_advance_result result;
    uint8_t *image;
    size_t i;

    CHECK(jw_machine_create(&config, &machine) == JW_OK && machine != NULL);
    image = raw_image(0x2004, 0x2000, nops, 2);
    CHECK(image != NULL);
    CHECK(jw_machine_load(machine, image, 0x2004) == JW_OK);
    free(image);

    CHECK(machine->state.content == JW_LOADED);
    CHECK(machine->state.pc == 0x802000 && machine->state.entry_address == 0x802000);
    CHECK(machine->state.sp == 0x1FFFFC && machine->state.initial_stack == 0x1FFFFC);
    CHECK(machine->state.sr == 0x2700);
    for (i = 0; i < 8; ++i) CHECK(machine->state.d[i] == 0);
    for (i = 0; i < 7; ++i) CHECK(machine->state.a[i] == 0);
    CHECK(machine->state.inactive_sp == 0);
    CHECK(machine->handoff == NULL && machine->handoff_header_bytes == 0);
    /* jw_machine_read_ram caps a copy at 256 bytes, so read the array directly. */
    for (i = 0; i < 1024; ++i) CHECK(machine->ram[i] == 0);

    /* Deep snapshot: a plain struct copy would alias the cartridge pointer, so
     * the two-reset comparison would compare the buffer with itself. */
    CHECK(snapshot_machine(machine, &snapshot) == 0 && snapshot != NULL);
    CHECK(jw_machine_advance(machine, 2, &input, &result) == JW_OK && result.actual_steps == 2);
    CHECK(jw_machine_reset(machine) == JW_OK);
    CHECK(jw_machine_reset(machine) == JW_OK);
    CHECK(same_machine(machine, snapshot));
    CHECK(machine->state.pc == 0x802000 && machine->state.entry_address == 0x802000);
    CHECK(machine->state.sp == 0x1FFFFC && machine->state.initial_stack == 0x1FFFFC);
    CHECK(machine->state.sr == 0x2700);
    CHECK(machine->state.d[0] == 0);
    for (i = 0; i < 8; ++i) CHECK(machine->state.d[i] == 0);
    for (i = 0; i < 7; ++i) CHECK(machine->state.a[i] == 0);
    CHECK(machine->state.inactive_sp == 0);
    CHECK(machine->handoff == NULL && machine->handoff_header_bytes == 0);
    for (i = 0; i < 1024; ++i) CHECK(machine->ram[i] == 0);

    snapshot_free(snapshot);
    jw_machine_destroy(machine);
    return 0;
}

/* A machine that was never loaded reports no entry and invents none on reset;
 * advance refuses with JW_NOT_READY rather than running from zero. */
static int test_policy_entry_never_loaded(void)
{
    jw_machine *machine = NULL;
    jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
    jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_state state;

    CHECK(jw_machine_create(&config, &machine) == JW_OK && machine != NULL);
    CHECK(machine->cartridge_bytes == 0);
    CHECK(jw_machine_inspect(machine, &state) == JW_OK);
    CHECK(state.content == JW_EMPTY && state.pc == 0 && state.sp == 0 && state.sr == 0);
    CHECK(jw_machine_reset(machine) == JW_OK);
    CHECK(machine->state.pc == 0 && machine->state.sp == 0 && machine->state.sr == 0);
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_NOT_READY &&
          result.stop_reason == JW_STOP_NOT_READY);
    jw_machine_destroy(machine);
    return 0;
}

/* The first fetched word comes from the image's file offset $2000 and equals the
 * authored constant 0x203c, while file offset 0 holds the different authored
 * word 0x4e71, so a wrong offset cannot hide. Neither bus read is compared to
 * the machine's own cartridge buffer, which would shift with an offset error. */
static int test_policy_first_instruction(void)
{
    jw_machine *machine = NULL;
    jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
    jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_writes writes;
    uint8_t *image;
    size_t size = 0;
    uint32_t first = 0, header = 0;

    CHECK(jw_machine_create(&config, &machine) == JW_OK && machine != NULL);
    image = policy_entry_image(&size);
    CHECK(image != NULL && size == 0x2100);
    CHECK(jw_machine_load(machine, image, size) == JW_OK);
    CHECK(machine->cartridge_bytes == (uint32_t)size);
    /* Compare the admitted bytes while the authored image is still alive. */
    CHECK(memcmp(machine->cartridge, image, size) == 0);
    free(image);

    memset(&writes, 0, sizeof(writes));
    CHECK(jw_bus_read(machine, &machine->state, &writes, 0x802000, 2, &first) == 1);
    CHECK(first == 0x203c);                 /* the authored first word at file offset $2000 */
    memset(&writes, 0, sizeof(writes));
    CHECK(jw_bus_read(machine, &machine->state, &writes, 0x800000, 2, &header) == 1);
    CHECK(header == 0x4e71);                /* the different authored word at file offset 0 */
    CHECK(first != header);

    /* One step executes MOVE.L #$12345678,D0 from the policy entry. */
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK);
    CHECK(result.actual_steps == 1 && result.retired_instructions == 1);
    CHECK(machine->state.d[0] == 0x12345678);
    CHECK(machine->state.pc == 0x802006);
    CHECK(machine->state.fault == JW_FAULT_NONE);
    CHECK(machine->state.sr == 0x2700);

    /* The next step executes MOVE.L A7,D0, which reads the policy SSP without
     * depending on any register the load path might have set by accident. */
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK);
    CHECK(result.actual_steps == 1 && result.retired_instructions == 1);
    CHECK(machine->state.d[0] == 0x1FFFFC);
    CHECK(machine->state.pc == 0x802008);
    CHECK(machine->state.fault == JW_FAULT_NONE);
    CHECK(machine->state.sr == 0x2700);

    jw_machine_destroy(machine);
    return 0;
}

static int test_raw_cartridge_faults(void)
{
    static const uint16_t nops[] = {0x4e71, 0x4e71};
    static const uint16_t store_cartridge[] = {0x33fc, 0x0000, 0x0080, 0x0000};
    static const uint16_t store_ram[] = {0x33fc, 0x0000, 0x0000, 0x1000};
    jw_machine *machine = NULL, *tom = NULL;
    jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
    jw_config c5 = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_writes writes;
    uint8_t *image;
    uint32_t value = 0;

    CHECK(jw_machine_create(&config, &machine) == JW_OK && machine != NULL);
    CHECK(machine->handoff == NULL && machine->cartridge != NULL);

    /* The entry offset copied onto the machine at create can be overridden by a
     * test and moves the installed entry; reset keeps it. */
    machine->cartridge_entry_offset = 0x2004;
    image = raw_image(0x2008, 0x2004, nops, 2);
    CHECK(image != NULL);
    CHECK(jw_machine_load(machine, image, 0x2008) == JW_OK);
    free(image);
    CHECK(machine->state.entry_address == 0x802004 && machine->state.pc == 0x802004);
    CHECK(jw_machine_reset(machine) == JW_OK && machine->state.pc == 0x802004);
    machine->cartridge_entry_offset = 0x2000;

    /* A store to the cartridge faults at the exact address and commits no PC. */
    image = raw_image(0x2008, 0x2000, store_cartridge, 4);
    CHECK(image != NULL);
    CHECK(jw_machine_load(machine, image, 0x2008) == JW_OK);
    free(image);
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_GUEST_FAULT);
    CHECK(result.actual_steps == 0 && result.stop_reason == JW_STOP_GUEST_FAULT);
    CHECK(machine->state.fault == JW_FAULT_ADDRESS);
    CHECK(machine->state.fault != JW_FAULT_EXCEPTION_DELIVERY);
    CHECK(machine->state.fault_address == 0x800000 && machine->state.fault_pc == 0x802000);
    CHECK(machine->state.fault_opcode_valid == 1 && machine->state.fault_opcode == 0x33fc);
    CHECK(machine->state.pc == 0x802000);

    /* The same instruction with a RAM destination commits, so the test is not
     * "all writes fault". */
    image = raw_image(0x2008, 0x2000, store_ram, 4);
    CHECK(image != NULL);
    CHECK(jw_machine_load(machine, image, 0x2008) == JW_OK);
    free(image);
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK && result.actual_steps == 1);
    CHECK(machine->state.pc == 0x802008 && machine->state.fault == JW_FAULT_NONE);

    /* The synthetic PIT is present; the profile-5 VI enable is not. */
    memset(&writes, 0, sizeof(writes));
    CHECK(jw_bus_writable(machine, &writes, 0xf00050, 2, 0) == 1);
    CHECK(jw_bus_writable(machine, &writes, 0xf000e0, 2, 0x0100) == 0);
    CHECK(jw_machine_create(&c5, &tom) == JW_OK && tom != NULL);
    memset(&writes, 0, sizeof(writes));
    CHECK(jw_bus_writable(tom, &writes, 0xf000e0, 2, 0x0100) == 1);
    jw_machine_destroy(tom);

    /* A read at $800404 is an ordinary cartridge read, never fatal. */
    image = raw_image(0x2004, 0, nops, 2);
    CHECK(image != NULL);
    put16(image + 0x404, 0xbeef);
    put16(image + 0x2000, 0x4e71);
    put16(image + 0x2002, 0x4e71);
    CHECK(jw_machine_load(machine, image, 0x2004) == JW_OK);
    free(image);
    CHECK(machine->state.fault == JW_FAULT_NONE);
    memset(&writes, 0, sizeof(writes));
    CHECK(jw_bus_read(machine, &machine->state, &writes, 0x800404, 2, &value) == 1 && value == 0xbeef);

    /* A fetch past the admitted length faults at exactly that address even when
     * a valid NOP sits just past the image. */
    image = raw_image(0x2004, 0, nops, 2);
    CHECK(image != NULL);
    put16(image + 0x2000, 0x4e71);
    put16(image + 0x2002, 0x4e71);
    CHECK(jw_machine_load(machine, image, 0x2004) == JW_OK);
    free(image);
    put16(machine->cartridge + 0x2004, 0x4e71);
    put16(machine->cartridge + 0x2006, 0x4e71);
    CHECK(jw_machine_advance(machine, 3, &input, &result) == JW_GUEST_FAULT);
    CHECK(result.actual_steps == 2 && result.stop_reason == JW_STOP_GUEST_FAULT);
    CHECK(machine->state.fault == JW_FAULT_ADDRESS);
    CHECK(machine->state.fault_address == 0x802004 && machine->state.fault_pc == 0x802004);
    CHECK(machine->state.fault_opcode_valid == 0 && machine->state.pc == 0x802004);

    jw_machine_destroy(machine);
    return 0;
}

/* Load a profile-6 image whose entry is MOVEM.L (A0)+,D0-D1 with two longwords
 * at $800000, set A0, and run the one instruction. The machine is handed back
 * for inspection; its advance status is returned. */
static jw_status movem_cartridge_machine(uint32_t a0, jw_machine **out)
{
    static const uint16_t movem[] = {0x4cd8, 0x0003, 0x4e71}; /* MOVEM.L (A0)+,D0-D1; NOP */
    jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
    jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_machine *machine = NULL;
    uint8_t *image;
    jw_status status;

    *out = NULL;
    if ((status = jw_machine_create(&config, &machine)) != JW_OK) return status;
    image = raw_image(0x2008, 0x2000, movem, 3);
    if (!image) { jw_machine_destroy(machine); return JW_OUT_OF_MEMORY; }
    put32(image + 0x0000, 0x11111111);
    put32(image + 0x0004, 0x22222222);
    status = jw_machine_load(machine, image, 0x2008);
    free(image);
    if (status != JW_OK) { jw_machine_destroy(machine); return status; }
    machine->state.a[0] = a0;
    status = jw_machine_advance(machine, 1, &input, &result);
    *out = machine;
    return status;
}

/* MOVEM is an operand read, so an admitted cartridge byte must be readable
 * exactly like a plain MOVE. The narrow cartridge extent admits RAM and the
 * cartridge but not the profile-5 handoff ROM, so profile-5 results stay
 * byte-identical. The positive case fails without that extent (the load faults
 * at $800000); the negative case shows the window is not widened past the
 * admitted length. */
static int test_raw_cartridge_movem(void)
{
    jw_machine *machine = NULL;

    /* MOVEM.L (A0)+,D0-D1 with A0 at $800000 reads the two admitted longwords. */
    CHECK(movem_cartridge_machine(JW_CARTRIDGE_BASE, &machine) == JW_OK);
    CHECK(machine->state.fault == JW_FAULT_NONE);
    CHECK(machine->state.d[0] == 0x11111111 && machine->state.d[1] == 0x22222222);
    CHECK(machine->state.a[0] == JW_CARTRIDGE_BASE + 8);
    CHECK(machine->state.pc == 0x802004);
    jw_machine_destroy(machine);

    /* Negative control: one longword past the admitted image still faults, so the
     * extent is the admitted length, not the whole cartridge window. */
    CHECK(movem_cartridge_machine(JW_CARTRIDGE_BASE + 0x2008, &machine) == JW_GUEST_FAULT);
    CHECK(machine->state.fault == JW_FAULT_ADDRESS);
    CHECK(machine->state.fault_address == JW_CARTRIDGE_BASE + 0x2008);
    jw_machine_destroy(machine);
    return 0;
}

/* A zero width is not a read. mem_read_extent and mem_extent must refuse it so a
 * caller cannot validate zero bytes and then read four (IN-05). */
static int test_extent_width_zero(void)
{
    jw_machine *machine = NULL;
    jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
    CHECK(jw_machine_create(&config, &machine) == JW_OK && machine != NULL);
    CHECK(!mem_extent(0x1000, 0));
    CHECK(!mem_read_extent(machine, 0x1000, 0));
    CHECK(!mem_read_extent(machine, JW_CARTRIDGE_BASE, 0));
    CHECK(mem_read_extent(machine, 0x1000, 2));
    jw_machine_destroy(machine);
    return 0;
}

/* Every refusal leaves the machine byte-identical, including the cartridge
 * area, proven against a deep snapshot. */
static int test_raw_cartridge_refusal(void)
{
    static const uint16_t nops[] = {0x4e71, 0x4e71};
    jw_machine *machine = NULL, *snapshot = NULL;
    jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
    uint8_t *image, *oversize, *short_image;
    const size_t size = 0x2004;

    CHECK(jw_machine_create(&config, &machine) == JW_OK && machine != NULL);
    image = raw_image(size, 0, nops, 2);
    CHECK(image != NULL);
    put16(image + 0x2000, 0x4e71);
    put16(image + 0x2002, 0x4e71);
    CHECK(jw_machine_load(machine, image, size) == JW_OK);
    free(image);
    CHECK(machine->state.entry_address == 0x802000 && machine->state.initial_stack == 0x1FFFFC);
    CHECK(snapshot_machine(machine, &snapshot) == 0 && snapshot != NULL);

    oversize = calloc(1, (size_t)JW_CARTRIDGE_MAX_BYTES + 1u);
    CHECK(oversize != NULL);
    CHECK(jw_machine_load(machine, oversize, (size_t)JW_CARTRIDGE_MAX_BYTES + 1u) == JW_LIMIT_EXCEEDED);
    CHECK(same_machine(machine, snapshot));
    CHECK(jw_machine_load(machine, (const uint8_t *)"JGD1", 4) == JW_UNSUPPORTED_FORMAT);
    CHECK(same_machine(machine, snapshot));
    short_image = calloc(1, 0x2000);
    CHECK(short_image != NULL);
    CHECK(jw_machine_load(machine, short_image, 0x2000) == JW_MALFORMED_CONTENT);
    CHECK(same_machine(machine, snapshot));
    free(short_image);
    free(oversize);

    /* The refused loads left the prior entry and stack intact, so a following
     * reset still starts where the admitted image said. */
    CHECK(machine->state.entry_address == 0x802000 && machine->state.initial_stack == 0x1FFFFC);
    CHECK(jw_machine_reset(machine) == JW_OK);
    CHECK(machine->state.pc == 0x802000 && machine->state.sp == 0x1FFFFC);

    snapshot_free(snapshot);
    jw_machine_destroy(machine);
    return 0;
}

/* Exact admission boundaries and the size-then-magic precedence. Small cases
 * use an exactly sized buffer so a magic check that reads past the supplied
 * length is an out-of-bounds read under the sanitizer legs. */
static int test_raw_cartridge_boundaries(void)
{
    static const struct row {
        size_t size;
        const char *magic;
        uint32_t profile_claim;
        jw_status expected;
    } rows[] = {
        {0x2000, NULL, 0, JW_MALFORMED_CONTENT},
        {0x2001, NULL, 0, JW_MALFORMED_CONTENT},
        {0x2002, NULL, 0, JW_OK},
        {0x2003, NULL, 0, JW_OK},
        {(size_t)JW_CARTRIDGE_MAX_BYTES - 1u, NULL, 0, JW_OK},
        {(size_t)JW_CARTRIDGE_MAX_BYTES, NULL, 0, JW_OK},
        {(size_t)JW_CARTRIDGE_MAX_BYTES + 1u, NULL, 0, JW_LIMIT_EXCEEDED},
        {SIZE_MAX, NULL, 0, JW_LIMIT_EXCEEDED},
        {4, "JGD1", 0, JW_UNSUPPORTED_FORMAT},
        {4, "JWH1", 0, JW_UNSUPPORTED_FORMAT},
        {4, "JWH2", 0, JW_UNSUPPORTED_FORMAT},
        {4, "\x7f" "ELF", 0, JW_UNSUPPORTED_FORMAT},
        {2, "PK", 0, JW_UNSUPPORTED_FORMAT},
        {1, NULL, 0, JW_MALFORMED_CONTENT},
        /* A well-formed JGD1 envelope claiming profile 6 is refused as a format,
         * not parsed: the magic precedes the profile field. */
        {34, "JGD1", JW_PROFILE_RAW_CARTRIDGE, JW_UNSUPPORTED_FORMAT},
        /* Size precedes magic: an oversize JGD1-prefixed input is a limit. */
        {(size_t)JW_CARTRIDGE_MAX_BYTES + 1u, "JGD1", 0, JW_LIMIT_EXCEEDED}
    };
    uint8_t *big = malloc((size_t)JW_CARTRIDGE_MAX_BYTES + 1u);
    jw_machine *machine = NULL;
    jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
    size_t i;

    CHECK(big != NULL);
    CHECK(jw_machine_create(&config, &machine) == JW_OK && machine != NULL);
    for (i = 0; i < sizeof(rows)/sizeof(rows[0]); ++i) {
        const int exact = rows[i].size <= 0x2004u;
        uint8_t *image = exact ? calloc(1, rows[i].size ? rows[i].size : 1u) : big;
        CHECK(image != NULL);
        if (!exact) memset(image, 0, 4);
        if (rows[i].magic) memcpy(image, rows[i].magic, strlen(rows[i].magic));
        if (rows[i].profile_claim) put32(image + 8, rows[i].profile_claim);
        if (jw_machine_load(machine, image, rows[i].size) != rows[i].expected) {
            fprintf(stderr, "%s:%d: boundary row %u size %zu\n",
                    __FILE__, __LINE__, (unsigned)i, rows[i].size);
            if (exact) free(image);
            free(big);
            jw_machine_destroy(machine);
            return 1;
        }
        if (exact) free(image);
    }
    free(big);
    jw_machine_destroy(machine);
    return 0;
}

/* Every query field for profiles 1-5 is pinned here. The committed accepted-set
 * ratchet is profiles 1-4; profile 5 has no separate ratchet row, so this test
 * is its query-level evidence. Profile 6 adds only the stated allocation. */
static int test_profile_query_identity(void)
{
    static const struct {
        uint32_t id;
        const char *name;
        uint32_t width, height, media;
    } rows[] = {
        {1, "jaggywar-diagnostic-ntsc", 16, 2, 0},
        {2, "jaggywar-development-direct-load", 160, 120, 0},
        {3, "jaggywar-development-direct-load-320x240", 320, 240, 0},
        {4, "jaggywar-development-direct-load-exceptions", 160, 120, 0},
        {5, "jaggywar-development-direct-load-tom", 160, 120, 1}
    };
    jw_profile first = {0}, profile = {0}, raw = {0};
    size_t i;

    for (i = 0; i < sizeof(rows)/sizeof(rows[0]); ++i) {
        CHECK(jw_profile_query(rows[i].id, &profile) == JW_OK);
        CHECK(profile.profile_id == rows[i].id);
        CHECK(strcmp(profile.name, rows[i].name) == 0);
        CHECK(profile.arena_bytes == 2097152);
        CHECK(profile.max_payload_bytes == 65536);
        CHECK(profile.max_content_bytes == 65568);
        CHECK(profile.max_work_steps == 1000000);
        CHECK(profile.admission_available == 1 && profile.execution_available == 1 &&
              profile.input_available == 1 && profile.video_available == 1 &&
              profile.audio_available == 1);
        CHECK(profile.logical_input_ports == 2 && profile.logical_input_mask == JW_PAD_MASK);
        CHECK(profile.max_video_width == rows[i].width && profile.max_video_height == rows[i].height);
        CHECK(profile.media_available == rows[i].media);
        CHECK(profile.snapshots_available == 0);
        CHECK(profile.allocation_bytes == sizeof(jw_machine));
        if (i == 0) first = profile;
        else CHECK(profile.allocation_bytes == first.allocation_bytes);
    }

    CHECK(jw_profile_query(JW_PROFILE_RAW_CARTRIDGE, &raw) == JW_OK);
    CHECK(raw.profile_id == JW_PROFILE_RAW_CARTRIDGE);
    CHECK(strcmp(raw.name, "jaggywar-raw-cartridge-policy-boot") == 0);
    CHECK(raw.max_content_bytes == 2097152);
    CHECK(raw.max_payload_bytes == 0);
    CHECK(raw.max_work_steps == 1000000);
    /* Profile 6 offers no object-list video: the query must not advertise a
     * capability whose render path always faults. */
    CHECK(raw.video_available == 0);
    CHECK(raw.max_video_width == 0 && raw.max_video_height == 0);
    CHECK(raw.media_available == 0 && raw.snapshots_available == 0);
    CHECK(raw.allocation_bytes == first.allocation_bytes + 2097152);
    return 0;
}

int main(int argc, char **argv)
{
    jw_profile profile;
    if (argc == 2 && !strcmp(argv[1], "cpu")) return test_cpu_progress();
    if (argc == 2 && strcmp(argv[1], "loader") == 0) return test_loader();
    if (argc == 2 && strcmp(argv[1], "api") == 0) return test_api_failures();
    if ((argc == 3 || argc == 4) && strcmp(argv[1], "--write-fixture") == 0) {
        uint8_t bytes[64] = {0};
        uint8_t chunk[4096];
        size_t length = 34, i;
        int raw_nops = 0;
        FILE *file;
        fixture(bytes);
        if (argc == 4) {
            if (!strcmp(argv[3], "loop")) { bytes[32]=0x60; bytes[33]=0xfe; }
            else if (!strcmp(argv[3], "empty")) length = 0;
            else if (!strcmp(argv[3], "truncated")) length = 31;
            else if (!strcmp(argv[3], "trailing")) length = 35;
            else if (!strcmp(argv[3], "endian")) { bytes[4] = 1; bytes[5] = 0; }
            else if (!strcmp(argv[3], "oversize")) length = (size_t)JW_MAX_CONTENT_BYTES+1;
            else if (!strcmp(argv[3], "raw")) { length = (size_t)JW_CARTRIDGE_MAX_BYTES; raw_nops = 1; }
            else if (!strcmp(argv[3], "raw-oversize")) { length = (size_t)JW_CARTRIDGE_MAX_BYTES + 1u; raw_nops = 1; }
            else if (!strcmp(argv[3], "tom")) { tom_fixture(bytes); length = 54; }
            else if (!strcmp(argv[3], "dsp-fault")) { dsp_fault_fixture(bytes); length = 52; }
            else return 2;
        }
        file = fopen(argv[2], "wb");
        CHECK(file != NULL);
        if (length <= sizeof(bytes)) CHECK(fwrite(bytes, 1, length, file) == length);
        else {
            /* Large fixtures are generated under the build tree only, never
             * tracked. The raw modes place two NOPs at the entry offset. */
            memset(chunk, 0, sizeof(chunk));
            for (i = 0; i < length; i += sizeof(chunk)) {
                const size_t n = length - i < sizeof(chunk) ? length - i : sizeof(chunk);
                const int holds_nops = raw_nops && i <= 0x2000u && 0x2000u + 4u <= i + n;
                if (holds_nops) {
                    put16(chunk + (0x2000u - i), 0x4e71);
                    put16(chunk + (0x2002u - i), 0x4e71);
                }
                CHECK(fwrite(chunk, 1, n, file) == n);
                if (holds_nops) {
                    put16(chunk + (0x2000u - i), 0);
                    put16(chunk + (0x2002u - i), 0);
                }
            }
        }
        CHECK(fclose(file) == 0);
        return 0;
    }
    if (argc != 1 && !(argc == 2 && (!strcmp(argv[1], "--expect-wrong") ||
                                     !strcmp(argv[1], "--expect-wrong-cartridge") ||
                                     !strcmp(argv[1], "--expect-wrong-movem") ||
                                     !strcmp(argv[1], "--expect-wrong-policy-entry") ||
                                     !strcmp(argv[1], "--expect-wrong-policy-stack") ||
                                     !strcmp(argv[1], "--expect-wrong-policy-first-word") ||
                                     !strcmp(argv[1], "--expect-wrong-policy-refusal")))) return 2;
    CHECK(jw_profile_query(1, &profile) == JW_OK);
    CHECK(profile.profile_id == 1);
    CHECK(strcmp(profile.name, "jaggywar-diagnostic-ntsc") == 0);
    if (argc == 2 && strcmp(argv[1], "--expect-wrong") == 0) {
        CHECK(profile.profile_id == 2);
    }
    if (argc == 2 && strcmp(argv[1], "--expect-wrong-movem") == 0) {
        jw_machine *machine = NULL;
        const jw_status status = movem_cartridge_machine(JW_CARTRIDGE_BASE, &machine);
        jw_machine_destroy(machine);
        /* Deliberately wrong expectation: before the fix a MOVEM load from the
         * cartridge faulted. With the fix it succeeds, so this control exits 1
         * with the marker; a regression that restores the fault lets the control
         * pass and TestVerification reports the missing marker as a failure.
         * Require exactly JW_OK for the fix-present branch: any other status
         * means the control cannot tell the targeted regression from an
         * unrelated load failure, so it fails loudly with a distinct code
         * instead of reporting the marker. */
        if (status == JW_GUEST_FAULT) return 0;
        if (status != JW_OK) {
            fprintf(stderr, "%s:%d: movem control could not distinguish: %s\n",
                    __FILE__, __LINE__, jw_status_string(status));
            return 2;
        }
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, "movem cartridge read");
        return 1;
    }
    if (argc == 2 && strcmp(argv[1], "--expect-wrong-cartridge") == 0) {
        static const uint16_t nops[] = {0x4e71, 0x4e71};
        jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
        jw_machine *machine = NULL, *snapshot = NULL;
        uint8_t *image;
        int detected;
        CHECK(jw_machine_create(&config, &machine) == JW_OK && machine != NULL);
        image = raw_image(0x2004, 0, nops, 2);
        CHECK(image != NULL);
        put16(image + 0x2000, 0x4e71);
        put16(image + 0x2002, 0x4e71);
        CHECK(jw_machine_load(machine, image, 0x2004) == JW_OK);
        free(image);
        CHECK(snapshot_machine(machine, &snapshot) == 0 && snapshot != NULL);
        machine->cartridge[0x10] ^= 0xff;
        detected = !same_machine(machine, snapshot);
        snapshot_free(snapshot);
        jw_machine_destroy(machine);
        /* Deliberately failing control: the deep comparison must detect the
         * flipped cartridge byte. A shallow compare returns 0 here, lets this
         * control pass, and TestVerification treats that as the failure. The
         * resources are freed first so a leak detector cannot mask the exit. */
        if (detected) {
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, "same_machine(machine, snapshot)");
            return 1;
        }
        return 0;
    }
    /* Policy-entry control: a descriptor override must move the step-0 PC to
     * $802004. With the entry honoured this exits 1 with the marker; a regression
     * that hard-codes $802000 exits 0 and TestVerification reports the missing
     * marker. Any other load status cannot distinguish its target from an
     * unrelated failure, so it prints a distinct line and exits 2. The machine is
     * destroyed before the exit so a leak detector cannot mask the code. */
    if (argc == 2 && strcmp(argv[1], "--expect-wrong-policy-entry") == 0) {
        jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
        jw_machine *machine = NULL;
        uint8_t *image;
        size_t size = 0;
        jw_status status;
        uint32_t pc;
        if (jw_machine_create(&config, &machine) != JW_OK || machine == NULL) {
            fprintf(stderr, "%s:%d: policy entry control could not create the machine\n", __FILE__, __LINE__);
            return 2;
        }
        machine->cartridge_entry_offset = 0x2004;   /* move the descriptor's value */
        image = policy_entry_image(&size);
        if (image == NULL) {
            fprintf(stderr, "%s:%d: policy entry control could not build the image\n", __FILE__, __LINE__);
            jw_machine_destroy(machine);
            return 2;
        }
        status = jw_machine_load(machine, image, size);
        free(image);
        pc = machine->state.pc;
        jw_machine_destroy(machine);
        if (status == JW_OK && pc == 0x802004) {
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, "policy entry pc");
            return 1;
        }
        if (status == JW_OK && pc == 0x802000) return 0;
        fprintf(stderr, "%s:%d: policy entry control could not distinguish: %s\n",
                __FILE__, __LINE__, jw_status_string(status));
        return 2;
    }
    /* Policy-stack control: a descriptor override must move the initial SP to
     * $1000. With the stack honoured this exits 1 with the marker; a regression
     * that hard-codes $1FFFFC exits 0. */
    if (argc == 2 && strcmp(argv[1], "--expect-wrong-policy-stack") == 0) {
        jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
        jw_machine *machine = NULL;
        uint8_t *image;
        size_t size = 0;
        jw_status status;
        uint32_t sp;
        if (jw_machine_create(&config, &machine) != JW_OK || machine == NULL) {
            fprintf(stderr, "%s:%d: policy stack control could not create the machine\n", __FILE__, __LINE__);
            return 2;
        }
        machine->cartridge_initial_stack = 0x1000;  /* move the descriptor's value */
        image = policy_entry_image(&size);
        if (image == NULL) {
            fprintf(stderr, "%s:%d: policy stack control could not build the image\n", __FILE__, __LINE__);
            jw_machine_destroy(machine);
            return 2;
        }
        status = jw_machine_load(machine, image, size);
        free(image);
        sp = machine->state.sp;
        jw_machine_destroy(machine);
        if (status == JW_OK && sp == 0x1000) {
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, "policy initial stack");
            return 1;
        }
        if (status == JW_OK && sp == 0x1FFFFC) return 0;
        fprintf(stderr, "%s:%d: policy stack control could not distinguish: %s\n",
                __FILE__, __LINE__, jw_status_string(status));
        return 2;
    }
    /* Policy-first-word control: the first step must fetch the word at file
     * offset $2000 (MOVE.L #$12345678,D0), so D0 becomes $12345678 and PC reaches
     * $802006. A regression that fetches from file offset 0 runs the NOP there,
     * leaving D0 zero and PC at $802002, and this control exits 0. */
    if (argc == 2 && strcmp(argv[1], "--expect-wrong-policy-first-word") == 0) {
        jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
        jw_machine *machine = NULL;
        jw_input input = {{0, 0}};
        jw_advance_result result;
        uint8_t *image;
        size_t size = 0;
        jw_status status;
        uint32_t d0, pc;
        if (jw_machine_create(&config, &machine) != JW_OK || machine == NULL) {
            fprintf(stderr, "%s:%d: policy first-word control could not create the machine\n", __FILE__, __LINE__);
            return 2;
        }
        image = policy_entry_image(&size);
        if (image == NULL) {
            fprintf(stderr, "%s:%d: policy first-word control could not build the image\n", __FILE__, __LINE__);
            jw_machine_destroy(machine);
            return 2;
        }
        status = jw_machine_load(machine, image, size);
        free(image);
        if (status != JW_OK) {
            fprintf(stderr, "%s:%d: policy first-word control could not load: %s\n",
                    __FILE__, __LINE__, jw_status_string(status));
            jw_machine_destroy(machine);
            return 2;
        }
        status = jw_machine_advance(machine, 1, &input, &result);
        d0 = machine->state.d[0];
        pc = machine->state.pc;
        jw_machine_destroy(machine);
        if (status == JW_OK && d0 == 0x12345678 && pc == 0x802006) {
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, "policy first word");
            return 1;
        }
        if (status == JW_OK && d0 == 0 && pc == 0x802002) return 0;
        fprintf(stderr, "%s:%d: policy first-word control could not distinguish: %s\n",
                __FILE__, __LINE__, jw_status_string(status));
        return 2;
    }
    /* Policy-refusal control: an image shorter than the entry offset plus two
     * bytes must be refused as JW_MALFORMED_CONTENT. A regression that clamps
     * instead of refusing accepts it and this control exits 0. */
    if (argc == 2 && strcmp(argv[1], "--expect-wrong-policy-refusal") == 0) {
        jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
        jw_machine *machine = NULL;
        uint8_t *image;
        size_t size = 0;
        jw_status status;
        if (jw_machine_create(&config, &machine) != JW_OK || machine == NULL) {
            fprintf(stderr, "%s:%d: policy refusal control could not create the machine\n", __FILE__, __LINE__);
            return 2;
        }
        image = policy_entry_image(&size);
        if (image == NULL) {
            fprintf(stderr, "%s:%d: policy refusal control could not build the image\n", __FILE__, __LINE__);
            jw_machine_destroy(machine);
            return 2;
        }
        status = jw_machine_load(machine, image, 0x2001);
        free(image);
        jw_machine_destroy(machine);
        if (status == JW_MALFORMED_CONTENT) {
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, "policy refusal status");
            return 1;
        }
        if (status == JW_OK) return 0;
        fprintf(stderr, "%s:%d: policy refusal control could not distinguish: %s\n",
                __FILE__, __LINE__, jw_status_string(status));
        return 2;
    }
    CHECK(profile.arena_bytes == 2097152);
    CHECK(profile.max_content_bytes == 65568);
    CHECK(profile.max_work_steps == 1000000);
    CHECK(profile.execution_available == 1);
    CHECK(profile.allocation_bytes > 0);
    CHECK(profile.max_video_width == 16 && profile.max_video_height == 2);
    CHECK(profile.logical_input_ports == 2 && profile.logical_input_mask == JW_PAD_MASK);
    CHECK(profile.audio_available == 1 && profile.media_available == 0 && profile.snapshots_available == 0);
    {
        jw_profile development;
        CHECK(jw_profile_query(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD, &development) == JW_OK);
        CHECK(development.profile_id == JW_PROFILE_DEVELOPMENT_DIRECT_LOAD);
        CHECK(strcmp(development.name, "jaggywar-development-direct-load") == 0);
    CHECK(development.max_video_width == 160 && development.max_video_height == 120);
        CHECK(development.logical_input_ports == 2 && development.logical_input_mask == JW_PAD_MASK);
        CHECK(development.audio_available == 1 && development.media_available == 0 && development.snapshots_available == 0);
    }
    {
        jw_profile larger, cleared = {0};
        jw_config config = {JW_API_VERSION, 7};
        jw_machine *machine = NULL;
        CHECK(jw_profile_query(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_320X240, &larger) == JW_OK);
        CHECK(larger.profile_id == 3);
        CHECK(strcmp(larger.name, "jaggywar-development-direct-load-320x240") == 0);
        CHECK(larger.max_video_width == 320 && larger.max_video_height == 240);
        CHECK(larger.logical_input_ports == 2 && larger.logical_input_mask == JW_PAD_MASK);
        CHECK(larger.audio_available == 1 && larger.media_available == 0 && larger.snapshots_available == 0);
        memset(&larger, 0xa5, sizeof(larger));
        CHECK(jw_profile_query(7, &larger) == JW_UNSUPPORTED_PROFILE);
        CHECK(memcmp(&larger, &cleared, sizeof(larger)) == 0);
        CHECK(jw_machine_create(&config, &machine) == JW_UNSUPPORTED_PROFILE && machine == NULL);
    }
    {
        jw_profile exceptions;
        CHECK(jw_profile_query(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS, &exceptions) == JW_OK);
        CHECK(exceptions.profile_id == 4);
        CHECK(strcmp(exceptions.name, "jaggywar-development-direct-load-exceptions") == 0);
        CHECK(exceptions.max_video_width == 160 && exceptions.max_video_height == 120);
        CHECK(exceptions.logical_input_ports == 2 && exceptions.logical_input_mask == JW_PAD_MASK);
        CHECK(exceptions.audio_available == 1 && exceptions.media_available == 0 && exceptions.snapshots_available == 0);
    }
    {
        jw_machine *machine = NULL;
        jw_config config = {JW_API_VERSION, 1};
        jw_state state;
        CHECK(jw_machine_create(&config, &machine) == JW_OK);
        CHECK(machine != NULL);
        CHECK(jw_machine_inspect(machine, &state) == JW_OK);
        CHECK(state.content == JW_EMPTY && state.total_steps == 0);
        CHECK(jw_machine_reset(machine) == JW_OK);
        jw_machine_destroy(machine);
        jw_machine_destroy(NULL);
    }
    {
        jw_config config = {JW_API_VERSION, 1};
        jw_machine *a = NULL, *b = NULL;
        jw_state before, after, zero = {0};
        jw_profile empty = {0};
        fail_next_allocation = 1;
        CHECK(jw_machine_create(&config, &a) == JW_OUT_OF_MEMORY);
        CHECK(a == NULL);
        CHECK(jw_machine_create(&config, &a) == JW_OK);
        CHECK(jw_machine_create(&config, &b) == JW_OK);
        CHECK(a != b);
        CHECK(a->ram[0] == 0 && a->ram[JW_ARENA_BYTES - 1] == 0);
        a->ram[0] = 0x5a;
        CHECK(b->ram[0] == 0);
        CHECK(jw_machine_inspect(b, &before) == JW_OK);
        CHECK(jw_machine_reset(a) == JW_OK);
        CHECK(a->ram[0] == 0);
        jw_machine_destroy(a);
        CHECK(jw_machine_inspect(b, &after) == JW_OK);
        CHECK(memcmp(&before, &after, sizeof(before)) == 0);
        jw_machine_destroy(b);
        CHECK(jw_machine_create(NULL, &a) == JW_INVALID_ARGUMENT && a == NULL);
        CHECK(jw_machine_create(&config, NULL) == JW_INVALID_ARGUMENT);
        config.api_version = 1;
        CHECK(jw_machine_create(&config, &a) == JW_UNSUPPORTED && a == NULL);
        config.api_version = 2;
        CHECK(jw_machine_create(&config, &a) == JW_UNSUPPORTED && a == NULL);
        config.api_version = UINT32_MAX;
        CHECK(jw_machine_create(&config, &a) == JW_UNSUPPORTED && a == NULL);
        config.api_version = JW_API_VERSION; config.profile_id = 0;
        CHECK(jw_machine_create(&config, &a) == JW_UNSUPPORTED_PROFILE && a == NULL);
        config.profile_id = UINT32_MAX;
        CHECK(jw_machine_create(&config, &a) == JW_UNSUPPORTED_PROFILE && a == NULL);
        CHECK(jw_machine_reset(NULL) == JW_INVALID_ARGUMENT);
        memset(&after, 0xa5, sizeof(after));
        CHECK(jw_machine_inspect(NULL, &after) == JW_INVALID_ARGUMENT);
        CHECK(memcmp(&after, &zero, sizeof(after)) == 0);
        CHECK(jw_machine_inspect(NULL, NULL) == JW_INVALID_ARGUMENT);
        memset(&profile, 0xa5, sizeof(profile));
        CHECK(jw_profile_query(0, &profile) == JW_UNSUPPORTED_PROFILE);
        CHECK(memcmp(&profile, &empty, sizeof(profile)) == 0);
        CHECK(jw_profile_query(UINT32_MAX, &profile) == JW_UNSUPPORTED_PROFILE);
        CHECK(memcmp(&profile, &empty, sizeof(profile)) == 0);
        CHECK(jw_profile_query(1, NULL) == JW_INVALID_ARGUMENT);
        CHECK(strcmp(jw_status_string((jw_status)999), "unknown_status") == 0);
    }
    {
        jw_config config = {JW_API_VERSION, JW_PROFILE_RAW_CARTRIDGE};
        jw_machine *machine = NULL;
        /* The instance allocation succeeds, then the cartridge allocation fails. */
        fail_allocation_after = 1;
        CHECK(jw_machine_create(&config, &machine) == JW_OUT_OF_MEMORY);
        CHECK(machine == NULL);
        fail_allocation_after = -1;
        CHECK(jw_machine_create(&config, &machine) == JW_OK && machine != NULL);
        jw_machine_destroy(machine);
    }
    CHECK(test_raw_cartridge_boundaries() == 0);
    CHECK(test_raw_cartridge_refusal() == 0);
    CHECK(test_raw_cartridge_profile() == 0);
    CHECK(test_policy_entry_state() == 0);
    CHECK(test_policy_entry_never_loaded() == 0);
    CHECK(test_policy_first_instruction() == 0);
    CHECK(test_raw_cartridge_faults() == 0);
    CHECK(test_raw_cartridge_movem() == 0);
    CHECK(test_extent_width_zero() == 0);
    CHECK(test_profile_query_identity() == 0);
    CHECK(test_tom_profile_lifecycle() == 0);
    return test_profile_matching();
}
