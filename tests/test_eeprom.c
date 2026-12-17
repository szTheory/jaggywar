/* Guest regressions for the cartridge EEPROM. Every program is original,
 * straight-line synthetic handoff content: one instruction per chip action, so
 * a test can step to an exact instruction and sample the data line. Row ids
 * name the rows of the table in docs/native-contract.md, "Cartridge EEPROM". */
#include "cpu.h"
#include "machine_compare.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* 2 in a control run, where exit 1 is reserved for the rejected expectation. */
static int setup_status = 1;

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        exit(setup_status); \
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
#define ERASE_AT(a) (0x1c0u | (a))
/* The don't-care bits are set to show that they are ignored. */
#define EWDS 0x10au
#define ERAL 0x125u
#define WRAL 0x11au
#define MAX_SAMPLES 512u
/* Comfortably longer than the busy time. */
#define WAIT_TICKS 1100u

static uint8_t *content;
static jw_machine *machine;
static size_t code_bytes, emitted, executed;
static jw_input held;
/* Every sample instruction is recorded; run() fills in what each one saw. */
static size_t sample_at[MAX_SAMPLES];
static unsigned observed[MAX_SAMPLES], samples;

static void begin(void)
{
    memset(content, 0, JW_HANDOFF_CONTENT_BYTES);
    memcpy(content, "JWH1", 4);
    store_be(content + 4 + 4, 4, UINT32_C(0xffffffff));      /* D1 */
    store_be(content + 4 + 8, 4, UINT32_C(0xffffffff));      /* D2 */
    store_be(content + 4 + 12, 4, 1);                        /* D3 */
    store_be(content + 36, 4, UINT32_C(0xf14800));           /* A0 */
    store_be(content + 40, 4, JW_HANDOFF_ROM_BASE);          /* A1 */
    store_be(content + 64, 4, 64);                           /* SP */
    store_be(content + 72, 4, JW_HANDOFF_ROM_BASE);          /* PC */
    store_be(content + 76, 4, 0x2700);                       /* SR */
    store_be(content + JW_HANDOFF_HEADER_BYTES, 4, 64);
    store_be(content + JW_HANDOFF_HEADER_BYTES + 4, 4, JW_HANDOFF_ROM_BASE);
    code_bytes = emitted = executed = 0;
    samples = 0;
    memset(&held, 0, sizeof(held));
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
static unsigned sample(void)                                                  /* MOVE.W to D0 */
{
    CHECK(samples < MAX_SAMPLES);
    sample_at[samples] = op_absolute(0x3039, 0xf14000);
    return samples++;
}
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
    jw_advance_result result;
    jw_state state;
    CHECK(ordinal >= executed);
    CHECK(jw_machine_advance(machine, (uint32_t)(ordinal - executed), &held, &result) == JW_OK);
    CHECK(result.retired_instructions == ordinal - executed);
    executed = ordinal;
    CHECK(jw_machine_inspect(machine, &state) == JW_OK);
    return state;
}
static unsigned data_out(size_t ordinal) { return run_to(ordinal).d[0] & 1u; }

static void run(void)
{
    unsigned i;
    load();
    for (i = 0; i < samples; ++i) observed[i] = data_out(sample_at[i]);
    run_to(emitted);
}

static void command(uint32_t bits) { pulse(); send(bits, 9); }
/* One programming command and its pulse, then a sample at once and one after
 * the busy time. Returns the first of the two samples. `data` is sent when
 * `with_data` is set. */
static unsigned program(uint32_t bits, int with_data, uint32_t data)
{
    unsigned first;
    command(bits);
    if (with_data) send(data, 16);
    pulse();
    first = sample();
    wait_ready();
    sample();
    return first;
}
static unsigned write_word(uint32_t address, uint32_t data) { return program(WRITE_AT(address), 1, data); }
static int was_busy(unsigned first) { return observed[first] == 0 && observed[first + 1] == 1; }
static int never_busy(unsigned first) { return observed[first] == 1 && observed[first + 1] == 1; }
/* READ: the dummy sample and one sample per data bit. */
static unsigned read_back(uint32_t address)
{
    unsigned first, i;
    command(READ_AT(address));
    first = sample();
    for (i = 0; i < 16; ++i) {
        read_clock();
        sample();
    }
    return first;
}
static uint32_t word_at(unsigned first)
{
    uint32_t value = 0;
    unsigned i;
    CHECK(observed[first] == 0);
    for (i = 1; i <= 16; ++i) value = value << 1 | observed[first + i];
    return value;
}
static int all_cells(uint16_t value)
{
    unsigned i;
    for (i = 0; i < JW_EEPROM_WORDS; ++i)
        if (machine->eeprom_cells[i] != value) return 0;
    return 1;
}

/* Enable writing, write one word, wait out busy and read it back. */
static void round_trip(void)
{
    const uint32_t word = 0xa5c3, address = 5;
    size_t busy, ready, dummy, bit[16];
    uint32_t value = 0;
    unsigned i;

    begin();
    command(EWEN);
    command(WRITE_AT(address)); send(word, 16);
    pulse(); busy = sample_at[sample()];
    wait_ready(); ready = sample_at[sample()];
    command(READ_AT(address)); dummy = sample_at[sample()];
    for (i = 0; i < 16; ++i) {
        /* One clock goes through the MOVE decoder: it advances one bit too. */
        if (i == 3) read_clock_move(); else read_clock();
        bit[i] = sample_at[sample()];
    }
    load();

    CHECK_ROW("EE-B1", data_out(busy) == 0);
    CHECK_ROW("EE-B1", data_out(ready) == 1);
    CHECK_ROW("EE-C3", data_out(dummy) == 0);
    for (i = 0; i < 16; ++i) value = value << 1 | data_out(bit[i]);
    CHECK_ROW("EE-C3", value == word);
}

/* ERASE, ERAL and WRAL, and words that stay independent. */
static void erase_and_write_all(void)
{
    unsigned first, last, neighbour, gone, next, other;

    begin();
    command(EWEN);
    first = write_word(0, 0x0001);
    last = write_word(63, 0x8000);
    write_word(62, 0x1234);
    other = write_word(5, 0xa5c3);
    write_word(5, 0x5a3c);
    neighbour = read_back(5);
    gone = program(ERASE_AT(63), 0, 0);
    run();
    CHECK_ROW("EE-C9", was_busy(first) && was_busy(last) && was_busy(other));
    CHECK_ROW("EE-C9", word_at(neighbour) == 0x5a3c);
    /* 40 is 5 with its six address bits reversed. */
    CHECK_ROW("EE-C2", machine->eeprom_cells[5] == 0x5a3c && machine->eeprom_cells[40] == 0xffff);
    CHECK_ROW("EE-C10", was_busy(gone) && machine->eeprom_cells[63] == 0xffff);
    CHECK_ROW("EE-C10", machine->eeprom_cells[62] == 0x1234 && machine->eeprom_cells[0] == 0x0001);

    begin();
    command(EWEN);
    write_word(0, 0x0001);
    write_word(63, 0x8000);
    first = read_back(0);
    last = read_back(63);
    run();
    CHECK_ROW("EE-C1", word_at(first) == 0x0001 && word_at(last) == 0x8000);
    CHECK_ROW("EE-C1", JW_EEPROM_WORDS == 64 && machine->eeprom_cells[1] == 0xffff);

    begin();
    command(EWEN);
    write_word(0, 0x0001);
    write_word(63, 0x8000);
    gone = program(ERAL, 0, 0);
    next = read_back(63);
    run();
    CHECK_ROW("EE-C11", was_busy(gone) && word_at(next) == 0xffff && all_cells(0xffff));

    begin();
    command(EWEN);
    write_word(7, 0x0001);
    gone = program(WRAL, 1, 0xbeef);
    next = read_back(42);
    run();
    CHECK_ROW("EE-C11", was_busy(gone) && word_at(next) == 0xbeef && all_cells(0xbeef));
}

/* The write-enable latch: clear at power-up and after EWDS. */
static void write_enable(void)
{
    unsigned write, erase, erase_all, write_all, zero, one, unchanged;
    size_t last;

    begin();
    unchanged = read_back(1);
    write = write_word(1, 0x2222);
    zero = read_back(1);
    run();
    CHECK_ROW("EE-C14", word_at(unchanged) == 0xffff);
    CHECK_ROW("EE-C15", never_busy(write) && word_at(zero) == 0xffff && all_cells(0xffff));

    begin();
    command(EWEN);
    write_word(0, 0x1111);
    write_word(1, 0x2222);
    command(EWDS);
    write = write_word(0, 0x3333);
    erase = program(ERASE_AT(1), 0, 0);
    erase_all = program(ERAL, 0, 0);
    write_all = program(WRAL, 1, 0x4444);
    zero = read_back(0);
    one = read_back(1);
    run();
    CHECK_ROW("EE-C13", never_busy(write) && never_busy(erase));
    CHECK_ROW("EE-C13", never_busy(erase_all) && never_busy(write_all));
    CHECK_ROW("EE-C13", machine->eeprom_cells[2] == 0xffff);
    CHECK_ROW("EE-C14", word_at(zero) == 0x1111 && word_at(one) == 0x2222);
    CHECK_ROW("EE-C7", !machine->devices.eeprom.write_enabled);

    begin();
    pulse(); send(0x13f >> 1, 8);
    send(1, 1); last = emitted;
    load();
    run_to(last - 1);
    CHECK_ROW("EE-C7", !machine->devices.eeprom.write_enabled);
    run_to(last);
    CHECK_ROW("EE-C7", machine->devices.eeprom.write_enabled);

    /* EWDS too takes effect on its ninth clock, before any pulse. */
    begin();
    command(EWEN);
    pulse(); send(EWDS >> 1, 8);
    send(EWDS & 1u, 1); last = emitted;
    load();
    run_to(last - 1);
    CHECK_ROW("EE-C7", machine->devices.eeprom.write_enabled);
    run_to(last);
    CHECK_ROW("EE-C7", !machine->devices.eeprom.write_enabled);
}

/* The strobe forms, DO, and pulses that are legal everywhere. */
static void strobes(void)
{
    static const uint16_t values[] = {0xfffe, 0xffff};
    unsigned idle, selected, mid_command, armed, busy, after, first, dropped, i;
    size_t move_select, move_clock;
    jw_state state;

    /* Only bit 0 of a clock write is data. */
    begin();
    command(EWEN);
    pulse();
    for (i = 9; i--;) move_immediate(values[WRITE_AT(9) >> i & 1u], 0xf14800);
    for (i = 16; i--;) move_immediate(values[0x0ff0u >> i & 1u], 0xf14800);
    pulse(); wait_ready();
    first = read_back(9);
    run();
    CHECK_ROW("EE-W1", word_at(first) == 0x0ff0);

    begin();
    move_select = op_absolute(0x3239, 0xf15000);             /* MOVE.W to D1 */
    send(READ_AT(0), 9);
    move_clock = op_absolute(0x3439, 0xf14800);              /* MOVE.W to D2 */
    move_immediate(0, 0xf15000);
    send(EWEN, 9);
    load();
    state = run_to(move_select);
    CHECK_ROW("EE-W3", state.d[1] == UINT32_C(0xffff0000));
    state = run_to(move_clock);
    CHECK_ROW("EE-W2", state.d[2] == UINT32_C(0xffff0000) && machine->devices.eeprom.bits == 1);
    run_to(emitted);
    CHECK_ROW("EE-W3", machine->devices.eeprom.write_enabled);

    /* The stop form of the recorded run, TST.W d16(A0), and register writes
     * and reads through (A0). */
    begin();
    for (i = 0; i < 2; ++i) {
        const uint32_t bits = i ? WRITE_AT(3) : EWEN;
        unsigned n;
        const uint16_t select[2] = {0x4a68, 0x0800};
        emit(select, 2);
        for (n = 9; n--;) op_word(bits >> n & 1u ? 0x3083 : 0x3084);    /* MOVE.W D3/D4,(A0) */
    }
    for (i = 16; i--;) op_word(0x8001u >> i & 1u ? 0x3083 : 0x3084);
    { const uint16_t select[2] = {0x4a68, 0x0800}; emit(select, 2); }
    wait_ready();
    command(READ_AT(3));
    first = sample();
    for (i = 0; i < 16; ++i) {
        op_word(0x4a50);                                                /* TST.W (A0) */
        sample();
    }
    run();
    CHECK_ROW("EE-W3", word_at(first) == 0x8001);

    /* DO stays high outside busy time and read-out; the joystick output
     * enable does not matter. */
    begin();
    idle = sample();
    pulse(); selected = sample();
    send(EWEN >> 4, 5); mid_command = sample();
    command(EWEN);
    command(WRITE_AT(2)); send(0, 16); armed = sample();
    move_immediate(0x8000, 0xf14000);
    pulse(); busy = sample();
    wait_ready(); after = sample();
    run();
    CHECK_ROW("EE-B4", observed[idle] && observed[selected] && observed[mid_command] && observed[armed]);
    CHECK_ROW("EE-W4", observed[busy] == 0 && observed[after] == 1);

    /* Idle, repeated, mid-command, mid-data and busy pulses. */
    begin();
    pulse(); pulse(); pulse();
    send(EWEN >> 4, 5);
    pulse(); pulse();
    dropped = write_word(4, 0x1111);
    command(EWEN);
    command(WRITE_AT(4)); send(0x2222 >> 6, 10);
    pulse(); idle = sample();
    command(WRITE_AT(6)); send(0x6666, 16);
    pulse();
    pulse(); busy = sample();
    wait_ready(); after = sample();
    run();
    CHECK_ROW("EE-S1", never_busy(dropped) && observed[idle] == 1);
    CHECK_ROW("EE-S1", machine->eeprom_cells[4] == 0xffff);
    CHECK_ROW("EE-B3", observed[busy] == 0 && observed[after] == 1 && machine->eeprom_cells[6] == 0x6666);
}

/* One sample by instruction number JW_EEPROM_BUSY_TICKS after the pulse and one
 * by the next instruction. */
static void busy_edges(void)
{
    unsigned first, last, ready, i;
    size_t programmed;

    begin();
    command(EWEN);
    command(WRITE_AT(8)); send(1, 16);
    programmed = pulse();
    first = sample();
    for (i = 0; i < JW_EEPROM_BUSY_TICKS - 2u; ++i) op_word(0x4e71);         /* NOP */
    last = sample();
    ready = sample();
    CHECK(sample_at[last] == programmed + JW_EEPROM_BUSY_TICKS);
    CHECK(sample_at[ready] == sample_at[last] + 1);
    run();
    /* The jagdox poll loop gives up after 15600 instructions. */
    CHECK_ROW("EE-B2", JW_EEPROM_BUSY_TICKS == 1000 && JW_EEPROM_BUSY_TICKS < 15600);
    CHECK_ROW("EE-B2", observed[first] == 0 && observed[last] == 0);
    CHECK_ROW("EE-B2", observed[ready] == 1);
}

/* A guest may pulse while it polls: ready still comes at the same instruction. */
static void pulse_while_busy(void)
{
    unsigned last, ready, i;
    size_t programmed;

    begin();
    command(EWEN);
    command(WRITE_AT(8)); send(1, 16);
    programmed = pulse();
    for (i = 0; i < JW_EEPROM_BUSY_TICKS / 2u; ++i) op_word(0x4e71);         /* NOP */
    pulse();
    while (emitted + 1 < programmed + JW_EEPROM_BUSY_TICKS) op_word(0x4e71);
    last = sample();
    ready = sample();
    CHECK(sample_at[last] == programmed + JW_EEPROM_BUSY_TICKS);
    run();
    CHECK_ROW("EE-B3", observed[last] == 0 && observed[ready] == 1);
}

/* The chip drives bit 0 only: the rest of the word is still the pad matrix. */
static void joystick_word(void)
{
    unsigned idle, busy;

    begin();
    held.pads[0] = JW_PAD_UP;
    /* Output enabled, rows 0 and 2 of the first pad selected. */
    move_immediate(0x80fa, 0xf14000);
    command(EWEN); command(WRITE_AT(0)); send(0, 16);
    idle = sample();
    pulse(); busy = sample();
    load();
    CHECK_ROW("EE-W4", (run_to(sample_at[idle]).d[0] & 0xffffu) == 0xfefbu);
    CHECK_ROW("EE-W4", (run_to(sample_at[busy]).d[0] & 0xffffu) == 0xfefau);
}

/* The listed forms that read a strobe, beyond MOVE to a data register, TST and
 * DIVS. Each must clock exactly once: the word starts 1, 0, so the data line is
 * 1 only after one clock and 0 after the next. A0 holds the clock strobe and A1
 * a free RAM address. */
static void accepted_forms(void)
{
    static const struct { uint16_t words[5]; size_t count; } forms[] = {
        {{0x0c68, 0x0000, 0x0000}, 3},                  /* CMPI.W #0,0(A0) */
        {{0x44f9, 0x00f1, 0x4800}, 3},                  /* MOVE abs.L,CCR */
        {{0x46f9, 0x00f1, 0x4800}, 3},                  /* MOVE abs.L,SR */
        {{0x49b9, 0x00f1, 0x4800}, 3},                  /* CHK.W abs.L,D4 */
        {{0x3210}, 1},                                  /* MOVE.W (A0),D1 */
        {{0x32d8}, 1},                                  /* MOVE.W (A0)+,(A1)+ to RAM */
        {{0x8879, 0x00f1, 0x4800}, 3},                  /* OR.W abs.L,D4 */
        {{0xc879, 0x00f1, 0x4800}, 3},                  /* AND.W abs.L,D4 */
        {{0xc9f9, 0x00f1, 0x4800}, 3},                  /* MULS.W abs.L,D4 */
        {{0xc8e8, 0x0000}, 2},                          /* MULU.W 0(A0),D4 */
        {{0xd868, 0x0000}, 2},                          /* ADD.W 0(A0),D4 */
        {{0x9858}, 1},                                  /* SUB.W (A0)+,D4 */
    };
    size_t i;
    for (i = 0; i < sizeof(forms) / sizeof(forms[0]); ++i) {
        unsigned once, twice;
        begin();
        store_be(content + 40, 4, 0x1000);
        command(EWEN);
        write_word(0, 0x8000);
        command(READ_AT(0));
        emit(forms[i].words, forms[i].count);
        once = sample();
        read_clock();
        twice = sample();
        run();
        if (observed[once] != 1 || observed[twice] != 0)
            fprintf(stderr, "strobe form %04x\n", (unsigned)forms[i].words[0]);
        CHECK_ROW("EE-W7", observed[once] == 1 && observed[twice] == 0);
    }
}

/* The program built so far, then one instruction that must fault at `address`
 * and leave the whole machine, the chip included, as it was. */
static void expect_refused(const char *id, jw_fault fault, uint32_t address,
                           const uint16_t *words, size_t count)
{
    const size_t prior = emitted, offset = code_bytes;
    const jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_state state;
    jw_machine *before = malloc(sizeof(*before));
    CHECK(before != NULL);
    emit(words, count);
    load();
    run_to(prior);
    memcpy(before, machine, sizeof(*before));
    CHECK_ROW(id, jw_machine_advance(machine, 1, &input, &result) == JW_GUEST_FAULT);
    CHECK(jw_machine_inspect(machine, &state) == JW_OK);
    CHECK_ROW(id, state.fault == (uint32_t)fault && state.fault_address == address);
    CHECK_ROW(id, state.fault_pc == JW_HANDOFF_ROM_BASE + offset);
    before->state.fault = state.fault;
    before->state.fault_pc = state.fault_pc;
    before->state.fault_address = state.fault_address;
    before->state.fault_opcode = state.fault_opcode;
    before->state.fault_opcode_valid = state.fault_opcode_valid;
    CHECK_ROW(id, same_machine(before, machine));
    free(before);
}
static void expect_fault(const char *id, uint32_t address, const uint16_t *words, size_t count)
{
    expect_refused(id, JW_FAULT_ADDRESS, address, words, count);
}
static void fault_absolute(const char *id, uint16_t op, uint32_t address)
{
    const uint16_t words[3] = {op, (uint16_t)(address >> 16), (uint16_t)address};
    expect_fault(id, address, words, 3);
}
static void fault_read_clock(const char *id) { fault_absolute(id, 0x4a79, 0xf14800); }
static void fault_write_clock(const char *id, uint16_t value)
{
    const uint16_t words[4] = {0x33fc, value, 0x00f1, 0x4800};
    expect_fault(id, 0xf14800, words, 4);
}
static void fault_both_clocks(const char *id)
{
    const size_t prior = emitted, offset = code_bytes;
    fault_read_clock(id);
    emitted = prior;
    code_bytes = offset;
    fault_write_clock(id, 1);
}

static void refused_accesses(void)
{
    static const struct { uint16_t op; uint32_t address; } wrong[] = {
        {0x4a39, 0xf14800}, {0x4a39, 0xf15000},     /* TST.B */
        {0x4ab9, 0xf14800}, {0x4ab9, 0xf15000},     /* TST.L */
        {0x4a79, 0xf14802}, {0x4a79, 0xf14ffe}, {0x4a79, 0xf15002}, {0x4a79, 0xf15ffe},
        {0x13c3, 0xf14800}, {0x13c3, 0xf15000},     /* MOVE.B D3 */
    };
    size_t i;

    /* Each case starts where a correct clock would be legal: read-out for the
     * reads, a pulse for the writes, whose D3 supplies DI = 1. */
    for (i = 0; i < sizeof(wrong) / sizeof(wrong[0]); ++i) {
        begin();
        if (wrong[i].op == 0x13c3) pulse();
        else command(READ_AT(0));
        fault_absolute("EE-W5", wrong[i].op, wrong[i].address);
    }
    {
        const uint16_t longword[5] = {0x23fc, 0, 1, 0x00f1, 0x4800};
        const uint16_t other[4] = {0x33fc, 1, 0x00f1, 0x4802};
        begin(); pulse(); expect_fault("EE-W5", 0xf14800, longword, 5);
        begin(); pulse(); expect_fault("EE-W5", 0xf14802, other, 4);
    }

    /* Word forms that require RAM. After a start bit a 0 bit is a legal clock,
     * and a pulse is always legal. */
    {
        static const uint16_t ram_only[] = {
            0x4279,     /* CLR.W abs.L */
            0x40f9,     /* MOVE SR,abs.L */
            0x8779,     /* OR.W D3,abs.L */
        };
        for (i = 0; i < sizeof(ram_only) / sizeof(ram_only[0]); ++i) {
            begin(); pulse(); send(1, 1); fault_absolute("EE-W7", ram_only[i], 0xf14800);
            begin(); fault_absolute("EE-W7", ram_only[i], 0xf15000);
        }
    }

    begin(); command(READ_AT(0)); fault_write_clock("EE-C4", 1);
    begin(); command(READ_AT(0)); read_clock(); read_clock(); fault_write_clock("EE-C4", 0);

    begin(); pulse(); fault_read_clock("EE-C5");
    begin(); pulse(); send(1, 1); fault_read_clock("EE-C5");
    begin(); command(WRITE_AT(0)); fault_read_clock("EE-C5");
    begin(); command(WRITE_AT(0)); send(0, 15); fault_read_clock("EE-C5");

    begin(); command(READ_AT(0));
    for (i = 0; i < 16; ++i) read_clock();
    fault_both_clocks("EE-C6");

    begin(); command(EWEN); fault_both_clocks("EE-C8");
    begin(); command(EWDS); fault_both_clocks("EE-C8");

    begin(); command(EWEN); command(WRITE_AT(0)); send(0, 16); fault_both_clocks("EE-C12");
    begin(); command(EWEN); command(ERASE_AT(0)); fault_both_clocks("EE-C12");
    begin(); command(EWEN); command(ERAL); fault_both_clocks("EE-C12");
    begin(); command(EWEN); command(WRAL); send(0, 16); fault_both_clocks("EE-C12");
    begin(); command(WRITE_AT(0)); send(0, 16); fault_both_clocks("EE-C12");

    begin(); fault_both_clocks("EE-S2");
    begin(); pulse(); fault_write_clock("EE-S3", 0);

    begin(); command(EWEN); command(WRITE_AT(0)); send(0, 16); pulse(); fault_both_clocks("EE-B3");

    /* One instruction's strobes apply in order. After a start bit, the source
     * pulse of MOVE.W (A0)+,(A1)+ returns the chip to the start position, where
     * the DI = 0 of the destination is refused; without the pulse that clock
     * would be a legal command bit. */
    begin();
    store_be(content + 36, 4, UINT32_C(0xf15000));
    store_be(content + 40, 4, UINT32_C(0xf14800));
    pulse(); send(1, 1);
    {
        const uint16_t copy = 0x32d8;
        expect_fault("EE-S3", 0xf14800, &copy, 1);
    }

    /* MOVE.W (A0)+,(A1)+ clocks a data bit out, then cannot write ROM. */
    begin(); command(READ_AT(0));
    {
        const uint16_t copy = 0x32d8;
        expect_fault("EE-L4", JW_HANDOFF_ROM_BASE, &copy, 1);
    }
    /* The same copy with A0 on the select strobe pulses an armed, enabled WRITE
     * before it faults, so no programming may start. */
    begin();
    store_be(content + 36, 4, UINT32_C(0xf15000));
    command(EWEN); command(WRITE_AT(0)); send(0, 16);
    {
        const uint16_t copy = 0x32d8;
        expect_fault("EE-L4", JW_HANDOFF_ROM_BASE, &copy, 1);
    }
}

/* DIVS.W with the clock strobe as divisor: the read returns 0, so it takes
 * vector 5. The read clock is committed with the delivery, and not without it. */
static void divide_by_the_strobe(void)
{
    const uint16_t divide[3] = {0x89f9, 0x00f1, 0x4800};                    /* DIVS.W abs.L,D4 */
    uint8_t *vector = content + JW_HANDOFF_HEADER_BYTES + 5 * 4;
    size_t divided;
    unsigned next;
    jw_state state;

    /* 0x4000: D15 is 0 and D14 is 1, so the next clock shows that one was used. */
    begin();
    command(EWEN);
    write_word(0, 0x4000);
    command(READ_AT(0));
    divided = emit(divide, 3);
    store_be(vector, 4, JW_HANDOFF_ROM_BASE + (uint32_t)code_bytes);        /* the handler follows */
    read_clock();
    next = sample();
    load();
    state = run_to(divided);
    CHECK_ROW("EE-L4", state.pc == be32(vector) && state.sp == 64 - 6);
    CHECK_ROW("EE-L4", machine->devices.eeprom.bits == 1 && jw_eeprom_do(&machine->devices.eeprom) == 0);
    CHECK_ROW("EE-L4", data_out(sample_at[next]) == 1 && machine->devices.eeprom.bits == 2);

    /* An odd handler address cannot be delivered. */
    begin();
    command(EWEN);
    write_word(0, 0x4000);
    command(READ_AT(0));
    store_be(vector, 4, 1);
    expect_refused("EE-L4", JW_FAULT_EXCEPTION_DELIVERY, 1, divide, 3);
}

/* Loads that must be refused keep the cells and the rest of the machine. */
static void direct_image(uint8_t *image, uint32_t profile, uint16_t op, uint32_t address);

static void refused_loads(void)
{
    uint8_t image[32 + 2] = {'J', 'G', 'D', '1', 0, 1, 0, 32};
    jw_machine *before = malloc(sizeof(*before));
    CHECK(before != NULL);
    memcpy(before, machine, sizeof(*before));

    CHECK_ROW("EE-L1", jw_machine_load_cartridge_handoff(machine, content,
                           JW_HANDOFF_CONTENT_BYTES - 1) == JW_MALFORMED_CONTENT);
    content[0] = 'X';
    CHECK_ROW("EE-L1", jw_machine_load_cartridge_handoff(machine, content,
                           JW_HANDOFF_CONTENT_BYTES) == JW_UNSUPPORTED_FORMAT);
    content[0] = 'J';
    content[75] |= 1;                                                        /* odd PC */
    CHECK_ROW("EE-L1", jw_machine_load_cartridge_handoff(machine, content,
                           JW_HANDOFF_CONTENT_BYTES) == JW_MALFORMED_CONTENT);
    content[75] &= 0xfe;
    store_be(image + 8, 4, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD);
    CHECK_ROW("EE-L1", jw_machine_load(machine, image, sizeof(image)) == JW_UNSUPPORTED_PROFILE);
    image[0] = 'X';
    CHECK_ROW("EE-L1", jw_machine_load(machine, image, sizeof(image)) == JW_UNSUPPORTED_FORMAT);
    {
        /* Refused by the last admission check: no initial stack. */
        uint8_t last[32 + 8];
        direct_image(last, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, 0x4e71, 0);
        store_be(last + 20, 4, 0);
        CHECK_ROW("EE-L1", jw_machine_load(machine, last, sizeof(last)) == JW_MALFORMED_CONTENT);
    }

    CHECK_ROW("EE-L1", machine->eeprom_cells[5] == 0xa5c3 && same_machine(before, machine));
    free(before);
}

static void direct_image(uint8_t *image, uint32_t profile, uint16_t op, uint32_t address)
{
    memcpy(image, "JGD1", 4);
    store_be(image + 4, 2, 1);
    store_be(image + 6, 2, 32);
    store_be(image + 8, 4, profile);
    store_be(image + 12, 4, 0x1000);
    store_be(image + 16, 4, 0x1000);
    store_be(image + 20, 4, 0x2000);
    store_be(image + 24, 4, 8);
    store_be(image + 28, 4, 0);
    store_be(image + 32, 2, op);
    store_be(image + 34, 4, address);
    store_be(image + 38, 2, 0x4e71);
}

/* Profiles 1 to 4 have no EEPROM: both strobes fault and DO is the pull-up. */
static void other_profiles(void)
{
    static const uint32_t addresses[] = {0xf14800, 0xf15000, 0xf14000};
    const jw_input input = {{0, 0}};
    uint32_t profile;
    unsigned i;

    for (profile = JW_PROFILE_DIAGNOSTIC_NTSC; profile < JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM; ++profile) {
        const jw_config config = {JW_API_VERSION, profile};
        jw_machine *other;
        CHECK(jw_machine_create(&config, &other) == JW_OK);
        for (i = 0; i < 3; ++i) {
            uint8_t image[32 + 8];
            jw_advance_result result;
            jw_state state;
            direct_image(image, profile, 0x3039, addresses[i]);              /* MOVE.W abs.L,D0 */
            CHECK(jw_machine_load(other, image, sizeof(image)) == JW_OK);
            (void)jw_machine_advance(other, 1, &input, &result);
            CHECK(jw_machine_inspect(other, &state) == JW_OK);
            if (addresses[i] == 0xf14000)
                CHECK_ROW("EE-W6", state.fault == JW_FAULT_NONE && (state.d[0] & 1u) == 1);
            else
                CHECK_ROW("EE-W6", state.fault == JW_FAULT_ADDRESS && state.fault_address == addresses[i]);
        }
        jw_machine_destroy(other);
    }
}

/* Contents across load and reset, on handoff and direct-loaded machines. */
static void lifecycle(void)
{
    uint8_t image[32 + 8];
    const jw_input input = {{0, 0}};
    jw_advance_result result;
    unsigned before, i;
    size_t programmed;
    uint32_t value = 0;
    jw_state state;

    begin();
    before = read_back(5);
    command(EWEN);
    command(WRITE_AT(5)); send(0xa5c3, 16);
    pulse(); programmed = emitted;
    load();
    CHECK_ROW("EE-L1", all_cells(0xffff));
    run_to(programmed);
    CHECK_ROW("EE-L3", machine->eeprom_cells[5] == 0xa5c3 && machine->devices.eeprom.busy);
    refused_loads();
    CHECK(jw_machine_reset(machine) == JW_OK);
    executed = 0;
    CHECK_ROW("EE-L3", machine->eeprom_cells[5] == 0xa5c3);
    CHECK_ROW("EE-L2", !machine->devices.eeprom.busy && !machine->devices.eeprom.write_enabled &&
                       jw_eeprom_do(&machine->devices.eeprom) == 1);
    CHECK(data_out(sample_at[before]) == 0);
    for (i = 1; i <= 16; ++i) value = value << 1 | data_out(sample_at[before + i]);
    CHECK_ROW("EE-L2", value == 0xa5c3);
    load();
    CHECK_ROW("EE-L1", all_cells(0xffff));

    /* A direct load after a write erases the cells and keeps the chip. */
    load();
    run_to(programmed);
    CHECK(machine->eeprom_cells[5] == 0xa5c3);
    direct_image(image, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, 0x4a79, 0xf15000);
    CHECK(jw_machine_load(machine, image, sizeof(image)) == JW_OK);
    CHECK_ROW("EE-L1", all_cells(0xffff));
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK);
    CHECK(jw_machine_inspect(machine, &state) == JW_OK);
    CHECK_ROW("EE-W6", state.fault == JW_FAULT_NONE && state.retired_instructions == 1);
}

/* What a guest sees after reset, when the run before it left writing enabled
 * and the chip busy. */
static void reset_during_busy(void)
{
    const jw_input input = {{0, 0}};
    jw_advance_result result;
    unsigned first, after_write;
    jw_state state;
    uint8_t *rom;

    begin();
    first = sample();
    command(WRITE_AT(6)); send(0x6666, 16);
    pulse(); after_write = sample();
    command(EWEN);
    command(WRITE_AT(5)); send(0xa5c3, 16);
    pulse();
    run();
    CHECK(machine->devices.eeprom.busy && machine->devices.eeprom.write_enabled);
    CHECK(jw_machine_reset(machine) == JW_OK);
    executed = 0;
    CHECK_ROW("EE-L2", data_out(sample_at[first]) == 1);
    CHECK_ROW("EE-L2", data_out(sample_at[after_write]) == 1);
    CHECK_ROW("EE-L2", machine->eeprom_cells[6] == 0xffff);
    CHECK_ROW("EE-L3", machine->eeprom_cells[5] == 0xa5c3);

    /* Put a read clock where the first sample was: no pulse has come yet. */
    run_to(emitted);
    CHECK(jw_machine_reset(machine) == JW_OK);
    rom = machine->handoff + machine->handoff_header_bytes + JW_ARENA_BYTES;
    store_be(rom, 2, 0x4a79);
    store_be(rom + 2, 4, 0xf14800);
    CHECK_ROW("EE-L2", jw_machine_advance(machine, 1, &input, &result) == JW_GUEST_FAULT);
    CHECK(jw_machine_inspect(machine, &state) == JW_OK);
    CHECK_ROW("EE-L2", state.fault == JW_FAULT_ADDRESS && state.fault_address == 0xf14800);
}

/* The data line after every instruction of the program. */
static void trace(uint8_t *line, size_t capacity)
{
    size_t n;
    unsigned i = 0;
    CHECK(emitted <= capacity);
    for (n = 1; n <= emitted; ++n) {
        const jw_state state = run_to(n);
        line[n - 1] = (uint8_t)jw_eeprom_do(&machine->devices.eeprom);
        if (i < samples && sample_at[i] == n) observed[i++] = state.d[0] & 1u;
    }
    CHECK(i == samples);
}

/* One program that enables, writes, polls and reads back, on a fresh machine
 * and again after reset: the same busy time and, the program writing the word
 * it reads, the same data. */
static void replay(void)
{
    static uint8_t fresh[2048], again[2048];
    static unsigned first_samples[MAX_SAMPLES];
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_machine *const previous = machine;
    unsigned data;

    begin();
    command(EWEN);
    command(WRITE_AT(5)); send(0xa5c3, 16);
    pulse(); sample();
    wait_ready(); sample();
    data = read_back(5);
    CHECK(jw_machine_create(&config, &machine) == JW_OK);
    load();
    trace(fresh, sizeof(fresh));
    CHECK_ROW("EE-B1", observed[0] == 0 && observed[1] == 1 && word_at(data) == 0xa5c3);
    memcpy(first_samples, observed, samples * sizeof(observed[0]));
    CHECK(jw_machine_reset(machine) == JW_OK);
    executed = 0;
    memset(observed, 0, sizeof(observed));
    trace(again, sizeof(again));
    CHECK_ROW("EE-L2", !memcmp(first_samples, observed, samples * sizeof(observed[0])));
    CHECK_ROW("EE-L2", !memcmp(fresh, again, emitted));
    jw_machine_destroy(machine);
    machine = previous;
}

/* A save image whose 64 words all differ, in bytes and as cells. */
static void save_pattern(uint8_t *image, uint16_t *cells, uint16_t salt)
{
    unsigned i;
    for (i = 0; i < JW_EEPROM_WORDS; ++i) {
        const uint16_t word = (uint16_t)((i << 8 | (i ^ 0x5au)) ^ salt);
        store_be(image + 2 * i, 2, word);
        if (cells) cells[i] = word;
    }
}
static jw_status save_import(const uint8_t *image, size_t size)
{
    return jw_machine_media_import(machine, JW_MEDIA_CARTRIDGE_SAVE, image, size);
}
static jw_status save_export(uint8_t *image, size_t capacity, size_t *written)
{
    return jw_machine_media_export(machine, JW_MEDIA_CARTRIDGE_SAVE, image, capacity, written);
}
/* Run the built program, importing `image` once instruction `at` has retired. */
static void run_importing(size_t at, const uint8_t *image)
{
    unsigned i;
    int imported = 0;
    load();
    for (i = 0; i < samples; ++i) {
        if (!imported && sample_at[i] > at) {
            run_to(at);
            CHECK(save_import(image, JW_CARTRIDGE_SAVE_BYTES) == JW_OK);
            imported = 1;
        }
        observed[i] = data_out(sample_at[i]);
    }
    if (!imported) {
        run_to(at);
        CHECK(save_import(image, JW_CARTRIDGE_SAVE_BYTES) == JW_OK);
    }
    run_to(emitted);
}

static void save_layout(void)
{
    uint8_t bytes[JW_CARTRIDGE_SAVE_BYTES + 2], again[JW_CARTRIDGE_SAVE_BYTES];
    size_t written = 0;
    unsigned i;
    int rest_erased = 1;

    begin();
    command(EWEN);
    write_word(0, 0x1234);
    write_word(63, 0xa5c3);
    run();
    memset(bytes, 0x77, sizeof(bytes));
    CHECK_ROW("EE-M1", save_export(bytes, sizeof(bytes), &written) == JW_OK &&
                       written == JW_CARTRIDGE_SAVE_BYTES);
    CHECK_ROW("EE-M1", bytes[0] == 0x12 && bytes[1] == 0x34 && bytes[126] == 0xa5 && bytes[127] == 0xc3);
    for (i = 2; i < 126; ++i) rest_erased &= bytes[i] == 0xff;
    CHECK_ROW("EE-M1", rest_erased && bytes[128] == 0x77 && bytes[129] == 0x77);
    CHECK(jw_machine_reset(machine) == JW_OK);
    executed = 0;
    CHECK_ROW("EE-M1", save_export(again, sizeof(again), &written) == JW_OK &&
                       !memcmp(again, bytes, sizeof(again)));
}

static void save_replaces_cells_only(void)
{
    uint8_t image[JW_CARTRIDGE_SAVE_BYTES];
    uint16_t cells[JW_EEPROM_WORDS];
    jw_machine *before = malloc(sizeof(*before));
    size_t mid_command;

    CHECK(before != NULL);
    begin();
    command(EWEN);
    pulse(); send(WRITE_AT(3) >> 4, 5);
    mid_command = emitted;
    load();
    run_to(mid_command);
    CHECK(machine->devices.eeprom.write_enabled && machine->devices.eeprom.bits);
    memcpy(before, machine, sizeof(*before));
    save_pattern(image, cells, 0);
    CHECK_ROW("EE-M2", save_import(image, sizeof(image)) == JW_OK);
    memcpy(before->eeprom_cells, cells, sizeof(cells));
    CHECK_ROW("EE-M2", same_machine(before, machine));
    free(before);
}

static void save_while_active(void)
{
    uint8_t image[JW_CARTRIDGE_SAVE_BYTES], out[JW_CARTRIDGE_SAVE_BYTES];
    uint16_t cells[JW_EEPROM_WORDS];
    unsigned first, last, ready, old, next, i;
    size_t programmed, at, written;
    int others;
    jw_advance_result result;
    jw_state state;
    const jw_input input = {{0, 0}};

    /* During busy: export holds the new word, ready comes at the same
     * instruction and a READ then returns the imported word. */
    save_pattern(image, cells, 0);
    begin();
    command(EWEN);
    command(WRITE_AT(3)); send(0x1111, 16);
    programmed = pulse();
    first = sample();
    for (i = 0; i < JW_EEPROM_BUSY_TICKS - 2u; ++i) op_word(0x4e71);
    last = sample();
    ready = sample();
    next = read_back(3);
    load();
    run_to(sample_at[first]);
    CHECK_ROW("EE-M3", machine->devices.eeprom.busy &&
                       save_export(out, sizeof(out), &written) == JW_OK &&
                       out[6] == 0x11 && out[7] == 0x11);
    CHECK(sample_at[last] == programmed + JW_EEPROM_BUSY_TICKS);
    run_importing(sample_at[first], image);
    CHECK_ROW("EE-M3", observed[first] == 0 && observed[last] == 0 && observed[ready] == 1);
    CHECK_ROW("EE-M3", word_at(next) == cells[3]);

    /* Mid READ: the latched word finishes, the next READ sees the import. */
    begin();
    command(EWEN);
    write_word(3, 0xa5c3);
    old = read_back(3);
    at = sample_at[old + 5];
    next = read_back(3);
    run_importing(at, image);
    CHECK_ROW("EE-M3", word_at(old) == 0xa5c3 && word_at(next) == cells[3]);

    /* Between an armed WRITE's last data bit and its pulse. */
    begin();
    command(EWEN);
    command(WRITE_AT(4)); send(0x7777, 16);
    at = emitted;
    pulse();
    wait_ready();
    run_importing(at, image);
    for (others = 1, i = 0; i < JW_EEPROM_WORDS; ++i)
        if (i != 4) others &= machine->eeprom_cells[i] == cells[i];
    CHECK_ROW("EE-M3", machine->eeprom_cells[4] == 0x7777 && others);

    /* Write enable survives an import. */
    begin();
    command(EWEN);
    at = emitted;
    write_word(6, 0x6666);
    run_importing(at, image);
    CHECK_ROW("EE-M3", machine->eeprom_cells[6] == 0x6666 && machine->eeprom_cells[7] == cells[7]);

    /* After a guest fault. */
    begin();
    read_clock();
    load();
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_GUEST_FAULT);
    CHECK_ROW("EE-M3", save_import(image, sizeof(image)) == JW_OK &&
                       save_export(out, sizeof(out), &written) == JW_OK &&
                       !memcmp(out, image, sizeof(out)));
    CHECK(jw_machine_inspect(machine, &state) == JW_OK);
    CHECK_ROW("EE-M3", state.fault == JW_FAULT_ADDRESS);
}

static void save_refusals(void)
{
    static const size_t sizes[] = {0, JW_CARTRIDGE_SAVE_BYTES - 1, JW_CARTRIDGE_SAVE_BYTES + 1};
    uint8_t image[JW_CARTRIDGE_SAVE_BYTES + 1], out[JW_CARTRIDGE_SAVE_BYTES], kept[JW_CARTRIDGE_SAVE_BYTES];
    jw_machine *before = malloc(sizeof(*before));
    size_t written, i;

    CHECK(before != NULL);
    memset(image, 0, sizeof(image));
    memset(out, 0x77, sizeof(out));
    memset(kept, 0x77, sizeof(kept));
    begin();
    load();
    memcpy(before, machine, sizeof(*before));
    for (i = 0; i < sizeof(sizes) / sizeof(sizes[0]); ++i)
        CHECK_ROW("EE-M4", save_import(image, sizes[i]) == JW_MALFORMED_CONTENT);
    CHECK_ROW("EE-M4", save_import(NULL, JW_CARTRIDGE_SAVE_BYTES) == JW_INVALID_ARGUMENT);
    CHECK_ROW("EE-M4", jw_machine_media_import(NULL, JW_MEDIA_CARTRIDGE_SAVE, image,
                           JW_CARTRIDGE_SAVE_BYTES) == JW_INVALID_ARGUMENT);
    CHECK_ROW("EE-M4", jw_machine_media_import(machine, (jw_media_kind)3, image,
                           JW_CARTRIDGE_SAVE_BYTES) == JW_INVALID_ARGUMENT);
    CHECK_ROW("EE-M4", jw_machine_media_import(machine, JW_MEDIA_CARTRIDGE, image,
                           JW_CARTRIDGE_SAVE_BYTES) == JW_UNSUPPORTED);
    written = 99;
    CHECK_ROW("EE-M4", save_export(out, 0, &written) == JW_LIMIT_EXCEEDED && !written);
    written = 99;
    CHECK_ROW("EE-M4", save_export(out, sizeof(out) - 1, &written) == JW_LIMIT_EXCEEDED && !written);
    written = 99;
    CHECK_ROW("EE-M4", save_export(NULL, sizeof(out), &written) == JW_INVALID_ARGUMENT && !written);
    CHECK_ROW("EE-M4", save_export(out, sizeof(out), NULL) == JW_INVALID_ARGUMENT);
    written = 99;
    CHECK_ROW("EE-M4", jw_machine_media_export(machine, (jw_media_kind)3, out, sizeof(out),
                           &written) == JW_INVALID_ARGUMENT && !written);
    written = 99;
    CHECK_ROW("EE-M4", jw_machine_media_export(machine, JW_MEDIA_CARTRIDGE, out, sizeof(out),
                           &written) == JW_UNSUPPORTED && !written);
    CHECK_ROW("EE-M4", !memcmp(out, kept, sizeof(out)) && same_machine(before, machine));
    free(before);
}

static void save_availability(void)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_machine *const previous = machine;
    jw_machine *before = malloc(sizeof(*before));
    uint8_t image[JW_CARTRIDGE_SAVE_BYTES], out[JW_CARTRIDGE_SAVE_BYTES], kept[JW_CARTRIDGE_SAVE_BYTES];
    uint8_t direct[32 + 8];
    size_t written = 99;
    uint32_t profile;

    CHECK(before != NULL);
    save_pattern(image, NULL, 0);
    memset(out, 0x77, sizeof(out));
    memset(kept, 0x77, sizeof(kept));
    CHECK(jw_machine_create(&config, &machine) == JW_OK);
    memcpy(before, machine, sizeof(*before));
    CHECK_ROW("EE-M5", save_export(out, sizeof(out), &written) == JW_NOT_READY && !written);
    CHECK_ROW("EE-M5", save_import(image, sizeof(image)) == JW_NOT_READY);
    /* Loaded content is checked before the size and the capacity. */
    CHECK_ROW("EE-M5", save_import(image, sizeof(image) - 1) == JW_NOT_READY);
    written = 99;
    CHECK_ROW("EE-M5", save_export(out, sizeof(out) - 1, &written) == JW_NOT_READY && !written);
    /* The cartridge-content kind is refused before loaded content is checked. */
    CHECK_ROW("EE-M5", jw_machine_media_import(machine, JW_MEDIA_CARTRIDGE, image,
                           sizeof(image)) == JW_UNSUPPORTED);
    written = 99;
    CHECK_ROW("EE-M5", jw_machine_media_export(machine, JW_MEDIA_CARTRIDGE, out, sizeof(out),
                           &written) == JW_UNSUPPORTED && !written);
    CHECK_ROW("EE-M5", !memcmp(out, kept, sizeof(out)) && same_machine(before, machine));

    begin();
    load();
    CHECK_ROW("EE-M5", save_import(image, sizeof(image)) == JW_OK && !all_cells(0xffff));
    load();
    CHECK_ROW("EE-M5", all_cells(0xffff));
    CHECK_ROW("EE-M5", save_import(image, sizeof(image)) == JW_OK);
    direct_image(direct, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, 0x4e71, 0);
    CHECK(jw_machine_load(machine, direct, sizeof(direct)) == JW_OK);
    CHECK_ROW("EE-M5", all_cells(0xffff) && save_export(out, sizeof(out), &written) == JW_OK);
    jw_machine_destroy(machine);

    memcpy(out, kept, sizeof(out));
    for (profile = JW_PROFILE_DIAGNOSTIC_NTSC; profile < JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM; ++profile) {
        const jw_config other = {JW_API_VERSION, profile};
        unsigned loaded;
        CHECK(jw_machine_create(&other, &machine) == JW_OK);
        for (loaded = 0; loaded < 2; ++loaded) {
            if (loaded) {
                direct_image(direct, profile, 0x4e71, 0);
                CHECK(jw_machine_load(machine, direct, sizeof(direct)) == JW_OK);
            }
            memcpy(before, machine, sizeof(*before));
            written = 99;
            CHECK_ROW("EE-M5", save_export(out, sizeof(out), &written) == JW_UNSUPPORTED && !written);
            CHECK_ROW("EE-M5", save_import(image, sizeof(image)) == JW_UNSUPPORTED);
            CHECK_ROW("EE-M5", !memcmp(out, kept, sizeof(out)) && same_machine(before, machine));
        }
        jw_machine_destroy(machine);
    }
    machine = previous;
    free(before);
}

static void save_media(void)
{
    save_layout();
    save_replaces_cells_only();
    save_while_active();
    save_refusals();
    save_availability();
}

/* Controls: each runs a guest scenario against a deliberately wrong expectation
 * and returns 1 with its marker when that expectation is rejected, or 0 if it
 * unexpectedly holds. */
static int rejected(int holds, const char *marker)
{
    if (holds) return 0;
    fprintf(stderr, "%s\n", marker);
    return 1;
}
static int expect_wrong_data(void)
{
    unsigned first;
    begin();
    command(EWEN);
    write_word(5, 0xa5c3);
    first = read_back(5);
    run();
    return rejected(word_at(first) == (0xa5c3 ^ 1), "wrong_expectation");
}
static int expect_write_while_disabled(void)
{
    unsigned first;
    begin();
    write_word(5, 0xa5c3);
    first = read_back(5);
    run();
    return rejected(word_at(first) == 0xa5c3, "wrong_expectation");
}
static int expect_always_ready(void)
{
    unsigned first;
    begin();
    command(EWEN);
    first = write_word(5, 0xa5c3);
    run();
    return rejected(observed[first] == 1, "wrong_expectation");
}
/* A guest writes a word whose two bytes differ; expect the low byte first. */
static int expect_little_endian_save(void)
{
    uint8_t image[JW_CARTRIDGE_SAVE_BYTES];
    size_t written;
    begin();
    command(EWEN);
    write_word(5, 0xa5c3);
    run();
    CHECK(save_export(image, sizeof(image), &written) == JW_OK);
    return rejected(image[10] == 0xc3 && image[11] == 0xa5, "wrong_expectation");
}
/* Import into a new machine, then expect its guest to read an erased word. */
static int expect_save_not_imported(void)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_machine *const previous = machine;
    uint8_t image[JW_CARTRIDGE_SAVE_BYTES];
    unsigned first, i;
    uint32_t word;
    save_pattern(image, NULL, 0);
    begin();
    first = read_back(5);
    CHECK(jw_machine_create(&config, &machine) == JW_OK);
    load();
    CHECK(save_import(image, sizeof(image)) == JW_OK);
    for (i = 0; i < samples; ++i) observed[i] = data_out(sample_at[i]);
    word = word_at(first);
    jw_machine_destroy(machine);
    machine = previous;
    return rejected(word == 0xffff, "wrong_expectation");
}

/* The faulting MOVE.W (A0)+,(A1)+ during read-out, compared with a snapshot in
 * which its read clock is assumed to have committed. */
static int partial_commit(void)
{
    const jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_state state;
    jw_machine *before = malloc(sizeof(*before));
    size_t prior;
    int outcome;
    CHECK(before != NULL);
    begin();
    command(READ_AT(0));
    prior = emitted;
    op_word(0x32d8);
    load();
    run_to(prior);
    memcpy(before, machine, sizeof(*before));
    CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_GUEST_FAULT);
    CHECK(jw_machine_inspect(machine, &state) == JW_OK);
    before->state.fault = state.fault;
    before->state.fault_pc = state.fault_pc;
    before->state.fault_address = state.fault_address;
    before->state.fault_opcode = state.fault_opcode;
    before->state.fault_opcode_valid = state.fault_opcode_valid;
    CHECK(same_machine(before, machine));
    CHECK(jw_eeprom_clock_read(&before->devices.eeprom));
    outcome = rejected(same_machine(before, machine), "not_atomic");
    free(before);
    return outcome;
}

static const struct { const char *flag; int (*run)(void); } controls[] = {
    {"--expect-wrong-data", expect_wrong_data},
    {"--expect-write-while-disabled", expect_write_while_disabled},
    {"--expect-always-ready", expect_always_ready},
    {"--partial-commit", partial_commit},
    {"--expect-little-endian-save", expect_little_endian_save},
    {"--expect-save-not-imported", expect_save_not_imported},
};

int main(int argc, char **argv)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    size_t i = 0;
    if (argc > 1) {
        setup_status = 2;
        while (i < sizeof(controls) / sizeof(controls[0]) && strcmp(argv[1], controls[i].flag)) ++i;
        if (argc != 2 || i == sizeof(controls) / sizeof(controls[0])) {
            fprintf(stderr, "unknown argument\n");
            return 2;
        }
    }
    content = malloc(JW_HANDOFF_CONTENT_BYTES);
    CHECK(content != NULL);
    CHECK(jw_machine_create(&config, &machine) == JW_OK);
    CHECK(all_cells(0xffff));
    if (argc > 1) {
        const int outcome = controls[i].run();
        jw_machine_destroy(machine);
        free(content);
        return outcome;
    }
    round_trip();
    erase_and_write_all();
    write_enable();
    strobes();
    busy_edges();
    pulse_while_busy();
    joystick_word();
    accepted_forms();
    refused_accesses();
    divide_by_the_strobe();
    lifecycle();
    other_profiles();
    reset_during_busy();
    replay();
    save_media();
    jw_machine_destroy(machine);
    free(content);
    return 0;
}
