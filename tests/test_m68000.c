/* Single-instruction comparison against SingleStepTests m68000 cases through a
 * flat 24-bit memory. The cases are MAME-generated semantics evidence; they do
 * not qualify prefetch, bus timing or physical hardware. Upstream revision
 * 64b253116a3de04aaac4346c43680960dc9b67e5, MIT notice in
 * SingleStepTests-MIT.txt. The cases are read from the slice written by
 * tools/make_m68000_slice.py.
 *
 * usage: jw-test-m68000 SLICE... [--only NAME[,NAME...]] [--slice N]
 *        [--structure-only N[,N...]]
 *        [--expect-wrong | --raise-floor | --truncate | --wrong-pair | --repeat-case
 *         | --unused-case | --wrong-family | --drop-form | --misclassify | --p4-wrong-pass]
 * The slices are bound by order to the tables in m68000_pins.h and their number
 * must equal the table length. The last ten are controls that must make the
 * comparison fail; --slice N aims a control at slice N (default 0, and 1 for
 * --drop-form, which needs a slice that replays on profile 2). A structure-only
 * slice takes every structural step but is not replayed through the machine.
 * A slice whose table row names profile 4 replays on the exceptions profile with the
 * status register and both stack pointers of each case as recorded, so a case that
 * ends in an exception frame is compared with the frame bytes; the other slices
 * replay on profile 2 with the supervisor mode forced and then again on profile 4
 * with the same forcing, where no exception occurs and the result must be the same;
 * --p4-wrong-pass inverts the first expected D0 of that second pass. */
#include "cpu.h"
#include "opcode_classes.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FLAT_BYTES UINT32_C(0x1000000)
#define MAX_WORDS 64u
#define MAX_STORES 256u
#define MAX_SLICE_BYTES (4u*1024u*1024u)
#define MAX_FAMILIES 64u
#define UPSTREAM_COMMIT "64b253116a3de04aaac4346c43680960dc9b67e5"

enum { REG_D0, REG_A0 = 8, REG_USP = 15, REG_SSP, REG_SR, REG_PC, REGISTERS };

typedef struct { uint32_t address, word; } ram_word;
#include "m68000_pins.h"
#include "cpu_breadth.h"
enum { MODE_NOT_LISTED, PRIVILEGE, ADDRESS_ERROR, UNSUPPORTED_STATUS, DIVIDE_BY_ZERO, REASONS };
enum { UNDAMAGED, WRONG_PAIR, REPEAT_CASE, UNUSED_CASE, WRONG_FAMILY };
typedef struct {
    uint32_t total, filtered[REASONS], kept, selected, compared, user_mode;
} family_counts;
/* How a slice is replayed: on profile 2 with the supervisor mode forced, on profile 4
 * with the same forcing, or on profile 4 with the status register and both stack
 * pointers of the case kept. */
enum { REPLAY_P2, REPLAY_P4_FORCED, REPLAY_P4_EXACT };

/* The upstream final RAM list is the initial list updated by `written`. */
typedef struct {
    const family_rule *family;
    uint32_t index;
    unsigned pair;
    int inverted;   /* --expect-wrong altered the expected D0 of this case. */
    uint32_t initial[REGISTERS], final[REGISTERS];
    unsigned initial_count, written_count;
    ram_word initial_ram[MAX_WORDS], written[MAX_WORDS];
} corpus_case;

static unsigned current_slice;
/* --misclassify: the first case of this slice has its opcode word flipped in the
 * classification table, which the cross-check must refuse. -1 means no flip. */
static int misclassify_slice = -1;
static int misclassify_done;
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
    if (c->inverted && !strcmp(field, "d0")) fprintf(stderr, "wrong_expectation: ");
    fprintf(stderr, "mismatch slice=%u family=%s source=%lu field=%s expected=%08lx actual=%08lx\n", current_slice,
            c->family->name,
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
static int compare(const corpus_case *c, const jw_machine *m, int replay)
{
    static const char *const names[] = {"d0","d1","d2","d3","d4","d5","d6","d7","a0","a1","a2","a3","a4","a5","a6"};
    const jw_state *s = &m->state;
    const int exact = replay == REPLAY_P4_EXACT;
    const uint32_t sr = (c->family->exact_status || exact) ? c->final[REG_SR] : (c->final[REG_SR] | 0x2000) & 0x271f;
    /* The active pointer of the final mode, and in the profile 4 passes the other one. */
    const int final_supervisor = exact ? (c->final[REG_SR] & 0x2000) != 0 : (c->initial[REG_SR] & 0x2000) != 0;
    const uint32_t stack = final_supervisor ? REG_SSP : REG_USP, other = final_supervisor ? REG_USP : REG_SSP;
    const uint32_t pc = c->final[REG_PC]-c->family->bias;
    const uint32_t stopped = !strcmp(c->family->name, "STOP") || !strcmp(c->family->name, "STOP.run");
    unsigned i;
    for (i = 0; i < 8; ++i)
        if (s->d[i] != c->final[REG_D0+i]) return mismatch(c, names[i], c->final[REG_D0+i], s->d[i]);
    for (i = 0; i < 7; ++i)
        if (s->a[i] != c->final[REG_A0+i]) return mismatch(c, names[8+i], c->final[REG_A0+i], s->a[i]);
    if (s->sp != c->final[stack]) return mismatch(c, "sp", c->final[stack], s->sp);
    if (replay != REPLAY_P2 && s->inactive_sp != c->final[other])
        return mismatch(c, "inactive_sp", c->final[other], s->inactive_sp);
    if (s->sr != sr) return mismatch(c, "sr", sr, s->sr);
    if (s->pc != pc) return mismatch(c, "pc", pc, s->pc);
    if (s->stopped != stopped) return mismatch(c, "stopped", stopped, s->stopped);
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
static int run_case(jw_machine *m, const corpus_case *c, int replay)
{
    const int exact = replay == REPLAY_P4_EXACT;
    const int supervisor = (c->initial[REG_SR] & 0x2000) != 0;
    const uint32_t stack = supervisor ? REG_SSP : REG_USP, other = supervisor ? REG_USP : REG_SSP;
    unsigned i;
    int ok;
    for (i = 0; i < c->initial_count; ++i) put_word(c->initial_ram[i].address, c->initial_ram[i].word);
    prepare(m);
    memcpy(m->state.d, &c->initial[REG_D0], sizeof(m->state.d));
    memcpy(m->state.a, &c->initial[REG_A0], sizeof(m->state.a));
    m->state.sp = c->initial[stack];
    m->state.inactive_sp = replay == REPLAY_P2 ? 0 : c->initial[other];
    m->state.sr = exact ? c->initial[REG_SR] : (c->initial[REG_SR] | 0x2000) & 0x271f;
    m->state.pc = c->initial[REG_PC]-4;
    ok = step_one(m) ? compare(c, m, replay) : mismatch(c, "fault", JW_FAULT_NONE, (uint32_t)m->state.fault);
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

/* Bounded big-endian reader. The first short or out-of-range read sets `bad`
 * and every later read returns zero. */
typedef struct {
    const uint8_t *bytes;
    size_t size, position;
    int bad;
} reader;

static const uint8_t *take(reader *r, size_t count)
{
    const uint8_t *p;
    if (r->bad || count > r->size-r->position) { r->bad = 1; return NULL; }
    p = r->bytes+r->position;
    r->position += count;
    return p;
}
static uint32_t read_number(reader *r, size_t width)
{
    const uint8_t *p = take(r, width);
    uint32_t value = 0;
    size_t i;
    if (p)
        for (i = 0; i < width; ++i) value = (value << 8) | p[i];
    return value;
}
static void read_words(reader *r, ram_word *list, unsigned *count)
{
    unsigned i;
    *count = read_number(r, 1);
    if (*count > MAX_WORDS) { r->bad = 1; *count = 0; }
    for (i = 0; i < *count; ++i) {
        list[i].address = read_number(r, 3);
        list[i].word = read_number(r, 2);
        if (list[i].address & 1) r->bad = 1;
    }
}
static void read_case(reader *r, corpus_case *c)
{
    unsigned i, changed;
    c->index = read_number(r, 2);
    c->pair = read_number(r, 1);
    for (i = 0; i < REGISTERS; ++i) c->initial[i] = read_number(r, 4);
    memcpy(c->final, c->initial, sizeof(c->final));
    changed = read_number(r, 1);
    if (changed > REGISTERS) { r->bad = 1; changed = 0; }
    for (i = 0; i < changed; ++i) {
        const uint32_t id = read_number(r, 1), value = read_number(r, 4);
        if (id >= REGISTERS) r->bad = 1;
        else c->final[id] = value;
    }
    read_words(r, c->initial_ram, &c->initial_count);
    read_words(r, c->written, &c->written_count);
}
static int family_index(unsigned slice, const uint8_t *name, size_t length)
{
    unsigned i;
    for (i = 0; i < slice_table[slice].count; ++i) {
        const char *known = slice_table[slice].families[i].name;
        if (strlen(known) == length && !memcmp(known, name, length)) return (int)i;
    }
    return -1;
}
/* Find a family name in any slice. */
static int find_family(const uint8_t *name, size_t length, unsigned *slice)
{
    unsigned s;
    for (s = 0; s < SLICES; ++s) {
        const int found = family_index(s, name, length);
        if (found >= 0) {
            *slice = s;
            return found;
        }
    }
    return -1;
}

static int malformed(const char *what)
{
    fprintf(stderr, "slice_malformed: slice=%u: %s\n", current_slice, what);
    return 0;
}
static int rejected_case(const corpus_case *c, const char *why)
{
    fprintf(stderr, "%s: slice=%u family=%s source=%lu pair=%u\n", why, current_slice, c->family->name,
            (unsigned long)c->index, c->pair);
    return 0;
}
/* The opcode must belong to the recorded pair and source indices must rise
 * within a pair, so no case can stand in for another pair or appear twice. */
static int check_case(const corpus_case *c, uint32_t *next_index, uint32_t *tally)
{
    const ram_word *opcode = find_word(c->initial_ram, c->initial_count, (c->initial[REG_PC]-4) & (FLAT_BYTES-1));
    const pair_rule *p;
    jw_opcode_class cls;

    if (c->pair >= MAX_PAIRS || !opcode) return rejected_case(c, "wrong_pair");
    /* Independent check: the opcode word of every case is a word the manual-derived
     * table calls legal or privileged; a pair of the two line families holds the
     * words the table calls line-A or line-F. */
    if ((int)current_slice == misclassify_slice && !misclassify_done) {
        jw_classify_flip((uint16_t)opcode->word);
        misclassify_done = 1;
    }
    cls = jw_classify_opcode((uint16_t)opcode->word);
    p = &c->family->pairs[c->pair];
    if (p->mask == 0xf000 ? cls != (p->value == 0xa000 ? JW_CLASS_LINE_A : JW_CLASS_LINE_F)
                          : cls != JW_CLASS_LEGAL && cls != JW_CLASS_PRIVILEGED)
        return rejected_case(c, "class_mismatch");
    if (!p->mask || (opcode->word & p->mask) != p->value || (p->mask == 0xff00 && !(opcode->word & 0xff)))
        return rejected_case(c, "wrong_pair");
    if (c->index < next_index[c->pair]) return rejected_case(c, "repeated_case");
    next_index[c->pair] = c->index+1;
    ++tally[c->pair];
    return 1;
}

typedef struct {
    int wanted[SLICES][MAX_FAMILIES];
    int structure_only[SLICES];
    unsigned damage_slice;
    int damage;
    int invert_first;
    int p4_wrong;   /* --p4-wrong-pass: the profile 4 pass of the aimed slice has its first D0 inverted */
} plan;

/* With a null machine, check the whole slice. With a machine, also run the
 * selected families of an already checked slice. */
static int walk(unsigned slice, const uint8_t *bytes, size_t size, jw_machine *m, const plan *p,
                family_counts *counts, int invert_first, int damage, int replay)
{
    const slice_rule *table = &slice_table[slice];
    reader r = {bytes, size, 0, 0};
    int seen[MAX_FAMILIES] = {0};
    const uint8_t *magic = take(&r, 4), *commit;
    uint32_t version, family_count, n;

    current_slice = slice;
    version = read_number(&r, 2);
    commit = take(&r, strlen(UPSTREAM_COMMIT));
    family_count = read_number(&r, 2);
    if (r.bad || memcmp(magic, "JWSS", 4) || version != 1 ||
        memcmp(commit, UPSTREAM_COMMIT, strlen(UPSTREAM_COMMIT)) || family_count != table->count)
        return malformed("header");
    for (n = 0; n < table->count; ++n) {
        const uint32_t length = read_number(&r, 1);
        const uint8_t *name = take(&r, length);
        size_t name_length = length;
        int found;
        family_counts *f;
        uint32_t i, accounted, next_index[MAX_PAIRS] = {0}, tally[MAX_PAIRS] = {0};
        size_t first;
        corpus_case c;

        /* --wrong-family: the first family of the slice claims the name of a family
         * that another slice owns. */
        if (damage == WRONG_FAMILY && !n) {
            const slice_rule *other = &slice_table[(slice+1) % SLICES];
            name = (const uint8_t *)other->families[0].name;
            name_length = strlen(other->families[0].name);
        }
        found = name ? family_index(slice, name, name_length) : -1;
        if (found < 0 || seen[found]) return malformed("unknown or repeated family");
        seen[found] = 1;
        f = &counts[found];
        (void)take(&r, 32); /* source digest */
        f->total = read_number(&r, 4);
        for (i = 0; i < REASONS; ++i) f->filtered[i] = read_number(&r, 4);
        f->kept = read_number(&r, 4);
        f->selected = read_number(&r, 4);
        /* A usable case the slice did not take: a short family gains one more usable
         * case than it selected, a full family selects one fewer than the maximum. */
        if (damage == UNUSED_CASE) {
            if (f->kept < table->maximum) { ++f->total; ++f->kept; }
            else if (f->selected) --f->selected;
        }
        if (r.bad || f->total > 100000 || f->kept > f->total || f->selected > f->kept)
            return malformed("family counts");
        accounted = f->kept;
        for (i = 0; i < REASONS; ++i) {
            if (f->filtered[i] > f->total) return malformed("filter count");
            accounted += f->filtered[i];
        }
        if (accounted != f->total) return malformed("kept plus filtered differs from total");
        if (f->selected != (f->kept < table->maximum ? f->kept : table->maximum))
            return malformed("selected is not every usable case up to the maximum");
        memset(&c, 0, sizeof(c));
        c.family = &table->families[found];
        first = r.position;
        for (i = 0; i < f->selected; ++i) {
            if (damage == REPEAT_CASE && i == 1) r.position = first;
            read_case(&r, &c);
            if (r.bad) return malformed("case");
            if (damage == WRONG_PAIR && !i) c.pair ^= 1;
            if (!check_case(&c, next_index, tally)) return 0;
            if (m && p->wanted[slice][found]) {
                c.inverted = invert_first;
                if (invert_first) c.final[REG_D0] ^= 1;
                invert_first = 0;
                if (!run_case(m, &c, replay)) return 0;
                ++f->compared;
                if (replay == REPLAY_P4_EXACT && !(c.initial[REG_SR] & 0x2000)) ++f->user_mode;
            }
        }
        for (i = 0; i < MAX_PAIRS; ++i)
            if (tally[i] != c.family->pairs[i].cases) {
                fprintf(stderr, "pair_count: slice=%u %s pair %lu has %lu cases, pinned %u\n", slice,
                        c.family->name, (unsigned long)i, (unsigned long)tally[i],
                        (unsigned)c.family->pairs[i].cases);
                return 0;
            }
    }
    if (r.position != r.size) return malformed("trailing bytes");
    return 1;
}
static int check_floors(unsigned slice, const family_counts *counts, const uint32_t *pinned)
{
    unsigned i;
    for (i = 0; i < slice_table[slice].count; ++i) {
        const char *name = slice_table[slice].families[i].name;
        if (counts[i].selected < pinned[i]) {
            fprintf(stderr, "below_floor: slice=%u %s has %lu cases, pinned %lu\n", slice, name,
                    (unsigned long)counts[i].selected, (unsigned long)pinned[i]);
            return 0;
        }
        if (counts[i].selected != pinned[i]) {
            fprintf(stderr, "above_pinned: slice=%u %s has %lu cases, pinned %lu\n", slice, name,
                    (unsigned long)counts[i].selected, (unsigned long)pinned[i]);
            return 0;
        }
    }
    return 1;
}
/* Every pair of a profile 2 slice after the first equals one corpus form row, and every
 * corpus row is matched by a pair with a pinned count above zero. The pairs of the
 * exceptions slice belong to the exception rows, which the breadth audit matches.
 * `hidden` is the row --drop-form removes from the first direction's search. */
static int check_forms(int hidden)
{
    unsigned s, f, i, k;
    for (s = 1; s < SLICES; ++s)
        for (f = 0; f < slice_table[s].count && slice_table[s].profile != 4; ++f) {
            const family_rule *family = &slice_table[s].families[f];
            for (i = 0; i < MAX_PAIRS && family->pairs[i].mask; ++i) {
                int matched = 0;
                for (k = 0; k < BREADTH_FORMS; ++k)
                    if ((int)k != hidden && (breadth_forms[k].flags & FORM_CORPUS) &&
                        breadth_forms[k].mask == family->pairs[i].mask &&
                        breadth_forms[k].value == family->pairs[i].value) matched = 1;
                if (!matched) {
                    fprintf(stderr, "form_mismatch: slice=%u %s pair mask=%04x value=%04x has no form row\n", s,
                            family->name, (unsigned)family->pairs[i].mask, (unsigned)family->pairs[i].value);
                    return 0;
                }
            }
        }
    for (k = 0; k < BREADTH_FORMS; ++k) {
        int matched = 0;
        if (!(breadth_forms[k].flags & FORM_CORPUS)) continue;
        for (s = 1; s < SLICES; ++s)
            for (f = 0; f < slice_table[s].count && slice_table[s].profile != 4; ++f)
                for (i = 0; i < MAX_PAIRS && slice_table[s].families[f].pairs[i].mask; ++i) {
                    const pair_rule *pair = &slice_table[s].families[f].pairs[i];
                    if (pair->cases && pair->mask == breadth_forms[k].mask && pair->value == breadth_forms[k].value)
                        matched = 1;
                }
        if (!matched) {
            fprintf(stderr, "form_mismatch: form %s has no pinned corpus pair\n", breadth_forms[k].name);
            return 0;
        }
    }
    return 1;
}
/* The first form row that a pair of the chosen slice equals. */
static int first_form_of_slice(unsigned slice)
{
    unsigned k, f, i;
    for (k = 0; k < BREADTH_FORMS; ++k)
        for (f = 0; f < slice_table[slice].count; ++f)
            for (i = 0; i < MAX_PAIRS && slice_table[slice].families[f].pairs[i].mask; ++i)
                if (slice_table[slice].families[f].pairs[i].mask == breadth_forms[k].mask &&
                    slice_table[slice].families[f].pairs[i].value == breadth_forms[k].value)
                    return (int)k;
    return -1;
}
static int names_unique(void)
{
    unsigned a, b, i, k;
    for (a = 0; a < SLICES; ++a)
        for (i = 0; i < slice_table[a].count; ++i)
            for (b = a; b < SLICES; ++b)
                for (k = (a == b) ? i+1 : 0; k < slice_table[b].count; ++k)
                    if (!strcmp(slice_table[a].families[i].name, slice_table[b].families[k].name)) {
                        fprintf(stderr, "slice_malformed: family %s is in two slices or twice\n",
                                slice_table[a].families[i].name);
                        return 0;
                    }
    return 1;
}
/* Every slice of a pass compared exactly its pinned total. Skipped when a family list
 * narrowed the run. */
static int check_totals(const family_counts counts[SLICES][MAX_FAMILIES], const plan *p, unsigned pass, int only)
{
    unsigned s, i;
    for (s = 0; !only && s < SLICES; ++s) {
        uint32_t total = 0;
        if (p->structure_only[s] || (pass && slice_table[s].profile == 4)) continue;
        for (i = 0; i < slice_table[s].count; ++i) total += counts[s][i].compared;
        if (total != pass_totals[pass][s]) {
            fprintf(stderr, "pass_total: pass=%s slice=%u compared %lu, pinned %lu\n", pass ? "profile4" : "native", s,
                    (unsigned long)total, (unsigned long)pass_totals[pass][s]);
            return 0;
        }
    }
    return 1;
}
static void report(family_counts counts[SLICES][MAX_FAMILIES], family_counts counts4[SLICES][MAX_FAMILIES],
                   const plan *p)
{
    unsigned s, i, total = 0;
    for (s = 0; s < SLICES; ++s) {
        unsigned slice_total = 0, user_mode = 0;
        for (i = 0; i < slice_table[s].count; ++i) {
            const family_counts *f = &counts[s][i];
            total += f->compared;
            slice_total += f->compared;
            user_mode += f->user_mode;
            printf("slice=%u %s compared=%lu selected=%lu kept=%lu total=%lu mode_not_listed=%lu privilege=%lu "
                   "address_error=%lu unsupported_status=%lu divide_by_zero=%lu%s\n",
                   s, slice_table[s].families[i].name, (unsigned long)f->compared, (unsigned long)f->selected,
                   (unsigned long)f->kept, (unsigned long)f->total,
                   (unsigned long)f->filtered[MODE_NOT_LISTED], (unsigned long)f->filtered[PRIVILEGE],
                   (unsigned long)f->filtered[ADDRESS_ERROR], (unsigned long)f->filtered[UNSUPPORTED_STATUS],
                   (unsigned long)f->filtered[DIVIDE_BY_ZERO], p->structure_only[s] ? "" : " executed");
        }
        printf("slice=%u profile=%u compared=%u user_mode_cases=%u\n", s, slice_table[s].profile, slice_total,
               user_mode);
    }
    printf("structure_only=");
    for (s = 0, i = 0; s < SLICES; ++s)
        if (p->structure_only[s]) printf("%s%u", i++ ? "," : "", s);
    printf("%s\n", i ? "" : "none");
    printf("total_compared=%u\n", total);
    total = 0;
    for (s = 0; s < SLICES; ++s) {
        unsigned slice_total = 0;
        if (p->structure_only[s] || slice_table[s].profile == 4) continue;
        for (i = 0; i < slice_table[s].count; ++i) slice_total += counts4[s][i].compared;
        total += slice_total;
        printf("pass=profile4 slice=%u compared=%u\n", s, slice_total);
    }
    printf("total_compared_profile4=%u\n", total);
}
static int select_families(const char *list, plan *p)
{
    while (*list) {
        const size_t length = strcspn(list, ",");
        unsigned slice = 0;
        const int found = find_family((const uint8_t *)list, length, &slice);
        if (found < 0) {
            fprintf(stderr, "unknown family: %.*s\n", (int)length, list);
            return 0;
        }
        p->wanted[slice][found] = 1;
        list += length;
        if (*list == ',') ++list;
    }
    return 1;
}
/* A comma list of slice numbers, each below the slice count. */
static int select_slices(const char *list, int *flags)
{
    while (*list) {
        char *end;
        const unsigned long n = strtoul(list, &end, 10);
        if (end == list || n >= SLICES || (*end && *end != ',')) return 0;
        flags[n] = 1;
        list = *end ? end+1 : end;
    }
    return 1;
}
static uint8_t *read_slice(const char *path, size_t *size)
{
    uint8_t *bytes = malloc(MAX_SLICE_BYTES+1u);
    FILE *file = bytes ? fopen(path, "rb") : NULL;
    int failed = !file;
    if (file) {
        *size = fread(bytes, 1, MAX_SLICE_BYTES+1u, file);
        failed = ferror(file) || *size > MAX_SLICE_BYTES;
        fclose(file);
    }
    if (failed) {
        free(bytes);
        return NULL;
    }
    return bytes;
}

int main(int argc, char **argv)
{
    const jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
    const jw_config config4 = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS};
    static family_counts counts[SLICES][MAX_FAMILIES], counts4[SLICES][MAX_FAMILIES];
    static plan p;
    uint32_t pinned[SLICES][MAX_FAMILIES];
    uint8_t *slices[SLICES] = {0};
    size_t sizes[SLICES] = {0};
    int only = 0, raise_floor = 0, truncate = 0, drop_form = 0, misclassify = 0, usage = argc < 2, slice_given = 0;
    unsigned slice_count = 0, i, s;
    jw_machine *m = NULL, *m4 = NULL;
    int ok = 0, hidden = -1, setup = 1;

    for (i = 1; i < (unsigned)argc && argv[i][0] != '-'; ++i) ++slice_count;
    if (slice_count != SLICES) usage = 1;
    for (i = 1+slice_count; !usage && i < (unsigned)argc; ++i) {
        if (!strcmp(argv[i], "--only") && !only && i+1 < (unsigned)argc && *argv[i+1]) {
            only = 1;
            usage = !select_families(argv[++i], &p);
        } else if (!strcmp(argv[i], "--slice") && !slice_given && i+1 < (unsigned)argc) {
            char *end;
            const unsigned long n = strtoul(argv[++i], &end, 10);
            slice_given = 1;
            if (!*argv[i] || *end || n >= SLICES) usage = 1;
            else p.damage_slice = (unsigned)n;
        } else if (!strcmp(argv[i], "--structure-only") && i+1 < (unsigned)argc) {
            usage = !select_slices(argv[++i], p.structure_only);
        } else if (!strcmp(argv[i], "--expect-wrong")) p.invert_first = 1;
        else if (!strcmp(argv[i], "--raise-floor")) raise_floor = 1;
        else if (!strcmp(argv[i], "--truncate")) truncate = 1;
        else if (!strcmp(argv[i], "--wrong-pair")) p.damage = WRONG_PAIR;
        else if (!strcmp(argv[i], "--repeat-case")) p.damage = REPEAT_CASE;
        else if (!strcmp(argv[i], "--unused-case")) p.damage = UNUSED_CASE;
        else if (!strcmp(argv[i], "--wrong-family")) p.damage = WRONG_FAMILY;
        else if (!strcmp(argv[i], "--drop-form")) drop_form = 1;
        else if (!strcmp(argv[i], "--misclassify")) misclassify = 1;
        else if (!strcmp(argv[i], "--p4-wrong-pass")) p.p4_wrong = 1;
        else usage = 1;
    }
    if (drop_form && !slice_given) p.damage_slice = 1;
    if (!usage && drop_form && (p.damage_slice < 1 || slice_table[p.damage_slice].profile == 4)) usage = 1;
    if (usage) {
        fprintf(stderr, "usage: jw-test-m68000 SLICE... [--only NAME[,NAME...]] [--slice N] "
                        "[--structure-only N[,N...]] [--expect-wrong | --raise-floor | --truncate | --wrong-pair "
                        "| --repeat-case | --unused-case | --wrong-family | --drop-form | --misclassify | --p4-wrong-pass]\n"
                        "the number of slices must be %u\n", (unsigned)SLICES);
        return 2;
    }
    for (s = 0; s < SLICES; ++s)
        for (i = 0; i < slice_table[s].count; ++i) {
            if (!only) p.wanted[s][i] = 1;
            pinned[s][i] = slice_table[s].families[i].pinned;
        }
    for (i = 0; raise_floor && i < slice_table[p.damage_slice].count; ++i)
        if (p.wanted[p.damage_slice][i]) { ++pinned[p.damage_slice][i]; break; }
    if (p.p4_wrong && (p.structure_only[p.damage_slice] || slice_table[p.damage_slice].profile == 4)) {
        fprintf(stderr, "usage: --p4-wrong-pass needs a slice that replays on profile 2\n");
        return 2;
    }
    if (p.invert_first && p.structure_only[p.damage_slice]) {
        fprintf(stderr, "usage: --expect-wrong needs a replayed slice, slice %u is structure-only\n",
                p.damage_slice);
        return 2;
    }
    for (s = 0; s < SLICES; ++s) {
        slices[s] = read_slice(argv[1+s], &sizes[s]);
        if (!slices[s] || !sizes[s]) setup = 0;
    }
    flat = calloc(FLAT_BYTES, 1);
    if (!setup || !flat || jw_machine_create(&config, &m) != JW_OK || jw_machine_create(&config4, &m4) != JW_OK) {
        fprintf(stderr, "setup failed\n");
        goto done;
    }
    if (misclassify) misclassify_slice = (int)p.damage_slice;
    if (truncate) --sizes[p.damage_slice];
    if (drop_form) {
        hidden = first_form_of_slice(p.damage_slice);
        if (hidden < 0) {
            fprintf(stderr, "setup failed: slice %u has no form row\n", p.damage_slice);
            setup = 0;
            goto done;
        }
    }
    ok = self_check(m) && names_unique() && check_forms(hidden);
    for (s = 0; ok && s < SLICES; ++s)
        ok = walk(s, slices[s], sizes[s], NULL, &p, counts[s], 0, s == p.damage_slice ? p.damage : UNDAMAGED,
                  REPLAY_P2) &&
             check_floors(s, counts[s], pinned[s]);
    for (s = 0; ok && s < SLICES; ++s)
        if (!p.structure_only[s])
            ok = slice_table[s].profile == 4
                     ? walk(s, slices[s], sizes[s], m4, &p, counts[s], s == p.damage_slice ? p.invert_first : 0,
                            UNDAMAGED, REPLAY_P4_EXACT)
                     : walk(s, slices[s], sizes[s], m, &p, counts[s], s == p.damage_slice ? p.invert_first : 0,
                            UNDAMAGED, REPLAY_P2);
    ok = ok && check_totals(counts, &p, 0, only);
    /* The profile 2 slices again on profile 4, same forced supervisor mode: no exception
     * occurs in them, so every compared case must give the profile 2 result. */
    for (s = 0; ok && s < SLICES; ++s)
        if (!p.structure_only[s] && slice_table[s].profile != 4)
            ok = walk(s, slices[s], sizes[s], m4, &p, counts4[s], s == p.damage_slice ? p.p4_wrong : 0, UNDAMAGED,
                      REPLAY_P4_FORCED);
    ok = ok && check_totals(counts4, &p, 1, only);
    if (ok) report(counts, counts4, &p);
done:
    if (m) jw_machine_destroy(m);
    if (m4) jw_machine_destroy(m4);
    free(flat);
    for (s = 0; s < SLICES; ++s) free(slices[s]);
    return ok ? 0 : (setup && m && m4 ? 1 : 2);
}
