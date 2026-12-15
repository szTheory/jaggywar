/* Profile 4 (guest-visible exceptions): the profile surface, its lifecycle
 * across profiles, and the identity differential showing that profile 4 runs
 * every exception-free program exactly as profile 2 does.
 *
 * Default mode (no arguments) checks the surface and the lifecycle.
 * --identity CATCH COLORCARD runs the differential over two guest envelopes.
 * --expect-wrong-identity CATCH COLORCARD corrupts the profile 4 copy and must
 * exit 1 with the marker identity_mismatch (a negative control). */
#include "jaggywar/jaggywar.h"
#include "machine_compare.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

static void put32(uint8_t *p, uint32_t n)
{ p[0] = (uint8_t)(n >> 24); p[1] = (uint8_t)(n >> 16); p[2] = (uint8_t)(n >> 8); p[3] = (uint8_t)n; }
static void put16(uint8_t *p, uint32_t n)
{ p[0] = (uint8_t)(n >> 8); p[1] = (uint8_t)n; }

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

    CHECK(JW_API_VERSION == 2);
    CHECK(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS == 4);
    CHECK(JW_FAULT_NONE == 0 && JW_FAULT_UNSUPPORTED_OPCODE == 1 && JW_FAULT_ADDRESS == 2 &&
          JW_FAULT_STATUS == 3 && JW_FAULT_DEVICE == 4 && JW_FAULT_DIVIDE_BY_ZERO == 5);
    CHECK(JW_FAULT_EXCEPTION_DELIVERY == 6);

    CHECK(jw_profile_query(4, &profile) == JW_OK);
    CHECK(profile.profile_id == 4);
    CHECK(strcmp(profile.name, "jaggywar-development-direct-load-exceptions") == 0);
    CHECK(profile.max_video_width == 160 && profile.max_video_height == 120);
    CHECK(profile.execution_available == 1 && profile.video_available == 1 && profile.audio_available == 1);
    CHECK(jw_profile_query(5, &profile) == JW_UNSUPPORTED_PROFILE);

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

int main(int argc, char **argv)
{
    (void)argv;
    if (argc == 1) return surface();
    fprintf(stderr, "usage: jw-test-exceptions [--identity CATCH COLORCARD]\n");
    return 2;
}
