#include "jaggywar/jaggywar.h"
#include "jw_libretro_message.h"
#include "libretro.h"

#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
#include "../cartridge_handoff.h"
#include "../machine_internal.h"
#include "../tom_cry.h"
#include <inttypes.h>
#endif
#include <stdint.h>
#include <string.h>

enum {
    JW_LIBRETRO_WIDTH = 160,
    JW_LIBRETRO_HEIGHT = 120,
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    JW_LIBRETRO_PIXEL_COUNT = JW_CRY_WIDTH * JW_CRY_HEIGHT,
#else
    JW_LIBRETRO_PIXEL_COUNT = JW_LIBRETRO_WIDTH * JW_LIBRETRO_HEIGHT,
#endif
    JW_LIBRETRO_RUN_TICKS = 131072,
    JW_LIBRETRO_TICK_RATE = 3072000,
    JW_LIBRETRO_AUDIO_RATE = 48000,
    JW_LIBRETRO_AUDIO_FRAME_TICKS =
        JW_LIBRETRO_TICK_RATE / JW_LIBRETRO_AUDIO_RATE,
    JW_LIBRETRO_AUDIO_FRAMES =
        JW_LIBRETRO_RUN_TICKS / JW_LIBRETRO_AUDIO_FRAME_TICKS,
    /* A handoff run at the fastest serial clock yields 18432 audio pairs and a
     * few fields. The work-step budget still bounds guest work. */
    JW_LIBRETRO_MAX_ADVANCES = 20000,
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    /* A handoff run lasts about 2129.4 output frames: 2129 or 2130. */
    JW_LIBRETRO_AUDIO_BUFFER_FRAMES = 2130,
#else
    JW_LIBRETRO_AUDIO_BUFFER_FRAMES = JW_LIBRETRO_AUDIO_FRAMES,
#endif
    JW_LIBRETRO_MAX_FIELDS = 8
};

#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
/* A run sends at most its exact length in output frames, rounded up. */
_Static_assert((uint64_t)JW_LIBRETRO_AUDIO_BUFFER_FRAMES * JW_NTSC_SYSTEM_CLOCK_HZ >=
                   (uint64_t)JW_LIBRETRO_RUN_TICKS * JW_SYSTEM_CLOCKS_PER_STEP *
                       JW_LIBRETRO_AUDIO_RATE,
               "the handoff audio buffer is shorter than one run");
#endif

typedef struct jw_libretro_core {
    retro_environment_t environment;
    retro_video_refresh_t video_refresh;
    retro_audio_sample_batch_t audio_sample_batch;
    retro_input_poll_t input_poll;
    retro_input_state_t input_state;
    retro_log_printf_t log;
    jw_machine *machine;
    uint32_t pixels[JW_LIBRETRO_PIXEL_COUNT];
    int16_t audio[JW_LIBRETRO_AUDIO_BUFFER_FRAMES * 2];
    uint64_t run_index;  /* runs of loaded content since load or reset */
    uint32_t run_frames; /* output frames in the current run */
    uint64_t machine_ticks;
    uint64_t audio_frame_cursor;
    uint64_t audio_hold_start;
    uint64_t audio_hold_until;
    int16_t held_left;
    int16_t held_right;
    bool audio_hold_valid;
    bool port0_joypad;
    bool loaded;
    bool runtime_fault;
    bool error_logged;
    bool message_shown;
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    unsigned video_width, video_height;
    uint64_t video_mask;
    bool cartridge_handoff;
    bool video_ready;
    bool video_pending;
    bool first_frame_logged;
    /* The save memory lent to the frontend, in the native export layout. */
    uint8_t save[JW_CARTRIDGE_SAVE_BYTES];
#endif
} jw_libretro_core;

static jw_libretro_core core;

static void clear_output_state(void)
{
    memset(core.pixels, 0, sizeof(core.pixels));
    memset(core.audio, 0, sizeof(core.audio));
    core.audio_frame_cursor = 0;
    core.audio_hold_start = 0;
    core.audio_hold_until = 0;
    core.held_left = 0;
    core.held_right = 0;
    core.audio_hold_valid = false;
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    core.video_ready = false;
    core.video_pending = false;
#endif
}

static void reset_timeline(void)
{
    core.machine_ticks = 0;
    core.run_index = 0;
    clear_output_state();
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    core.video_width = JW_LIBRETRO_WIDTH;
    core.video_height = JW_LIBRETRO_HEIGHT;
    core.video_mask = 0;
    core.first_frame_logged = false;
#endif
}

#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
/* On the handoff path machine time is system clocks. This is the first output
 * frame at or after `clocks`. Splitting off the whole seconds keeps the product
 * in range. */
static uint64_t system_samples_at(uint64_t clocks)
{
    const uint64_t whole = clocks / JW_NTSC_SYSTEM_CLOCK_HZ;
    const uint64_t rest = clocks % JW_NTSC_SYSTEM_CLOCK_HZ;
    return whole * JW_LIBRETRO_AUDIO_RATE +
        (rest * JW_LIBRETRO_AUDIO_RATE + JW_NTSC_SYSTEM_CLOCK_HZ - 1) /
        JW_NTSC_SYSTEM_CLOCK_HZ;
}
#endif

static void destroy_machine(void)
{
    if (core.machine)
        jw_machine_destroy(core.machine);
    core.machine = NULL;
    core.loaded = false;
    core.runtime_fault = false;
    core.message_shown = false;
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    core.cartridge_handoff = false;
#endif
    reset_timeline();
}

static void report_error(const char *message)
{
    if (core.error_logged)
        return;
    core.error_logged = true;
    if (core.log)
        core.log(RETRO_LOG_ERROR, "Jaggywar: %s\n", message);
}

/* One user-visible message per occurrence. The extended call is preferred; a
 * refused extended call falls back to the legacy message. Both results are
 * advisory: a frontend that refuses messages must not fault the core. */
static void notify_user(enum jw_libretro_message_kind kind)
{
    const char *text = jw_libretro_message_text(kind);
    struct retro_message_ext ext;
    struct retro_message legacy;
    bool ext_accepted;

    if (!text || !core.environment ||
        !jw_libretro_message_take(&core.message_shown))
        return;

    memset(&ext, 0, sizeof(ext));
    ext.msg = text;
    ext.duration = 3000u;
    ext.priority = 3u;
    ext.level = RETRO_LOG_ERROR;
    ext.target = RETRO_MESSAGE_TARGET_OSD;
    ext.type = RETRO_MESSAGE_TYPE_NOTIFICATION;
    ext.progress = -1;
    ext_accepted = core.environment(RETRO_ENVIRONMENT_SET_MESSAGE_EXT, &ext);
    if (jw_libretro_message_api(ext_accepted) == JW_LIBRETRO_MESSAGE_API_LEGACY) {
        legacy.msg = text;
        legacy.frames = 180u;
        (void)core.environment(RETRO_ENVIRONMENT_SET_MESSAGE, &legacy);
    }
}

/* Only the two content-admission sites claim a content refusal; internal
 * failures keep the log line alone. */
static void report_content_refusal(const char *message)
{
    report_error(message);
    notify_user(JW_LIBRETRO_MESSAGE_CONTENT_REFUSAL);
}

static void register_input_descriptors(void)
{
    static const struct retro_input_descriptor descriptors[] = {
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT, "Move left" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "Move right" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A, "Start / restart" },
        { 0, 0, 0, 0, NULL }
    };
    if (core.environment)
        (void)core.environment(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS,
                              (void *)descriptors);
}

static void configure_environment(void)
{
    bool support_no_game = false;
    if (!core.environment)
        return;
    (void)core.environment(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME,
                           &support_no_game);
    register_input_descriptors();
}

static void refresh_video(void)
{
    unsigned width = JW_LIBRETRO_WIDTH, height = JW_LIBRETRO_HEIGHT;
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    if (core.cartridge_handoff) {
        width = core.video_width;
        height = core.video_height;
    }
#endif
    if (core.video_refresh)
        core.video_refresh(core.pixels, width, height, width * sizeof(core.pixels[0]));
}

static void send_audio(void)
{
    if (core.audio_sample_batch)
        (void)core.audio_sample_batch(core.audio, core.run_frames);
}

static bool input_pressed(unsigned id)
{
    return core.port0_joypad && core.input_state &&
           core.input_state(0, RETRO_DEVICE_JOYPAD, 0, id) != 0;
}

static bool video_output_is_valid(const jw_video *video)
{
    bool geometry = video->width == JW_LIBRETRO_WIDTH && video->height == JW_LIBRETRO_HEIGHT;
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    geometry = geometry ||
        (core.cartridge_handoff && video->width == JW_CRY_WIDTH && video->height == JW_CRY_HEIGHT);
#endif
    return video->valid && video->pixels &&
           geometry && video->stride_pixels == video->width &&
           video->format == JW_PIXELS_XRGB8888 && !video->interlaced;
}

static void fill_audio_frames(uint64_t start, uint64_t end,
                              int16_t left, int16_t right)
{
    uint64_t run_end = core.audio_frame_cursor + core.run_frames;
    uint64_t first = start > core.audio_frame_cursor
        ? start : core.audio_frame_cursor;
    uint64_t last = end < run_end ? end : run_end;
    uint64_t frame;
    if (first >= last)
        return;
    for (frame = first; frame < last; ++frame) {
        size_t offset = (size_t)(frame - core.audio_frame_cursor) * 2;
        core.audio[offset] = left;
        core.audio[offset + 1] = right;
    }
}

static void commit_audio_until(uint64_t limit)
{
    uint64_t run_end = core.audio_frame_cursor + core.run_frames;
    uint64_t end = limit < run_end ? limit : run_end;
    if (core.audio_hold_valid && core.audio_hold_start < end &&
        core.audio_hold_until > core.audio_frame_cursor) {
        uint64_t start = core.audio_hold_start > core.audio_frame_cursor
            ? core.audio_hold_start : core.audio_frame_cursor;
        uint64_t held_end = core.audio_hold_until < end
            ? core.audio_hold_until : end;
        fill_audio_frames(start, held_end, core.held_left, core.held_right);
    }
}

/* Output frames [*start, *end) covered by a pair delivered at the current
 * machine time, on the nominal time base: whole frames per pair. */
static bool nominal_span(const jw_audio *audio, uint64_t *start, uint64_t *end)
{
    const uint32_t period = audio->frame_periods[0];
    uint64_t duration_frames;
    if (!period || period % JW_LIBRETRO_AUDIO_FRAME_TICKS != 0 ||
        core.machine_ticks > UINT64_MAX - (JW_LIBRETRO_AUDIO_FRAME_TICKS - 1))
        return false;
    *start = (core.machine_ticks + JW_LIBRETRO_AUDIO_FRAME_TICKS - 1) /
             JW_LIBRETRO_AUDIO_FRAME_TICKS;
    duration_frames = period / JW_LIBRETRO_AUDIO_FRAME_TICKS;
    if (duration_frames > UINT64_MAX - *start)
        return false;
    *end = *start + duration_frames;
    return true;
}

#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
/* The same on the handoff path, in system-clock time. A pair holds until the
 * next one replaces it. The extra step covers the one-step difference in pair
 * spacing, so a running stream has no gap and a stopped one ends in silence. */
static bool system_span(const jw_audio *audio, uint64_t *start, uint64_t *end)
{
    const uint64_t hold = (uint64_t)audio->rate_denominator + JW_SYSTEM_CLOCKS_PER_STEP;
    uint64_t clocks;
    if (audio->rate_numerator != JW_NTSC_SYSTEM_CLOCK_HZ || !audio->rate_denominator ||
        core.machine_ticks > UINT64_MAX / JW_SYSTEM_CLOCKS_PER_STEP)
        return false;
    clocks = core.machine_ticks * JW_SYSTEM_CLOCKS_PER_STEP;
    if (clocks > UINT64_MAX - hold)
        return false;
    *start = system_samples_at(clocks);
    *end = system_samples_at(clocks + hold);
    return true;
}
#endif

static bool accept_audio_output(const jw_audio *audio)
{
    uint64_t start_frame;
    uint64_t end_frame;
    bool spanned;
    if (!audio->valid || !audio->samples || !audio->frame_periods ||
        audio->frames != 1 || audio->channels != 2 ||
        audio->format != JW_AUDIO_S16_INTERLEAVED)
        return false;

#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    if (core.cartridge_handoff)
        spanned = system_span(audio, &start_frame, &end_frame);
    else
#endif
        spanned = nominal_span(audio, &start_frame, &end_frame);
    if (!spanned || start_frame < core.audio_frame_cursor ||
        start_frame > core.audio_frame_cursor + core.run_frames)
        return false;

    commit_audio_until(start_frame);

    core.held_left = audio->samples[0];
    core.held_right = audio->samples[1];
    core.audio_hold_start = start_frame;
    core.audio_hold_until = end_frame;
    core.audio_hold_valid = true;
    return true;
}

static void fail_run(const char *message)
{
    core.runtime_fault = true;
    notify_user(JW_LIBRETRO_MESSAGE_GUEST_FAULT);
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    if (core.cartridge_handoff && core.video_ready)
        memset(core.audio, 0, sizeof(core.audio));
    else
#endif
        clear_output_state();
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    if (core.cartridge_handoff && core.log && !core.error_logged) {
        jw_state state;
        if (jw_machine_inspect(core.machine, &state) == JW_OK &&
            state.fault != JW_FAULT_NONE) {
            core.error_logged = true;
            core.log(RETRO_LOG_ERROR,
                "Jaggywar: checkpoint=guest-fault fault=%u processor=%u pc=%08" PRIx32
                " address=%08" PRIx32 " opcode_valid=%" PRIu32 " opcode=%04" PRIx32
                " retired=%" PRIu64 " olp=%08" PRIx32 " video_mode=%04" PRIx32 "\n",
                (unsigned)state.fault, (unsigned)state.fault_processor,
                state.fault_pc, state.fault_address,
                state.fault_opcode_valid, state.fault_opcode,
                state.retired_instructions, state.video_olp, state.video_mode);
            return;
        }
    }
#endif
    report_error(message);
}

static bool process_run(void)
{
    jw_input input = {{ 0, 0 }};
    uint64_t run_start = core.machine_ticks;
    uint64_t target;
    uint64_t end_frame;
    unsigned advances = 0;
    unsigned fields = 0;
    bool left;
    bool right;
    bool action;

    if (run_start > UINT64_MAX - JW_LIBRETRO_RUN_TICKS)
        return false;
    target = run_start + JW_LIBRETRO_RUN_TICKS;
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    if (core.cartridge_handoff) {
        if (target > UINT64_MAX / JW_SYSTEM_CLOCKS_PER_STEP)
            return false;
        core.audio_frame_cursor = system_samples_at(run_start * JW_SYSTEM_CLOCKS_PER_STEP);
        end_frame = system_samples_at(target * JW_SYSTEM_CLOCKS_PER_STEP);
    } else
#endif
    {
        if (run_start % JW_LIBRETRO_AUDIO_FRAME_TICKS != 0)
            return false;
        core.audio_frame_cursor = run_start / JW_LIBRETRO_AUDIO_FRAME_TICKS;
        end_frame = target / JW_LIBRETRO_AUDIO_FRAME_TICKS;
    }
    left = input_pressed(RETRO_DEVICE_ID_JOYPAD_LEFT);
    right = input_pressed(RETRO_DEVICE_ID_JOYPAD_RIGHT);
    action = input_pressed(RETRO_DEVICE_ID_JOYPAD_A);
    if (left)
        input.pads[0] |= JW_PAD_LEFT;
    if (right)
        input.pads[0] |= JW_PAD_RIGHT;
    if (action)
        input.pads[0] |= JW_PAD_A;

    memset(core.audio, 0, sizeof(core.audio));

    while (core.machine_ticks < target && advances < JW_LIBRETRO_MAX_ADVANCES) {
        jw_advance_result result;
        uint64_t remaining = target - core.machine_ticks;
        uint32_t budget = remaining < JW_MAX_WORK_STEPS
            ? (uint32_t)remaining : JW_MAX_WORK_STEPS;
        jw_status status = jw_machine_advance(core.machine, budget, &input,
                                               &result);
        ++advances;
        if (status != JW_OK || result.status != JW_OK || !result.actual_steps ||
            result.actual_steps > budget ||
            result.actual_steps > UINT64_MAX - core.machine_ticks ||
            result.video.valid > 1 || result.audio.valid > 1 ||
            ((result.audio.frames != 0) != (result.audio.valid != 0)))
            return false;

        core.machine_ticks += result.actual_steps;
        if (result.video.valid) {
            if (!video_output_is_valid(&result.video) ||
                ++fields > JW_LIBRETRO_MAX_FIELDS)
                return false;
            memcpy(core.pixels, result.video.pixels,
                   (size_t)result.video.width * result.video.height * sizeof(core.pixels[0]));
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
            if (core.cartridge_handoff &&
                (core.video_width != result.video.width || core.video_height != result.video.height)) {
                struct retro_game_geometry geometry = {
                    result.video.width, result.video.height, JW_CRY_WIDTH, JW_CRY_HEIGHT, 4.0f / 3.0f
                };
                core.video_width = result.video.width;
                core.video_height = result.video.height;
                if (core.environment)
                    (void)core.environment(RETRO_ENVIRONMENT_SET_GEOMETRY, &geometry);
            }
            core.video_ready = true;
            core.video_pending = true;
#endif
        }
        if (result.audio.valid && !accept_audio_output(&result.audio))
            return false;

        if (result.stop_reason == JW_STOP_OUTPUT) {
            if (!result.video.valid && !result.audio.valid)
                return false;
        } else if (result.stop_reason == JW_STOP_BUDGET) {
            if (result.actual_steps != budget || result.video.valid ||
                result.audio.valid)
                return false;
        } else {
            return false;
        }
    }

    if (core.machine_ticks != target)
        return false;
    commit_audio_until(end_frame);
    core.audio_frame_cursor += core.run_frames;
    return true;
}

RETRO_API void retro_set_environment(retro_environment_t callback)
{
    core.environment = callback;
    configure_environment();
}

RETRO_API void retro_set_video_refresh(retro_video_refresh_t callback)
{
    core.video_refresh = callback;
}

RETRO_API void retro_set_audio_sample(retro_audio_sample_t callback)
{
    (void)callback;
}

RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t callback)
{
    core.audio_sample_batch = callback;
}

RETRO_API void retro_set_input_poll(retro_input_poll_t callback)
{
    core.input_poll = callback;
}

RETRO_API void retro_set_input_state(retro_input_state_t callback)
{
    core.input_state = callback;
}

RETRO_API void retro_init(void)
{
    struct retro_log_callback log_callback;
    destroy_machine();
    core.error_logged = false;
    core.port0_joypad = true;
    core.log = NULL;
    if (core.environment) {
        memset(&log_callback, 0, sizeof(log_callback));
        if (core.environment(RETRO_ENVIRONMENT_GET_LOG_INTERFACE,
                             &log_callback))
            core.log = log_callback.log;
    }
}

RETRO_API void retro_deinit(void)
{
    destroy_machine();
    memset(&core, 0, sizeof(core));
}

RETRO_API unsigned retro_api_version(void)
{
    return RETRO_API_VERSION;
}

RETRO_API void retro_get_system_info(struct retro_system_info *info)
{
    if (!info)
        return;
    info->library_name = "Jaggywar";
    info->library_version = JW_LIBRETRO_VERSION;
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    info->valid_extensions = "jgd|jwh";
#else
    info->valid_extensions = "jgd";
#endif
    info->need_fullpath = false;
    info->block_extract = false;
}

RETRO_API void retro_get_system_av_info(struct retro_system_av_info *info)
{
    if (!info)
        return;
    info->geometry.base_width = JW_LIBRETRO_WIDTH;
    info->geometry.base_height = JW_LIBRETRO_HEIGHT;
    info->geometry.max_width = JW_LIBRETRO_WIDTH;
    info->geometry.max_height = JW_LIBRETRO_HEIGHT;
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    if (core.cartridge_handoff) {
        info->geometry.base_width = core.video_width;
        info->geometry.base_height = core.video_height;
        info->geometry.max_width = JW_CRY_WIDTH;
        info->geometry.max_height = JW_CRY_HEIGHT;
    }
#endif
    info->geometry.aspect_ratio = 4.0f / 3.0f;
    info->timing.fps = (double)JW_LIBRETRO_TICK_RATE / JW_LIBRETRO_RUN_TICKS;
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    if (core.cartridge_handoff)
        info->timing.fps = (double)JW_NTSC_SYSTEM_CLOCK_HZ /
            ((double)JW_SYSTEM_CLOCKS_PER_STEP * JW_LIBRETRO_RUN_TICKS);
#endif
    info->timing.sample_rate = JW_LIBRETRO_AUDIO_RATE;
}

RETRO_API void retro_set_controller_port_device(unsigned port, unsigned device)
{
    if (port == 0)
        core.port0_joypad = device == RETRO_DEVICE_JOYPAD;
}

RETRO_API void retro_reset(void)
{
    if (!core.loaded || !core.machine)
        return;
    if (jw_machine_reset(core.machine) != JW_OK) {
        core.runtime_fault = true;
        clear_output_state();
        report_error("machine reset failed");
        return;
    }
    core.runtime_fault = false;
    core.error_logged = false;
    core.message_shown = false;
    reset_timeline();
}

#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
static void log_video_checkpoint(void)
{
    if (!core.cartridge_handoff || !core.video_ready || !core.video_pending ||
        !core.video_refresh || !core.log)
        return;
    core.video_pending = false;
    if (!core.first_frame_logged) {
        core.first_frame_logged = true;
        core.log(RETRO_LOG_INFO, "Jaggywar: checkpoint=first-video-frame\n");
    }
    /* FNV-1a over row-major nonblack pixels lets the launcher recognize a
     * verified silhouette independently of the current fade intensity. */
    uint64_t mask = UINT64_C(14695981039346656037);
    unsigned nonblack = 0;
    for (size_t i = 0; i < (size_t)core.video_width * core.video_height; ++i) {
        const unsigned present = !!(core.pixels[i] & UINT32_C(0xffffff));
        mask = (mask ^ present) * UINT64_C(1099511628211);
        nonblack += present;
    }
    if (nonblack && mask != core.video_mask) {
        core.video_mask = mask;
        core.log(RETRO_LOG_INFO,
                 "Jaggywar: checkpoint=video-mask width=%u height=%u nonblack=%u mask=%016" PRIx64 "\n",
                 core.video_width, core.video_height, nonblack, mask);
    }
}
#endif

/* Run one frame. The frontend may rewrite the save memory between frames, so a
 * handoff takes it before the run. */
static bool run_machine(void)
{
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    if (core.cartridge_handoff) {
        size_t written;
        bool ran;
        /* A refused import leaves the cells stale: keep the frontend's bytes. */
        if (jw_machine_media_import(core.machine, JW_MEDIA_CARTRIDGE_SAVE,
                core.save, sizeof(core.save)) != JW_OK)
            return false;
        ran = process_run();
        /* Also after a failed run, which keeps what the guest wrote first. */
        return jw_machine_media_export(core.machine, JW_MEDIA_CARTRIDGE_SAVE,
                   core.save, sizeof(core.save), &written) == JW_OK && ran;
    }
#endif
    return process_run();
}

RETRO_API void retro_run(void)
{
    if (!core.loaded)
        return;
    /* Counted from the run index, so a run after a fault sends as many frames. */
    core.run_frames = JW_LIBRETRO_AUDIO_FRAMES;
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    if (core.cartridge_handoff) {
        const uint64_t clocks = (uint64_t)JW_LIBRETRO_RUN_TICKS * JW_SYSTEM_CLOCKS_PER_STEP;
        core.run_frames = (uint32_t)(system_samples_at((core.run_index + 1) * clocks) -
                                     system_samples_at(core.run_index * clocks));
    }
#endif
    ++core.run_index;
    if (core.input_poll)
        core.input_poll();
    if (!core.runtime_fault && !run_machine())
        fail_run("guest stopped, faulted, or exceeded an output bound");
    refresh_video();
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    log_video_checkpoint();
#endif
    send_audio();
}

RETRO_API size_t retro_serialize_size(void)
{
    return 0;
}

RETRO_API bool retro_serialize(void *data, size_t size)
{
    (void)data;
    (void)size;
    return false;
}

RETRO_API bool retro_unserialize(const void *data, size_t size)
{
    (void)data;
    (void)size;
    return false;
}

RETRO_API void retro_cheat_reset(void)
{
}

RETRO_API void retro_cheat_set(unsigned index, bool enabled, const char *code)
{
    (void)index;
    (void)enabled;
    (void)code;
}

RETRO_API bool retro_load_game(const struct retro_game_info *game)
{
    jw_config config = { JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD };
    enum retro_pixel_format pixel_format = RETRO_PIXEL_FORMAT_XRGB8888;
    jw_status status;
    jw_profile profile;
    size_t max_content_bytes = JW_MAX_CONTENT_BYTES;
    /* Default the content cap to the selected profile's queried bound; the
     * JWH1/JWH2 override below still wins for handoff images. Raw profile-6
     * routing is deferred, so only the selected-profile cap changes here. */
    if (jw_profile_query(config.profile_id, &profile) == JW_OK)
        max_content_bytes = profile.max_content_bytes;
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    bool timed_handoff = game && game->data && game->size >= 4 &&
                         memcmp(game->data, "JWH2", 4) == 0;
    bool cartridge_handoff = timed_handoff || (game && game->data && game->size >= 4 &&
                             memcmp(game->data, "JWH1", 4) == 0);
    if (cartridge_handoff) {
        config.profile_id = JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM;
        max_content_bytes = timed_handoff ? JW_HANDOFF_TIMED_CONTENT_BYTES : JW_HANDOFF_CONTENT_BYTES;
    }
#endif
    destroy_machine();
    core.error_logged = false;
    core.message_shown = false;
    if (!core.environment ||
        !core.environment(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &pixel_format)) {
        report_error("frontend did not accept XRGB8888 video");
        return false;
    }
    if (!game || !game->data || !game->size || game->size > max_content_bytes) {
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
        if (cartridge_handoff) {
            report_error("content exceeds the diagnostic handoff size bound");
            return false;
        }
#endif
        report_content_refusal("content must be a bounded in-memory JGD1 image");
        return false;
    }
    status = jw_machine_create(&config, &core.machine);
    if (status != JW_OK) {
        report_error("could not create the development-profile machine");
        destroy_machine();
        return false;
    }
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    if (cartridge_handoff)
        status = jw_machine_load_cartridge_handoff(core.machine, game->data, game->size);
    else
#endif
        status = jw_machine_load(core.machine, game->data, game->size);
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    if (status == JW_OK && cartridge_handoff) {
        size_t written;
        status = jw_machine_media_export(core.machine, JW_MEDIA_CARTRIDGE_SAVE,
                                         core.save, sizeof(core.save), &written);
    }
#endif
    if (status != JW_OK) {
        /* An allocation or argument failure is not a content refusal; only a
         * load refusal is. Both keep the log line. */
        if (status == JW_OUT_OF_MEMORY || status == JW_INVALID_ARGUMENT)
            report_error(jw_status_string(status));
        else
            report_content_refusal(jw_status_string(status));
        destroy_machine();
        return false;
    }
    core.loaded = true;
    core.runtime_fault = false;
    reset_timeline();
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    core.cartridge_handoff = cartridge_handoff;
    if (cartridge_handoff && core.log)
        core.log(RETRO_LOG_INFO, "Jaggywar: core=Jaggywar version=%s "
                 "boot_mode=diagnostic-direct-handoff checkpoint=loaded\n",
                 JW_LIBRETRO_VERSION);
#endif
    return true;
}

RETRO_API bool retro_load_game_special(unsigned game_type,
                                       const struct retro_game_info *info,
                                       size_t num_info)
{
    (void)game_type;
    (void)info;
    (void)num_info;
    return false;
}

RETRO_API void retro_unload_game(void)
{
    destroy_machine();
    core.error_logged = false;
}

RETRO_API unsigned retro_get_region(void)
{
    return RETRO_REGION_NTSC;
}

RETRO_API void *retro_get_memory_data(unsigned id)
{
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
    if (id == RETRO_MEMORY_SAVE_RAM && core.loaded && core.cartridge_handoff)
        return core.save;
#else
    (void)id;
#endif
    return NULL;
}

RETRO_API size_t retro_get_memory_size(unsigned id)
{
    return retro_get_memory_data(id) ? JW_CARTRIDGE_SAVE_BYTES : 0;
}
