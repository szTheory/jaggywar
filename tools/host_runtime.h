#ifndef JW_HOST_RUNTIME_H
#define JW_HOST_RUNTIME_H
#include "jaggywar/jaggywar.h"
#include <SDL3/SDL.h>
enum { JW_HOST_WIDTH=160, JW_HOST_HEIGHT=120, JW_HOST_FRAME_BYTES=160*120*4,
       JW_HOST_QUEUE_TARGET=2048, JW_HOST_QUEUE_MAX=4096, JW_HOST_BACKPRESSURE=2 };
typedef struct jw_host_input {
    bool held[SDL_SCANCODE_COUNT], suppressed[SDL_SCANCODE_COUNT];
    bool paused, focus_paused, minimized, quit, reset, release_pending, boundary_open;
    uint32_t desired_mask, installed_mask;
} jw_host_input;
typedef struct jw_host_timeline {
    uint64_t cursor, start, end, last_tick;
    int16_t pair[2];
    bool pending, offered;
} jw_host_timeline;
typedef struct jw_host_audio_commit {
    uint64_t cursor;
    bool consume;
} jw_host_audio_commit_state;
typedef struct jw_host_clock { uint64_t epoch_ns, epoch_tick; bool initialized; } jw_host_clock;
typedef struct jw_host_report {
    uint64_t calls, ticks, fields, pairs, presents, uploads, readbacks, audio_frames;
    uint64_t nonzero_frames, calls_after_quit, cleanup_mask, elapsed_ns;
    uint64_t pauses, focus_pauses, stalls, resets, waits, no_output_calls, zero_progress_calls;
    uint64_t max_lead_ticks, max_pending_lead_ticks, max_pump_gap_ns;
    uint64_t frame_intervals_ns[16], field_work_ticks[16];
    uint32_t interval_count, max_budget;
    uint32_t queue_high_bytes;
    SDL_AudioSpec device_spec;
    int device_frames;
    bool shown, cocoa, dummy_audio;
} jw_host_report;
typedef struct jw_host_error {
    char stage[80];
    const char *detail,*recovery;
    bool owns_detail,owns_recovery;
} jw_host_error;
void jw_host_error_dispose(jw_host_error *);
typedef struct jw_host_view {
    const jw_host_input *input;
    const jw_host_timeline *timeline;
    const jw_host_report *report;
    SDL_AudioStream *stream;
    SDL_Window *window;
    uint64_t now_ns;
} jw_host_view;
typedef struct jw_host_hooks {
    void (*iteration)(void *, const jw_host_view *);
    uint64_t (*now_ns)(void *);
    int (*queued)(void *, SDL_AudioStream *);
    bool (*fail)(void *, const char *);
    const char *failure_detail;
    void (*cleanup)(void *, const char *);
    void (*advance)(void *, uint32_t, const jw_input *, const jw_host_view *);
    void (*output)(void *, jw_advance_result *);
    void (*wait)(void *, int);
    bool (*drawable)(void *, int *, int *);
} jw_host_hooks;
typedef struct jw_host_probe {
    void *data;
    int (*boundary)(void *, uint64_t);
    int (*frame)(void *, const uint8_t *, uint64_t);
    int (*before_present)(void *, SDL_Renderer *, bool);
    int (*finish)(void *, const jw_host_report *);
    void (*machine_call)(void *);
    void (*accepted_quit)(void *);
    const jw_host_hooks *hooks;
} jw_host_probe;
typedef struct jw_host_options { const char *guest_path; const jw_host_probe *probe; } jw_host_options;
void jw_host_reduce(jw_host_input *, const SDL_Event *);
void jw_host_latch(jw_host_input *);
const char *jw_host_title(const jw_host_input *);
int jw_host_rgba(const jw_video *, const jw_profile *, uint8_t *, size_t);
int jw_host_audio_offer(jw_host_timeline *, const jw_audio *, uint64_t);
int jw_host_audio_prepare(const jw_host_timeline *, uint64_t, size_t, int16_t *, size_t, size_t *, jw_host_audio_commit_state *);
void jw_host_audio_commit(jw_host_timeline *, const jw_host_audio_commit_state *);
int jw_host_audio_put(SDL_AudioStream *, jw_host_timeline *, const int16_t *, size_t, const jw_host_audio_commit_state *);
int jw_host_budget(jw_host_clock *, uint64_t, uint64_t, uint64_t, uint32_t *);
int jw_host_draw(SDL_Renderer *, SDL_Texture *, bool);
int jw_host_run(const jw_host_options *, jw_host_report *, jw_host_error *);
#ifdef JW_HOST_TEST_HOOKS
int jw_host_verify_window(const char *);
#endif
#endif
