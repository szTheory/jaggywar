#include "jaggywar/jaggywar.h"
#include "cartridge_handoff.h"
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* One retro_run is a 131,072-tick work budget, not a guest field. This harness
 * drives the same machine advance loop that process_run() uses in the libretro
 * core and counts result.video.valid, so the fields-per-run ratio is measured on
 * the deterministic NTSC handoff fixture instead of assumed. A video_refresh
 * callback is not a field (the libretro ABI fires it once per run) and
 * info->timing.fps is the run rate, not the field rate. */

enum { JW_RUN_FIELD_MAX_FIELDS = 8 };

/* The deterministic NTSC-timed handoff guest and timing words, copied from
 * tests/test_libretro_handoff.c:548-557. HP=844 and VP=523 place one field
 * every ~49,198 work steps. */
static const uint16_t cry_program[] = {
    0x23fc, 0x1000, 0x0000, 0x00f0, 0x0020,
    0x23fc, 0x44ff, 0x0077, 0x00f0, 0x002a,
    0x23fc, 0xf0ff, 0x0000, 0x00f0, 0x0058,
    0x33fc, 0x06c1, 0x00f0, 0x0028,
    0x60fe
};
static const uint16_t timing[] = {
    844, 0, 0, 0, 0, 205, 205, 0x0687, 523, 500, 0, 0, 54, 511, 0, 0, 0, 519
};

static void write_u32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value >> 24);
    out[1] = (uint8_t)(value >> 16);
    out[2] = (uint8_t)(value >> 8);
    out[3] = (uint8_t)value;
}

static void write_words(uint8_t *out, const uint16_t *words, size_t count)
{
    for (size_t i = 0; i < count; ++i) {
        out[2 * i] = (uint8_t)(words[i] >> 8);
        out[2 * i + 1] = (uint8_t)words[i];
    }
}

static int fail(const char *reason)
{
    fprintf(stderr, "run_field_unit: %s\n", reason);
    return 1;
}

static void build_timed_handoff(uint8_t *content)
{
    memset(content, 0, JW_HANDOFF_TIMED_CONTENT_BYTES);
    memcpy(content, "JWH2", 4);
    write_u32(content + 64, JW_ARENA_BYTES);
    write_u32(content + 72, JW_HANDOFF_ROM_BASE);
    write_u32(content + 76, 0x2700);
    write_words(content + JW_HANDOFF_HEADER_BYTES, timing,
                sizeof(timing) / sizeof(timing[0]));
    uint8_t *ram = content + JW_HANDOFF_TIMED_HEADER_BYTES;
    uint8_t *rom = ram + JW_ARENA_BYTES;
    write_u32(ram, JW_ARENA_BYTES);
    write_u32(ram + 4, JW_HANDOFF_ROM_BASE);
    write_u32(ram + 0x1004, 4);
    write_words(rom, cry_program, sizeof(cry_program) / sizeof(cry_program[0]));
}

static int measure(unsigned runs, uint32_t run_ticks,
                   unsigned long long *fields_out)
{
    const jw_config config = {JW_API_VERSION,
                              JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    const jw_input input = {{0, 0}};
    jw_machine *machine = NULL;
    uint8_t *content = malloc(JW_HANDOFF_TIMED_CONTENT_BYTES);
    uint64_t ticks = 0;
    unsigned long long fields = 0;
    int result_code = 0;

    if (content == NULL)
        return fail("memory");
    build_timed_handoff(content);
    if (jw_machine_create(&config, &machine) != JW_OK) {
        free(content);
        return fail("create");
    }
    if (jw_machine_load_cartridge_handoff(machine, content,
                                          JW_HANDOFF_TIMED_CONTENT_BYTES) != JW_OK) {
        jw_machine_destroy(machine);
        free(content);
        return fail("load");
    }
    free(content);

    for (unsigned run = 0; run < runs && result_code == 0; ++run) {
        const uint64_t target = ticks + run_ticks;
        unsigned run_fields = 0;
        while (ticks < target) {
            jw_advance_result result;
            const uint64_t remaining = target - ticks;
            const uint32_t budget = remaining < JW_MAX_WORK_STEPS
                ? (uint32_t)remaining : JW_MAX_WORK_STEPS;
            const jw_status status =
                jw_machine_advance(machine, budget, &input, &result);
            if (status != JW_OK || result.status != JW_OK ||
                result.actual_steps == 0 || result.actual_steps > budget ||
                result.video.valid > 1 || result.audio.valid > 1 ||
                ((result.audio.frames != 0) != (result.audio.valid != 0))) {
                result_code = fail("advance");
                break;
            }
            ticks += result.actual_steps;
            if (result.video.valid) {
                if (++run_fields > JW_RUN_FIELD_MAX_FIELDS) {
                    result_code = fail("fields");
                    break;
                }
                ++fields;
            }
            if (result.stop_reason == JW_STOP_OUTPUT) {
                if (!result.video.valid && !result.audio.valid) {
                    result_code = fail("output");
                    break;
                }
            } else if (result.stop_reason == JW_STOP_BUDGET) {
                if (result.actual_steps != budget || result.video.valid ||
                    result.audio.valid) {
                    result_code = fail("budget");
                    break;
                }
            } else {
                result_code = fail("stop_reason");
                break;
            }
        }
        if (result_code == 0 && ticks != target)
            result_code = fail("target");
    }

    jw_machine_destroy(machine);
    if (result_code == 0)
        *fields_out = fields;
    return result_code;
}

static int parse_count(const char *text, unsigned long *out)
{
    char *end = NULL;
    errno = 0;
    const unsigned long value = strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || value > 1000000000ul)
        return 0;
    *out = value;
    return 1;
}

int main(int argc, char **argv)
{
    unsigned long runs = 100;
    unsigned long run_ticks = 131072;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--runs") == 0 && i + 1 < argc) {
            if (!parse_count(argv[++i], &runs))
                return fail("arguments");
        } else if (strcmp(argv[i], "--run-ticks") == 0 && i + 1 < argc) {
            if (!parse_count(argv[++i], &run_ticks))
                return fail("arguments");
        } else {
            return fail("arguments");
        }
    }
    if (runs == 0 || run_ticks == 0)
        return fail("arguments");

    unsigned long long fields = 0;
    if (measure((unsigned)runs, (uint32_t)run_ticks, &fields) != 0)
        return 1;
    printf("runs=%lu fields=%llu\n", runs, fields);
    return 0;
}
