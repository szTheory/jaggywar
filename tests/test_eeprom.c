/* Guest regressions for the cartridge EEPROM. Every program is original,
 * straight-line synthetic handoff content: one instruction per chip action, so
 * a test can step to an exact instruction and sample the data line. Row ids
 * name the rows of the table in docs/native-contract.md, "Cartridge EEPROM". */
#include "cpu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        exit(1); \
    } \
} while (0)

/* The condition is the observation of the row's behavior. */
#define CHECK_ROW(id, condition) check_row((id), !!(condition), __LINE__, #condition)

static void check_row(const char *id, int held, int line, const char *condition)
{
    static char passed[64][8];
    static unsigned count;
    unsigned i;
    if (!held) {
        fprintf(stderr, "%s:%d: row %s: %s\n", __FILE__, line, id, condition);
        exit(1);
    }
    for (i = 0; i < count; ++i)
        if (!strcmp(passed[i], id)) return;
    CHECK(count < 64 && strlen(id) < sizeof(passed[0]));
    strcpy(passed[count++], id);
    printf("row %s\n", id);
}

/* Commands as nine bits: start bit, two opcode bits, six address bits. */
#define EWEN 0x130u
#define WRITE_AT(a) (0x140u | (a))
#define READ_AT(a) (0x180u | (a))
/* Comfortably longer than the busy time. */
#define WAIT_TICKS 1100u

static uint8_t *content;
static jw_machine *machine;
static size_t code_bytes, emitted, executed;

static void begin(void)
{
    memset(content, 0, JW_HANDOFF_CONTENT_BYTES);
    memcpy(content, "JWH1", 4);
    store_be(content + 4 + 4, 4, UINT32_C(0xffffffff));      /* D1 */
    store_be(content + 36, 4, UINT32_C(0xf14800));           /* A0 */
    store_be(content + 64, 4, 64);                           /* SP */
    store_be(content + 72, 4, JW_HANDOFF_ROM_BASE);          /* PC */
    store_be(content + 76, 4, 0x2700);                       /* SR */
    store_be(content + JW_HANDOFF_HEADER_BYTES, 4, 64);
    store_be(content + JW_HANDOFF_HEADER_BYTES + 4, 4, JW_HANDOFF_ROM_BASE);
    code_bytes = emitted = executed = 0;
}

/* The emitters return the ordinal of the instruction, counted from 1. */
static size_t emit(const uint16_t *words, size_t count)
{
    uint8_t *rom = content + JW_HANDOFF_HEADER_BYTES + JW_ARENA_BYTES;
    size_t i;
    for (i = 0; i < count; ++i, code_bytes += 2)
        store_be(rom + code_bytes, 2, words[i]);
    return ++emitted;
}
static size_t op_word(uint16_t op) { return emit(&op, 1); }
static size_t op_absolute(uint16_t op, uint32_t address)
{
    const uint16_t words[3] = {op, (uint16_t)(address >> 16), (uint16_t)address};
    return emit(words, 3);
}
/* MOVE.W #value,abs.L */
static size_t move_immediate(uint16_t value, uint32_t address)
{
    const uint16_t words[4] = {0x33fc, value, (uint16_t)(address >> 16), (uint16_t)address};
    return emit(words, 4);
}
static size_t pulse(void) { return op_absolute(0x4a79, 0xf15000); }          /* TST.W */
static size_t read_clock(void) { return op_absolute(0x4a79, 0xf14800); }     /* TST.W */
static size_t read_clock_move(void) { return op_absolute(0x3239, 0xf14800); }/* MOVE.W to D1 */
static size_t sample(void) { return op_absolute(0x3039, 0xf14000); }         /* MOVE.W to D0 */
static void wait_ready(void)
{
    unsigned i;
    for (i = 0; i < WAIT_TICKS; ++i) op_word(0x4e71);                        /* NOP */
}
static void send(uint32_t bits, unsigned count)
{
    while (count--) move_immediate((uint16_t)(bits >> count & 1u), 0xf14800);
}

static void load(void)
{
    CHECK(jw_machine_load_cartridge_handoff(machine, content, JW_HANDOFF_CONTENT_BYTES) == JW_OK);
    executed = 0;
}
/* Retire instructions up to and including `ordinal`. */
static jw_state run_to(size_t ordinal)
{
    const jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_state state;
    CHECK(ordinal >= executed);
    CHECK(jw_machine_advance(machine, (uint32_t)(ordinal - executed), &input, &result) == JW_OK);
    CHECK(result.retired_instructions == ordinal - executed);
    executed = ordinal;
    CHECK(jw_machine_inspect(machine, &state) == JW_OK);
    return state;
}
static unsigned data_out(size_t ordinal) { return run_to(ordinal).d[0] & 1u; }

/* Enable writing, write one word, wait out busy and read it back. */
static void round_trip(void)
{
    const uint32_t word = 0xa5c3, address = 5;
    size_t busy, ready, dummy, bit[16];
    uint32_t read = 0;
    unsigned i;

    begin();
    pulse(); send(EWEN, 9);
    pulse(); send(WRITE_AT(address), 9); send(word, 16);
    pulse(); busy = sample();
    wait_ready(); ready = sample();
    pulse(); send(READ_AT(address), 9); dummy = sample();
    for (i = 0; i < 16; ++i) {
        /* One clock goes through the MOVE decoder: it advances one bit too. */
        if (i == 3) read_clock_move(); else read_clock();
        bit[i] = sample();
    }
    load();

    CHECK_ROW("EE-B1", data_out(busy) == 0);
    CHECK_ROW("EE-B1", data_out(ready) == 1);
    CHECK_ROW("EE-C3", data_out(dummy) == 0);
    for (i = 0; i < 16; ++i) read = read << 1 | data_out(bit[i]);
    CHECK_ROW("EE-C3", read == word);
}

int main(void)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    content = malloc(JW_HANDOFF_CONTENT_BYTES);
    CHECK(content != NULL);
    CHECK(jw_machine_create(&config, &machine) == JW_OK);
    round_trip();
    jw_machine_destroy(machine);
    free(content);
    return 0;
}
