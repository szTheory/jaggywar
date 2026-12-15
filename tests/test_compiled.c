/* Compare the compiled guest's final RAM with a host compile of the same
 * recorded hello.c. Expected values come only from that host run and the
 * program's own header comment, never from the emulator.
 *
 * usage: jw-test-compiled IMAGE BOUND [--expect-wrong | --expect-wrong-result]
 */
#include "jaggywar/jaggywar.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Textual include: the program's balls array is static. */
#define main jw_hello_main
#include "hello.c"
#undef main

/* c_result (four words) at $62EC, then balls[BALLS] of x, y, dx, dy. */
#define RESULT_ADDRESS UINT32_C(25324)
#define RESULT_BYTES 16u
#define CHECKED_BYTES (RESULT_BYTES + BALLS * 16u)
/* "main returns ... 355149", from the header comment of hello.c. */
#define EXPECTED_RETURN 355149

static int mismatch(const char *what)
{
    fprintf(stderr, "JW_GUEST_SEMANTIC_MISMATCH: %s\n", what);
    return 0;
}

static void put_be32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value >> 24); out[1] = (uint8_t)(value >> 16);
    out[2] = (uint8_t)(value >> 8); out[3] = (uint8_t)value;
}

/* The guest's big-endian layout, written field by field. */
static int expected_bytes(uint8_t *out)
{
    int i, result = jw_hello_main();
    if (result != EXPECTED_RETURN) return mismatch("host result");
    memcpy(out, "JCOK", 4);
    put_be32(out + 4, (uint32_t)result);
    put_be32(out + 8, 0);
    put_be32(out + 12, 1);
    for (i = 0; i < BALLS; ++i) {
        uint8_t *ball = out + RESULT_BYTES + 16 * i;
        put_be32(ball, (uint32_t)balls[i].x);
        put_be32(ball + 4, (uint32_t)balls[i].y);
        put_be32(ball + 8, (uint32_t)balls[i].dx);
        put_be32(ball + 12, (uint32_t)balls[i].dy);
    }
    return 1;
}

/* Advance to STOP in chunks, then compare the checked RAM. */
static int run(jw_machine *machine, uint32_t chunk, uint32_t bound,
               const uint8_t *expected, uint32_t *steps)
{
    jw_input input = {{0, 0}};
    jw_advance_result result;
    uint8_t actual[CHECKED_BYTES];
    uint32_t total = 0;
    size_t copied = 0;
    do {
        if (jw_machine_advance(machine, chunk, &input, &result) != JW_OK) {
            fprintf(stderr, "jw-test-compiled: guest stopped with status %s\n",
                    jw_status_string(result.status));
            return 0;
        }
        total += result.actual_steps;
        if (total > bound) return mismatch("step bound");
    } while (result.stop_reason != JW_STOP_WAITING);
    *steps = total;
    if (jw_machine_read_ram(machine, RESULT_ADDRESS, actual, sizeof(actual), &copied) != JW_OK ||
        copied != sizeof(actual)) {
        fprintf(stderr, "jw-test-compiled: could not read guest RAM\n");
        return 0;
    }
    if (memcmp(actual, expected, RESULT_BYTES)) return mismatch("result");
    if (memcmp(actual + RESULT_BYTES, expected + RESULT_BYTES, sizeof(actual) - RESULT_BYTES))
        return mismatch("balls");
    return 1;
}

static int check(uint8_t *image, size_t size, uint32_t bound, const uint8_t *expected)
{
    static const uint32_t chunks[] = {1, 97, 1000000};
    uint32_t profile, first = 0, steps = 0;
    size_t i;
    int pass;
    for (profile = 2; profile <= 3; ++profile) {
        put_be32(image + 8, profile);
        for (i = 0; i < sizeof(chunks) / sizeof(chunks[0]); ++i) {
            jw_config config = {JW_API_VERSION, profile};
            jw_machine *machine = NULL;
            int ok = jw_machine_create(&config, &machine) == JW_OK &&
                     jw_machine_load(machine, image, size) == JW_OK;
            if (!ok) fprintf(stderr, "jw-test-compiled: image was not admitted\n");
            /* The second pass follows a reset: the run counter is 1 again. */
            for (pass = 0; ok && pass < 2; ++pass) {
                if (pass) ok = jw_machine_reset(machine) == JW_OK;
                if (ok) ok = run(machine, chunks[i], bound, expected, &steps);
                if (ok && !first) first = steps;
                if (ok && steps != first) ok = mismatch("step count");
            }
            jw_machine_destroy(machine);
            if (!ok) return 0;
        }
    }
    printf("jw-test-compiled: RAM matches the host run after %u steps\n", (unsigned)first);
    return 1;
}

int main(int argc, char **argv)
{
    static uint8_t image[JW_MAX_CONTENT_BYTES];
    uint8_t expected[CHECKED_BYTES];
    unsigned long bound;
    char *end = NULL;
    size_t size;
    FILE *input;
    /* Each control alters one expected byte: the first ball or the return value. */
    size_t wrong = CHECKED_BYTES;
    if (argc != 3 && argc != 4) return 2;
    if (argc == 4) {
        if (!strcmp(argv[3], "--expect-wrong")) wrong = RESULT_BYTES;
        else if (!strcmp(argv[3], "--expect-wrong-result")) wrong = 7;
        else return 2;
    }
    bound = strtoul(argv[2], &end, 10);
    if (!bound || bound > JW_MAX_WORK_STEPS || *end) return 2;
    input = fopen(argv[1], "rb");
    if (!input) {
        fprintf(stderr, "jw-test-compiled: could not open image\n");
        return 1;
    }
    size = fread(image, 1, sizeof(image), input);
    if (ferror(input) || fclose(input) || size < 32) {
        fprintf(stderr, "jw-test-compiled: could not read image\n");
        return 1;
    }
    if (!expected_bytes(expected)) return 1;
    if (wrong < CHECKED_BYTES) expected[wrong] ^= 1;
    return check(image, size, (uint32_t)bound, expected) ? 0 : 1;
}
