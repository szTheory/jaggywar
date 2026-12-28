#ifndef JAGGYWAR_JAGGYWAR_H
#define JAGGYWAR_JAGGYWAR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define JW_API_VERSION UINT32_C(3)
#define JW_PROFILE_DIAGNOSTIC_NTSC UINT32_C(1)
#define JW_PROFILE_DEVELOPMENT_DIRECT_LOAD UINT32_C(2)
#define JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_320X240 UINT32_C(3)
/* Profile 4 is profile 2's 160x120 development profile with guest-visible 68000
 * exceptions, user mode and stack banking; see the native contract. */
#define JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS UINT32_C(4)
/* Profile 5 is profile 4's 160x120 development profile plus a synthetic TOM time
 * base and the group-0 vector-3 address-error frame for an odd width>1 RAM data
 * access; see the native contract. */
#define JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM UINT32_C(5)
/* Profile 6 is the policy boot: a raw big-endian cartridge image mapped
 * read-only at $800000, with the entry at file offset $2000, SSP $1FFFFC and
 * SR $2700. It admits no JGD1/JWH1/JWH2/ELF/ZIP envelope, has no handoff, and
 * carries the synthetic PIT; see the native contract. */
#define JW_PROFILE_RAW_CARTRIDGE UINT32_C(6)
#define JW_ARENA_BYTES UINT32_C(2097152)
#define JW_MAX_PAYLOAD_BYTES UINT32_C(65536)
#define JW_MAX_CONTENT_BYTES UINT32_C(65568)
#define JW_MAX_WORK_STEPS UINT32_C(1000000)
#define JW_MAX_AUDIO_FRAMES UINT32_C(15626)
#define JW_PAD_MASK UINT32_C(0x001fffff)
/* NTSC Jaguar system clock in Hz, from a secondary source (the public Virtual
 * Jaguar emulator header; 3,579,545 x 52/7 = 26,590,905.71, which rounds to it),
 * not a measurement. PAL is not modeled. */
#define JW_NTSC_SYSTEM_CLOCK_HZ UINT32_C(26590906)
/* Exact size of a JW_MEDIA_CARTRIDGE_SAVE image. */
#define JW_CARTRIDGE_SAVE_BYTES UINT32_C(128)

typedef enum jw_button {
    JW_PAD_UP = 1u << 0, JW_PAD_DOWN = 1u << 1,
    JW_PAD_LEFT = 1u << 2, JW_PAD_RIGHT = 1u << 3,
    JW_PAD_A = 1u << 4, JW_PAD_B = 1u << 5, JW_PAD_C = 1u << 6,
    JW_PAD_OPTION = 1u << 7, JW_PAD_PAUSE = 1u << 8,
    JW_PAD_0 = 1u << 9, JW_PAD_1 = 1u << 10, JW_PAD_2 = 1u << 11,
    JW_PAD_3 = 1u << 12, JW_PAD_4 = 1u << 13, JW_PAD_5 = 1u << 14,
    JW_PAD_6 = 1u << 15, JW_PAD_7 = 1u << 16, JW_PAD_8 = 1u << 17,
    JW_PAD_9 = 1u << 18, JW_PAD_STAR = 1u << 19, JW_PAD_HASH = 1u << 20
} jw_button;

typedef enum jw_status {
    JW_OK = 0,
    JW_INVALID_ARGUMENT,
    JW_UNSUPPORTED,
    JW_MALFORMED_CONTENT,
    JW_LIMIT_EXCEEDED,
    JW_OUT_OF_MEMORY,
    JW_NOT_READY,
    JW_EXECUTION_UNAVAILABLE,
    JW_UNSUPPORTED_FORMAT,
    JW_UNSUPPORTED_PROFILE,
    JW_GUEST_FAULT
} jw_status;

typedef enum jw_content_state { JW_EMPTY = 0, JW_LOADED = 1 } jw_content_state;
typedef struct jw_machine jw_machine;

typedef struct jw_config {
    uint32_t api_version;
    uint32_t profile_id;
} jw_config;

typedef struct jw_profile {
    uint32_t profile_id;
    const char *name;
    uint32_t arena_bytes;
    uint32_t max_payload_bytes;
    uint32_t max_content_bytes;
    uint32_t max_work_steps;
    size_t allocation_bytes;
    uint32_t admission_available;
    uint32_t execution_available;
    uint32_t input_available;
    uint32_t video_available;
    uint32_t audio_available;
    uint32_t media_available;
    uint32_t snapshots_available;
    uint32_t logical_input_ports;
    uint32_t logical_input_mask;
    uint32_t max_video_width;
    uint32_t max_video_height;
} jw_profile;

/* JW_FAULT_EXCEPTION_DELIVERY (profiles 4, 5 and 6): the exception or interrupt frame
 * could not be pushed (odd stack pointer; below 6 for a six-byte frame or below 14
 * for the profile-5 group-0 frame; or a non-RAM stack pointer) or the handler
 * could not be fetched (odd or non-RAM address; profile 6 can also fetch a
 * handler from its cartridge image). fault_address holds the stack
 * pointer or handler address; nothing but the fault record changes. */
typedef enum jw_fault {
    JW_FAULT_NONE = 0, JW_FAULT_UNSUPPORTED_OPCODE, JW_FAULT_ADDRESS, JW_FAULT_STATUS, JW_FAULT_DEVICE,
    JW_FAULT_DIVIDE_BY_ZERO, JW_FAULT_EXCEPTION_DELIVERY
} jw_fault;

/* Values of jw_state.fault_processor. */
#define JW_PROCESSOR_68000 UINT32_C(0)
#define JW_PROCESSOR_DSP UINT32_C(1)
#define JW_PROCESSOR_GPU UINT32_C(2)

typedef struct jw_tom_state {
    uint32_t pit0, pit1, pending, enabled, priority_restored;
    uint32_t object_pending, object_enabled;
    uint64_t period, countdown;
} jw_tom_state;

typedef struct jw_state {
    jw_content_state content;
    uint32_t load_address;
    uint32_t payload_bytes;
    uint32_t entry_address;
    uint32_t initial_stack;
    uint32_t pc;
    uint32_t sp;
    uint64_t total_steps;
    uint32_t d[8];
    /* A0-A6 only. A7 has one representation: sp is the active A7. On profiles
     * 1 to 3 it is always the supervisor stack pointer. On profiles 4, 5 and 6 it is the
     * supervisor pointer while SR.S is set and the user pointer while S is
     * clear, and inactive_sp holds the other pointer. inactive_sp is zero on
     * profiles 1 to 3 and after create, load and reset. */
    uint32_t a[7];
    uint32_t sr, stopped, pads[2];
    uint64_t retired_instructions, interrupt_entries, idle_ticks, virtual_ticks;
    jw_tom_state tom;
    uint32_t video_olp, video_mode, video_phase;
    uint64_t video_fields;
    /* audio_phase counts system clocks on profile 5 and work steps on
     * profiles 1 to 4 and 6. */
    uint32_t audio_mode, audio_divider, audio_phase;
    uint64_t audio_pairs;
    jw_fault fault;
    uint32_t fault_pc, fault_address, fault_opcode, fault_opcode_valid;
    uint32_t inactive_sp;
    /* Which processor the fault record describes: fault_pc, fault_address and
     * fault_opcode refer to that processor. Meaningful only when fault is not
     * JW_FAULT_NONE. */
    uint32_t fault_processor;
} jw_state;

typedef struct jw_input { uint32_t pads[2]; } jw_input;
typedef enum jw_pixel_format { JW_PIXELS_NONE = 0, JW_PIXELS_XRGB8888 } jw_pixel_format;
typedef enum jw_audio_format { JW_AUDIO_NONE = 0, JW_AUDIO_S16_INTERLEAVED } jw_audio_format;
typedef enum jw_stop_reason {
    JW_STOP_NONE = 0, JW_STOP_NO_WORK, JW_STOP_NOT_READY,
    JW_STOP_EXECUTION_UNAVAILABLE, JW_STOP_ERROR,
    JW_STOP_BUDGET, JW_STOP_WAITING, JW_STOP_GUEST_FAULT, JW_STOP_OUTPUT
} jw_stop_reason;
typedef struct jw_video {
    const uint32_t *pixels; /* Native C integers, 0x00RRGGBB, not a byte encoding. */
    size_t stride_pixels;
    uint32_t width, height, valid, interlaced;
    uint64_t field_index;
    jw_pixel_format format;
} jw_video;
typedef struct jw_audio {
    const int16_t *samples;
    size_t frames;
    uint32_t sample_rate, channels, valid;
    jw_audio_format format;
    /* The exact pair rate is rate_numerator / rate_denominator in Hz. SCLK is
     * the guest's serial clock divider.
     * - Profiles 1 to 4 and 6 keep the nominal software rate 48000 / (SCLK+1), which
     *   is not a physical Jaguar rate.
     * - On profile 5 rate_numerator is JW_NTSC_SYSTEM_CLOCK_HZ and
     *   rate_denominator is 64(SCLK+1), the system clocks per pair, not reduced.
     * sample_rate is 0 unless the fraction is a whole number, which never
     * happens on profile 5 with this clock. ticks_per_frame is the work steps
     * per pair when that is a whole number (on profile 5, when 64(SCLK+1) is a
     * multiple of 9), else 0. frame_periods[i] is the work steps since the
     * previous pair, or since the register write that restarted the serial
     * clock; on profile 5 the values differ by at most one step and sum exactly
     * over time. cadence_varies marks a register-driven rate change within one
     * result, never this one-step spacing difference; it clears the scalar
     * rate and period fields. */
    uint32_t rate_numerator, rate_denominator, ticks_per_frame, cadence_varies;
    const uint32_t *frame_periods;
} jw_audio;
/* A DSP fault stops the call with JW_GUEST_FAULT. The work step it occurs in
 * counts but devices do not tick in it, earlier DSP instructions keep their
 * effects and the faulting instruction changes nothing. */
typedef struct jw_advance_result {
    jw_status status;
    jw_stop_reason stop_reason;
    uint32_t actual_steps;
    uint32_t retired_instructions, interrupt_entries, idle_ticks, virtual_ticks;
    jw_video video;
    jw_audio audio;
} jw_advance_result;
typedef enum jw_media_kind { JW_MEDIA_CARTRIDGE = 1, JW_MEDIA_CARTRIDGE_SAVE = 2 } jw_media_kind;

/* Experimental source API, no stable ABI. Owner serializes all instance calls.
 * All pointers must denote live correctly sized objects. Writable output objects
 * must not overlap inputs or machine storage. Never use a destroyed instance.
 * Config is borrowed only for create; successful instances are caller-owned.
 * Query/refusal outputs are cleared. Valid execution may return completed
 * partial work/output with a guest fault. Query name is static library storage. */
jw_status jw_profile_query(uint32_t profile_id, jw_profile *out);
jw_status jw_machine_create(const jw_config *config, jw_machine **out);
void jw_machine_destroy(jw_machine *machine);
jw_status jw_machine_reset(jw_machine *machine);
jw_status jw_machine_load(jw_machine *machine, const uint8_t *bytes, size_t size);
jw_status jw_machine_inspect(const jw_machine *machine, jw_state *out);
/* RAM-only bounded copy, at most 256 bytes. NULL destination requires count=0.
 * Refusal clears copied and leaves destination/state unchanged. Address may
 * equal arena size only for an empty extent. Outputs must be disjoint. */
jw_status jw_machine_read_ram(const jw_machine *machine, uint32_t address, uint8_t *bytes, size_t count, size_t *copied);
/* Raw buffers are read-only and per instance. Valid denotes new complete output
 * in this call, including possible earlier output before a later guest fault.
 * Borrow until next committed step (including partial fault), reset, accepted
 * load or destruction. Zero/refused calls leave stored buffers unchanged. */
jw_status jw_machine_advance(jw_machine *machine, uint32_t steps, const jw_input *input, jw_advance_result *out);
/* Persistent media, distinct from versioned whole-machine snapshots.
 * JW_MEDIA_CARTRIDGE_SAVE is the 128-byte cartridge EEPROM of a
 * JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM machine: 64 words, high byte first,
 * with no header and no content identity. Export and import need loaded content
 * (JW_NOT_READY otherwise) and each accepted load erases the words. The
 * cartridge-content kind JW_MEDIA_CARTRIDGE stays unsupported, as do
 * snapshots. Import spans borrowed for call only. Export storage caller-owned;
 * *written=0 on refusal and destination unchanged. NULL span requires zero
 * size/capacity. */
jw_status jw_machine_media_import(jw_machine *machine, jw_media_kind kind, const uint8_t *bytes, size_t size);
jw_status jw_machine_media_export(const jw_machine *machine, jw_media_kind kind, uint8_t *bytes, size_t capacity, size_t *written);
jw_status jw_machine_snapshot_import(jw_machine *machine, const uint8_t *bytes, size_t size);
jw_status jw_machine_snapshot_export(const jw_machine *machine, uint8_t *bytes, size_t capacity, size_t *written);
const char *jw_status_string(jw_status status);

#ifdef __cplusplus
}
#endif
#endif
