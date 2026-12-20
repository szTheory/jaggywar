#include "cartridge_handoff.h"
#include "dsp_tone.h"
#include "libretro.h"

#include <dlfcn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct {
    unsigned callbacks, loads, frames, faults;
    uint32_t border, interior;
    bool cry_geometry;
    bool valid_geometry;
    char loaded[256], fault[256];
} observed;

#define AUDIO_CAPTURE_FRAMES 20000

static struct {
    unsigned batches;
    size_t last, frames;
    bool capturing, overflow;
    int16_t samples[2 * AUDIO_CAPTURE_FRAMES];
} audio;

/* The locked guest-fault message, compared byte for byte. U+2014 EM DASH is
 * e2 80 94. */
static const char fault_text[] =
    "Jaggywar: guest fault \xe2\x80\x94 the emulated machine stopped";

typedef struct message_record {
    unsigned ext_calls;
    unsigned legacy_calls;
    bool ext_supported;
    char ext_text[128];
    unsigned ext_duration;
    unsigned ext_priority;
    enum retro_log_level ext_level;
    enum retro_message_target ext_target;
    enum retro_message_type ext_type;
    int ext_progress;
    char legacy_text[128];
    unsigned legacy_frames;
} message_record;

static message_record messages;

static void message_reset(void)
{
    memset(&messages, 0, sizeof(messages));
    messages.ext_supported = true;
}

static size_t audio_batch(const int16_t *data, size_t frames)
{
    ++audio.batches;
    audio.last = frames;
    if (audio.capturing) {
        if (frames > AUDIO_CAPTURE_FRAMES - audio.frames) {
            audio.overflow = true;
        } else {
            memcpy(audio.samples + 2 * audio.frames, data, 2 * frames * sizeof(*data));
            audio.frames += frames;
        }
    }
    return frames;
}

static void log_message(enum retro_log_level level, const char *format, ...)
{
    char message[256];
    va_list args;
    (void)level;
    va_start(args, format);
    vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    if (strstr(message, "checkpoint=loaded")) {
        ++observed.loads;
        strcpy(observed.loaded, message);
    }
    if (strstr(message, "checkpoint=first-video-frame"))
        ++observed.frames;
    if (strstr(message, "checkpoint=guest-fault")) {
        ++observed.faults;
        strcpy(observed.fault, message);
    }
}

static bool environment(unsigned command, void *data)
{
    if (command == RETRO_ENVIRONMENT_GET_LOG_INTERFACE) {
        ((struct retro_log_callback *)data)->log = log_message;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_MESSAGE_EXT) {
        const struct retro_message_ext *ext = data;
        ++messages.ext_calls;
        snprintf(messages.ext_text, sizeof(messages.ext_text), "%s", ext->msg);
        messages.ext_duration = ext->duration;
        messages.ext_priority = ext->priority;
        messages.ext_level = ext->level;
        messages.ext_target = ext->target;
        messages.ext_type = ext->type;
        messages.ext_progress = ext->progress;
        return messages.ext_supported;
    }
    if (command == RETRO_ENVIRONMENT_SET_MESSAGE) {
        const struct retro_message *legacy = data;
        ++messages.legacy_calls;
        snprintf(messages.legacy_text, sizeof(messages.legacy_text), "%s", legacy->msg);
        messages.legacy_frames = legacy->frames;
        return true;
    }
    return command == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT &&
           *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
}

static void video_refresh(const void *data, unsigned width, unsigned height,
                          size_t pitch)
{
    const uint8_t *pixels = data;
    ++observed.callbacks;
    observed.valid_geometry = data && width == 160 && height == 120 &&
                              pitch == 160 * sizeof(uint32_t);
    observed.cry_geometry = data && width == 352 && height == 240 &&
                            pitch == 352 * sizeof(uint32_t);
    if (observed.valid_geometry || observed.cry_geometry) {
        const unsigned border_x = observed.cry_geometry ? 5 : 20;
        memcpy(&observed.border, pixels + 20 * pitch + border_x * sizeof(uint32_t),
               sizeof(observed.border));
        memcpy(&observed.interior, pixels + 20 * pitch + 80 * sizeof(uint32_t),
               sizeof(observed.interior));
    }
}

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
        out[2*i] = (uint8_t)(words[i] >> 8);
        out[2*i + 1] = (uint8_t)words[i];
    }
}

/* Persistence guests: straight-line ROM programs, one instruction per cartridge
 * EEPROM action. A word access to $F15000 is a chip-select pulse, one to
 * $F14800 is a serial clock, and bit 0 of $F14000 is the chip's data output. */
#define EWEN 0x130u
#define WRITE_AT(a) (0x140u | (a))
#define READ_AT(a) (0x180u | (a))

typedef struct program_writer {
    uint8_t *rom;
    size_t bytes;
} program_writer;

static void emit(program_writer *out, const uint16_t *words, size_t count)
{
    write_words(out->rom + out->bytes, words, count);
    out->bytes += 2 * count;
}

static void emit_word(program_writer *out, uint16_t word) { emit(out, &word, 1); }

/* MOVE.W #value,abs.L */
static void emit_move(program_writer *out, uint16_t value, uint32_t address)
{
    const uint16_t words[4] = {0x33fc, value, (uint16_t)(address >> 16), (uint16_t)address};
    emit(out, words, 4);
}

/* TST.W abs.L and the other forms with one absolute operand. */
static void emit_absolute(program_writer *out, uint16_t op, uint32_t address)
{
    const uint16_t words[3] = {op, (uint16_t)(address >> 16), (uint16_t)address};
    emit(out, words, 3);
}

static void emit_bits(program_writer *out, uint32_t bits, unsigned count)
{
    while (count--)
        emit_move(out, (uint16_t)(bits >> count & 1u), 0xf14800);
}

static void emit_command(program_writer *out, uint32_t command)
{
    emit_absolute(out, 0x4a79, 0xf15000);
    emit_bits(out, command, 9);
}

/* A WRITE, its programming pulse and a wait longer than the busy time. */
static void emit_write(program_writer *out, uint32_t address, uint16_t word)
{
    emit_command(out, WRITE_AT(address));
    emit_bits(out, word, 16);
    emit_absolute(out, 0x4a79, 0xf15000);
    for (unsigned i = 0; i < 1100; ++i)
        emit_word(out, 0x4e71);
}

/* A READ into D1 or D2: sixteen clocks, each sampled and shifted in. */
static void emit_read(program_writer *out, uint32_t address, unsigned data_register)
{
    emit_command(out, READ_AT(address));
    for (unsigned i = 0; i < 16; ++i) {
        const uint16_t mask_bit[2] = {0x0240, 0x0001};               /* ANDI.W #1,D0 */
        emit_absolute(out, 0x4a79, 0xf14800);
        emit_absolute(out, 0x3039, 0xf14000);                        /* MOVE.W abs.L,D0 */
        emit(out, mask_bit, 2);
        emit_word(out, data_register == 1 ? 0xd241 : 0xd442);        /* ADD.W Dn,Dn */
        emit_word(out, data_register == 1 ? 0x8240 : 0x8440);        /* OR.W D0,Dn */
    }
}

static void write_both_words(program_writer *out)
{
    emit_command(out, EWEN);
    emit_write(out, 0, 0x1234);
    emit_write(out, 63, 0xa5c3);
}

static void writer_guest(program_writer *out)
{
    write_both_words(out);
    emit_word(out, 0x60fe);
}

/* The same writes, then MOVE.L D0,$00800000: a ROM write, which faults. */
static void faulting_writer_guest(program_writer *out)
{
    write_both_words(out);
    emit_absolute(out, 0x23c0, JW_HANDOFF_ROM_BASE);
}

/* Show D1 as the background and D2 as the border. */
static void show_registers(program_writer *out)
{
    static const uint16_t olp[] = {0x23fc, 0x1000, 0x0000, 0x00f0, 0x0020};
    static const uint16_t background[] = {0x33c1, 0x00f0, 0x0058};   /* MOVE.W D1 */
    static const uint16_t border[] = {0x33c2, 0x00f0, 0x002a};       /* MOVE.W D2 */
    emit(out, olp, 5);
    emit(out, background, 3);
    emit(out, border, 3);
    emit_move(out, 0x0087, 0xf00028);
    emit_word(out, 0x60fe);
}

/* Show word 63 as the background and word 0 as the border. */
static void reader_guest(program_writer *out)
{
    emit_read(out, 63, 1);
    emit_read(out, 0, 2);
    show_registers(out);
}

/* Read word 0 until it is no longer $1234, then show both words. */
static void waiting_reader_guest(program_writer *out)
{
    static const uint16_t unchanged[] = {0x0c42, 0x1234, 0x6700};    /* CMPI.W; BEQ.W */
    emit_read(out, 0, 2);
    emit(out, unchanged, 3);
    emit_word(out, (uint16_t)(0u - (unsigned)out->bytes));
    emit_read(out, 63, 1);
    show_registers(out);
}

/* MOVE.L #value,abs.L */
static void emit_move_long(program_writer *out, uint32_t value, uint32_t address)
{
    const uint16_t words[5] = {0x23fc, (uint16_t)(value >> 16), (uint16_t)value,
                               (uint16_t)(address >> 16), (uint16_t)address};
    emit(out, words, 5);
}

/* A constant tone: left -12288, right 12288, one pair per 1280 system clocks. */
static void tone_guest(program_writer *out)
{
    emit_move_long(out, 0x3000, 0xf1a148);
    emit_move_long(out, 0xd000, 0xf1a14c);
    emit_move_long(out, 19, 0xf1a150);
    emit_move_long(out, 5, 0xf1a154);
    emit_word(out, 0x60fe);
}

/* Constant words, then the serial clock at one pair per 64(divider+1) system
 * clocks. Four instructions; the last write starts the clock. */
static void start_serial(program_writer *out, uint32_t divider)
{
    emit_move_long(out, 0x3000, 0xf1a148);
    emit_move_long(out, 0xd000, 0xf1a14c);
    emit_move_long(out, divider, 0xf1a150);
    emit_move_long(out, 5, 0xf1a154);
}

/* Start the DSP without writing its word order, then loop. */
static void dsp_fault_guest(program_writer *out)
{
    emit_move_long(out, 1, 0xf1a114);
    emit_word(out, 0x60fe);
}

/* The sound program of dsp_tone.h: the main CPU copies it to DSP RAM, starts
 * the DSP and the serial clock, then loops. */
static void dsp_tone_guest(program_writer *out)
{
    static dsp_tone_write writes[DSP_TONE_MAX_WRITES];
    const size_t count = dsp_tone_build(0, dsp_tone_left, dsp_tone_right, writes);
    for (size_t i = 0; i < count; ++i)
        emit_move_long(out, writes[i].value, writes[i].address);
    emit_move_long(out, DSP_TONE_DIVIDER, 0xf1a150);
    emit_move_long(out, 0x00050005, 0xf1a10c);
    emit_move_long(out, DSP_TONE_MAIN, 0xf1a110);
    emit_move_long(out, 1, 0xf1a114);
    emit_move_long(out, 0x15, 0xf1a154);
    emit_word(out, 0x60fe);
}

/* The program's PCM from its tables. The serial clock starts after the SMODE
 * write, one step per instruction, so pair m is complete at step
 * s0 + ceil(1280m/9). Pair 1 is silent and pair m from 2 on holds table entry
 * (m-2) mod 16. Output frame i holds the latest pair complete by i/48000
 * seconds. */
static bool tone_matches(const int16_t *samples, size_t count, bool swapped)
{
    static dsp_tone_write writes[DSP_TONE_MAX_WRITES];
    const uint64_t s0 = dsp_tone_build(0, dsp_tone_left, dsp_tone_right, writes) + 5;
    uint64_t pair = 0;
    int left = 0, right = 0;
    for (size_t i = 0; i < count; ++i) {
        while (9 * (s0 + (1280 * (pair + 1) + 8) / 9) * 48000 <= (uint64_t)i * 26590906) {
            if (++pair >= 2) {
                left = (int)((dsp_tone_left[(pair - 2) % 16] & 0xffff) ^ 0x8000) - 0x8000;
                right = (int)((dsp_tone_right[(pair - 2) % 16] & 0xffff) ^ 0x8000) - 0x8000;
            }
        }
        if (samples[2 * i] != (swapped ? right : left) ||
            samples[2 * i + 1] != (swapped ? left : right))
            return false;
    }
    return true;
}

static void emit_nops(program_writer *out, unsigned count)
{
    while (count--)
        emit_word(out, 0x4e71);
}

/* OLP, border and background, then display enable, then more than two field
 * periods (2 * 80 * 240 = 38,400 steps) so the latched background is in the
 * last field, then a ROM write, which faults. The display-enable write is
 * width 2 because jw_devices_writable accepts 0xf00028 only as a word. */
static void render_then_fault_guest(program_writer *out)
{
    emit_move_long(out, 0x10000000, 0x00f00020);
    emit_move_long(out, 0x44ff0077, 0x00f0002a);
    emit_move_long(out, 0xf8000000, 0x00f00058);
    emit_move(out, 0x0087, 0x00f00028);
    emit_nops(out, 40000);
    emit_absolute(out, 0x23c0, JW_HANDOFF_ROM_BASE);
}

/* A square wave. The loop is 2005 instructions: 1000 NOPs, the left and right
 * writes, 1000 NOPs, the opposite writes and BRA.W back. */
static void pitch_guest(program_writer *out)
{
    size_t loop;
    start_serial(out, 19);
    loop = out->bytes;
    emit_nops(out, 1000);
    emit_move_long(out, 0xd000, 0xf1a148);
    emit_move_long(out, 0x3000, 0xf1a14c);
    emit_nops(out, 1000);
    emit_move_long(out, 0x3000, 0xf1a148);
    emit_move_long(out, 0xd000, 0xf1a14c);
    emit_word(out, 0x6000);
    emit_word(out, (uint16_t)(0u - (unsigned)(out->bytes - loop)));
}

/* The fastest serial clock: more than 18000 pairs in one run. */
static void fastest_guest(program_writer *out)
{
    start_serial(out, 0);
    emit_word(out, 0x60fe);
}

/* The tone, then SMODE 0. */
static void disable_guest(program_writer *out)
{
    start_serial(out, 19);
    emit_nops(out, 1000);
    emit_move_long(out, 0, 0xf1a154);
    emit_word(out, 0x60fe);
}

/* The tone, then a ROM write, which faults. */
static void faulting_tone_guest(program_writer *out)
{
    start_serial(out, 19);
    emit_nops(out, 1000);
    emit_absolute(out, 0x23c0, JW_HANDOFF_ROM_BASE);
}

/* The pitch guest's PCM, worked out from its instruction steps alone. One
 * instruction is one step and 9 system clocks. The first pair's clock starts
 * after step 4, so pair m is complete at step 4 + ceil(m*P/9), where the
 * 0xF1A148 word is read for the right channel, and the 0xF1A14C word, the left
 * channel, is taken at step 4 + ceil((2m-1)*P/18). Writes of 0xd000 to
 * 0xF1A148 and 0x3000 to 0xF1A14C fall on steps 1005 and 1006 of the 2005-step
 * loop, and the opposite writes 1002 steps later. Output frame i
 * holds the latest pair complete by i/48000 seconds. */
static bool pcm_matches(const int16_t *samples, size_t count, uint64_t clock,
                        uint64_t pair_clocks)
{
    uint64_t pair = 0;
    int left = 0, right = 0;
    for (size_t i = 0; i < count; ++i) {
        for (;;) {
            const uint64_t next = pair + 1;
            const uint64_t end = 4 + (next * pair_clocks + 8) / 9;
            const uint64_t half = 4 + ((2 * next - 1) * pair_clocks + 17) / 18;
            if (9 * end * 48000 > (uint64_t)i * clock)
                break;
            pair = next;
            right = end >= 1005 && (end - 1005) % 2005 < 1002 ? -12288 : 12288;
            left = half >= 1006 && (half - 1006) % 2005 < 1002 ? 12288 : -12288;
        }
        if (samples[2 * i] != left || samples[2 * i + 1] != right)
            return false;
    }
    return true;
}

/* Every captured frame from `from` up to `to` is this pair. */
static bool frames_are(size_t from, size_t to, int left, int right)
{
    if (to > audio.frames)
        return false;
    for (size_t i = from; i < to; ++i)
        if (audio.samples[2 * i] != left || audio.samples[2 * i + 1] != right)
            return false;
    return true;
}

/* Run and keep the audio. Each run must send one batch of 2129 or 2130. */
static bool capture(void (*run)(void), unsigned runs)
{
    audio.capturing = true;
    audio.frames = 0;
    audio.overflow = false;
    for (unsigned i = 0; i < runs; ++i) {
        const unsigned batches = audio.batches;
        run();
        if (audio.batches != batches + 1 || (audio.last != 2129 && audio.last != 2130))
            return false;
    }
    return !audio.overflow;
}

/* The XRGB8888 pixel for an RGB16 background word. */
static uint32_t background_pixel(uint32_t word)
{
    return ((word & 0xf800) << 8) | ((word & 0x3f) << 10) | ((word & 0x7c0) >> 3);
}

/* The XRGB8888 pixel for a BORD1 word: red low, green high. */
static uint32_t border_pixel(uint32_t word)
{
    return ((word & 0xff) << 16) | (word & 0xff00);
}

/* The last field shows save words 0 and 63 as the reader guest does. */
static bool shows(uint32_t first, uint32_t last)
{
    return observed.valid_geometry && observed.border == border_pixel(first) &&
           observed.interior == background_pixel(last);
}

static bool erased(const uint8_t *save, size_t from, size_t to)
{
    for (size_t i = from; i < to; ++i)
        if (save[i] != 0xff)
            return false;
    return true;
}

static void build_handoff(uint8_t *content, void (*guest)(program_writer *))
{
    uint8_t *ram = content + JW_HANDOFF_HEADER_BYTES;
    program_writer out = {ram + JW_ARENA_BYTES, 0};
    memset(content, 0, JW_HANDOFF_CONTENT_BYTES);
    memcpy(content, "JWH1", 4);
    write_u32(content + 64, JW_ARENA_BYTES);
    write_u32(content + 72, JW_HANDOFF_ROM_BASE);
    write_u32(content + 76, 0x2700);
    write_u32(ram, JW_ARENA_BYTES);
    write_u32(ram + 4, JW_HANDOFF_ROM_BASE);
    write_u32(ram + 0x1004, 4);
    guest(&out);
}

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "cartridge handoff:%d: %s\n", __LINE__, #condition); \
        goto done; \
    } \
} while (0)

/* Audio expectations are reported apart from load and setup failures. */
#define AUDIO_CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "cartridge handoff audio:%d: %s\n", __LINE__, #condition); \
        goto done; \
    } \
} while (0)

#define LOAD_SYMBOL(target, name) do { \
    void *symbol = dlsym(module, (name)); \
    CHECK(symbol); \
    memcpy(&(target), &symbol, sizeof(target)); \
} while (0)

int main(int argc, char **argv)
{
    /* Original ROM program. Use a ROM operand to point OLP at a STOP object,
     * then set the border and background with separate longword writes. */
    static const uint16_t program[] = {
        0x203a, 0x0028,
        0x23c0, 0x00f0, 0x0020,
        0x23fc, 0x44ff, 0x0077, 0x00f0, 0x002a,
        0x23fc, 0xf800, 0x0000, 0x00f0, 0x0058,
        0x303c, 0x0087,
        0x33c0, 0x00f0, 0x0028,
        0x60fe,
        0x1000, 0x0000
    };
    static const uint16_t write_rom[] = {0x23c0, 0x0080, 0x0000};
    static const uint16_t write_bg_adjacent[] = {0x23fc, 0xf800, 0x0001, 0x00f0, 0x0058};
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
    void *module = NULL;
    uint8_t *content = NULL;
    uint8_t *ram, *rom;
    struct retro_game_info game = {0};
    struct retro_system_info info = {0};
    void (*set_environment)(retro_environment_t);
    void (*set_video_refresh)(retro_video_refresh_t);
    void (*init)(void), (*deinit)(void), (*run)(void), (*reset)(void);
    void (*get_system_info)(struct retro_system_info *);
    bool (*load_game)(const struct retro_game_info *);
    void (*unload_game)(void);
    void (*set_audio_sample_batch)(retro_audio_sample_batch_t);
    void (*get_system_av_info)(struct retro_system_av_info *);
    struct retro_system_av_info av;
    void *(*memory_data)(unsigned);
    size_t (*memory_size)(unsigned);
    uint8_t saved[JW_CARTRIDGE_SAVE_BYTES];
    static int16_t first[2 * AUDIO_CAPTURE_FRAMES];
    uint8_t *save;
    unsigned faults;
    bool initialized = false;
    int result = 1;

    CHECK(argc == 2);
    module = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    CHECK(module);
    LOAD_SYMBOL(set_environment, "retro_set_environment");
    LOAD_SYMBOL(set_video_refresh, "retro_set_video_refresh");
    LOAD_SYMBOL(init, "retro_init");
    LOAD_SYMBOL(deinit, "retro_deinit");
    LOAD_SYMBOL(run, "retro_run");
    LOAD_SYMBOL(reset, "retro_reset");
    LOAD_SYMBOL(get_system_info, "retro_get_system_info");
    LOAD_SYMBOL(load_game, "retro_load_game");
    LOAD_SYMBOL(unload_game, "retro_unload_game");
    LOAD_SYMBOL(memory_data, "retro_get_memory_data");
    LOAD_SYMBOL(memory_size, "retro_get_memory_size");
    LOAD_SYMBOL(set_audio_sample_batch, "retro_set_audio_sample_batch");
    LOAD_SYMBOL(get_system_av_info, "retro_get_system_av_info");

    set_environment(environment);
    set_video_refresh(video_refresh);
    set_audio_sample_batch(audio_batch);
    init();
    initialized = true;
    get_system_info(&info);
    CHECK(!strcmp(info.valid_extensions, "jgd|jwh") && !info.need_fullpath);

    content = calloc(1, JW_HANDOFF_TIMED_CONTENT_BYTES);
    CHECK(content);
    ram = content + JW_HANDOFF_HEADER_BYTES;
    rom = ram + JW_ARENA_BYTES;
    memcpy(content, "JWH1", 4);
    write_u32(content + 64, JW_ARENA_BYTES);
    write_u32(content + 72, JW_HANDOFF_ROM_BASE);
    write_u32(content + 76, 0x2700);
    write_u32(ram, JW_ARENA_BYTES);
    write_u32(ram + 4, JW_HANDOFF_ROM_BASE);
    write_u32(ram + 0x1004, 4);
    write_words(rom, program, sizeof(program) / sizeof(program[0]));

    game.data = rom;
    game.size = JW_HANDOFF_ROM_BYTES;
    CHECK(!load_game(&game));
    game.data = content;
    game.size = JW_HANDOFF_CONTENT_BYTES - 1;
    CHECK(!load_game(&game));
    game.size = JW_HANDOFF_CONTENT_BYTES;
    content[80] = 1;
    CHECK(!load_game(&game));
    content[80] = 0;
    run();
    CHECK(!observed.callbacks && !observed.loads);

    CHECK(load_game(&game));
    CHECK(observed.loads == 1 && strstr(observed.loaded, info.library_name) &&
          strstr(observed.loaded, info.library_version) &&
          strstr(observed.loaded, "boot_mode=diagnostic-direct-handoff"));
    /* The frontend is free to dispose of the envelope immediately after load. */
    memset(content, 0, JW_HANDOFF_CONTENT_BYTES);
    run();
    CHECK(observed.valid_geometry && observed.border == 0x00ff4477 &&
          observed.interior == 0x00f80000 && observed.frames == 1 && !observed.faults);
    run();
    CHECK(observed.frames == 1);
    reset();
    run();
    CHECK(observed.border == 0x00ff4477 && observed.interior == 0x00f80000 && observed.frames == 2 &&
          observed.loads == 1 && !observed.faults);

    memcpy(content, "JWH1", 4);
    write_u32(content + 64, JW_ARENA_BYTES);
    write_u32(content + 72, JW_HANDOFF_ROM_BASE);
    write_u32(content + 76, 0x2700);
    write_u32(ram, JW_ARENA_BYTES);
    write_u32(ram + 4, JW_HANDOFF_ROM_BASE);
    write_words(rom, write_rom, sizeof(write_rom) / sizeof(write_rom[0]));
    CHECK(load_game(&game));
    run();
    run();
    CHECK(observed.faults == 1 && observed.frames == 2 && observed.border == 0);
    CHECK(strstr(observed.fault, "processor=0") &&
          strstr(observed.fault, "pc=00800000 address=00800000") &&
          strstr(observed.fault, "opcode_valid=1 opcode=23c0 retired=0"));

    write_words(rom, write_bg_adjacent, sizeof(write_bg_adjacent) / sizeof(write_bg_adjacent[0]));
    CHECK(load_game(&game));
    run();
    CHECK(observed.faults == 2 && observed.frames == 2 && observed.border == 0);
    CHECK(strstr(observed.fault, "pc=00800000 address=00f00058") &&
          strstr(observed.fault, "opcode_valid=1 opcode=23fc retired=0"));

    memset(content, 0, JW_HANDOFF_TIMED_CONTENT_BYTES);
    memcpy(content, "JWH2", 4);
    write_u32(content + 64, JW_ARENA_BYTES);
    write_u32(content + 72, JW_HANDOFF_ROM_BASE);
    write_u32(content + 76, 0x2700);
    write_words(content + JW_HANDOFF_HEADER_BYTES, timing, sizeof(timing) / sizeof(timing[0]));
    ram = content + JW_HANDOFF_TIMED_HEADER_BYTES;
    rom = ram + JW_ARENA_BYTES;
    write_u32(ram, JW_ARENA_BYTES);
    write_u32(ram + 4, JW_HANDOFF_ROM_BASE);
    write_u32(ram + 0x1004, 4);
    write_words(rom, cry_program, sizeof(cry_program) / sizeof(cry_program[0]));
    game.size = JW_HANDOFF_TIMED_CONTENT_BYTES;
    content[JW_HANDOFF_HEADER_BYTES] |= 0x80;
    CHECK(!load_game(&game));
    content[JW_HANDOFF_HEADER_BYTES] &= 0x7f;
    CHECK(load_game(&game));
    memset(content, 0, JW_HANDOFF_TIMED_CONTENT_BYTES);
    run();
    CHECK(observed.cry_geometry && observed.border == 0x00ff4477 &&
          observed.interior == 0x00fe0000 && observed.frames == 3 && observed.faults == 2);
    reset();
    run();
    CHECK(observed.cry_geometry && observed.interior == 0x00fe0000 && observed.frames == 4);

    /* A save written by a guest is what a guest reads after the frontend copies
     * the save memory out, unloads, loads again and copies it back. */
    faults = observed.faults;
    build_handoff(content, writer_guest);
    game.size = JW_HANDOFF_CONTENT_BYTES;
    CHECK(load_game(&game));
    CHECK(memory_size(RETRO_MEMORY_SAVE_RAM) == JW_CARTRIDGE_SAVE_BYTES);
    save = memory_data(RETRO_MEMORY_SAVE_RAM);
    CHECK(save);
    CHECK(!memory_size(RETRO_MEMORY_SYSTEM_RAM) && !memory_data(RETRO_MEMORY_SYSTEM_RAM));
    CHECK(!memory_size(RETRO_MEMORY_RTC) && !memory_data(RETRO_MEMORY_RTC));
    CHECK(erased(save, 0, JW_CARTRIDGE_SAVE_BYTES));
    run();
    CHECK(observed.faults == faults);
    CHECK(save[0] == 0x12 && save[1] == 0x34 && save[126] == 0xa5 && save[127] == 0xc3);
    CHECK(erased(save, 2, 126));
    memcpy(saved, save, sizeof(saved));
    unload_game();
    CHECK(!memory_size(RETRO_MEMORY_SAVE_RAM) && !memory_data(RETRO_MEMORY_SAVE_RAM));

    /* Without the copy back the next session reads erased words. */
    build_handoff(content, reader_guest);
    CHECK(load_game(&game));
    save = memory_data(RETRO_MEMORY_SAVE_RAM);
    CHECK(save && erased(save, 0, JW_CARTRIDGE_SAVE_BYTES));
    run();
    CHECK(shows(0xffff, 0xffff));
    unload_game();

    /* The byte order matters: swapped pairs are read as swapped words. */
    CHECK(load_game(&game));
    save = memory_data(RETRO_MEMORY_SAVE_RAM);
    CHECK(save);
    for (size_t i = 0; i < JW_CARTRIDGE_SAVE_BYTES; ++i)
        save[i] = saved[i ^ 1];
    run();
    CHECK(shows(0x3412, 0xc3a5));
    unload_game();

    CHECK(load_game(&game));
    save = memory_data(RETRO_MEMORY_SAVE_RAM);
    CHECK(save && memory_size(RETRO_MEMORY_SAVE_RAM) == JW_CARTRIDGE_SAVE_BYTES);
    memcpy(save, saved, sizeof(saved));
    run();
    CHECK(shows(0x1234, 0xa5c3));

    /* Reset keeps the save. */
    observed.border = observed.interior = 0;
    reset();
    run();
    CHECK(shows(0x1234, 0xa5c3));
    CHECK(memory_data(RETRO_MEMORY_SAVE_RAM) == save && !memcmp(save, saved, sizeof(saved)));

    /* A frontend write between runs is what the guest reads after reset. */
    save[0] = 0x0f;
    save[1] = 0x1e;
    save[126] = 0x2d;
    save[127] = 0x4b;
    reset();
    run();
    CHECK(shows(0x0f1e, 0x2d4b));
    CHECK(observed.faults == faults);
    unload_game();

    /* Without a reset or a load, a frontend write between runs is kept and is
     * what the guest reads in the next run. */
    build_handoff(content, waiting_reader_guest);
    CHECK(load_game(&game));
    save = memory_data(RETRO_MEMORY_SAVE_RAM);
    CHECK(save);
    memcpy(save, saved, sizeof(saved));
    run();
    CHECK(observed.border == 0 && observed.interior == 0); /* still waiting */
    save[0] = 0x0f;
    save[1] = 0x1e;
    save[126] = 0x2d;
    save[127] = 0x4b;
    run();
    CHECK(save[0] == 0x0f && save[1] == 0x1e && save[126] == 0x2d && save[127] == 0x4b);
    CHECK(shows(0x0f1e, 0x2d4b));
    CHECK(observed.faults == faults);

    /* A refused load leaves no save memory. */
    game.size = JW_HANDOFF_CONTENT_BYTES - 1;
    CHECK(!load_game(&game));
    CHECK(!memory_size(RETRO_MEMORY_SAVE_RAM) && !memory_data(RETRO_MEMORY_SAVE_RAM));

    /* Words written before a guest fault are kept. */
    build_handoff(content, faulting_writer_guest);
    game.size = JW_HANDOFF_CONTENT_BYTES;
    CHECK(load_game(&game));
    save = memory_data(RETRO_MEMORY_SAVE_RAM);
    CHECK(save && erased(save, 0, JW_CARTRIDGE_SAVE_BYTES));
    run();
    CHECK(observed.faults == faults + 1 && strstr(observed.fault, "address=00800000"));
    CHECK(!memcmp(save, saved, sizeof(saved)));
    run();
    CHECK(observed.faults == faults + 1 && !memcmp(save, saved, sizeof(saved)));

    /* The guest's serial clock follows the system clock: a run lasts 131072
     * steps of 9 clocks at 26,590,906 Hz, and the tone plays at 48 kHz with no
     * gap. Its first pair is complete 1323 clocks in, at output frame 3. */
    faults = observed.faults;
    build_handoff(content, tone_guest);
    CHECK(load_game(&game));
    get_system_av_info(&av);
    {
        const double difference = av.timing.fps - 26590906.0 / 1179648.0;
        AUDIO_CHECK(difference < 1e-9 && difference > -1e-9);
    }
    AUDIO_CHECK(av.timing.sample_rate == 48000.0);
    AUDIO_CHECK(capture(run, 1) && audio.last == 2130);
    AUDIO_CHECK(capture(run, 1));
    AUDIO_CHECK(frames_are(0, audio.frames, -12288, 12288));
    reset();
    AUDIO_CHECK(capture(run, 8) && audio.frames == 17036 && observed.faults == faults);
    AUDIO_CHECK(frames_are(0, 3, 0, 0));
    AUDIO_CHECK(frames_are(3, 17036, -12288, 12288));

    /* Pitch: a square wave with one pair per 1280 system clocks. */
    build_handoff(content, pitch_guest);
    CHECK(load_game(&game));
    /* A 26,593,900 Hz clock would send 17034 frames, not 17036. */
    AUDIO_CHECK(capture(run, 8) && audio.frames == 17036 && observed.faults == faults);
    AUDIO_CHECK(pcm_matches(audio.samples, audio.frames, 26590906, 1280));
    AUDIO_CHECK(frames_are(2, 3, 0, 0) && frames_are(3, 19, -12288, 12288));
    AUDIO_CHECK(frames_are(19, 35, 12288, -12288) && frames_are(35, 51, -12288, 12288));
    AUDIO_CHECK(frames_are(51, 68, 12288, -12288) && frames_are(68, 69, -12288, 12288));
    /* The two words are taken half a pair apart. */
    AUDIO_CHECK(frames_are(181, 183, -12288, -12288));
    /* Controls: a wrong clock or a wrong period does not describe this audio. */
    AUDIO_CHECK(!pcm_matches(audio.samples, audio.frames, 26593900, 1280));
    AUDIO_CHECK(!pcm_matches(audio.samples, audio.frames, 26590906, 1216));

    /* Reset restores the same audio. */
    memcpy(first, audio.samples, 2 * 17036 * sizeof(*first));
    reset();
    AUDIO_CHECK(capture(run, 8) && audio.frames == 17036);
    AUDIO_CHECK(!memcmp(first, audio.samples, 2 * 17036 * sizeof(*first)));

    /* SCLK 0 fills one run without stopping it short. */
    build_handoff(content, fastest_guest);
    CHECK(load_game(&game));
    AUDIO_CHECK(capture(run, 1) && audio.frames == 2130 && observed.faults == faults);
    AUDIO_CHECK(frames_are(0, 1, 0, 0) && frames_are(1, 2130, -12288, 12288));

    /* A disabled serial clock ends in silence. */
    build_handoff(content, disable_guest);
    CHECK(load_game(&game));
    AUDIO_CHECK(capture(run, 1) && observed.faults == faults);
    AUDIO_CHECK(frames_are(3, 19, -12288, 12288));
    AUDIO_CHECK(frames_are(19, audio.frames, 0, 0));
    AUDIO_CHECK(capture(run, 1) && observed.faults == faults);
    AUDIO_CHECK(frames_are(0, audio.frames, 0, 0));

    /* A guest fault leaves no audio behind, and later runs still send theirs. */
    build_handoff(content, faulting_tone_guest);
    CHECK(load_game(&game));
    AUDIO_CHECK(capture(run, 8) && audio.frames == 17036);
    AUDIO_CHECK(observed.faults == faults + 1);
    AUDIO_CHECK(frames_are(0, 17036, 0, 0));

    /* A DSP program's sound, from its own sample tables. */
    faults = observed.faults;
    build_handoff(content, dsp_tone_guest);
    CHECK(load_game(&game));
    AUDIO_CHECK(capture(run, 8) && audio.frames == 17036 && observed.faults == faults);
    AUDIO_CHECK(tone_matches(audio.samples, audio.frames, false));
    AUDIO_CHECK(!tone_matches(audio.samples, audio.frames, true));
    memcpy(first, audio.samples, 2 * 17036 * sizeof(*first));
    reset();
    AUDIO_CHECK(capture(run, 8) && audio.frames == 17036 && observed.faults == faults);
    AUDIO_CHECK(!memcmp(first, audio.samples, 2 * 17036 * sizeof(*first)));

    /* A DSP fault is logged as the DSP's. */
    faults = observed.faults;
    build_handoff(content, dsp_fault_guest);
    CHECK(load_game(&game));
    run();
    CHECK(observed.faults == faults + 1);
    CHECK(strstr(observed.fault, "fault=3 processor=1") &&
          strstr(observed.fault, "address=00f1a10c"));

    /* A guest that renders two fields before faulting keeps the last field,
     * sends the distinct fault message once and keeps the checkpoint line. */
    faults = observed.faults;
    build_handoff(content, render_then_fault_guest);
    game.size = JW_HANDOFF_CONTENT_BYTES;
    CHECK(load_game(&game));
    message_reset();
    run();
    CHECK(observed.faults == faults + 1);
    CHECK(observed.valid_geometry && observed.border == 0x00ff4477 &&
          observed.interior == 0x00f80000);
    CHECK(messages.ext_calls == 1 && messages.legacy_calls == 0);
    CHECK(strcmp(messages.ext_text, fault_text) == 0);
    CHECK(messages.ext_duration == 3000u && messages.ext_priority == 3u);
    CHECK(messages.ext_level == RETRO_LOG_ERROR &&
          messages.ext_target == RETRO_MESSAGE_TARGET_OSD &&
          messages.ext_type == RETRO_MESSAGE_TYPE_NOTIFICATION &&
          messages.ext_progress == -1);
    CHECK(strstr(observed.fault, "checkpoint=guest-fault"));
    /* A later run returns without re-emitting the message, and the preserved
     * last field is re-sent unchanged. */
    run();
    CHECK(observed.faults == faults + 1 && messages.ext_calls == 1);
    CHECK(observed.valid_geometry && observed.border == 0x00ff4477 &&
          observed.interior == 0x00f80000);
    result = 0;

done:
    if (initialized)
        deinit();
    free(content);
    if (module)
        dlclose(module);
    return result;
}
