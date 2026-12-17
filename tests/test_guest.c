#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jaggywar/jaggywar.h"

static uint32_t get_be16(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 8) | bytes[1];
}

static uint32_t get_be32(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
           ((uint32_t)bytes[2] << 8) | bytes[3];
}

static int parse_expected_d0(const char *text, uint32_t *out)
{
    uint32_t value = 0;
    const unsigned char *cursor = (const unsigned char *)text;

    if (!cursor || !*cursor) return 0;
    for (; *cursor; ++cursor) {
        uint32_t digit;
        if (*cursor < '0' || *cursor > '9') return 0;
        digit = (uint32_t)(*cursor - '0');
        if (value > 12u || (value == 12u && digit > 7u)) return 0;
        value = value * 10u + digit;
    }
    *out = value;
    return 1;
}

static int read_image(const char *path, uint8_t *bytes, size_t *size)
{
    FILE *input = fopen(path, "rb");
    long length;
    size_t read_count;
    int extra, failed;

    if (!input) {
        fprintf(stderr, "jw-test-guest: could not open image\n");
        return 0;
    }
    if (fseek(input, 0, SEEK_END) != 0 || (length = ftell(input)) < 0 ||
        length > (long)JW_MAX_CONTENT_BYTES || fseek(input, 0, SEEK_SET) != 0) {
        fprintf(stderr, "jw-test-guest: image length is invalid or exceeds the public limit\n");
        (void)fclose(input);
        return 0;
    }
    read_count = fread(bytes, 1, (size_t)length, input);
    extra = fgetc(input);
    failed = read_count != (size_t)length || extra != EOF || ferror(input);
    if (fclose(input) != 0) {
        fprintf(stderr, "jw-test-guest: image close failed\n");
        failed = 1;
    }
    if (failed) {
        fprintf(stderr, "jw-test-guest: image changed, ended early, or failed while reading\n");
        return 0;
    }
    *size = (size_t)length;
    return 1;
}

static int corrupt_copy(const char *source, const char *destination)
{
    uint8_t bytes[JW_MAX_CONTENT_BYTES];
    size_t size = 0, written;
    int close_error;
    FILE *output;
    if (!read_image(source, bytes, &size) || size == 0) return 2;
    bytes[size > 33 ? 33 : 0] ^= 1;
    output = fopen(destination, "wb");
    if (!output) return 2;
    written = fwrite(bytes, 1, size, output);
    close_error = fclose(output);
    return written == size && close_error == 0 ? 0 : 2;
}

static int truncate_copy(const char *source, const char *destination)
{
    uint8_t bytes[JW_MAX_CONTENT_BYTES];
    size_t size = 0, written;
    FILE *output;
    if (!read_image(source, bytes, &size) || size < 2) return 2;
    output = fopen(destination, "wb");
    if (!output) return 2;
    written = fwrite(bytes, 1, size - 1, output);
    {
        int close_error = fclose(output);
        return written == size - 1 && close_error == 0 ? 0 : 2;
    }
}

static int profile_copy(const char *source, const char *destination, const char *profile_text)
{
    uint8_t bytes[JW_MAX_CONTENT_BYTES];
    size_t size = 0;
    uint32_t profile = 0;
    FILE *output;
    const unsigned char *cursor = (const unsigned char *)profile_text;
    if (!cursor || !*cursor || !read_image(source, bytes, &size)) return 2;
    for (; *cursor; ++cursor) {
        if (*cursor < '0' || *cursor > '9' || profile > 99u) return 2;
        profile = profile * 10u + (uint32_t)(*cursor - '0');
    }
    if (size < 12) return 2;
    bytes[8] = (uint8_t)(profile >> 24); bytes[9] = (uint8_t)(profile >> 16);
    bytes[10] = (uint8_t)(profile >> 8); bytes[11] = (uint8_t)profile;
    output = fopen(destination, "wb");
    if (!output) return 2;
    {
        size_t written = fwrite(bytes, 1, size, output);
        int close_error = fclose(output);
        return written == size && close_error == 0 ? 0 : 2;
    }
}

static int profile_is_cleared(const jw_profile *profile)
{
    return profile->profile_id == 0 && profile->name == NULL &&
        profile->arena_bytes == 0 && profile->max_payload_bytes == 0 &&
        profile->max_content_bytes == 0 && profile->max_work_steps == 0 &&
        profile->allocation_bytes == 0 && profile->admission_available == 0 &&
        profile->execution_available == 0 && profile->input_available == 0 &&
        profile->video_available == 0 && profile->audio_available == 0 &&
        profile->media_available == 0 && profile->snapshots_available == 0 &&
        profile->logical_input_ports == 0 && profile->logical_input_mask == 0 &&
        profile->max_video_width == 0 && profile->max_video_height == 0;
}

static int profile_matches(const jw_profile *profile, uint32_t id, const char *name)
{
    return profile->profile_id == id && profile->name && strcmp(profile->name, name) == 0 &&
        profile->arena_bytes == JW_ARENA_BYTES &&
        profile->max_payload_bytes == JW_MAX_PAYLOAD_BYTES &&
        profile->max_content_bytes == JW_MAX_CONTENT_BYTES &&
        profile->max_work_steps == JW_MAX_WORK_STEPS && profile->allocation_bytes > 0 &&
        profile->admission_available == 1 && profile->execution_available == 1 &&
        profile->input_available == 1 && profile->video_available == 1 &&
        profile->audio_available == 1 && profile->media_available == 0 &&
        profile->snapshots_available == 0 && profile->logical_input_ports == 2 &&
        profile->logical_input_mask == JW_PAD_MASK && profile->max_video_width == (id == 2 ? 160u : 16u) &&
        profile->max_video_height == (id == 2 ? 120u : 2u);
}

static int semantic_mismatch(const char *reason)
{
    fprintf(stderr, "JW_GUEST_SEMANTIC_MISMATCH: %s\n", reason);
    return 1;
}

static int same_state(const jw_state *a, const jw_state *b)
{
    size_t i;
    if (a->content != b->content || a->load_address != b->load_address ||
        a->payload_bytes != b->payload_bytes || a->entry_address != b->entry_address ||
        a->initial_stack != b->initial_stack || a->pc != b->pc || a->sp != b->sp ||
        a->total_steps != b->total_steps || a->sr != b->sr || a->stopped != b->stopped ||
        a->pads[0] != b->pads[0] || a->pads[1] != b->pads[1] ||
        a->retired_instructions != b->retired_instructions ||
        a->interrupt_entries != b->interrupt_entries || a->idle_ticks != b->idle_ticks ||
        a->virtual_ticks != b->virtual_ticks || a->fault != b->fault ||
        a->fault_pc != b->fault_pc || a->fault_address != b->fault_address ||
        a->fault_opcode != b->fault_opcode || a->fault_opcode_valid != b->fault_opcode_valid ||
        a->fault_processor != b->fault_processor ||
        memcmp(a->d, b->d, sizeof(a->d)) || memcmp(a->a, b->a, sizeof(a->a))) return 0;
    for (i = 0; i < 2; ++i) {
        if (a->pads[i] != b->pads[i]) return 0;
    }
    return a->tom.pit0 == b->tom.pit0 && a->tom.pit1 == b->tom.pit1 &&
        a->tom.pending == b->tom.pending && a->tom.enabled == b->tom.enabled &&
        a->tom.priority_restored == b->tom.priority_restored &&
        a->tom.object_pending == b->tom.object_pending && a->tom.object_enabled == b->tom.object_enabled &&
        a->tom.period == b->tom.period && a->tom.countdown == b->tom.countdown &&
        a->video_olp == b->video_olp && a->video_mode == b->video_mode &&
        a->video_phase == b->video_phase && a->video_fields == b->video_fields &&
        a->audio_mode == b->audio_mode && a->audio_divider == b->audio_divider &&
        a->audio_phase == b->audio_phase && a->audio_pairs == b->audio_pairs;
}

static void write_be16(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)(value >> 8); p[1] = (uint8_t)value;
}

static void write_be32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)(value >> 24); p[1] = (uint8_t)(value >> 16);
    p[2] = (uint8_t)(value >> 8); p[3] = (uint8_t)value;
}

static void prepare_image(uint8_t *bytes, size_t payload, uint32_t profile,
                          uint32_t load, uint32_t stack)
{
    memset(bytes, 0, 32 + payload);
    memcpy(bytes, "JGD1", 4);
    write_be16(bytes + 4, 1); write_be16(bytes + 6, 32);
    write_be32(bytes + 8, profile); write_be32(bytes + 12, load);
    write_be32(bytes + 16, load); write_be32(bytes + 20, stack);
    write_be32(bytes + 24, (uint32_t)payload);
}

static int test_boundaries(const char *path)
{
    uint8_t source[JW_MAX_CONTENT_BYTES], profile_one[JW_MAX_CONTENT_BYTES];
    uint8_t loop[34], partial[36], edge[34], ram_before[8], ram_after[8];
    size_t image_size = 0, copied = 0;
    jw_config config_one = {JW_API_VERSION, JW_PROFILE_DIAGNOSTIC_NTSC};
    jw_config config_two = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
    jw_machine *one = NULL, *two = NULL, *fresh = NULL;
    jw_input input = {{JW_PAD_A, 0}}, wrong_input = {{UINT32_C(1) << 31, 0}};
    jw_advance_result result;
    jw_state before, after, one_state, two_state;
    uint8_t byte;

    if (!read_image(path, source, &image_size) || image_size != 40)
        return semantic_mismatch("boundary fixture is unavailable or has the wrong size");
    memcpy(profile_one, source, image_size);
    write_be32(profile_one + 8, JW_PROFILE_DIAGNOSTIC_NTSC);
    if (jw_machine_create(&config_one, &one) != JW_OK ||
        jw_machine_create(&config_two, &two) != JW_OK ||
        jw_machine_create(&config_two, &fresh) != JW_OK)
        return semantic_mismatch("could not create the two configured API profiles");

    if (jw_machine_inspect(one, &before) != JW_OK ||
        jw_machine_load(one, source, image_size) != JW_UNSUPPORTED_PROFILE ||
        jw_machine_inspect(one, &after) != JW_OK || !same_state(&before, &after) ||
        jw_machine_inspect(two, &before) != JW_OK ||
        jw_machine_load(two, profile_one, image_size) != JW_UNSUPPORTED_PROFILE ||
        jw_machine_inspect(two, &after) != JW_OK || !same_state(&before, &after)) {
        semantic_mismatch("cross-profile envelopes were not refused transactionally");
        goto fail;
    }
    if (jw_machine_load(one, profile_one, image_size) != JW_OK ||
        jw_machine_load(two, source, image_size) != JW_OK ||
        jw_machine_load(fresh, source, image_size) != JW_OK) {
        semantic_mismatch("matching profile image was not admitted");
        goto fail;
    }

    /* Zero work, invalid pads, and over-budget work all leave sampled input untouched. */
    if (jw_machine_advance(two, 0, &input, &result) != JW_OK || result.actual_steps != 0 ||
        result.stop_reason != JW_STOP_NO_WORK || jw_machine_inspect(two, &before) != JW_OK ||
        before.pads[0] != 0 || before.pads[1] != 0) {
        semantic_mismatch("zero work latched candidate pads"); goto fail;
    }
    if (jw_machine_advance(two, 1, &wrong_input, &result) != JW_INVALID_ARGUMENT ||
        jw_machine_inspect(two, &after) != JW_OK || !same_state(&before, &after)) {
        semantic_mismatch("invalid pad bits changed machine state"); goto fail;
    }
    if (jw_machine_advance(two, JW_MAX_WORK_STEPS + 1u, &input, &result) != JW_LIMIT_EXCEEDED ||
        result.actual_steps != 0 || jw_machine_inspect(two, &after) != JW_OK || !same_state(&before, &after)) {
        semantic_mismatch("over-budget work changed machine state before refusal"); goto fail;
    }

    /* The caller's image bytes are not retained by reference; reset restores the copy. */
    source[32] = 0;
    if (jw_machine_reset(two) != JW_OK || jw_machine_read_ram(two, 0x1000, &byte, 1, &copied) != JW_OK ||
        copied != 1 || byte != 0x70 || jw_machine_inspect(two, &before) != JW_OK ||
        before.pc != 0x1000 || before.sp != 0x200000 || before.content != JW_LOADED || before.d[0] != 0) {
        semantic_mismatch("reset did not restore the owned image and initial registers"); goto fail;
    }
    if (jw_machine_advance(two, 3, &input, &result) != JW_OK || result.actual_steps != 2 ||
        result.retired_instructions != 2 || result.stop_reason != JW_STOP_WAITING ||
        jw_machine_inspect(two, &two_state) != JW_OK || two_state.d[0] != 42 || two_state.pc != 0x1006 ||
        two_state.sp != 0x200000 || two_state.sr != 0x2700 || two_state.pads[0] != JW_PAD_A) {
        semantic_mismatch("first profile-2 run missed the independent checkpoint"); goto fail;
    }
    if (jw_machine_inspect(one, &one_state) != JW_OK || one_state.content != JW_LOADED ||
        one_state.total_steps != 0 || one_state.d[0] != 0 ||
        jw_machine_advance(two, 4, &(jw_input){{JW_PAD_B, 0}}, &result) != JW_OK ||
        result.actual_steps != 0 || result.stop_reason != JW_STOP_WAITING ||
        jw_machine_inspect(two, &after) != JW_OK || !same_state(&two_state, &after)) {
        semantic_mismatch("stopped execution latched input or changed another instance"); goto fail;
    }

    if (jw_machine_reset(two) != JW_OK || jw_machine_advance(two, 3, &input, &result) != JW_OK ||
        jw_machine_inspect(two, &after) != JW_OK || !same_state(&two_state, &after) ||
        jw_machine_advance(fresh, 3, &input, &result) != JW_OK ||
        jw_machine_inspect(fresh, &after) != JW_OK || !same_state(&two_state, &after)) {
        semantic_mismatch("reset replay or fresh-instance replay diverged"); goto fail;
    }

    /* A guest branch to itself exercises the advertised full work cap. */
    prepare_image(loop, 2, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD, 0x1000, 0x200000);
    loop[32] = 0x60; loop[33] = 0xfe;
    if (jw_machine_load(two, loop, sizeof(loop)) != JW_OK ||
        jw_machine_advance(two, JW_MAX_WORK_STEPS, &input, &result) != JW_OK ||
        result.actual_steps != JW_MAX_WORK_STEPS || result.retired_instructions != JW_MAX_WORK_STEPS ||
        result.stop_reason != JW_STOP_BUDGET || jw_machine_inspect(two, &before) != JW_OK ||
        before.pc != 0x1000 || before.total_steps != JW_MAX_WORK_STEPS) {
        semantic_mismatch("the advertised work cap did not complete the bounded loop"); goto fail;
    }
    if (jw_machine_advance(two, JW_MAX_WORK_STEPS + 1u, &input, &result) != JW_LIMIT_EXCEEDED ||
        result.actual_steps != 0 || jw_machine_inspect(two, &after) != JW_OK || !same_state(&before, &after)) {
        semantic_mismatch("cap-plus-one work was not refused before execution"); goto fail;
    }

    /* One complete instruction remains committed; the following bad opcode commits nothing. */
    prepare_image(partial, 4, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD, 0x1000, 0x200000);
    partial[32] = 0x70; partial[33] = 7; partial[34] = 0x71; partial[35] = 1;
    if (jw_machine_load(two, partial, sizeof(partial)) != JW_OK ||
        jw_machine_advance(two, 2, &input, &result) != JW_GUEST_FAULT || result.actual_steps != 1 ||
        result.retired_instructions != 1 || jw_machine_inspect(two, &after) != JW_OK ||
        after.pc != 0x1002 || after.d[0] != 7 || after.pads[0] != JW_PAD_A ||
        after.fault != JW_FAULT_UNSUPPORTED_OPCODE || after.fault_pc != 0x1002 ||
        jw_machine_read_ram(two, 0x1800, ram_after, sizeof(ram_after), &copied) != JW_OK ||
        copied != sizeof(ram_after) || memcmp(ram_after, (uint8_t[8]){0}, sizeof(ram_after))) {
        semantic_mismatch("failing opcode partially committed or hid the earlier complete instruction"); goto fail;
    }

    /* An instruction whose extension starts beyond the arena must not commit its opcode. */
    prepare_image(edge, 2, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD, JW_ARENA_BYTES - 2, JW_ARENA_BYTES);
    edge[32] = 0x23; edge[33] = 0xfc;
    if (jw_machine_load(two, edge, sizeof(edge)) != JW_OK ||
        jw_machine_read_ram(two, JW_ARENA_BYTES - 2, ram_before, 2, &copied) != JW_OK || copied != 2 ||
        jw_machine_advance(two, 1, &input, &result) != JW_GUEST_FAULT || result.actual_steps != 0 ||
        jw_machine_inspect(two, &after) != JW_OK || after.pc != JW_ARENA_BYTES - 2 ||
        after.fault != JW_FAULT_ADDRESS || after.fault_pc != JW_ARENA_BYTES - 2 ||
        after.fault_address != JW_ARENA_BYTES ||
        jw_machine_read_ram(two, JW_ARENA_BYTES - 2, ram_after, 2, &copied) != JW_OK ||
        copied != 2 || memcmp(ram_before, ram_after, 2) || after.pads[0] != 0) {
        semantic_mismatch("out-of-arena extension fault committed part of its instruction"); goto fail;
    }

    jw_machine_destroy(fresh); jw_machine_destroy(two); jw_machine_destroy(one);
    return 0;
fail:
    jw_machine_destroy(fresh); jw_machine_destroy(two); jw_machine_destroy(one);
    return 1;
}

int main(int argc, char **argv)
{
    uint8_t image[JW_MAX_CONTENT_BYTES], payload[8], before[4], after[4];
    static const uint8_t stop_and_fill[] = {0x4e, 0x72, 0x27, 0x00, 0x00, 0x00};
    size_t image_size = 0, copied = 0, i;
    uint32_t expected_d0;
    jw_profile diagnostic, development, unknown;
    jw_config config;
    jw_machine *machine = NULL;
    jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_state state;
    jw_status status;
    int exit_code = 2;

    if (argc == 4 && strcmp(argv[1], "--corrupt-copy") == 0)
        return corrupt_copy(argv[2], argv[3]);
    if (argc == 4 && strcmp(argv[1], "--truncate-copy") == 0)
        return truncate_copy(argv[2], argv[3]);
    if (argc == 5 && strcmp(argv[1], "--profile-copy") == 0)
        return profile_copy(argv[2], argv[3], argv[4]);
    if (argc == 3 && strcmp(argv[1], "--boundaries") == 0)
        return test_boundaries(argv[2]);

    if (argc != 4 || strcmp(argv[2], "--expect-d0") != 0 ||
        !parse_expected_d0(argv[3], &expected_d0)) {
        fprintf(stderr, "usage: jw-test-guest IMAGE --expect-d0 N (0..127)\n");
        return 2;
    }
    if (!read_image(argv[1], image, &image_size)) return 2;
    if (image_size != 40 || memcmp(image, "JGD1", 4) != 0 ||
        get_be16(image + 4) != 1 || get_be16(image + 6) != 32 ||
        get_be32(image + 8) != JW_PROFILE_DEVELOPMENT_DIRECT_LOAD ||
        get_be32(image + 12) != 0x1000 || get_be32(image + 16) != 0x1000 ||
        get_be32(image + 20) != 0x200000 || get_be32(image + 24) != 8 ||
        get_be32(image + 28) != 0) {
        fprintf(stderr, "jw-test-guest: image does not match the bounded development guest envelope\n");
        return 2;
    }

    memset(&diagnostic, 0xa5, sizeof(diagnostic));
    memset(&development, 0xa5, sizeof(development));
    memset(&unknown, 0xa5, sizeof(unknown));
    if (jw_profile_query(JW_PROFILE_DIAGNOSTIC_NTSC, &diagnostic) != JW_OK ||
        !profile_matches(&diagnostic, JW_PROFILE_DIAGNOSTIC_NTSC, "jaggywar-diagnostic-ntsc") ||
        jw_profile_query(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD, &development) != JW_OK ||
        !profile_matches(&development, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD,
                         "jaggywar-development-direct-load"))
        return semantic_mismatch("supported profile query differs from the public v2 contract");
    if (jw_profile_query(UINT32_MAX, &unknown) != JW_UNSUPPORTED_PROFILE ||
        !profile_is_cleared(&unknown))
        return semantic_mismatch("unknown profile query was not refused with a cleared output");

    config.api_version = 1;
    config.profile_id = JW_PROFILE_DEVELOPMENT_DIRECT_LOAD;
    if (jw_machine_create(&config, &machine) != JW_UNSUPPORTED || machine != NULL)
        return semantic_mismatch("API v1 did not refuse creation with a null machine output");
    config.api_version = 2;
    if (jw_machine_create(&config, &machine) != JW_UNSUPPORTED || machine != NULL)
        return semantic_mismatch("API v2 did not refuse creation with a null machine output");
    config.api_version = UINT32_MAX;
    if (jw_machine_create(&config, &machine) != JW_UNSUPPORTED || machine != NULL)
        return semantic_mismatch("unknown API version did not refuse creation with a null output");
    config.api_version = JW_API_VERSION;
    config.profile_id = UINT32_MAX;
    if (jw_machine_create(&config, &machine) != JW_UNSUPPORTED_PROFILE || machine != NULL)
        return semantic_mismatch("unknown machine profile was not refused with a null output");

    config.api_version = JW_API_VERSION;
    config.profile_id = JW_PROFILE_DEVELOPMENT_DIRECT_LOAD;
    status = jw_machine_create(&config, &machine);
    if (status != JW_OK || !machine) return semantic_mismatch("API v2 profile 2 machine creation failed");
    status = jw_machine_load(machine, image, image_size);
    if (status != JW_OK) {
        fprintf(stderr, "jw-test-guest: public image load failed: %s\n", jw_status_string(status));
        goto done;
    }

    if (image[32] != 0x70 ||
        memcmp(image + 34, stop_and_fill, sizeof(stop_and_fill)) != 0) {
        exit_code = semantic_mismatch("source bytes do not encode a MOVEQ instruction and declared STOP layout");
        goto done;
    }
    if (jw_machine_read_ram(machine, 0x1000, payload, sizeof(payload), &copied) != JW_OK ||
        copied != sizeof(payload) || memcmp(payload, image + 32, sizeof(payload)) != 0) {
        exit_code = semantic_mismatch("admitted payload bytes differ from the independently checked source span");
        goto done;
    }
    if (jw_machine_read_ram(machine, 0x0ffc, before, sizeof(before), &copied) != JW_OK ||
        copied != sizeof(before) || jw_machine_read_ram(machine, 0x1008, after, sizeof(after), &copied) != JW_OK ||
        copied != sizeof(after)) {
        exit_code = semantic_mismatch("public RAM reads outside the loaded extent failed");
        goto done;
    }
    for (i = 0; i < sizeof(before); ++i) {
        if (before[i] != 0 || after[i] != 0) {
            exit_code = semantic_mismatch("RAM outside the declared payload is not at reset values");
            goto done;
        }
    }

    status = jw_machine_advance(machine, 3, &input, &result);
    if (status != JW_OK || result.stop_reason != JW_STOP_WAITING || result.actual_steps != 2 ||
        result.retired_instructions != 2 || result.virtual_ticks != 2 || result.idle_ticks != 0 ||
        result.interrupt_entries != 0) {
        exit_code = semantic_mismatch("three requested steps did not retire exactly two instructions and wait");
        goto done;
    }
    if (jw_machine_inspect(machine, &state) != JW_OK || state.content != JW_LOADED ||
        state.load_address != 0x1000 || state.payload_bytes != 8 || state.entry_address != 0x1000 ||
        state.initial_stack != 0x200000 || state.pc != 0x1006 || state.sp != 0x200000 ||
        state.sr != 0x2700 || state.stopped != 1 ||
        state.total_steps != 2 || state.retired_instructions != 2 || state.virtual_ticks != 2 ||
        state.interrupt_entries != 0 || state.idle_ticks != 0 || state.pads[0] != 0 || state.pads[1] != 0 ||
        state.fault != JW_FAULT_NONE || state.fault_pc != 0 || state.fault_address != 0 ||
        state.fault_opcode != 0 || state.fault_opcode_valid != 0 || state.video_olp != 0 ||
        state.video_mode != 0 || state.video_phase != 0 || state.video_fields != 0 ||
        state.audio_mode != 0 || state.audio_divider != 0 || state.audio_phase != 0 ||
        state.audio_pairs != 0 || state.tom.pit0 != 0 || state.tom.pit1 != 0 || state.tom.pending != 0 ||
        state.tom.enabled != 0 || state.tom.priority_restored != 0 || state.tom.object_pending != 0 ||
        state.tom.object_enabled != 0 || state.tom.period != 0 || state.tom.countdown != 0)
        {
            exit_code = semantic_mismatch("public machine state differs from the independent checkpoint");
            goto done;
        }
    for (i = 1; i < 8; ++i) {
        if (state.d[i] != 0) {
            exit_code = semantic_mismatch("a non-target data register changed from its reset value");
            goto done;
        }
    }
    for (i = 0; i < 7; ++i) {
        if (state.a[i] != 0) {
            exit_code = semantic_mismatch("an exposed A0-A6 register changed from its reset value");
            goto done;
        }
    }
    if (result.video.pixels || result.video.stride_pixels || result.video.width || result.video.height ||
        result.video.valid || result.video.interlaced || result.video.field_index ||
        result.video.format != JW_PIXELS_NONE || result.audio.samples || result.audio.frames ||
        result.audio.sample_rate || result.audio.channels || result.audio.valid ||
        result.audio.format != JW_AUDIO_NONE || result.audio.rate_numerator ||
        result.audio.rate_denominator || result.audio.ticks_per_frame || result.audio.cadence_varies ||
        result.audio.frame_periods)
        {
            exit_code = semantic_mismatch("the guest unexpectedly produced raw A/V output");
            goto done;
        }

    if (state.d[0] != expected_d0) {
        exit_code = semantic_mismatch("public D0 differs from requested expected value");
        goto done;
    }

    printf("guest semantic checkpoint: profile=2 D0=0x%08" PRIx32
           " PC=0x%08" PRIx32 " SP=0x%08" PRIx32 " SR=0x%04" PRIx32
           " retired=%" PRIu32 " software_ticks=%" PRIu32 "\n",
           state.d[0], state.pc, state.sp, state.sr, result.retired_instructions,
           result.virtual_ticks);
    exit_code = 0;

done:
    jw_machine_destroy(machine);
    return exit_code;
}
