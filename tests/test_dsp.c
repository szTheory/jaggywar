#include "machine_internal.h"
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

/* A direct-load image whose 68000 program runs from 0x1000. */
#define CODE_BASE UINT32_C(0x1000)

typedef struct guest {
    uint8_t bytes[32 + 512];
    size_t count;
} guest;

static const jw_input no_input = {{0, 0}};

static void put_be(uint8_t *p, unsigned width, uint32_t value)
{
    while (width--) { p[width] = (uint8_t)value; value >>= 8; }
}

static void emit(guest *g, uint16_t word)
{
    put_be(g->bytes + 32 + g->count, 2, word);
    g->count += 2;
}

static void emit_long(guest *g, uint32_t value)
{
    emit(g, (uint16_t)(value >> 16));
    emit(g, (uint16_t)value);
}

static void emit_move_long(guest *g, uint32_t value, uint32_t address)
{
    emit(g, 0x23fc); emit_long(g, value); emit_long(g, address); /* MOVE.L #,abs.L */
}

/* Through D1: the profile does not accept a memory-to-memory form here. */
static void emit_copy_long(guest *g, uint32_t from, uint32_t to)
{
    emit(g, 0x2239); emit_long(g, from);          /* MOVE.L abs.L,D1 */
    emit(g, 0x21c1); emit(g, (uint16_t)to);       /* MOVE.L D1,abs.W */
}

static size_t finish_image(guest *g)
{
    memcpy(g->bytes, "JGD1", 4);
    put_be(g->bytes + 4, 2, 1); put_be(g->bytes + 6, 2, 32);
    put_be(g->bytes + 8, 4, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    put_be(g->bytes + 12, 4, CODE_BASE); put_be(g->bytes + 16, 4, CODE_BASE);
    put_be(g->bytes + 20, 4, 0x200000); put_be(g->bytes + 24, 4, (uint32_t)g->count);
    put_be(g->bytes + 28, 4, 0);
    return 32 + g->count;
}

/* Sums N down to 1 and counts the iterations in the delay slot of the loop:
 *   MOVEI #$F1B100,R10 / LOAD (R10),R1 / MOVEQ #0,R2 / MOVEQ #0,R3
 *   MOVEI #$F1B104,R11
 *   loop: ADD R1,R2 / SUBQ #1,R1 / JR NZ,loop / ADDQ #1,R3
 *   STORE R2,(R11) / ADDQ #4,R11 / STORE R3,(R11)
 *   MOVEI #$F1A114,R12 / MOVEQ #0,R13 / STORE R13,(R12) / NOP x3 */
static const uint32_t sum_program[12] = {
    0x980ab100, 0x00f1a541, 0x8c028c03, 0x980bb104, 0x00f10022, 0x1821d7a1,
    0x0823bd62, 0x088bbd63, 0x980ca114, 0x00f18c0d, 0xbd8de400, 0xe400e400
};
/* 1000*1001/2 and 1000. */
#define SUM_INPUT UINT32_C(1000)
#define SUM_RESULT UINT32_C(0x0007a314)
#define SUM_COUNT UINT32_C(0x000003e8)

/* The 68000 loads the program and N, sets the word order (D_END), clears the
 * flags, sets the program counter and sets DSPGO. */
static void emit_start(guest *g)
{
    for (unsigned i = 0; i < COUNT(sum_program); ++i)
        emit_move_long(g, sum_program[i], 0xf1b000 + 4 * i);
    emit_move_long(g, SUM_INPUT, 0xf1b100);
    emit_move_long(g, 0x00050005, 0xf1a10c);
    emit_move_long(g, 0, 0xf1a100);
    emit_move_long(g, 0xf1b000, 0xf1a110);
    emit_move_long(g, 1, 0xf1a114);
}

/* Poll DSPGO, then copy the two results to RAM and stop. */
static void build_polling(guest *g)
{
    memset(g, 0, sizeof(*g));
    emit_start(g);
    emit(g, 0x2039); emit_long(g, 0xf1a114);      /* MOVE.L D_CTRL,D0 */
    emit(g, 0x0c80); emit_long(g, 0x2000);        /* CMPI.L #$2000,D0 */
    emit(g, 0x66f2);                              /* BNE.S back */
    emit_copy_long(g, 0xf1b104, 0x3000);
    emit_copy_long(g, 0xf1b108, 0x3004);
    emit(g, 0x4e72); emit(g, 0x2700);             /* STOP #$2700 */
}

static jw_machine *create(uint32_t profile)
{
    const jw_config config = {JW_API_VERSION, profile};
    jw_machine *machine = NULL;
    return jw_machine_create(&config, &machine) == JW_OK ? machine : NULL;
}

static int load(jw_machine *machine, guest *g)
{
    const size_t size = finish_image(g);
    return jw_machine_load(machine, g->bytes, size) == JW_OK;
}

/* Advance in calls of `budget` steps until the machine reports waiting. */
static int run_to_waiting(jw_machine *machine, uint32_t budget)
{
    jw_advance_result result;
    for (unsigned call = 0; call < 100000; ++call) {
        if (jw_machine_advance(machine, budget, &no_input, &result) != JW_OK) return 0;
        if (result.stop_reason == JW_STOP_WAITING) return 1;
    }
    return 0;
}

static int ram_long_is(const jw_machine *machine, uint32_t address, uint32_t expected)
{
    uint8_t bytes[4], wanted[4];
    size_t copied = 0;
    put_be(wanted, 4, expected);
    return jw_machine_read_ram(machine, address, bytes, 4, &copied) == JW_OK && copied == 4 &&
        !memcmp(bytes, wanted, 4);
}

static int polling_guest(void)
{
    static guest g;
    jw_machine *machine = create(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    build_polling(&g);
    CHECK(machine && load(machine, &g));
    CHECK(run_to_waiting(machine, JW_MAX_WORK_STEPS));
    CHECK(ram_long_is(machine, 0x3000, SUM_RESULT) && ram_long_is(machine, 0x3004, SUM_COUNT));
    CHECK(!machine->dsp.go);
    jw_machine_destroy(machine);
    return 0;
}

int main(void)
{
    if (polling_guest()) return 1;
    return 0;
}
