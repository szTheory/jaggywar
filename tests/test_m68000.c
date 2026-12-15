/* Single-instruction comparison against SingleStepTests m68000 cases through a
 * flat 24-bit memory. The cases are MAME-generated semantics evidence; they do
 * not qualify prefetch, bus timing or physical hardware. Upstream revision
 * 64b253116a3de04aaac4346c43680960dc9b67e5, MIT notice in
 * SingleStepTests-MIT.txt. */
#include "cpu.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FLAT_BYTES UINT32_C(0x1000000)
#define MAX_WORDS 64u
#define MAX_STORES 256u

enum { REG_D0, REG_A0 = 8, REG_USP = 15, REG_SSP, REG_SR, REG_PC, REGISTERS };

typedef struct { uint32_t address, word; } ram_word;
/* The upstream final RAM list is the initial list updated by `written`. */
typedef struct {
    const char *family;
    uint32_t index;
    uint32_t initial[REGISTERS], final[REGISTERS];
    unsigned initial_count, written_count;
    ram_word initial_ram[MAX_WORDS], written[MAX_WORDS];
} corpus_case;

static uint8_t *flat;
static uint32_t stores[MAX_STORES];
static unsigned store_count;

uint8_t jw_flat_load(uint32_t address) { return flat[address & (FLAT_BYTES-1)]; }
void jw_flat_store(uint32_t address, uint8_t byte)
{
    address &= FLAT_BYTES-1;
    flat[address] = byte;
    if (store_count < MAX_STORES) stores[store_count] = address;
    ++store_count;
}

static void put_word(uint32_t address, uint32_t word)
{
    flat[address & (FLAT_BYTES-1)] = (uint8_t)(word >> 8);
    flat[(address+1) & (FLAT_BYTES-1)] = (uint8_t)word;
}
static uint32_t get_word(uint32_t address)
{ return ((uint32_t)flat[address & (FLAT_BYTES-1)] << 8) | flat[(address+1) & (FLAT_BYTES-1)]; }

static int mismatch(const corpus_case *c, const char *field, uint32_t expected, uint32_t actual)
{
    fprintf(stderr, "mismatch family=%s source=%lu field=%s expected=%08lx actual=%08lx\n", c->family,
            (unsigned long)c->index, field, (unsigned long)expected, (unsigned long)actual);
    return 0;
}
static int step_one(jw_machine *m)
{
    const jw_input input = {{0, 0}};
    jw_advance_result result;
    return jw_machine_advance(m, 1, &input, &result) == JW_OK && result.retired_instructions == 1;
}
static void prepare(jw_machine *m)
{
    m->state.content = JW_LOADED;
    m->state.stopped = 0;
    m->state.fault = JW_FAULT_NONE;
    store_count = 0;
}
static const ram_word *find_word(const ram_word *list, unsigned count, uint32_t address)
{
    unsigned i;
    for (i = 0; i < count; ++i)
        if (list[i].address == address) return &list[i];
    return NULL;
}
static int compare(const corpus_case *c, const jw_machine *m)
{
    static const char *const names[] = {"d0","d1","d2","d3","d4","d5","d6","d7","a0","a1","a2","a3","a4","a5","a6"};
    const jw_state *s = &m->state;
    const uint32_t stack = (c->initial[REG_SR] & 0x2000) ? REG_SSP : REG_USP;
    const uint32_t sr = (c->final[REG_SR] | 0x2000) & 0x271f, pc = c->final[REG_PC]-4;
    unsigned i;
    for (i = 0; i < 8; ++i)
        if (s->d[i] != c->final[REG_D0+i]) return mismatch(c, names[i], c->final[REG_D0+i], s->d[i]);
    for (i = 0; i < 7; ++i)
        if (s->a[i] != c->final[REG_A0+i]) return mismatch(c, names[8+i], c->final[REG_A0+i], s->a[i]);
    if (s->sp != c->final[stack]) return mismatch(c, "sp", c->final[stack], s->sp);
    if (s->sr != sr) return mismatch(c, "sr", sr, s->sr);
    if (s->pc != pc) return mismatch(c, "pc", pc, s->pc);
    for (i = 0; i < c->written_count; ++i)
        if (get_word(c->written[i].address) != c->written[i].word)
            return mismatch(c, "written_ram", c->written[i].word, get_word(c->written[i].address));
    for (i = 0; i < c->initial_count; ++i) {
        const uint32_t address = c->initial_ram[i].address;
        if (!find_word(c->written, c->written_count, address) && get_word(address) != c->initial_ram[i].word)
            return mismatch(c, "kept_ram", c->initial_ram[i].word, get_word(address));
    }
    if (store_count > MAX_STORES) return mismatch(c, "store_count", MAX_STORES, store_count);
    for (i = 0; i < store_count; ++i) {
        const uint32_t address = stores[i] & ~UINT32_C(1);
        if (!find_word(c->written, c->written_count, address) && !find_word(c->initial_ram, c->initial_count, address))
            return mismatch(c, "unlisted_store", 0, stores[i]);
    }
    return 1;
}
/* One instruction on one reused machine; only touched memory is cleared. */
static int run_case(jw_machine *m, const corpus_case *c)
{
    const uint32_t stack = (c->initial[REG_SR] & 0x2000) ? REG_SSP : REG_USP;
    unsigned i;
    int ok;
    for (i = 0; i < c->initial_count; ++i) put_word(c->initial_ram[i].address, c->initial_ram[i].word);
    prepare(m);
    memcpy(m->state.d, &c->initial[REG_D0], sizeof(m->state.d));
    memcpy(m->state.a, &c->initial[REG_A0], sizeof(m->state.a));
    m->state.sp = c->initial[stack];
    m->state.sr = (c->initial[REG_SR] | 0x2000) & 0x271f;
    m->state.pc = c->initial[REG_PC]-4;
    ok = step_one(m) ? compare(c, m) : mismatch(c, "fault", JW_FAULT_NONE, (uint32_t)m->state.fault);
    for (i = 0; i < c->initial_count; ++i) put_word(c->initial_ram[i].address, 0);
    for (i = 0; i < store_count && i < MAX_STORES; ++i) flat[stores[i]] = 0;
    return ok;
}

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "flat self-check line %d: %s\n", __LINE__, #x); return 0; } } while (0)

static int devices_untouched(const jw_machine *m)
{
    size_t i;
    for (i = 0; i < 256; ++i)
        if (m->devices.palette[i]) return 0;
    return !m->state.tom.pit0 && !m->state.tom.pit1 && !m->state.tom.period && !m->devices.joystick;
}
static int flat_step(jw_machine *m, const uint16_t *words, unsigned count)
{
    unsigned i;
    for (i = 0; i < count; ++i) put_word(0x1000+2*i, words[i]);
    prepare(m);
    m->state.pc = 0x1000;
    m->state.sr = 0x2700;
    return step_one(m);
}
/* Device addresses are ordinary memory in this build. */
static int self_check(jw_machine *m)
{
    static const uint16_t pea[] = {0x4879, 0x1234, 0x5678};
    static const uint16_t pit[] = {0x33fc, 0xabcd, 0x00f0, 0x0050};
    static const uint16_t palette[] = {0x33fc, 0x1234, 0x00f0, 0x0400};
    static const uint16_t load[] = {0x3039, 0x00f1, 0x4000};
    m->state.sp = 0x00f00054;
    CHECK(flat_step(m, pea, 3));
    CHECK(m->state.sp == 0x00f00050 && get_word(0x00f00050) == 0x1234 && get_word(0x00f00052) == 0x5678);
    CHECK(devices_untouched(m));
    CHECK(flat_step(m, pit, 4));
    CHECK(get_word(0x00f00050) == 0xabcd);
    CHECK(devices_untouched(m));
    CHECK(flat_step(m, palette, 4));
    CHECK(get_word(0x00f00400) == 0x1234);
    CHECK(devices_untouched(m));
    put_word(0x00f14000, 0xbeef);
    m->state.d[0] = 0x55550000;
    CHECK(flat_step(m, load, 3));
    CHECK(m->state.d[0] == 0x5555beef);
    memset(flat, 0, FLAT_BYTES);
    return 1;
}

/* PEA.json.bin records 1 (absolute word, user mode) and 42 (absolute long,
 * supervisor). Unused registers carry sentinels and must not change. */
static int pea_cases(jw_machine *m)
{
    static const ram_word short_ram[] = {{0x92eb3a, 0x4878}, {0x92eb3c, 0x83b6}, {0x92eb3e, 0x96a0}, {0x92eb40, 0x9cea}};
    static const ram_word short_new[] = {{0x195eea, 0xffff}, {0x195eec, 0x83b6}};
    static const ram_word long_ram[] = {{0x9b753c, 0x4879}, {0x9b753e, 0x5bc5}, {0x9b7540, 0x51b1},
                                        {0x9b7542, 0xad05}, {0x9b7544, 0x815f}};
    static const ram_word long_new[] = {{0x96998c, 0x5bc5}, {0x96998e, 0x51b1}};
    corpus_case c;
    unsigned i;

    memset(&c, 0, sizeof(c));
    c.family = "PEA";
    for (i = 0; i < REGISTERS; ++i) c.initial[i] = UINT32_C(0x11110000)+i;
    c.index = 1;
    c.initial[REG_SR] = 0x870b; c.initial[REG_PC] = 0x0092eb3e; c.initial[REG_USP] = 0x00195eee;
    memcpy(c.final, c.initial, sizeof(c.final));
    c.final[REG_PC] = 0x0092eb42; c.final[REG_USP] = 0x00195eea;
    c.initial_count = 4; memcpy(c.initial_ram, short_ram, sizeof(short_ram));
    c.written_count = 2; memcpy(c.written, short_new, sizeof(short_new));
    if (!run_case(m, &c)) return 0;

    c.index = 42;
    c.initial[REG_SR] = 0x2715; c.initial[REG_PC] = 0x009b7540; c.initial[REG_SSP] = 0x00969990;
    memcpy(c.final, c.initial, sizeof(c.final));
    c.final[REG_PC] = 0x009b7546; c.final[REG_SSP] = 0x0096998c;
    c.initial_count = 5; memcpy(c.initial_ram, long_ram, sizeof(long_ram));
    c.written_count = 2; memcpy(c.written, long_new, sizeof(long_new));
    return run_case(m, &c);
}

int main(void)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
    jw_machine *m = NULL;
    int ok;
    flat = calloc(FLAT_BYTES, 1);
    if (!flat || jw_machine_create(&config, &m) != JW_OK) {
        fprintf(stderr, "setup failed\n");
        free(flat);
        return 2;
    }
    ok = self_check(m) && pea_cases(m);
    jw_machine_destroy(m);
    free(flat);
    if (ok) puts("flat self-check and 2 PEA cases passed");
    return ok ? 0 : 1;
}
