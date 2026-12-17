#include "libretro.h"

#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SCREEN_WIDTH = 160,
    SCREEN_HEIGHT = 120,
    SCREEN_PITCH = SCREEN_WIDTH * (int)sizeof(uint32_t),
    RUN_TICKS = 131072,
    AUDIO_FRAMES = 2048,
    AUDIO_RATE = 48000,
    FIRST_IRQ_TICK = 170934,
    SAMPLE_PERIOD = 2048,
    HELD_FRAMES = 32
};

enum input_mask {
    INPUT_LEFT = 1u << 0,
    INPUT_RIGHT = 1u << 1,
    INPUT_A = 1u << 2
};

typedef struct cue {
    unsigned update;
    unsigned field_offset;
    bool caught;
} cue;

typedef struct run_oracle {
    unsigned run_index;
    bool black_frame;
} run_oracle;

typedef struct consumer {
    retro_video_refresh_t video;
    retro_audio_sample_t audio_sample;
    retro_audio_sample_batch_t audio_batch;
    retro_input_poll_t input_poll;
    retro_input_state_t input_state;
    unsigned video_calls;
    unsigned audio_calls;
    unsigned audio_single_calls;
    unsigned poll_calls;
    unsigned input_calls;
    unsigned input_ids;
    uint16_t host_buttons;
    bool connected;
    bool pixel_format_set;
    bool expect_output;
    bool expect_black;
    bool short_audio_used;
    run_oracle *expected;
    char failure[256];
} consumer;

typedef struct core_api {
    unsigned (*api_version)(void);
    void (*set_environment)(retro_environment_t);
    void (*set_video_refresh)(retro_video_refresh_t);
    void (*set_audio_sample)(retro_audio_sample_t);
    void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
    void (*set_input_poll)(retro_input_poll_t);
    void (*set_input_state)(retro_input_state_t);
    void (*init)(void);
    void (*deinit)(void);
    void (*get_system_info)(struct retro_system_info *);
    void (*get_system_av_info)(struct retro_system_av_info *);
    bool (*load_game)(const struct retro_game_info *);
    void (*unload_game)(void);
    void (*run)(void);
    void (*reset)(void);
    void (*set_controller_port_device)(unsigned, unsigned);
    size_t (*serialize_size)(void);
    bool (*serialize)(void *, size_t);
    bool (*unserialize)(const void *, size_t);
    void *(*get_memory_data)(unsigned);
    size_t (*get_memory_size)(unsigned);
} core_api;

static consumer current;

/* These are the standard catch-path field offsets recorded in catch.cmake. */
static const cue catch_path[] = {
    {9, 1179, true}, {17, 1167, true},
    {25, 1199, false}, {33, 1205, false}, {41, 1013, false}
};

static const int16_t catch_samples[8] = {8192, -8192, 0, 0, -8192, 8192, 0, 0};
static const int16_t miss_samples[4] = {-4096, 4096, 4096, -4096};

static void fail_callback(const char *message)
{
    if (!current.failure[0])
        snprintf(current.failure, sizeof(current.failure), "%s", message);
}

static bool environment(unsigned command, void *data)
{
    if (command == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT) {
        enum retro_pixel_format format = *(enum retro_pixel_format *)data;
        current.pixel_format_set = format == RETRO_PIXEL_FORMAT_XRGB8888;
        return current.pixel_format_set;
    }
    if (command == RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS)
        return true;
    if (command == RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME)
        return !*(bool *)data;
    if (command == RETRO_ENVIRONMENT_GET_CAN_DUPE) {
        *(bool *)data = false;
        return true;
    }
    return false;
}

static uint32_t read_pixel(const uint8_t *pixels, size_t pitch, unsigned x, unsigned y)
{
    uint32_t pixel;
    memcpy(&pixel, pixels + (size_t)y * pitch + (size_t)x * sizeof(pixel), sizeof(pixel));
    return pixel;
}

static bool pixel_is(const uint8_t *pixels, size_t pitch, unsigned x, unsigned y, uint32_t color)
{
    return read_pixel(pixels, pitch, x, y) == color;
}

static bool picture_matches(const uint8_t *pixels, size_t pitch, unsigned run_index)
{
    if (!pixel_is(pixels, pitch, 4, 16, 0x00ffffff) ||
        !pixel_is(pixels, pitch, 155, 115, 0x00ffffff))
        return false;

    switch (run_index) {
    case 0: /* Title */
        return pixel_is(pixels, pitch, 13, 5, 0x00ffffff) &&
               pixel_is(pixels, pitch, 80, 24, 0) &&
               pixel_is(pixels, pitch, 80, 100, 0);
    case 1: /* Started */
    case 43: /* Restarted after game over */
        return pixel_is(pixels, pitch, 13, 5, 0) &&
               pixel_is(pixels, pitch, 80, 24, 0x00ffff00) &&
               pixel_is(pixels, pitch, 72, 96, 0x0000ffff) &&
               pixel_is(pixels, pitch, 80, 99, 0x0000ffff);
    case 9: /* First catch */
        return pixel_is(pixels, pitch, 24, 24, 0x00ffff00) &&
               pixel_is(pixels, pitch, 72, 96, 0x0000ffff) &&
               pixel_is(pixels, pitch, 96, 5, 0x00ffff00) &&
               pixel_is(pixels, pitch, 97, 5, 0x00ffff00) &&
               pixel_is(pixels, pitch, 98, 5, 0);
    case 17: /* Second catch after moving left */
        return pixel_is(pixels, pitch, 128, 24, 0x00ffff00) &&
               pixel_is(pixels, pitch, 24, 96, 0x0000ffff) &&
               pixel_is(pixels, pitch, 72, 96, 0) &&
               pixel_is(pixels, pitch, 96, 5, 0) &&
               pixel_is(pixels, pitch, 98, 5, 0x00ffff00);
    case 41: /* Third miss, game over */
    case 42: /* Disconnected A must leave game over intact */
        return pixel_is(pixels, pitch, 76, 52, 0x00ff0000) &&
               pixel_is(pixels, pitch, 133, 6, 0x00ff0000) &&
               pixel_is(pixels, pitch, 24, 96, 0x0000ffff) &&
               pixel_is(pixels, pitch, 128, 24, 0);
    default:
        return true;
    }
}

static void video_refresh(const void *data, unsigned width, unsigned height, size_t pitch)
{
    const uint8_t *pixels = data;
    unsigned x;
    unsigned y;

    current.video_calls++;
    if (!current.expect_output)
        return;
    if (!data || width != SCREEN_WIDTH || height != SCREEN_HEIGHT || pitch != SCREEN_PITCH) {
        fail_callback("video dimensions or pitch differ from the fixed profile");
        return;
    }

    if (current.expect_black) {
        for (y = 0; y < height; y++)
            for (x = 0; x < width; x++)
                if (!pixel_is(pixels, pitch, x, y, 0)) {
                    fail_callback("faulted core did not present a black frame");
                    return;
                }
    } else if (!picture_matches(pixels, pitch, current.expected->run_index)) {
        snprintf(current.failure, sizeof(current.failure),
                 "independent picture checkpoint failed on run %u", current.expected->run_index);
    }
}

static uint16_t button_bits(void)
{
    uint16_t result = 0;
    if (!current.connected)
        return 0;
    if (current.host_buttons & INPUT_LEFT)
        result |= (uint16_t)(1u << RETRO_DEVICE_ID_JOYPAD_LEFT);
    if (current.host_buttons & INPUT_RIGHT)
        result |= (uint16_t)(1u << RETRO_DEVICE_ID_JOYPAD_RIGHT);
    if (current.host_buttons & INPUT_A)
        result |= (uint16_t)(1u << RETRO_DEVICE_ID_JOYPAD_A);
    return result;
}

static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    uint16_t buttons = button_bits();
    current.input_calls++;
    if (port != 0 || device != RETRO_DEVICE_JOYPAD || index != 0) {
        fail_callback("core queried an unexpected input port or device");
        return 0;
    }
    if (id == RETRO_DEVICE_ID_JOYPAD_LEFT) {
        current.input_ids |= 1u;
        return (buttons & (1u << id)) != 0;
    }
    if (id == RETRO_DEVICE_ID_JOYPAD_RIGHT) {
        current.input_ids |= 2u;
        return (buttons & (1u << id)) != 0;
    }
    if (id == RETRO_DEVICE_ID_JOYPAD_A) {
        current.input_ids |= 4u;
        return (buttons & (1u << id)) != 0;
    }
    fail_callback("core queried an unexpected joypad button");
    return 0;
}

static void input_poll(void)
{
    current.poll_calls++;
}

static void expected_audio(const run_oracle *oracle, int16_t output[AUDIO_FRAMES * 2])
{
    uint64_t frame_begin = (uint64_t)oracle->run_index * AUDIO_FRAMES;
    uint64_t frame_end = frame_begin + AUDIO_FRAMES;
    size_t cue_index;
    memset(output, 0, AUDIO_FRAMES * 2 * sizeof(*output));

    for (cue_index = 0; cue_index < sizeof(catch_path) / sizeof(catch_path[0]); cue_index++) {
        const cue *item = &catch_path[cue_index];
        unsigned pair_count = item->caught ? 32 : 16;
        unsigned pair_index;
        uint64_t irq_tick = FIRST_IRQ_TICK + (uint64_t)(item->update - 1) * RUN_TICKS;
        uint64_t field_tick = irq_tick + item->field_offset;

        for (pair_index = 0; pair_index < pair_count; pair_index++) {
            uint64_t sample_tick = field_tick + 15 + (uint64_t)(pair_index + 1) * SAMPLE_PERIOD;
            uint64_t first_frame = (sample_tick + 63) / 64;
            uint64_t last_frame = first_frame + HELD_FRAMES;
            uint64_t frame;
            const int16_t *samples = item->caught ? catch_samples : miss_samples;
            unsigned sample_count = item->caught ? 8 : 4;
            int16_t left = samples[(2 * pair_index) % sample_count];
            int16_t right = samples[(2 * pair_index + 1) % sample_count];

            if (first_frame < frame_begin)
                first_frame = frame_begin;
            if (last_frame > frame_end)
                last_frame = frame_end;
            for (frame = first_frame; frame < last_frame; frame++) {
                size_t offset = (size_t)(frame - frame_begin) * 2;
                output[offset] = left;
                output[offset + 1] = right;
            }
        }
    }
}

static size_t audio_sample_batch(const int16_t *data, size_t frames)
{
    int16_t expected[AUDIO_FRAMES * 2];
    size_t index;

    current.audio_calls++;
    if (!current.expect_output)
        return frames;
    if (!data || frames != AUDIO_FRAMES) {
        fail_callback("audio callback did not provide 2048 stereo frames");
        return frames;
    }
    if (current.expect_black) {
        for (index = 0; index < frames * 2; index++) {
            if (data[index] != 0) {
                fail_callback("faulted core emitted non-silent audio");
                break;
            }
        }
    } else {
        expected_audio(current.expected, expected);
        for (index = 0; index < frames * 2; index++) {
            if (data[index] != expected[index]) {
                snprintf(current.failure, sizeof(current.failure),
                         "audio sample %zu got %d expected %d on run %u", index,
                         data[index], expected[index], current.expected->run_index);
                break;
            }
        }
    }

    /* The first catch cue ends in run 9. A zero-length frontend write must
     * not queue its rejected tail into the following silent run. */
    if (!current.short_audio_used && current.expected->run_index == 9) {
        current.short_audio_used = true;
        return 0;
    }
    return frames;
}

static void audio_sample(int16_t left, int16_t right)
{
    (void)left;
    (void)right;
    current.audio_single_calls++;
}

static int check(bool condition, const char *message)
{
    if (condition)
        return 0;
    fprintf(stderr, "libretro ABI acceptance: %s\n", message);
    return 1;
}

static int run_checked(core_api *api, run_oracle *expected, unsigned buttons,
                       bool connected, bool black)
{
    unsigned videos = current.video_calls;
    unsigned audios = current.audio_calls;
    unsigned polls = current.poll_calls;
    unsigned inputs = current.input_calls;
    unsigned expected_input_queries = connected && !(black && expected->run_index != 0) ? 3 : 0;

    current.expected = expected;
    current.expect_output = true;
    current.expect_black = black;
    current.host_buttons = (uint16_t)buttons;
    current.connected = connected;
    current.input_ids = 0;
    current.failure[0] = '\0';
    api->run();
    current.expect_output = false;

    if (check(!current.failure[0], current.failure[0] ? current.failure : "callback failed"))
        return 1;
    if (check(current.video_calls == videos + 1, "loaded run did not emit exactly one frame"))
        return 1;
    if (check(current.audio_calls == audios + 1, "loaded run did not emit exactly one audio batch"))
        return 1;
    if (check(current.audio_single_calls == 0, "core used the individual audio callback"))
        return 1;
    if (check(current.poll_calls == polls + 1, "input was not polled exactly once"))
        return 1;
    if (check(current.input_calls == inputs + expected_input_queries &&
              current.input_ids == (expected_input_queries ? 7u : 0u),
              "core queried unexpected input controls for the current device state"))
        return 1;

    expected->run_index++;
    expected->black_frame = black;
    return 0;
}

static int run_without_content(core_api *api)
{
    unsigned videos = current.video_calls;
    unsigned audios = current.audio_calls;
    unsigned polls = current.poll_calls;
    unsigned inputs = current.input_calls;

    current.expect_output = false;
    current.failure[0] = '\0';
    api->run();
    if (check(!current.failure[0], current.failure[0] ? current.failure : "callback failed"))
        return 1;
    return check(current.video_calls == videos && current.audio_calls == audios &&
                 current.poll_calls == polls && current.input_calls == inputs,
                 "failed or unloaded core emitted callbacks");
}

static int read_content(const char *path, uint8_t **data, size_t *size)
{
    FILE *file = fopen(path, "rb");
    long length;
    if (!file)
        return check(false, "could not open catch guest");
    if (fseek(file, 0, SEEK_END) || (length = ftell(file)) < 0 || fseek(file, 0, SEEK_SET)) {
        fclose(file);
        return check(false, "could not measure catch guest");
    }
    *data = malloc((size_t)length);
    if (!*data) {
        fclose(file);
        return check(false, "could not allocate catch guest");
    }
    *size = fread(*data, 1, (size_t)length, file);
    if (*size != (size_t)length || ferror(file) || fclose(file)) {
        free(*data);
        *data = NULL;
        return check(false, "could not read catch guest");
    }
    return 0;
}

static bool load_bytes(core_api *api, const uint8_t *data, size_t size)
{
    struct retro_game_info info;
    uint8_t *copy = malloc(size ? size : 1);
    bool loaded;
    if (!copy)
        return false;
    if (size)
        memcpy(copy, data, size);
    memset(&info, 0, sizeof(info));
    info.data = copy;
    info.size = size;
    loaded = api->load_game(&info);
    memset(copy, 0, size);
    free(copy);
    return loaded;
}

static int failed_load(core_api *api, const uint8_t *data, size_t size, const char *message)
{
    if (check(!load_bytes(api, data, size), message))
        return 1;
    return run_without_content(api);
}

static void make_fault_guest(uint8_t image[34])
{
    static const uint8_t header[32] = {
        'J', 'G', 'D', '1', 0, 1, 0, 32, 0, 0, 0, 2,
        0, 0, 0x10, 0, 0, 0, 0x10, 0, 0, 0x20, 0, 0,
        0, 0, 0, 2, 0, 0, 0, 0
    };
    memcpy(image, header, sizeof(header));
    image[32] = 0xff;
    image[33] = 0xff;
}

#define LOAD_SYMBOL(handle, api, name) do { \
    void *address = dlsym((handle), (name)); \
    if (!address) { \
        fprintf(stderr, "libretro ABI acceptance: missing export %s\n", (name)); \
        goto done; \
    } \
    memcpy(&(api), &address, sizeof(api)); \
} while (0)

int main(int argc, char **argv)
{
    core_api api;
    void *module = NULL;
    uint8_t *content = NULL;
    uint8_t *bad = NULL;
    size_t content_size = 0;
    run_oracle expected = {0};
    struct retro_system_info system_info;
    struct retro_system_av_info av_info;
    unsigned run;
    bool initialized = false;
    int result = 1;

    memset(&api, 0, sizeof(api));
    memset(&current, 0, sizeof(current));
    if (argc != 3) {
        fprintf(stderr, "usage: %s MODULE CATCH\n", argv[0]);
        return 2;
    }
    if (read_content(argv[2], &content, &content_size))
        goto done;

    module = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!module) {
        fprintf(stderr, "libretro ABI acceptance: dlopen failed: %s\n", dlerror());
        goto done;
    }
    LOAD_SYMBOL(module, api.api_version, "retro_api_version");
    LOAD_SYMBOL(module, api.set_environment, "retro_set_environment");
    LOAD_SYMBOL(module, api.set_video_refresh, "retro_set_video_refresh");
    LOAD_SYMBOL(module, api.set_audio_sample, "retro_set_audio_sample");
    LOAD_SYMBOL(module, api.set_audio_sample_batch, "retro_set_audio_sample_batch");
    LOAD_SYMBOL(module, api.set_input_poll, "retro_set_input_poll");
    LOAD_SYMBOL(module, api.set_input_state, "retro_set_input_state");
    LOAD_SYMBOL(module, api.init, "retro_init");
    LOAD_SYMBOL(module, api.deinit, "retro_deinit");
    LOAD_SYMBOL(module, api.get_system_info, "retro_get_system_info");
    LOAD_SYMBOL(module, api.get_system_av_info, "retro_get_system_av_info");
    LOAD_SYMBOL(module, api.load_game, "retro_load_game");
    LOAD_SYMBOL(module, api.unload_game, "retro_unload_game");
    LOAD_SYMBOL(module, api.run, "retro_run");
    LOAD_SYMBOL(module, api.reset, "retro_reset");
    LOAD_SYMBOL(module, api.set_controller_port_device, "retro_set_controller_port_device");
    LOAD_SYMBOL(module, api.serialize_size, "retro_serialize_size");
    LOAD_SYMBOL(module, api.serialize, "retro_serialize");
    LOAD_SYMBOL(module, api.unserialize, "retro_unserialize");
    LOAD_SYMBOL(module, api.get_memory_data, "retro_get_memory_data");
    LOAD_SYMBOL(module, api.get_memory_size, "retro_get_memory_size");

    if (check(api.api_version() == RETRO_API_VERSION, "libretro API version differs"))
        goto done;
    current.video = video_refresh;
    current.audio_sample = audio_sample;
    current.audio_batch = audio_sample_batch;
    current.input_poll = input_poll;
    current.input_state = input_state;
    api.set_environment(environment);
    api.set_video_refresh(video_refresh);
    api.set_audio_sample(audio_sample);
    api.set_audio_sample_batch(audio_sample_batch);
    api.set_input_poll(input_poll);
    api.set_input_state(input_state);
    api.init();
    initialized = true;

    memset(&system_info, 0, sizeof(system_info));
    api.get_system_info(&system_info);
    if (check(!system_info.need_fullpath, "core requires a content path instead of in-memory data"))
        goto done;
    if (check(api.serialize_size() == 0 && !api.serialize(NULL, 0) &&
              !api.unserialize(NULL, 0), "unsupported snapshot operations were accepted"))
        goto done;
    if (check(!api.get_memory_data(RETRO_MEMORY_SAVE_RAM) &&
              api.get_memory_size(RETRO_MEMORY_SAVE_RAM) == 0 &&
              !api.get_memory_data(RETRO_MEMORY_SYSTEM_RAM) &&
              api.get_memory_size(RETRO_MEMORY_SYSTEM_RAM) == 0,
              "unsupported memory regions were exposed"))
        goto done;
    if (check(!api.load_game(NULL), "no-content loading was accepted") ||
        run_without_content(&api))
        goto done;

    if (check(load_bytes(&api, content, content_size), "valid catch guest was refused") ||
        check(current.pixel_format_set, "core did not negotiate XRGB8888"))
        goto done;
    if (check(!api.get_memory_data(RETRO_MEMORY_SAVE_RAM) &&
              api.get_memory_size(RETRO_MEMORY_SAVE_RAM) == 0,
              "save memory was exposed for direct-load content"))
        goto done;
    memset(&av_info, 0, sizeof(av_info));
    api.get_system_av_info(&av_info);
    if (check(av_info.geometry.base_width == SCREEN_WIDTH &&
              av_info.geometry.base_height == SCREEN_HEIGHT &&
              av_info.geometry.max_width == SCREEN_WIDTH &&
              av_info.geometry.max_height == SCREEN_HEIGHT &&
              av_info.timing.fps == 23.4375 &&
              av_info.timing.sample_rate == (double)AUDIO_RATE,
              "core AV information differs from the selected fixed transport"))
        goto done;
    api.set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    memset(content, 0, content_size);
    free(content);
    content = NULL;

    for (run = 0; run < 42; run++) {
        unsigned buttons = run == 1 ? INPUT_A : run >= 10 && run <= 15 ? INPUT_LEFT : 0;
        if (run_checked(&api, &expected, buttons, true, false))
            goto done;
    }
    api.set_controller_port_device(0, RETRO_DEVICE_NONE);
    if (run_checked(&api, &expected, INPUT_A, false, false))
        goto done;
    api.set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    if (run_checked(&api, &expected, INPUT_A, true, false))
        goto done;

    if (read_content(argv[2], &content, &content_size))
        goto done;
    bad = malloc(content_size);
    if (!bad)
        goto done;
    memcpy(bad, content, content_size);
    if (failed_load(&api, bad, 16, "truncated content was accepted"))
        goto done;
    if (check(load_bytes(&api, content, content_size), "catch guest reload failed"))
        goto done;
    memset(&expected, 0, sizeof(expected));
    if (run_checked(&api, &expected, 0, true, false))
        goto done;

    memcpy(bad, content, content_size);
    bad[4] = 0;
    bad[5] = 2;
    if (failed_load(&api, bad, content_size, "unsupported JGD1 version was accepted"))
        goto done;
    if (check(load_bytes(&api, content, content_size), "catch guest reload failed"))
        goto done;
    memset(&expected, 0, sizeof(expected));
    if (run_checked(&api, &expected, 0, true, false))
        goto done;

    memcpy(bad, content, content_size);
    bad[11] = 1;
    if (failed_load(&api, bad, content_size, "profile-1 content was accepted"))
        goto done;
    if (check(load_bytes(&api, content, content_size), "catch guest reload failed"))
        goto done;
    memset(&expected, 0, sizeof(expected));
    if (run_checked(&api, &expected, 0, true, false))
        goto done;

    {
        const size_t oversized = 65569;
        uint8_t *large = calloc(1, oversized);
        if (!large)
            goto done;
        memcpy(large, content, content_size);
        if (failed_load(&api, large, oversized, "oversized content was accepted")) {
            free(large);
            goto done;
        }
        free(large);
    }

    if (check(load_bytes(&api, content, content_size), "catch guest reload failed"))
        goto done;
    memset(&expected, 0, sizeof(expected));
    {
        if (run_checked(&api, &expected, 0, true, false) ||
            run_checked(&api, &expected, INPUT_A, true, false))
            goto done;
        unsigned videos = current.video_calls;
        unsigned audios = current.audio_calls;
        api.reset();
        if (check(current.video_calls == videos && current.audio_calls == audios,
                  "reset emitted callbacks outside retro_run"))
            goto done;
        memset(&expected, 0, sizeof(expected));
    }
    if (run_checked(&api, &expected, 0, true, false) ||
        run_checked(&api, &expected, INPUT_A, true, false))
        goto done;

    api.unload_game();
    if (check(load_bytes(&api, content, content_size), "reload after unload failed"))
        goto done;
    memset(&expected, 0, sizeof(expected));
    if (run_checked(&api, &expected, 0, true, false) ||
        run_checked(&api, &expected, INPUT_A, true, false))
        goto done;

    {
        uint8_t fault_guest[34];
        make_fault_guest(fault_guest);
        api.unload_game();
        if (check(load_bytes(&api, fault_guest, sizeof(fault_guest)),
                  "well-formed fault guest was refused"))
            goto done;
        expected.run_index = 0;
        if (run_checked(&api, &expected, 0, true, true) ||
            run_checked(&api, &expected, 0, true, true))
            goto done;
    }

    api.unload_game();
    api.deinit();
    initialized = false;
    result = 0;

done:
    free(bad);
    free(content);
    if (module) {
        if (initialized)
            api.deinit();
        dlclose(module);
    }
    return result;
}
