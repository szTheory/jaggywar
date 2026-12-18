#include "tom_cry.h"
#include "cpu.h"
#include "cartridge_handoff.h"
#include "machine_compare.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        free(machine); \
        return 1; \
    } \
} while (0)

static void put_phrase(jw_machine *machine, uint32_t address, uint64_t phrase)
{
    store_be(machine->ram + address, 4, (uint32_t)(phrase >> 32));
    store_be(machine->ram + address + 4, 4, (uint32_t)phrase);
}

/* One step that must fault at `address` and change only the fault fields. */
static int faults_atomically(jw_machine *machine, jw_machine *before, uint32_t address)
{
    const jw_input input = {{0, 0}};
    jw_advance_result result;
    memcpy(before, machine, sizeof(*before));
    if (jw_machine_advance(machine, 1, &input, &result) != JW_GUEST_FAULT || result.actual_steps ||
        !machine->state.fault || machine->state.fault_address != address)
        return 0;
    before->state.fault = machine->state.fault;
    before->state.fault_pc = machine->state.fault_pc;
    before->state.fault_address = machine->state.fault_address;
    before->state.fault_opcode = machine->state.fault_opcode;
    before->state.fault_opcode_valid = machine->state.fault_opcode_valid;
    const int unchanged = same_machine(machine, before);
    machine->state.fault = 0;
    return unchanged;
}

static void put_long_move(uint8_t *p, uint32_t value, uint32_t address)
{
    store_be(p, 2, 0x23fc);
    store_be(p + 2, 4, value);
    store_be(p + 6, 4, address);
}

/* A handoff image whose program sets both transmit words and the serial clock,
 * writes `mode` to SMODE in step 4 and stops. */
static void serial_handoff(uint8_t *image, uint32_t divider, uint32_t mode)
{
    const uint32_t sp = 0x1000, pc = JW_HANDOFF_ROM_BASE;
    uint8_t *ram = image + JW_HANDOFF_HEADER_BYTES, *rom = ram + JW_ARENA_BYTES;
    memset(image, 0, JW_HANDOFF_CONTENT_BYTES);
    memcpy(image, "JWH1", 4);
    store_be(image + 64, 4, sp);
    store_be(image + 72, 4, pc);
    store_be(image + 76, 4, 0x2700);
    store_be(ram, 4, sp);
    store_be(ram + 4, 4, pc);
    put_long_move(rom, 0x4000, 0xf1a148);
    put_long_move(rom + 10, 0xc000, 0xf1a14c);
    put_long_move(rom + 20, divider, 0xf1a150);
    put_long_move(rom + 30, mode, 0xf1a154);
    store_be(rom + 40, 4, 0x4e722700); /* STOP #$2700 */
}

/* A handoff image whose program reads the aligned long at JOYSTICK and stops. */
static void joystick_handoff(uint8_t *image)
{
    const uint32_t sp = 0x1000, pc = JW_HANDOFF_ROM_BASE;
    uint8_t *ram = image + JW_HANDOFF_HEADER_BYTES, *rom = ram + JW_ARENA_BYTES;
    memset(image, 0, JW_HANDOFF_CONTENT_BYTES);
    memcpy(image, "JWH1", 4);
    store_be(image + 64, 4, sp);
    store_be(image + 72, 4, pc);
    store_be(image + 76, 4, 0x2700);
    store_be(ram, 4, sp);
    store_be(ram + 4, 4, pc);
    store_be(rom, 2, 0x2039); /* MOVE.L (0xF14000),D0 */
    store_be(rom + 2, 4, 0x00f14000);
    store_be(rom + 6, 4, 0x4e722700); /* STOP #$2700 */
}

/* A distinct selector, pad and EEPROM state pins the word order and the EEPROM
 * bit position. With 0x807E in JOYSTICK, pad 0 Up+A and the EEPROM busy, the
 * JOYSTICK word reads 0xfe7e (data output 0 in bit 0) and JOYBUTS reads 0xfffd,
 * so the aligned long is 0xfe7efffd. Profiles 1 to 4 have no EEPROM and keep
 * JOYSTICK bit 0 high. */
static int joystick_long_read(void)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    const jw_input input = {{JW_PAD_UP | JW_PAD_A, 0}};
    jw_advance_result result;
    jw_machine *machine = NULL;
    uint8_t *image = malloc(JW_HANDOFF_CONTENT_BYTES);
    uint32_t word = 0;
    CHECK(image && jw_machine_create(&config, &machine) == JW_OK);
    joystick_handoff(image);
    CHECK(jw_machine_load_cartridge_handoff(machine, image, JW_HANDOFF_CONTENT_BYTES) == JW_OK);
    machine->devices.joystick = 0x807e;
    machine->devices.eeprom.busy = 1;
    CHECK(jw_machine_advance(machine, 1000, &input, &result) == JW_OK && !machine->state.fault);
    CHECK(machine->state.d[0] == 0xfe7efffd);
    CHECK((machine->state.d[0] >> 16) == 0xfe7e);        /* JOYSTICK half */
    CHECK((machine->state.d[0] & 0xffff) == 0xfffd);     /* JOYBUTS half */
    CHECK(!((machine->state.d[0] >> 16) & 1u));          /* EEPROM DO in JOYSTICK bit 0 */
    CHECK(!jw_devices_read(machine, &machine->state, 0xf14002, 4, &word));
    jw_machine_destroy(machine);

    /* The aligned long is accepted on every profile; only profile 5 replaces the
     * JOYSTICK bit-0 pull-up with the EEPROM data output. */
    for (uint32_t profile = JW_PROFILE_DIAGNOSTIC_NTSC;
         profile < JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM; ++profile) {
        const jw_config plain = {JW_API_VERSION, profile};
        jw_writes writes;
        machine = NULL;
        CHECK(jw_machine_create(&plain, &machine) == JW_OK);
        machine->devices.joystick = 0x807e;
        machine->state.pads[0] = JW_PAD_UP | JW_PAD_A;
        memset(&writes, 0, sizeof(writes));
        CHECK(jw_bus_read(machine, &machine->state, &writes, 0xf14000, 4, &word));
        CHECK(word == 0xfe7ffffd);
        CHECK((word >> 16) == 0xfe7f);                   /* pull-up, not the EEPROM */
        CHECK((word & 0xffff) == 0xfffd);
        jw_machine_destroy(machine);
    }
    free(image);
    return 0;
}

/* The planted wrong expectation: the old emulator faulted on the 0xF14000 long
 * read. The correct value and the refused 0xF14002 long are checked first. */
static int joystick_long_control(void)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    const jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_machine *machine = NULL;
    uint8_t *image = malloc(JW_HANDOFF_CONTENT_BYTES);
    uint32_t word = 0;
    CHECK(image && jw_machine_create(&config, &machine) == JW_OK);
    joystick_handoff(image);
    CHECK(jw_machine_load_cartridge_handoff(machine, image, JW_HANDOFF_CONTENT_BYTES) == JW_OK);
    if (jw_machine_advance(machine, 1000, &input, &result) != JW_OK || machine->state.fault ||
        machine->state.d[0] != 0xffffffff ||
        jw_devices_read(machine, &machine->state, 0xf14002, 4, &word)) {
        jw_machine_destroy(machine);
        free(image);
        return 2;
    }
    CHECK(jw_machine_load_cartridge_handoff(machine, image, JW_HANDOFF_CONTENT_BYTES) == JW_OK);
    if (jw_machine_advance(machine, 1000, &input, &result) == JW_GUEST_FAULT &&
        machine->state.fault_address == 0xf14000) {
        jw_machine_destroy(machine);
        free(image);
        return 0;
    }
    fprintf(stderr, "wrong_expectation: joystick-long\n");
    jw_machine_destroy(machine);
    free(image);
    return 1;
}

/* TRM rev. 8 and SRM "SMODE": INTERNAL and WSEN run the 16-bit transmitter;
 * RISING, FALLING and EVERYWORD only enable interrupt requests. */
static int serial_interrupt_enables(void)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    const jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_machine *machine = NULL;
    uint8_t *image = malloc(JW_HANDOFF_CONTENT_BYTES);
    CHECK(image && jw_machine_create(&config, &machine) == JW_OK);

    static const uint32_t accepted[8] = {0x05, 0x0d, 0x15, 0x1d, 0x25, 0x2d, 0x35, 0x3d};
    for (unsigned i = 0; i < 8; ++i) {
        serial_handoff(image, 0, accepted[i]);
        CHECK(jw_machine_load_cartridge_handoff(machine, image, JW_HANDOFF_CONTENT_BYTES) == JW_OK);
        /* The second pass starts from a reset and gives the same output. */
        for (unsigned pass = 0; pass < 2; ++pass) {
            CHECK(jw_machine_advance(machine, 1000, &input, &result) == JW_OK &&
                  result.stop_reason == JW_STOP_OUTPUT && result.actual_steps == 12);
            CHECK(result.audio.frames == 1 && result.audio.ticks_per_frame == 0 &&
                  result.audio.frame_periods[0] == 8 &&
                  result.audio.rate_numerator == 26590906 && result.audio.rate_denominator == 64 &&
                  result.audio.sample_rate == 0 &&
                  result.audio.samples[0] == -16384 && result.audio.samples[1] == 16384);
            CHECK(machine->state.audio_mode == accepted[i] && !machine->state.fault);
            CHECK(jw_machine_advance(machine, 1000, &input, &result) == JW_OK &&
                  result.actual_steps == 7 && result.audio.frames == 1 &&
                  result.audio.frame_periods[0] == 7);
            CHECK(jw_machine_reset(machine) == JW_OK && !machine->state.audio_mode &&
                  !machine->state.audio_phase && !machine->state.audio_pairs);
        }
    }

    /* The 68000 cannot enable or observe the requested interrupt through JERRY:
     * only the DSP takes it. */
    uint32_t word;
    CHECK(!jw_devices_writable(machine, 0xf10020, 2, 0x20));
    CHECK(!jw_devices_read(machine, &machine->state, 0xf10020, 2, &word));

    /* Without INTERNAL or WSEN, with bit 1 or a bit above 5, still refused. */
    static const uint32_t refused[] = {0x01, 0x04, 0x07, 0x08, 0x10, 0x11, 0x14, 0x17,
                                       0x20, 0x3f, 0x45, 0x95, 0x115, 0x10015};
    for (unsigned i = 0; i < sizeof(refused) / sizeof(*refused); ++i)
        CHECK(!jw_devices_writable(machine, 0xf1a154, 4, refused[i]));
    CHECK(!jw_devices_writable(machine, 0xf1a154, 2, 0x15));
    serial_handoff(image, 0, 0x11);
    CHECK(jw_machine_load_cartridge_handoff(machine, image, JW_HANDOFF_CONTENT_BYTES) == JW_OK);
    CHECK(jw_machine_advance(machine, 1000, &input, &result) == JW_GUEST_FAULT &&
          result.actual_steps == 3 && !machine->state.audio_mode && !result.audio.frames);

    /* Loading other content clears the mode. Without a handoff profile 5 still
     * accepts the interrupt enables; the earlier profiles accept only 0 and 5. */
    serial_handoff(image, 0, 0x15);
    CHECK(jw_machine_load_cartridge_handoff(machine, image, JW_HANDOFF_CONTENT_BYTES) == JW_OK);
    CHECK(jw_machine_advance(machine, 4, &input, &result) == JW_OK && machine->state.audio_mode == 0x15);
    uint8_t stop_only[36] = {0};
    memcpy(stop_only, "JGD1", 4);
    store_be(stop_only + 4, 2, 1);
    store_be(stop_only + 6, 2, 32);
    store_be(stop_only + 8, 4, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    store_be(stop_only + 12, 4, 0x1000);
    store_be(stop_only + 16, 4, 0x1000);
    store_be(stop_only + 20, 4, 0x200000);
    store_be(stop_only + 24, 4, 4);
    store_be(stop_only + 32, 4, 0x4e722700);
    CHECK(jw_machine_load(machine, stop_only, sizeof(stop_only)) == JW_OK && !machine->state.audio_mode);
    for (uint32_t profile = 1; profile <= JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM; ++profile) {
        machine->profile_id = profile;
        CHECK(jw_devices_writable(machine, 0xf1a154, 4, 5) && jw_devices_writable(machine, 0xf1a154, 4, 0));
        for (unsigned i = 1; i < 8; ++i)
            CHECK(jw_devices_writable(machine, 0xf1a154, 4, accepted[i]) ==
                  (profile == JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM));
    }

    jw_machine_destroy(machine);
    free(image);
    return 0;
}

/* Profile 5 counts 64(SCLK+1) system clocks per pair at nine clocks per work
 * step, carrying the remainder. With the SMODE write in step 4, pair m arrives
 * at step 4 + ceil(64m(SCLK+1) / 9) and its right word is latched at step
 * 4 + ceil(32(2m-1)(SCLK+1) / 9). */
typedef struct serial_case {
    uint32_t divider, denominator, ticks_per_frame;
    unsigned pairs, latches;
    uint32_t steps[19], periods[19], latch_steps[3];
} serial_case;

static const serial_case serial_cases[3] = {
    {0, 64, 0, 19, 3,
     {12, 19, 26, 33, 40, 47, 54, 61, 68, 76, 83, 90, 97, 104, 111, 118, 125, 132, 140},
     {8, 7, 7, 7, 7, 7, 7, 7, 7, 8, 7, 7, 7, 7, 7, 7, 7, 7, 8},
     {8, 15, 22}},
    {8, 576, 64, 2, 2, {68, 132}, {64, 64}, {36, 100}},
    {19, 1280, 0, 5, 3, {147, 289, 431, 573, 716}, {143, 142, 142, 142, 143}, {76, 218, 360}},
};

/* A mismatch with the expected clock or a pair period is reported by name, so a
 * control can tell it from any other failure. */
static int serial_clock_anchors(uint32_t clock, const serial_case cases[3])
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    const jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_machine *machine = NULL;
    uint8_t *image = malloc(JW_HANDOFF_CONTENT_BYTES);
    CHECK(image && jw_machine_create(&config, &machine) == JW_OK);

    for (unsigned c = 0; c < 3; ++c) {
        const serial_case *expect = &cases[c];
        unsigned pairs = 0, latches = 0;
        serial_handoff(image, expect->divider, 5);
        CHECK(jw_machine_load_cartridge_handoff(machine, image, JW_HANDOFF_CONTENT_BYTES) == JW_OK);
        CHECK(jw_machine_advance(machine, 4, &input, &result) == JW_OK && result.actual_steps == 4 &&
              machine->state.audio_mode == 5 && machine->devices.unconsumed[1] == 1);
        while (pairs < expect->pairs) {
            CHECK(machine->state.total_steps < 1000);
            CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK && result.actual_steps == 1);
            /* The guest writes nothing more: rearm the flag to see each latch. */
            if (!machine->devices.unconsumed[1]) {
                if (latches < expect->latches)
                    CHECK(machine->state.total_steps == expect->latch_steps[latches]);
                ++latches;
                machine->devices.unconsumed[1] = 1;
            }
            if (!result.audio.frames)
                continue;
            if (result.audio.rate_numerator != clock) {
                fprintf(stderr, "wrong_expectation: clock\n");
                free(image);
                free(machine);
                return 1;
            }
            CHECK(result.audio.frames == 1 && result.audio.rate_denominator == expect->denominator &&
                  result.audio.ticks_per_frame == expect->ticks_per_frame &&
                  !result.audio.sample_rate && !result.audio.cadence_varies);
            CHECK(machine->state.total_steps == expect->steps[pairs]);
            if (result.audio.frame_periods[0] != expect->periods[pairs]) {
                fprintf(stderr, "wrong_expectation: period\n");
                free(image);
                free(machine);
                return 1;
            }
            ++pairs;
        }
        CHECK(latches >= expect->latches);
    }

    /* The work budget does not change when a pair arrives. */
    const serial_case *uneven = &cases[2];
    static const uint32_t budgets[3] = {1, 5, 1000};
    serial_handoff(image, uneven->divider, 5);
    CHECK(jw_machine_load_cartridge_handoff(machine, image, JW_HANDOFF_CONTENT_BYTES) == JW_OK);
    for (unsigned b = 0; b < 3; ++b) {
        unsigned pairs = 0;
        CHECK(jw_machine_reset(machine) == JW_OK && !machine->state.audio_phase);
        while (machine->state.total_steps < 716) {
            const uint32_t left = (uint32_t)(716 - machine->state.total_steps);
            CHECK(jw_machine_advance(machine, left < budgets[b] ? left : budgets[b],
                                     &input, &result) == JW_OK && result.actual_steps);
            if (result.audio.frames) {
                CHECK(pairs < uneven->pairs && machine->state.total_steps == uneven->steps[pairs] &&
                      result.audio.frame_periods[0] == uneven->periods[pairs]);
                ++pairs;
            }
        }
        CHECK(pairs == uneven->pairs);
    }
    /* A reset in mid-pair discards the phase. */
    CHECK(jw_machine_advance(machine, 10, &input, &result) == JW_OK && machine->state.audio_phase);
    CHECK(jw_machine_reset(machine) == JW_OK && !machine->state.audio_phase);
    CHECK(jw_machine_advance(machine, 1000, &input, &result) == JW_OK &&
          result.stop_reason == JW_STOP_OUTPUT && result.actual_steps == 147);

    jw_machine_destroy(machine);
    free(image);
    return 0;
}

/* Advance until four fields have completed, checking the step that completes
 * each and the pairs delivered up to and including that step. */
static int four_fields(jw_machine *machine, const uint32_t steps[4], const unsigned pairs[4])
{
    const jw_input input = {{0, 0}};
    jw_advance_result result;
    unsigned field = 0, count = 0;
    while (field < 4) {
        if (machine->state.total_steps > steps[3] ||
            jw_machine_advance(machine, JW_MAX_WORK_STEPS, &input, &result) != JW_OK ||
            result.stop_reason != JW_STOP_OUTPUT)
            return 0;
        count += (unsigned)result.audio.frames;
        if (!result.video.valid)
            continue;
        if (machine->state.total_steps != steps[field] || count != pairs[field]) {
            fprintf(stderr, "field %u: step %llu, %u pairs\n", field + 1,
                    (unsigned long long)machine->state.total_steps, count);
            return 0;
        }
        count = 0;
        ++field;
    }
    return 1;
}

/* The handoff CRY beam: (844 + 1) x (523 + 1) = 442780 clocks per field,
 * counted from the VMODE write in step 2. SMODE is written in step 6. */
static int serial_clock_field_pairs(void)
{
    static const uint16_t timing[] = {
        844, 0, 0, 0, 0, 205, 205, 0x0687, 523, 500, 0, 0, 54, 511, 0, 0, 0, 519
    };
    static const uint32_t steps[4] = {49199, 98397, 147595, 196793};
    static const uint32_t dividers[2] = {19, 0};
    static const unsigned pairs[2][4] = {{345, 346, 346, 346}, {6917, 6919, 6918, 6919}};
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    const uint32_t sp = 0x1000, pc = JW_HANDOFF_ROM_BASE;
    jw_machine *machine = NULL;
    uint8_t *image = malloc(JW_HANDOFF_TIMED_CONTENT_BYTES);
    CHECK(image && jw_machine_create(&config, &machine) == JW_OK);
    uint8_t *ram = image + JW_HANDOFF_TIMED_HEADER_BYTES, *rom = ram + JW_ARENA_BYTES;

    for (unsigned c = 0; c < 2; ++c) {
        memset(image, 0, JW_HANDOFF_TIMED_CONTENT_BYTES);
        memcpy(image, "JWH2", 4);
        store_be(image + 64, 4, sp);
        store_be(image + 72, 4, pc);
        store_be(image + 76, 4, 0x2700);
        for (unsigned i = 0; i < sizeof(timing) / sizeof(*timing); ++i)
            store_be(image + JW_HANDOFF_HEADER_BYTES + 2 * i, 2, timing[i]);
        store_be(ram, 4, sp);
        store_be(ram + 4, 4, pc);
        store_be(ram + 0x1004, 4, 4);                /* STOP object at $1000 */
        put_long_move(rom, 0x10000000, 0xf00020);    /* OLP, word swapped */
        store_be(rom + 10, 2, 0x33fc);               /* MOVE.W #$06c1,VMODE */
        store_be(rom + 12, 2, JW_TOM_CRY_MODE);
        store_be(rom + 14, 4, 0xf00028);
        put_long_move(rom + 18, 0x4000, 0xf1a148);
        put_long_move(rom + 28, 0xc000, 0xf1a14c);
        put_long_move(rom + 38, dividers[c], 0xf1a150);
        put_long_move(rom + 48, 5, 0xf1a154);
        store_be(rom + 58, 4, 0x4e722700);           /* STOP #$2700 */
        CHECK(jw_machine_load_cartridge_handoff(machine, image,
                  JW_HANDOFF_TIMED_CONTENT_BYTES) == JW_OK);
        CHECK(four_fields(machine, steps, pairs[c]));
    }

    jw_machine_destroy(machine);
    free(image);
    return 0;
}

/* Profile 5 without a handoff has a synthetic time base, not a video standard
 * field: 80 x 240 steps = 172800 clocks, counted from the VMODE write. */
static int serial_clock_timebase_field_pairs(void)
{
    static const uint32_t steps[4] = {19201, 38401, 57601, 76801};
    static const uint32_t dividers[2] = {19, 0};
    static const unsigned pairs[2][4] = {{134, 135, 135, 135}, {2699, 2700, 2700, 2700}};
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_machine *machine = NULL;
    CHECK(jw_machine_create(&config, &machine) == JW_OK);

    for (unsigned c = 0; c < 2; ++c) {
        uint8_t image[32 + 62] = {0};
        uint8_t *code = image + 32;
        memcpy(image, "JGD1", 4);
        store_be(image + 4, 2, 1);
        store_be(image + 6, 2, 32);
        store_be(image + 8, 4, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
        store_be(image + 12, 4, 0x1000);
        store_be(image + 16, 4, 0x1000);
        store_be(image + 20, 4, 0x200000);
        store_be(image + 24, 4, 62);
        put_long_move(code, 0x30000000, 0xf00020);   /* OLP, word swapped */
        store_be(code + 10, 2, 0x33fc);              /* MOVE.W #7,VMODE */
        store_be(code + 12, 2, 7);
        store_be(code + 14, 4, 0xf00028);
        put_long_move(code + 18, 0x4000, 0xf1a148);
        put_long_move(code + 28, 0xc000, 0xf1a14c);
        put_long_move(code + 38, dividers[c], 0xf1a150);
        put_long_move(code + 48, 5, 0xf1a154);
        store_be(code + 58, 4, 0x4e722700);          /* STOP #$2700 */
        CHECK(jw_machine_load(machine, image, sizeof(image)) == JW_OK);
        put_phrase(machine, 0x3000, 4);              /* STOP object */
        CHECK(four_fields(machine, steps, pairs[c]));
    }

    jw_machine_destroy(machine);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        /* Controls: a wrong clock (26593900) and the wrong 64-step spacing. */
        if (argc == 2 && !strcmp(argv[1], "--expect-wrong-clock"))
            return serial_clock_anchors(26593900, serial_cases);
        if (argc == 2 && !strcmp(argv[1], "--expect-wrong-period")) {
            serial_case wrong[3];
            memcpy(wrong, serial_cases, sizeof(wrong));
            wrong[0].periods[0] = 64;
            return serial_clock_anchors(26590906, wrong);
        }
        if (argc == 2 && !strcmp(argv[1], "--expect-wrong-joystick-long"))
            return joystick_long_control();
        return 2;
    }
    if (serial_interrupt_enables() || serial_clock_anchors(26590906, serial_cases) ||
        serial_clock_field_pairs() || serial_clock_timebase_field_pairs() || joystick_long_read())
        return 1;
    jw_machine *machine = calloc(1, sizeof(*machine));
    CHECK(machine != NULL);
    const uint32_t list = 0x1008, bitmap = 0x1010, stop = 0x1020, data = 0x2000;
    const uint32_t border = 0x123456;
    const uint64_t branch_before_start = UINT64_C(3) | (UINT64_C(6) << 3) |
        (UINT64_C(1) << 14) | ((uint64_t)(stop >> 3) << 24);
    const uint64_t original_bitmap = (UINT64_C(3) << 14) | (UINT64_C(6) << 3) |
        ((uint64_t)(stop >> 3) << 24) | ((uint64_t)(data >> 3) << 43);
    const uint64_t attrs = (UINT64_C(3) << 12) | (UINT64_C(1) << 15) |
        (UINT64_C(1) << 18) | (UINT64_C(1) << 28) | (UINT64_C(1) << 47);
    machine->state.video_olp = list;
    machine->state.video_mode = JW_TOM_CRY_MODE;
    machine->devices.tom_timing[JW_TOM_HDE] = 40;
    machine->devices.tom_bord1 = 0x3412;
    machine->devices.tom_bord2 = 0x0056;
    machine->devices.palette[0] = 0xf0ff;
    machine->devices.palette[1] = 0x00ff;
    machine->ram[data] = 1;
    put_phrase(machine, list, branch_before_start);
    put_phrase(machine, bitmap, original_bitmap);
    put_phrase(machine, bitmap + 8, attrs);
    put_phrase(machine, stop, 4);

    CHECK(jw_cry_scanline(machine, 4, 0, 2));
    CHECK(machine->devices.pixels[2] == 0);
    CHECK(be32(machine->ram + bitmap + 4) == (uint32_t)original_bitmap);

    CHECK(jw_cry_scanline(machine, 6, 1, 2));
    const uint32_t *line = machine->devices.pixels + JW_CRY_WIDTH;
    /* The original reference chart independently produced blue 254 at this
     * chroma and intensity and blue 127 at half intensity. */
    CHECK(jw_cry_rgb(0x0080) == 0x00007f);
    CHECK(line[0] == border && line[2] == 0x0000fe);
    CHECK(line[3] == 0 && line[11] == 0 && line[12] == border);
    CHECK(be32(machine->ram + bitmap) == (uint32_t)((original_bitmap + (UINT64_C(1) << 43)) >> 32));
    CHECK(be32(machine->ram + bitmap + 4) == (uint32_t)(original_bitmap - (UINT64_C(1) << 14)));

    const uint64_t loop = UINT64_C(3) | (UINT64_C(0x7ff) << 3) |
        ((uint64_t)(bitmap >> 3) << 24);
    put_phrase(machine, stop, loop);
    const uint32_t prior_data = be32(machine->ram + bitmap);
    const uint32_t prior_height = be32(machine->ram + bitmap + 4);
    machine->devices.pixels[2 * JW_CRY_WIDTH + 2] = border;
    CHECK(!jw_cry_scanline(machine, 8, 2, 2));
    CHECK(machine->state.fault == JW_FAULT_DEVICE && machine->state.fault_address == bitmap);
    CHECK(be32(machine->ram + bitmap) == prior_data &&
          be32(machine->ram + bitmap + 4) == prior_height);
    CHECK(machine->devices.pixels[2 * JW_CRY_WIDTH + 2] == border);

    /* Shortening HP while active must not leave the counter outside the
     * new period, where a one-clock tick could no longer advance the beam. */
    uint8_t installed_handoff = 0;
    jw_advance_result result = {0};
    machine->handoff = &installed_handoff;
    machine->profile_id = JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM;
    machine->devices.tom_timing[JW_TOM_VP] = 10;
    machine->devices.tom_timing[JW_TOM_VDB] = 4;
    machine->devices.tom_h = 79;
    CHECK(jw_devices_writable(machine, 0xf0002e, 2, 0));
    jw_devices_write(machine, &machine->state, 0xf0002e, 2, 0);
    CHECK(machine->devices.tom_h == 0);
    CHECK(jw_devices_tick(machine, &result) && machine->devices.tom_v == 1);

    /* TRM rev. 8 "BORD1, BORD2": the registers determine the border colour
     * and carry no video-disabled condition. The handoff CRY beam accepts them
     * while enabled, by word or as one long across both. */
    machine->state.video_mode = JW_TOM_CRY_MODE;
    CHECK(jw_devices_writable(machine, 0xf0002a, 4, 0x78560034));
    jw_devices_write(machine, &machine->state, 0xf0002a, 4, 0x78560034);
    CHECK(machine->devices.tom_bord1 == 0x7856 && machine->devices.tom_bord2 == 0x0034);
    CHECK(jw_devices_writable(machine, 0xf0002a, 2, 0xbc9a));
    jw_devices_write(machine, &machine->state, 0xf0002a, 2, 0xbc9a);
    CHECK(jw_devices_writable(machine, 0xf0002c, 2, 0x00de));
    jw_devices_write(machine, &machine->state, 0xf0002c, 2, 0x00de);
    CHECK(machine->devices.tom_bord1 == 0xbc9a && machine->devices.tom_bord2 == 0x00de);
    /* The next rendered line outside the active span uses the new colour. */
    put_phrase(machine, stop, 4);
    put_phrase(machine, list, 4);
    CHECK(jw_cry_scanline(machine, 8, 2, 2));
    CHECK(machine->devices.pixels[2 * JW_CRY_WIDTH + 20] == 0x009abcde);
    /* A guest MOVE.L #imm,abs.l takes the CPU route to both registers. */
    const uint32_t code = 0x3000;
    store_be(machine->ram + code, 2, 0x23fc);
    store_be(machine->ram + code + 2, 4, 0x13570024);
    store_be(machine->ram + code + 6, 4, 0x00f0002a);
    machine->state.content = JW_LOADED;
    machine->state.fault = 0; /* left by the bad descriptor above */
    machine->state.pc = code;
    machine->state.sr = 0x2700;
    const jw_input input = {{0, 0}};
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
          result.retired_instructions == 1);
    CHECK(machine->devices.tom_bord1 == 0x1357 && machine->devices.tom_bord2 == 0x0024);
    CHECK(!jw_devices_writable(machine, 0xf0002a, 4, 0x00000100));
    CHECK(!jw_devices_writable(machine, 0xf0002c, 2, 0x0100));
    CHECK(!jw_devices_writable(machine, 0xf0002c, 4, 0));
    CHECK(!jw_devices_writable(machine, 0xf0002a, 1, 0));
    /* Other enabled modes, the diagnostic route and earlier profiles refuse. */
    machine->state.video_mode = 7;
    CHECK(!jw_devices_writable(machine, 0xf0002a, 4, 0));
    CHECK(!jw_devices_writable(machine, 0xf0002a, 2, 0));
    CHECK(!jw_devices_writable(machine, 0xf0002c, 2, 0));
    machine->state.video_mode = JW_TOM_CRY_MODE;
    machine->handoff = NULL;
    CHECK(!jw_devices_writable(machine, 0xf0002a, 4, 0));
    CHECK(!jw_devices_writable(machine, 0xf0002a, 2, 0));
    CHECK(!jw_devices_writable(machine, 0xf0002c, 2, 0));
    machine->handoff = &installed_handoff;

    /* OLP set before its list is built (TRM rev. 8 "OLP"): the register holds
     * any phrase-aligned address, word swapped on the bus, and the Object
     * Processor uses it only when it fetches. */
    machine->state.video_mode = JW_TOM_CRY_MODE;
    CHECK(jw_devices_writable(machine, 0xf00020, 4, 0x00080090));
    store_be(machine->ram + code, 2, 0x23c0);
    store_be(machine->ram + code + 2, 4, 0x00f00020);
    machine->state.d[0] = 0x00080090;
    machine->state.pc = code;
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
          result.retired_instructions == 1);
    CHECK(machine->state.video_olp == 0x00900008);
    /* Emulator policy, not documented hardware behavior: on the handoff, a
     * line whose OLP lies outside RAM shows border and background, fetches no
     * object and writes nothing back. */
    machine->devices.tom_bg = 0x00ff;
    machine->devices.tom_bord1 = 0x3412;
    machine->devices.tom_bord2 = 0x0056;
    machine->state.tom.object_pending = 0;
    for (unsigned x = 0; x < JW_CRY_WIDTH; ++x)
        machine->devices.pixels[2 * JW_CRY_WIDTH + x] = 0x00fedcba;
    CHECK(jw_cry_scanline(machine, 8, 2, 2));
    const uint32_t *empty = machine->devices.pixels + 2 * JW_CRY_WIDTH;
    CHECK(empty[0] == border && empty[2] == 0x0000fe && empty[11] == 0x0000fe &&
          empty[12] == border);
    CHECK(!machine->state.fault && !machine->state.tom.object_pending);
    /* The first address past RAM is outside; the last phrase is still read. */
    machine->state.video_olp = JW_ARENA_BYTES;
    CHECK(jw_cry_scanline(machine, 8, 2, 2) && !machine->state.fault);
    machine->state.video_olp = JW_ARENA_BYTES - 8;
    CHECK(!jw_cry_scanline(machine, 8, 2, 2));
    CHECK(machine->state.fault == JW_FAULT_DEVICE &&
          machine->state.fault_address == JW_ARENA_BYTES - 8);
    machine->state.fault = 0;
    /* A link that leaves RAM, and the same pointer without the handoff, fault. */
    put_phrase(machine, list, UINT64_C(3) | (UINT64_C(0x7ff) << 3) |
               ((uint64_t)(JW_ARENA_BYTES >> 3) << 24));
    machine->state.video_olp = list;
    CHECK(!jw_cry_scanline(machine, 8, 2, 2));
    CHECK(machine->state.fault == JW_FAULT_DEVICE &&
          machine->state.fault_address == JW_ARENA_BYTES);
    machine->state.fault = 0;
    machine->handoff = NULL;
    machine->state.video_olp = 0x00900008;
    CHECK(!jw_cry_scanline(machine, 8, 2, 2));
    CHECK(machine->state.fault == JW_FAULT_DEVICE && machine->state.fault_address == 0x00900008);
    machine->state.fault = 0;
    machine->handoff = &installed_handoff;
    /* Unaligned pointers and partial writes stay refused. */
    CHECK(!jw_devices_writable(machine, 0xf00020, 4, 0x00040090));
    CHECK(!jw_devices_writable(machine, 0xf00020, 4, 0x10040000));
    CHECK(!jw_devices_writable(machine, 0xf00020, 2, 0x1000));
    machine->handoff = NULL;
    CHECK(!jw_devices_writable(machine, 0xf00020, 4, 0x00080090));
    machine->handoff = &installed_handoff;
    machine->state.video_mode = 0;
    CHECK(!jw_devices_writable(machine, 0xf00020, 4, 0x00080090));
    machine->state.video_mode = JW_TOM_CRY_MODE;

    /* A guest clears the RISC flag registers before it loads a program (TRM
     * rev. 8 "GPU Flags Register", "DSP Flags Register"): a zero long is
     * accepted on the handoff and starts nothing. The DSP register is part of
     * profile 5 itself; the GPU one needs the handoff. */
    static const uint32_t flag_registers[2] = {0xf02100, 0xf1a100};
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t flags = flag_registers[i];
        store_be(machine->ram + code, 2, 0x23fc);
        store_be(machine->ram + code + 2, 4, 0);
        store_be(machine->ram + code + 6, 4, flags);
        machine->state.pc = code;
        CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
              result.retired_instructions == 1 && !machine->state.fault);
        /* Any set bit, a narrower write and a read stay refused. */
        CHECK(!jw_devices_writable(machine, flags, 4, 1));
        CHECK(!jw_devices_writable(machine, flags, 4, 0x4000));
        CHECK(!jw_devices_writable(machine, flags, 2, 0));
        machine->handoff = NULL;
        CHECK(jw_devices_writable(machine, flags, 4, 0) == (flags == 0xf1a100));
        machine->handoff = &installed_handoff;
        store_be(machine->ram + code, 2, 0x2039); /* MOVE.L flags,D0 */
        store_be(machine->ram + code + 2, 4, flags);
        machine->state.pc = code;
        CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_GUEST_FAULT);
        machine->state.fault = 0;
    }

    /* A guest copies a program into DSP local RAM (TRM rev. 8 "Memory Map",
     * "External CPU Access"): long words are stored and read back, and nothing
     * runs until DSPGO is set. */
    const uint32_t dsp_ram = 0xf1b000, dsp_end = 0xf1d000;
    store_be(machine->ram + code, 2, 0x22d8); /* MOVE.L (A0)+,(A1)+ */
    store_be(machine->ram + 0x3100, 4, 0x13572468);
    machine->state.a[0] = 0x3100;
    machine->state.a[1] = dsp_ram;
    machine->state.pc = code;
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
          result.retired_instructions == 1 && !machine->state.fault);
    CHECK(machine->state.a[0] == 0x3104 && machine->state.a[1] == dsp_ram + 4);
    store_be(machine->ram + code, 2, 0x2039); /* MOVE.L dsp_ram,D0 */
    store_be(machine->ram + code + 2, 4, dsp_ram);
    machine->state.d[0] = 0;
    machine->state.pc = code;
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
          machine->state.d[0] == 0x13572468);
    /* A copy that faults on either side moves no register, flag or DSP word. */
    static jw_machine before;
    machine->state.sr = 0x271f;
    store_be(machine->ram + code, 2, 0x22d8); /* MOVE.L (A0)+,(A1)+ */
    machine->state.pc = code;
    machine->state.a[0] = 0x3100;
    machine->state.a[1] = dsp_ram + 2;
    CHECK(faults_atomically(machine, &before, dsp_ram + 2));
    machine->state.a[0] = 0x300000;
    machine->state.a[1] = dsp_ram;
    CHECK(faults_atomically(machine, &before, 0x300000));
    /* The comparison sees a change to either end of DSP RAM. */
    memcpy(&before, machine, sizeof(before));
    CHECK(same_machine(machine, &before));
    before.dsp.ram[0] ^= 1u;
    CHECK(!same_machine(machine, &before));
    before.dsp.ram[0] ^= 1u;
    before.dsp.ram[JW_DSP_RAM_WORDS - 1] ^= 1u;
    CHECK(!same_machine(machine, &before));

    /* Forms that read through the device bus reach DSP RAM; forms that
     * require RAM fault there and change nothing. */
    static const uint16_t readers[3][2] = {
        {0x4a91, 0},      /* TST.L (A1) */
        {0xd091, 0},      /* ADD.L (A1),D0 */
        {0xb0a9, 0},      /* CMP.L 0(A1),D0 */
    };
    for (unsigned i = 0; i < 3; ++i) {
        store_be(machine->ram + code, 2, readers[i][0]);
        store_be(machine->ram + code + 2, 2, readers[i][1]);
        machine->state.pc = code;
        machine->state.a[1] = dsp_ram;
        CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK && !machine->state.fault);
    }
    static const uint16_t ram_only[5][2] = {
        {0x4291, 0},      /* CLR.L (A1) */
        {0x5291, 0},      /* ADDQ.L #1,(A1) */
        {0x8191, 0},      /* OR.L D0,(A1) */
        {0x48e1, 0x8000}, /* MOVEM.L D0,-(A1) */
        {0x4cd9, 0x0001}, /* MOVEM.L (A1)+,D0 */
    };
    for (unsigned i = 0; i < 5; ++i) {
        const uint32_t fault_at = i == 3 ? dsp_ram + 4 : dsp_ram + 8;
        store_be(machine->ram + code, 2, ram_only[i][0]);
        store_be(machine->ram + code + 2, 2, ram_only[i][1]);
        machine->state.pc = code;
        machine->state.a[1] = dsp_ram + 8;
        CHECK(faults_atomically(machine, &before, fault_at));
    }
    /* A guest reaches the last long word and reads the same word back. */
    store_be(machine->ram + code, 2, 0x22d8); /* MOVE.L (A0)+,(A1)+ */
    store_be(machine->ram + 0x3100, 4, 0x2468ace0);
    machine->state.pc = code;
    machine->state.a[0] = 0x3100;
    machine->state.a[1] = dsp_end - 4;
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK && !machine->state.fault);
    CHECK(machine->dsp.ram[JW_DSP_RAM_WORDS - 1] == 0x2468ace0 &&
          machine->dsp.ram[JW_DSP_RAM_WORDS - 2] == 0);
    store_be(machine->ram + code, 2, 0x2039); /* MOVE.L last,D0 */
    store_be(machine->ram + code + 2, 4, dsp_end - 4);
    machine->state.d[0] = 0;
    machine->state.pc = code;
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
          machine->state.d[0] == 0x2468ace0);

    /* The last long word is inside; unaligned, partial and outside stay refused. */
    CHECK(jw_devices_writable(machine, dsp_end - 4, 4, 1));
    CHECK(!jw_devices_writable(machine, dsp_end, 4, 1));
    CHECK(!jw_devices_writable(machine, dsp_end - 2, 4, 1));
    CHECK(!jw_devices_writable(machine, dsp_ram - 4, 4, 1));
    CHECK(!jw_devices_writable(machine, dsp_ram + 2, 4, 1));
    CHECK(!jw_devices_writable(machine, dsp_ram, 2, 1));
    uint32_t word;
    CHECK(!jw_devices_read(machine, &machine->state, dsp_ram, 2, &word));
    CHECK(!jw_devices_read(machine, &machine->state, dsp_end, 4, &word));
    /* DSP RAM is part of profile 5, with or without the handoff. */
    machine->handoff = NULL;
    CHECK(jw_devices_writable(machine, dsp_ram, 4, 1));
    CHECK(jw_devices_read(machine, &machine->state, dsp_ram, 4, &word));
    machine->handoff = &installed_handoff;
    jw_devices_reset(machine);
    CHECK(jw_devices_read(machine, &machine->state, dsp_ram, 4, &word) && !word);
    machine->state.video_mode = JW_TOM_CRY_MODE;

    machine->profile_id = JW_PROFILE_DEVELOPMENT_DIRECT_LOAD;
    CHECK(!jw_devices_writable(machine, 0xf0002a, 4, 0));

    free(machine);
    return 0;
}
