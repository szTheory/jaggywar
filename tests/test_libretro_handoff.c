#include "cartridge_handoff.h"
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

/* A constant tone: left 12288, right -12288, one pair per 1280 system clocks. */
static void tone_guest(program_writer *out)
{
    emit_move_long(out, 0x3000, 0xf1a148);
    emit_move_long(out, 0xd000, 0xf1a14c);
    emit_move_long(out, 19, 0xf1a150);
    emit_move_long(out, 5, 0xf1a154);
    emit_word(out, 0x60fe);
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
    CHECK(strstr(observed.fault, "pc=00800000 address=00800000") &&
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
        CHECK(difference < 1e-9 && difference > -1e-9);
    }
    CHECK(av.timing.sample_rate == 48000.0);
    audio.capturing = true;
    for (unsigned i = 0; i < 8; ++i) {
        const unsigned batches = audio.batches;
        run();
        CHECK(audio.batches == batches + 1 && (audio.last == 2129 || audio.last == 2130));
        CHECK(i || audio.last == 2130);
    }
    CHECK(!audio.overflow && audio.frames == 17036 && observed.faults == faults);
    for (size_t i = 0; i < 17036; ++i) {
        const int left = i < 3 ? 0 : 12288, right = i < 3 ? 0 : -12288;
        if (audio.samples[2 * i] != left || audio.samples[2 * i + 1] != right) {
            fprintf(stderr, "cartridge handoff: audio frame %zu is %d, %d\n", i,
                    audio.samples[2 * i], audio.samples[2 * i + 1]);
            goto done;
        }
    }
    result = 0;

done:
    if (initialized)
        deinit();
    free(content);
    if (module)
        dlclose(module);
    return result;
}
