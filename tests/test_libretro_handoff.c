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

    set_environment(environment);
    set_video_refresh(video_refresh);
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
    result = 0;

done:
    if (initialized)
        deinit();
    free(content);
    if (module)
        dlclose(module);
    return result;
}
