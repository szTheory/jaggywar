/* Guest regressions for the cartridge EEPROM. Every program is original,
 * straight-line synthetic handoff content: one instruction per chip action, so
 * a test can step to an exact instruction and sample the data line. Row ids
 * name the rows of the table in docs/native-contract.md, "Cartridge EEPROM". */
#include "cpu.h"
#include "machine_compare.h"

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

    begin();
    command(EWEN);
    command(WRITE_AT(8)); send(1, 16);
    pulse(); busy = sample();
    wait_ready(); after = sample();
    run();
    CHECK_ROW("EE-B2", JW_EEPROM_BUSY_TICKS == 1000 && JW_EEPROM_BUSY_TICKS < 15600);
    CHECK_ROW("EE-B2", observed[busy] == 0 && observed[after] == 1);
}

/* The program built so far, then one instruction that must fault at `address`
 * and leave the whole machine as it was. */
static void expect_fault(const char *id, uint32_t address, const uint16_t *words, size_t count)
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
    CHECK_ROW(id, state.fault == JW_FAULT_ADDRESS && state.fault_address == address);
    CHECK_ROW(id, state.fault_pc == JW_HANDOFF_ROM_BASE + offset);
    before->state.fault = state.fault;
    before->state.fault_pc = state.fault_pc;
    before->state.fault_address = state.fault_address;
    before->state.fault_opcode = state.fault_opcode;
    before->state.fault_opcode_valid = state.fault_opcode_valid;
    CHECK_ROW(id, same_machine(before, machine));
    CHECK_ROW(id, !memcmp(&before->devices.eeprom, &machine->devices.eeprom, sizeof(jw_eeprom)));
    CHECK_ROW(id, !memcmp(before->eeprom_cells, machine->eeprom_cells, sizeof(machine->eeprom_cells)));
    free(before);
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
        {0x13c0, 0xf14800}, {0x13c0, 0xf15000},     /* MOVE.B D0 */
    };
    size_t i;

    for (i = 0; i < sizeof(wrong) / sizeof(wrong[0]); ++i) {
        begin();
        command(EWEN);
        fault_absolute("EE-W5", wrong[i].op, wrong[i].address);
    }
    {
        const uint16_t longword[5] = {0x23fc, 0, 1, 0x00f1, 0x4800};
        const uint16_t other[4] = {0x33fc, 1, 0x00f1, 0x4802};
        begin(); pulse(); expect_fault("EE-W5", 0xf14800, longword, 5);
        begin(); pulse(); expect_fault("EE-W5", 0xf14802, other, 4);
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

    /* MOVE.W (A0)+,(A1)+ clocks a data bit out, then cannot write ROM. */
    begin(); command(READ_AT(0));
    {
        const uint16_t copy = 0x32d8;
        expect_fault("EE-L4", JW_HANDOFF_ROM_BASE, &copy, 1);
    }
}

/* Contents across load and reset, and machines without a cartridge. */
static void lifecycle(void)
{
    uint8_t image[32 + 8] = {'J', 'G', 'D', '1', 0, 1, 0, 32};
    unsigned before, idle;
    size_t programmed;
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
    CHECK(jw_machine_reset(machine) == JW_OK);
    executed = 0;
    CHECK_ROW("EE-L3", machine->eeprom_cells[5] == 0xa5c3);
    CHECK_ROW("EE-L2", !machine->devices.eeprom.busy && !machine->devices.eeprom.write_enabled &&
                       jw_eeprom_do(&machine->devices.eeprom) == 1);
    {
        unsigned i;
        uint32_t value = 0;
        CHECK(data_out(sample_at[before]) == 0);
        for (i = 1; i <= 16; ++i) value = value << 1 | data_out(sample_at[before + i]);
        CHECK_ROW("EE-L2", value == 0xa5c3);
    }
    load();
    CHECK_ROW("EE-L1", all_cells(0xffff));

    /* A direct-load image: sample DO, then touch a strobe. */
    store_be(image + 8, 4, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    store_be(image + 12, 4, 0x1000);
    store_be(image + 16, 4, 0x1000);
    store_be(image + 20, 4, 0x2000);
    store_be(image + 24, 4, 8);
    for (idle = 0; idle < 2; ++idle) {
        const uint32_t address = idle ? 0xf15000 : 0xf14800;
        const jw_input input = {{0, 0}};
        jw_advance_result result;
        store_be(image + 32, 2, 0x4a79);
        store_be(image + 34, 4, address);
        store_be(image + 38, 2, 0x4e71);
        machine->eeprom_cells[0] = 0;
        CHECK(jw_machine_load(machine, image, sizeof(image)) == JW_OK);
        CHECK_ROW("EE-L1", all_cells(0xffff));
        CHECK_ROW("EE-W6", jw_machine_advance(machine, 1, &input, &result) == JW_GUEST_FAULT);
        CHECK(jw_machine_inspect(machine, &state) == JW_OK);
        CHECK_ROW("EE-W6", state.fault == JW_FAULT_ADDRESS && state.fault_address == address);
    }
    {
        const jw_input input = {{0, 0}};
        jw_advance_result result;
        store_be(image + 32, 2, 0x3039);
        store_be(image + 34, 4, 0xf14000);
        CHECK(jw_machine_load(machine, image, sizeof(image)) == JW_OK);
        CHECK(jw_machine_advance(machine, 1, &input, &result) == JW_OK);
        CHECK(jw_machine_inspect(machine, &state) == JW_OK);
        CHECK_ROW("EE-W6", (state.d[0] & 1u) == 1);
    }
}

int main(void)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    content = malloc(JW_HANDOFF_CONTENT_BYTES);
    CHECK(content != NULL);
    CHECK(jw_machine_create(&config, &machine) == JW_OK);
    CHECK(all_cells(0xffff));
    round_trip();
    erase_and_write_all();
    write_enable();
    strobes();
    refused_accesses();
    lifecycle();
    jw_machine_destroy(machine);
    free(content);
    return 0;
}
