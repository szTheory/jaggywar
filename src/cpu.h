#ifndef JW_CPU_H
#define JW_CPU_H
#include "machine_internal.h"

/* One instruction stages its memory writes here and commits them only after
 * every check has passed. MOVEM.L of 16 registers is the largest transfer. */
#define JW_MAX_WRITES 16u
/* The status-register bits of a 68000: T, S, interrupt mask and CCR. */
#define JW_SR_IMPLEMENTED UINT32_C(0xa71f)
typedef struct jw_write { uint32_t address, width, value; } jw_write;
/* The kind of the last data access a helper refused, so the machine step can
 * tell a refused data access from a refused instruction fetch. A successful
 * access never sets it. */
typedef enum { JW_ACCESS_NONE, JW_ACCESS_READ, JW_ACCESS_WRITE } jw_access;
/* A strobe access changes the staged copy of the EEPROM serial state, so a
 * refused instruction changes no chip state. The copy is valid when used. */
typedef struct jw_writes {
    jw_write entry[JW_MAX_WRITES];
    unsigned count;
    jw_eeprom eeprom;
    int eeprom_used;
    jw_access access;
    uint32_t access_width;
} jw_writes;

/* Callers stage no more than JW_MAX_WRITES entries per instruction. */
static inline void jw_writes_add(jw_writes *writes, uint32_t address, uint32_t width, uint32_t value)
{
    jw_write *w = &writes->entry[writes->count++];
    w->address = address; w->width = width; w->value = value;
}

/* The only code that changes the S bit. sp is always the active A7 and
 * inactive_sp the other mode's pointer, so a change of mode swaps them. */
static inline void jw_set_sr(jw_state *state, uint32_t new_sr)
{
    if ((state->sr ^ new_sr) & UINT32_C(0x2000)) {
        const uint32_t active = state->sp;
        state->sp = state->inactive_sp;
        state->inactive_sp = active;
    }
    state->sr = new_sr;
}

static inline uint32_t be16(const uint8_t *p)
{ return ((uint32_t)p[0] << 8) | (uint32_t)p[1]; }
static inline uint32_t be32(const uint8_t *p)
{ return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3]; }
static inline void store_be(uint8_t *p, uint32_t width, uint32_t value)
{
    uint32_t i;
    for (i = 0; i < width; ++i) p[i] = (uint8_t)(value >> (8*(width-1-i)));
}

/* Flat 24-bit memory of the CPU test build. Only a test harness defines these;
 * the shipped library never references them. */
uint8_t jw_flat_load(uint32_t address);
void jw_flat_store(uint32_t address, uint8_t byte);

/* RAM extent is also the write bound. A diagnostic handoff can additionally
 * supply read-only cartridge bytes for instruction fetch and operand reads. */
static inline int mem_extent(uint32_t address, uint32_t width)
{
    /* Width 0 is not a read: refuse it so a caller cannot validate zero bytes
     * and then read four (IN-05). */
    if (width == 0) return 0;
#ifdef JW_TEST_FLAT_BUS
    return width == 1 || !(address & 1);
#else
    return (width == 1 || !(address & 1)) && address < JW_ARENA_BYTES && width <= JW_ARENA_BYTES-address;
#endif
}
static inline int mem_read_extent(const jw_machine *machine, uint32_t address, uint32_t width)
{
    if (width == 0) return 0;
#ifdef JW_TEST_FLAT_BUS
    (void)machine;
    return mem_extent(address, width);
#else
    if (mem_extent(address, width)) return 1;
    if (machine->cartridge && address >= JW_CARTRIDGE_BASE && (width == 1 || !(address & 1))) {
        const uint32_t offset = address - JW_CARTRIDGE_BASE;
        return offset < machine->cartridge_bytes && width <= machine->cartridge_bytes - offset;
    }
    if (!machine->handoff || address < JW_HANDOFF_ROM_BASE || (width != 1 && (address & 1)))
        return 0;
    const uint32_t offset = address - JW_HANDOFF_ROM_BASE;
    return offset < JW_HANDOFF_ROM_BYTES && width <= JW_HANDOFF_ROM_BYTES - offset;
#endif
}
/* A data-operand read may come from RAM or the admitted cartridge image, but not
 * from the profile-5 handoff ROM. This is the read extent for MOVEM, which is an
 * operand read like any other; admitting the handoff ROM here would change
 * profile-5 results, which stay byte-identical. */
static inline int mem_cartridge_extent(const jw_machine *machine, uint32_t address, uint32_t width)
{
#ifdef JW_TEST_FLAT_BUS
    (void)machine;
    return mem_extent(address, width);
#else
    if (width == 0) return 0;
    if (mem_extent(address, width)) return 1;
    if (machine->cartridge && address >= JW_CARTRIDGE_BASE && (width == 1 || !(address & 1))) {
        const uint32_t offset = address - JW_CARTRIDGE_BASE;
        return offset < machine->cartridge_bytes && width <= machine->cartridge_bytes - offset;
    }
    return 0;
#endif
}
static inline uint32_t mem_read(const jw_machine *machine, uint32_t address, uint32_t width)
{
#ifdef JW_TEST_FLAT_BUS
    uint32_t i, value = 0;
    (void)machine;
    for (i = 0; i < width; ++i) value = (value << 8) | jw_flat_load((address+i) & UINT32_C(0xffffff));
    return value;
#else
    const uint8_t *source = (machine->cartridge && address >= JW_CARTRIDGE_BASE)
        ? machine->cartridge + (address - JW_CARTRIDGE_BASE)
        : (machine->handoff && address >= JW_HANDOFF_ROM_BASE)
            ? machine->handoff + machine->handoff_header_bytes + JW_ARENA_BYTES + (address - JW_HANDOFF_ROM_BASE)
            : machine->ram + address;
    /* Widths other than 1, 2 and 4 read nothing, so a width-0 read cannot read
     * four bytes past a zero-byte validation (IN-05). */
    return width == 1 ? source[0] : width == 2 ? be16(source) : width == 4 ? be32(source) : 0;
#endif
}
static inline void mem_write(jw_machine *machine, uint32_t address, uint32_t width, uint32_t value)
{
#ifdef JW_TEST_FLAT_BUS
    uint32_t i;
    (void)machine;
    for (i = 0; i < width; ++i)
        jw_flat_store((address+i) & UINT32_C(0xffffff), (uint8_t)(value >> (8*(width-1-i))));
#else
    store_be(machine->ram+address, width, value);
#endif
}

/* Both may clock the EEPROM of a cartridge machine into writes->eeprom. */
int jw_bus_read(const jw_machine *machine, const jw_state *candidate, jw_writes *writes, uint32_t address,
                uint32_t width, uint32_t *value);
int jw_bus_writable(const jw_machine *machine, jw_writes *writes, uint32_t address, uint32_t width,
                    uint32_t value);
void jw_move_flags(jw_state *state, uint32_t value, uint32_t sign);
void jw_arithmetic_flags(jw_state *state, uint32_t a, uint32_t b, uint32_t result, uint32_t mask, int subtract);
/* Development-profile instruction forms. Returns 0 for an unsupported shape, -1
 * for a fault of *fault_kind at *fault_address, and 1 for a validated candidate
 * state plus staged writes. Never mutates the machine. */
int jw_development_step(const jw_machine *machine, jw_state *candidate, uint32_t opcode,
                        uint32_t *fault_address, jw_writes *writes, jw_fault *fault_kind);

/* A guest-visible exception waiting to be delivered: its vector number and the
 * program counter to stack. */
typedef struct jw_exception { uint32_t vector, pc; } jw_exception;
/* The two frame shapes the entry builds: the six-byte SR + PC frame of every
 * vector but 3, and the 14-byte group-0 frame of an address error. */
typedef enum { JW_FRAME_SIX, JW_FRAME_GROUP0 } jw_frame_kind;
/* The fields of the group-0 frame that do not come from the raised exception. */
typedef struct jw_group0 {
    uint32_t status_word;      /* R/W bit 4, I/N bit 3, FC bits 2-0 */
    uint32_t access_address;   /* recomputed effective address */
    uint32_t instruction;      /* the faulting instruction's first word */
    uint32_t stacked_pc;       /* clamped candidate next program counter */
} jw_group0;
/* The forms a profile with the exceptions flag adds: TRAP, TRAPV, CHK and the
 * supervisor instructions (SR immediates, MOVE to and from SR, MOVE USP, STOP,
 * RTE). Returns 0 for a word that is not one (or does not raise now), 1 for a
 * validated candidate with no exception, 2 for an exception pending in *raised
 * (the candidate carries the instruction's own effects) and -1 for a fault of
 * *fault_kind at *fault_address. Memory a form writes is staged in `writes`.
 * Never mutates the machine. The caller has already raised the privilege
 * violation for a privileged word in user mode. */
int jw_exception_step(const jw_machine *machine, jw_state *candidate, uint32_t opcode,
                      uint32_t *fault_address, jw_writes *writes, jw_fault *fault_kind, jw_exception *raised);
/* Stage the frame and take the handler from the vector slot. A NULL group0
 * payload stages the six-byte SR + PC frame of every vector but 3; a payload
 * stages the 14-byte group-0 frame of a vector-3 address error. The entry runs
 * in supervisor mode on the supervisor stack, as the candidate's status
 * register is stacked before it. Returns 1 with the candidate redirected, or 0
 * with *fault_address set; never mutates the machine. */
int jw_exception_enter(const jw_machine *machine, jw_state *candidate, jw_writes *writes,
                       const jw_exception *raised, const jw_group0 *group0,
                       uint32_t *fault_address);
#endif
