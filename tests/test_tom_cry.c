#include "tom_cry.h"
#include "cpu.h"
#include "cartridge_handoff.h"
#include "machine_compare.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        free(machine); \
        return 1; \
    } \
} while (0)

static void put_phrase(jw_machine *machine, uint32_t address, uint64_t phrase)
{
    store_be(machine->ram + address, 4, (uint32_t)(phrase >> 32));
    store_be(machine->ram + address + 4, 4, (uint32_t)phrase);
}

/* One step that must fault at `address` and change only the fault fields. */
static int faults_atomically(jw_machine *machine, jw_machine *before, uint32_t address)
{
    const jw_input input = {{0, 0}};
    jw_advance_result result;
    memcpy(before, machine, sizeof(*before));
    if (jw_machine_advance(machine, 1, &input, &result) != JW_GUEST_FAULT || result.actual_steps ||
        !machine->state.fault || machine->state.fault_address != address)
        return 0;
    before->state.fault = machine->state.fault;
    before->state.fault_pc = machine->state.fault_pc;
    before->state.fault_address = machine->state.fault_address;
    before->state.fault_opcode = machine->state.fault_opcode;
    before->state.fault_opcode_valid = machine->state.fault_opcode_valid;
    const int unchanged = same_machine(machine, before);
    machine->state.fault = 0;
    return unchanged;
}

static void put_long_move(uint8_t *p, uint32_t value, uint32_t address)
{
    store_be(p, 2, 0x23fc);
    store_be(p + 2, 4, value);
    store_be(p + 6, 4, address);
}

/* A handoff image whose program sets both transmit words and the serial clock,
 * writes `mode` to SMODE and stops. */
static void serial_handoff(uint8_t *image, uint32_t mode)
{
    const uint32_t sp = 0x1000, pc = JW_HANDOFF_ROM_BASE;
    uint8_t *ram = image + JW_HANDOFF_HEADER_BYTES, *rom = ram + JW_ARENA_BYTES;
    memset(image, 0, JW_HANDOFF_CONTENT_BYTES);
    memcpy(image, "JWH1", 4);
    store_be(image + 64, 4, sp);
    store_be(image + 72, 4, pc);
    store_be(image + 76, 4, 0x2700);
    store_be(ram, 4, sp);
    store_be(ram + 4, 4, pc);
    put_long_move(rom, 0x4000, 0xf1a148);
    put_long_move(rom + 10, 0xc000, 0xf1a14c);
    put_long_move(rom + 20, 0, 0xf1a150);
    put_long_move(rom + 30, mode, 0xf1a154);
    store_be(rom + 40, 4, 0x4e722700); /* STOP #$2700 */
}

/* TRM rev. 8 and SRM "SMODE": INTERNAL and WSEN run the 16-bit transmitter;
 * RISING, FALLING and EVERYWORD only enable interrupt requests. */
static int serial_interrupt_enables(void)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    const jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_machine *machine = NULL;
    uint8_t *image = malloc(JW_HANDOFF_CONTENT_BYTES);
    CHECK(image && jw_machine_create(&config, &machine) == JW_OK);

    static const uint32_t accepted[8] = {0x05, 0x0d, 0x15, 0x1d, 0x25, 0x2d, 0x35, 0x3d};
    for (unsigned i = 0; i < 8; ++i) {
        serial_handoff(image, accepted[i]);
        CHECK(jw_machine_load_cartridge_handoff(machine, image, JW_HANDOFF_CONTENT_BYTES) == JW_OK);
        /* The second pass starts from a reset and gives the same output. */
        for (unsigned pass = 0; pass < 2; ++pass) {
            CHECK(jw_machine_advance(machine, 1000, &input, &result) == JW_OK &&
                  result.stop_reason == JW_STOP_OUTPUT && result.actual_steps == 12);
            CHECK(result.audio.frames == 1 && result.audio.ticks_per_frame == 0 &&
                  result.audio.frame_periods[0] == 8 &&
                  result.audio.rate_numerator == 26590906 && result.audio.rate_denominator == 64 &&
                  result.audio.sample_rate == 0 &&
                  result.audio.samples[0] == 16384 && result.audio.samples[1] == -16384);
            CHECK(machine->state.audio_mode == accepted[i] && !machine->state.fault);
            CHECK(jw_machine_advance(machine, 1000, &input, &result) == JW_OK &&
                  result.actual_steps == 7 && result.audio.frames == 1 &&
                  result.audio.frame_periods[0] == 7);
            CHECK(jw_machine_reset(machine) == JW_OK && !machine->state.audio_mode &&
                  !machine->state.audio_phase && !machine->state.audio_pairs);
        }
    }

    /* No accepted access can enable or observe the requested interrupt. */
    uint32_t word;
    CHECK(!jw_devices_writable(machine, 0xf10020, 2, 0x20));
    CHECK(!jw_devices_read(machine, &machine->state, 0xf10020, 2, &word));

    /* Without INTERNAL or WSEN, with bit 1 or a bit above 5, still refused. */
    static const uint32_t refused[] = {0x01, 0x04, 0x07, 0x08, 0x10, 0x11, 0x14, 0x17,
                                       0x20, 0x3f, 0x45, 0x95, 0x115, 0x10015};
    for (unsigned i = 0; i < sizeof(refused) / sizeof(*refused); ++i)
        CHECK(!jw_devices_writable(machine, 0xf1a154, 4, refused[i]));
    CHECK(!jw_devices_writable(machine, 0xf1a154, 2, 0x15));
    serial_handoff(image, 0x11);
    CHECK(jw_machine_load_cartridge_handoff(machine, image, JW_HANDOFF_CONTENT_BYTES) == JW_OK);
    CHECK(jw_machine_advance(machine, 1000, &input, &result) == JW_GUEST_FAULT &&
          result.actual_steps == 3 && !machine->state.audio_mode && !result.audio.frames);

    /* Loading other content clears the mode; without a handoff, and on the
     * earlier profiles, only 0 and 5 are accepted. */
    serial_handoff(image, 0x15);
    CHECK(jw_machine_load_cartridge_handoff(machine, image, JW_HANDOFF_CONTENT_BYTES) == JW_OK);
    CHECK(jw_machine_advance(machine, 4, &input, &result) == JW_OK && machine->state.audio_mode == 0x15);
    uint8_t stop_only[36] = {0};
    memcpy(stop_only, "JGD1", 4);
    store_be(stop_only + 4, 2, 1);
    store_be(stop_only + 6, 2, 32);
    store_be(stop_only + 8, 4, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    store_be(stop_only + 12, 4, 0x1000);
    store_be(stop_only + 16, 4, 0x1000);
    store_be(stop_only + 20, 4, 0x200000);
    store_be(stop_only + 24, 4, 4);
    store_be(stop_only + 32, 4, 0x4e722700);
    CHECK(jw_machine_load(machine, stop_only, sizeof(stop_only)) == JW_OK && !machine->state.audio_mode);
    for (uint32_t profile = 1; profile <= JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM; ++profile) {
        machine->profile_id = profile;
        CHECK(jw_devices_writable(machine, 0xf1a154, 4, 5) && jw_devices_writable(machine, 0xf1a154, 4, 0));
        for (unsigned i = 1; i < 8; ++i)
            CHECK(!jw_devices_writable(machine, 0xf1a154, 4, accepted[i]));
    }

    jw_machine_destroy(machine);
    free(image);
    return 0;
}

int main(void)
{
    if (serial_interrupt_enables())
        return 1;
    jw_machine *machine = calloc(1, sizeof(*machine));
    CHECK(machine != NULL);
    const uint32_t list = 0x1008, bitmap = 0x1010, stop = 0x1020, data = 0x2000;
    const uint32_t border = 0x123456;
    const uint64_t branch_before_start = UINT64_C(3) | (UINT64_C(6) << 3) |
        (UINT64_C(1) << 14) | ((uint64_t)(stop >> 3) << 24);
    const uint64_t original_bitmap = (UINT64_C(3) << 14) | (UINT64_C(6) << 3) |
        ((uint64_t)(stop >> 3) << 24) | ((uint64_t)(data >> 3) << 43);
    const uint64_t attrs = (UINT64_C(3) << 12) | (UINT64_C(1) << 15) |
        (UINT64_C(1) << 18) | (UINT64_C(1) << 28) | (UINT64_C(1) << 47);
    machine->state.video_olp = list;
    machine->state.video_mode = JW_TOM_CRY_MODE;
    machine->devices.tom_timing[JW_TOM_HDE] = 40;
    machine->devices.tom_bord1 = 0x3412;
    machine->devices.tom_bord2 = 0x0056;
    machine->devices.palette[0] = 0xf0ff;
    machine->devices.palette[1] = 0x00ff;
    machine->ram[data] = 1;
    put_phrase(machine, list, branch_before_start);
    put_phrase(machine, bitmap, original_bitmap);
    put_phrase(machine, bitmap + 8, attrs);
    put_phrase(machine, stop, 4);

    CHECK(jw_cry_scanline(machine, 4, 0, 2));
    CHECK(machine->devices.pixels[2] == 0);
    CHECK(be32(machine->ram + bitmap + 4) == (uint32_t)original_bitmap);

    CHECK(jw_cry_scanline(machine, 6, 1, 2));
    const uint32_t *line = machine->devices.pixels + JW_CRY_WIDTH;
    /* The original reference chart independently produced blue 254 at this
     * chroma and intensity and blue 127 at half intensity. */
    CHECK(jw_cry_rgb(0x0080) == 0x00007f);
    CHECK(line[0] == border && line[2] == 0x0000fe);
    CHECK(line[3] == 0 && line[11] == 0 && line[12] == border);
    CHECK(be32(machine->ram + bitmap) == (uint32_t)((original_bitmap + (UINT64_C(1) << 43)) >> 32));
    CHECK(be32(machine->ram + bitmap + 4) == (uint32_t)(original_bitmap - (UINT64_C(1) << 14)));

    const uint64_t loop = UINT64_C(3) | (UINT64_C(0x7ff) << 3) |
        ((uint64_t)(bitmap >> 3) << 24);
    put_phrase(machine, stop, loop);
    const uint32_t prior_data = be32(machine->ram + bitmap);
    const uint32_t prior_height = be32(machine->ram + bitmap + 4);
    machine->devices.pixels[2 * JW_CRY_WIDTH + 2] = border;
    CHECK(!jw_cry_scanline(machine, 8, 2, 2));
    CHECK(machine->state.fault == JW_FAULT_DEVICE && machine->state.fault_address == bitmap);
    CHECK(be32(machine->ram + bitmap) == prior_data &&
          be32(machine->ram + bitmap + 4) == prior_height);
    CHECK(machine->devices.pixels[2 * JW_CRY_WIDTH + 2] == border);

    /* Shortening HP while active must not leave the counter outside the
     * new period, where a one-clock tick could no longer advance the beam. */
    uint8_t installed_handoff = 0;
    jw_advance_result result = {0};
    machine->handoff = &installed_handoff;
    machine->profile_id = JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM;
    machine->devices.tom_timing[JW_TOM_VP] = 10;
    machine->devices.tom_timing[JW_TOM_VDB] = 4;
    machine->devices.tom_h = 79;
    CHECK(jw_devices_writable(machine, 0xf0002e, 2, 0));
    jw_devices_write(machine, &machine->state, 0xf0002e, 2, 0);
    CHECK(machine->devices.tom_h == 0);
    CHECK(jw_devices_tick(machine, &result) && machine->devices.tom_v == 1);

    /* TRM rev. 8 "BORD1, BORD2": the registers determine the border colour
     * and carry no video-disabled condition. The handoff CRY beam accepts them
     * while enabled, by word or as one long across both. */
    machine->state.video_mode = JW_TOM_CRY_MODE;
    CHECK(jw_devices_writable(machine, 0xf0002a, 4, 0x78560034));
    jw_devices_write(machine, &machine->state, 0xf0002a, 4, 0x78560034);
    CHECK(machine->devices.tom_bord1 == 0x7856 && machine->devices.tom_bord2 == 0x0034);
    CHECK(jw_devices_writable(machine, 0xf0002a, 2, 0xbc9a));
    jw_devices_write(machine, &machine->state, 0xf0002a, 2, 0xbc9a);
    CHECK(jw_devices_writable(machine, 0xf0002c, 2, 0x00de));
    jw_devices_write(machine, &machine->state, 0xf0002c, 2, 0x00de);
    CHECK(machine->devices.tom_bord1 == 0xbc9a && machine->devices.tom_bord2 == 0x00de);
    /* The next rendered line outside the active span uses the new colour. */
    put_phrase(machine, stop, 4);
    put_phrase(machine, list, 4);
    CHECK(jw_cry_scanline(machine, 8, 2, 2));
    CHECK(machine->devices.pixels[2 * JW_CRY_WIDTH + 20] == 0x009abcde);
    /* A guest MOVE.L #imm,abs.l takes the CPU route to both registers. */
    const uint32_t code = 0x3000;
    store_be(machine->ram + code, 2, 0x23fc);
    store_be(machine->ram + code + 2, 4, 0x13570024);
    store_be(machine->ram + code + 6, 4, 0x00f0002a);
    machine->state.content = JW_LOADED;
    machine->state.fault = 0; /* left by the bad descriptor above */
    machine->state.pc = code;
    machine->state.sr = 0x2700;
    const jw_input input = {{0, 0}};
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
          result.retired_instructions == 1);
    CHECK(machine->devices.tom_bord1 == 0x1357 && machine->devices.tom_bord2 == 0x0024);
    CHECK(!jw_devices_writable(machine, 0xf0002a, 4, 0x00000100));
    CHECK(!jw_devices_writable(machine, 0xf0002c, 2, 0x0100));
    CHECK(!jw_devices_writable(machine, 0xf0002c, 4, 0));
    CHECK(!jw_devices_writable(machine, 0xf0002a, 1, 0));
    /* Other enabled modes, the diagnostic route and earlier profiles refuse. */
    machine->state.video_mode = 7;
    CHECK(!jw_devices_writable(machine, 0xf0002a, 4, 0));
    CHECK(!jw_devices_writable(machine, 0xf0002a, 2, 0));
    CHECK(!jw_devices_writable(machine, 0xf0002c, 2, 0));
    machine->state.video_mode = JW_TOM_CRY_MODE;
    machine->handoff = NULL;
    CHECK(!jw_devices_writable(machine, 0xf0002a, 4, 0));
    CHECK(!jw_devices_writable(machine, 0xf0002a, 2, 0));
    CHECK(!jw_devices_writable(machine, 0xf0002c, 2, 0));
    machine->handoff = &installed_handoff;

    /* OLP set before its list is built (TRM rev. 8 "OLP"): the register holds
     * any phrase-aligned address, word swapped on the bus, and the Object
     * Processor uses it only when it fetches. */
    machine->state.video_mode = JW_TOM_CRY_MODE;
    CHECK(jw_devices_writable(machine, 0xf00020, 4, 0x00080090));
    store_be(machine->ram + code, 2, 0x23c0);
    store_be(machine->ram + code + 2, 4, 0x00f00020);
    machine->state.d[0] = 0x00080090;
    machine->state.pc = code;
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
          result.retired_instructions == 1);
    CHECK(machine->state.video_olp == 0x00900008);
    /* Emulator policy, not documented hardware behavior: on the handoff, a
     * line whose OLP lies outside RAM shows border and background, fetches no
     * object and writes nothing back. */
    machine->devices.tom_bg = 0x00ff;
    machine->devices.tom_bord1 = 0x3412;
    machine->devices.tom_bord2 = 0x0056;
    machine->state.tom.object_pending = 0;
    for (unsigned x = 0; x < JW_CRY_WIDTH; ++x)
        machine->devices.pixels[2 * JW_CRY_WIDTH + x] = 0x00fedcba;
    CHECK(jw_cry_scanline(machine, 8, 2, 2));
    const uint32_t *empty = machine->devices.pixels + 2 * JW_CRY_WIDTH;
    CHECK(empty[0] == border && empty[2] == 0x0000fe && empty[11] == 0x0000fe &&
          empty[12] == border);
    CHECK(!machine->state.fault && !machine->state.tom.object_pending);
    /* The first address past RAM is outside; the last phrase is still read. */
    machine->state.video_olp = JW_ARENA_BYTES;
    CHECK(jw_cry_scanline(machine, 8, 2, 2) && !machine->state.fault);
    machine->state.video_olp = JW_ARENA_BYTES - 8;
    CHECK(!jw_cry_scanline(machine, 8, 2, 2));
    CHECK(machine->state.fault == JW_FAULT_DEVICE &&
          machine->state.fault_address == JW_ARENA_BYTES - 8);
    machine->state.fault = 0;
    /* A link that leaves RAM, and the same pointer without the handoff, fault. */
    put_phrase(machine, list, UINT64_C(3) | (UINT64_C(0x7ff) << 3) |
               ((uint64_t)(JW_ARENA_BYTES >> 3) << 24));
    machine->state.video_olp = list;
    CHECK(!jw_cry_scanline(machine, 8, 2, 2));
    CHECK(machine->state.fault == JW_FAULT_DEVICE &&
          machine->state.fault_address == JW_ARENA_BYTES);
    machine->state.fault = 0;
    machine->handoff = NULL;
    machine->state.video_olp = 0x00900008;
    CHECK(!jw_cry_scanline(machine, 8, 2, 2));
    CHECK(machine->state.fault == JW_FAULT_DEVICE && machine->state.fault_address == 0x00900008);
    machine->state.fault = 0;
    machine->handoff = &installed_handoff;
    /* Unaligned pointers and partial writes stay refused. */
    CHECK(!jw_devices_writable(machine, 0xf00020, 4, 0x00040090));
    CHECK(!jw_devices_writable(machine, 0xf00020, 4, 0x10040000));
    CHECK(!jw_devices_writable(machine, 0xf00020, 2, 0x1000));
    machine->handoff = NULL;
    CHECK(!jw_devices_writable(machine, 0xf00020, 4, 0x00080090));
    machine->handoff = &installed_handoff;
    machine->state.video_mode = 0;
    CHECK(!jw_devices_writable(machine, 0xf00020, 4, 0x00080090));
    machine->state.video_mode = JW_TOM_CRY_MODE;

    /* A guest clears the RISC flag registers before it loads a program (TRM
     * rev. 8 "GPU Flags Register", "DSP Flags Register"): a zero long is
     * accepted on the handoff and starts nothing. */
    static const uint32_t flag_registers[2] = {0xf02100, 0xf1a100};
    for (unsigned i = 0; i < 2; ++i) {
        const uint32_t flags = flag_registers[i];
        store_be(machine->ram + code, 2, 0x23fc);
        store_be(machine->ram + code + 2, 4, 0);
        store_be(machine->ram + code + 6, 4, flags);
        machine->state.pc = code;
        CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
              result.retired_instructions == 1 && !machine->state.fault);
        /* Any set bit, a narrower write and a read stay refused. */
        CHECK(!jw_devices_writable(machine, flags, 4, 1));
        CHECK(!jw_devices_writable(machine, flags, 4, 0x4000));
        CHECK(!jw_devices_writable(machine, flags, 2, 0));
        machine->handoff = NULL;
        CHECK(!jw_devices_writable(machine, flags, 4, 0));
        machine->handoff = &installed_handoff;
        store_be(machine->ram + code, 2, 0x2039); /* MOVE.L flags,D0 */
        store_be(machine->ram + code + 2, 4, flags);
        machine->state.pc = code;
        CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_GUEST_FAULT);
        machine->state.fault = 0;
    }

    /* A guest copies a program into DSP local RAM (TRM rev. 8 "Memory Map",
     * "External CPU Access"): long words are stored and read back, and nothing
     * runs. */
    const uint32_t dsp_ram = 0xf1b000, dsp_end = 0xf1d000;
    store_be(machine->ram + code, 2, 0x22d8); /* MOVE.L (A0)+,(A1)+ */
    store_be(machine->ram + 0x3100, 4, 0x13572468);
    machine->state.a[0] = 0x3100;
    machine->state.a[1] = dsp_ram;
    machine->state.pc = code;
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
          result.retired_instructions == 1 && !machine->state.fault);
    CHECK(machine->state.a[0] == 0x3104 && machine->state.a[1] == dsp_ram + 4);
    store_be(machine->ram + code, 2, 0x2039); /* MOVE.L dsp_ram,D0 */
    store_be(machine->ram + code + 2, 4, dsp_ram);
    machine->state.d[0] = 0;
    machine->state.pc = code;
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
          machine->state.d[0] == 0x13572468);
    /* A copy that faults on either side moves no register, flag or DSP word. */
    static jw_machine before;
    machine->state.sr = 0x271f;
    store_be(machine->ram + code, 2, 0x22d8); /* MOVE.L (A0)+,(A1)+ */
    machine->state.pc = code;
    machine->state.a[0] = 0x3100;
    machine->state.a[1] = dsp_ram + 2;
    CHECK(faults_atomically(machine, &before, dsp_ram + 2));
    machine->state.a[0] = 0x300000;
    machine->state.a[1] = dsp_ram;
    CHECK(faults_atomically(machine, &before, 0x300000));
    /* The comparison sees a change to either end of DSP RAM. */
    memcpy(&before, machine, sizeof(before));
    CHECK(same_machine(machine, &before));
    before.devices.dsp_ram[0] ^= 1u;
    CHECK(!same_machine(machine, &before));
    before.devices.dsp_ram[0] ^= 1u;
    before.devices.dsp_ram[JW_DSP_RAM_WORDS - 1] ^= 1u;
    CHECK(!same_machine(machine, &before));

    /* Forms that read through the device bus reach DSP RAM; forms that
     * require RAM fault there and change nothing. */
    static const uint16_t readers[3][2] = {
        {0x4a91, 0},      /* TST.L (A1) */
        {0xd091, 0},      /* ADD.L (A1),D0 */
        {0xb0a9, 0},      /* CMP.L 0(A1),D0 */
    };
    for (unsigned i = 0; i < 3; ++i) {
        store_be(machine->ram + code, 2, readers[i][0]);
        store_be(machine->ram + code + 2, 2, readers[i][1]);
        machine->state.pc = code;
        machine->state.a[1] = dsp_ram;
        CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK && !machine->state.fault);
    }
    static const uint16_t ram_only[5][2] = {
        {0x4291, 0},      /* CLR.L (A1) */
        {0x5291, 0},      /* ADDQ.L #1,(A1) */
        {0x8191, 0},      /* OR.L D0,(A1) */
        {0x48e1, 0x8000}, /* MOVEM.L D0,-(A1) */
        {0x4cd9, 0x0001}, /* MOVEM.L (A1)+,D0 */
    };
    for (unsigned i = 0; i < 5; ++i) {
        const uint32_t fault_at = i == 3 ? dsp_ram + 4 : dsp_ram + 8;
        store_be(machine->ram + code, 2, ram_only[i][0]);
        store_be(machine->ram + code + 2, 2, ram_only[i][1]);
        machine->state.pc = code;
        machine->state.a[1] = dsp_ram + 8;
        CHECK(faults_atomically(machine, &before, fault_at));
    }
    /* A guest reaches the last long word and reads the same word back. */
    store_be(machine->ram + code, 2, 0x22d8); /* MOVE.L (A0)+,(A1)+ */
    store_be(machine->ram + 0x3100, 4, 0x2468ace0);
    machine->state.pc = code;
    machine->state.a[0] = 0x3100;
    machine->state.a[1] = dsp_end - 4;
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK && !machine->state.fault);
    CHECK(machine->devices.dsp_ram[JW_DSP_RAM_WORDS - 1] == 0x2468ace0 &&
          machine->devices.dsp_ram[JW_DSP_RAM_WORDS - 2] == 0);
    store_be(machine->ram + code, 2, 0x2039); /* MOVE.L last,D0 */
    store_be(machine->ram + code + 2, 4, dsp_end - 4);
    machine->state.d[0] = 0;
    machine->state.pc = code;
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK &&
          machine->state.d[0] == 0x2468ace0);

    /* The last long word is inside; unaligned, partial and outside stay refused. */
    CHECK(jw_devices_writable(machine, dsp_end - 4, 4, 1));
    CHECK(!jw_devices_writable(machine, dsp_end, 4, 1));
    CHECK(!jw_devices_writable(machine, dsp_end - 2, 4, 1));
    CHECK(!jw_devices_writable(machine, dsp_ram - 4, 4, 1));
    CHECK(!jw_devices_writable(machine, dsp_ram + 2, 4, 1));
    CHECK(!jw_devices_writable(machine, dsp_ram, 2, 1));
    uint32_t word;
    CHECK(!jw_devices_read(machine, &machine->state, dsp_ram, 2, &word));
    CHECK(!jw_devices_read(machine, &machine->state, dsp_end, 4, &word));
    machine->handoff = NULL;
    CHECK(!jw_devices_writable(machine, dsp_ram, 4, 1));
    CHECK(!jw_devices_read(machine, &machine->state, dsp_ram, 4, &word));
    machine->handoff = &installed_handoff;
    jw_devices_reset(machine);
    CHECK(jw_devices_read(machine, &machine->state, dsp_ram, 4, &word) && !word);
    machine->state.video_mode = JW_TOM_CRY_MODE;

    machine->profile_id = JW_PROFILE_DEVELOPMENT_DIRECT_LOAD;
    CHECK(!jw_devices_writable(machine, 0xf0002a, 4, 0));

    free(machine);
    return 0;
}
