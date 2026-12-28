#include "cpu.h"
#include "legality.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(CHAR_BIT == 8, "Jaggywar requires 8-bit bytes");
_Static_assert(sizeof(uint32_t) == 4 && sizeof(uint64_t) == 8, "integer widths");
_Static_assert(JW_HANDOFF_TIMED_HEADER_BYTES == JW_HANDOFF_HEADER_BYTES +
               2u * (JW_TOM_TIMING_REGISTERS + 2u), "timed handoff header layout");

#ifdef JW_TESTING
extern void *jw_test_allocate(size_t size);
#endif

static const jw_profile_desc profiles[] = {
    {JW_PROFILE_DIAGNOSTIC_NTSC, "jaggywar-diagnostic-ntsc", 16, 2, 0, 0, 0, 0,
     JW_CONTENT_ENVELOPE, 0u, 0u, JW_MAX_CONTENT_BYTES, JW_MAX_PAYLOAD_BYTES},
    {JW_PROFILE_DEVELOPMENT_DIRECT_LOAD, "jaggywar-development-direct-load", 160, 120, 1,
     UINT64_C(0x0000000280a0c000), UINT64_C(0x000100014050b000), 0,
     JW_CONTENT_ENVELOPE, 0u, 0u, JW_MAX_CONTENT_BYTES, JW_MAX_PAYLOAD_BYTES},
    {JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_320X240, "jaggywar-development-direct-load-320x240", 320, 240, 1,
     UINT64_C(0x000000050140c000), 0, 0,
     JW_CONTENT_ENVELOPE, 0u, 0u, JW_MAX_CONTENT_BYTES, JW_MAX_PAYLOAD_BYTES},
    {JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS, "jaggywar-development-direct-load-exceptions", 160, 120, 1,
     UINT64_C(0x0000000280a0c000), UINT64_C(0x000100014050b000), 1,
     JW_CONTENT_ENVELOPE, 0u, 0u, JW_MAX_CONTENT_BYTES, JW_MAX_PAYLOAD_BYTES},
    {JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM, "jaggywar-development-direct-load-tom", 160, 120, 1,
     UINT64_C(0x0000000280a0c000), 0, 1,
     JW_CONTENT_ENVELOPE, 0u, 0u, JW_MAX_CONTENT_BYTES, JW_MAX_PAYLOAD_BYTES},
    {JW_PROFILE_RAW_CARTRIDGE, "jaggywar-raw-cartridge-policy-boot", 160, 120, 1, 0, 0, 1,
     JW_CONTENT_RAW_CARTRIDGE, 0x2000u, UINT32_C(0x1FFFFC), JW_CARTRIDGE_MAX_BYTES, 0u}
};
const jw_profile_desc *jw_profile_lookup(uint32_t id)
{
    size_t i;
    for (i = 0; i < sizeof(profiles)/sizeof(profiles[0]); ++i)
        if (profiles[i].id == id) return &profiles[i];
    return NULL;
}

jw_status jw_profile_query(uint32_t id, jw_profile *out)
{
    const jw_profile_desc *desc;
    if (!out) return JW_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    desc = jw_profile_lookup(id);
    if (!desc) return JW_UNSUPPORTED_PROFILE;
    out->profile_id = id;
    out->name = desc->name;
    out->arena_bytes = JW_ARENA_BYTES;
    out->max_payload_bytes = desc->max_payload_bytes;
    out->max_content_bytes = desc->max_content_bytes;
    out->max_work_steps = JW_MAX_WORK_STEPS;
    out->allocation_bytes = sizeof(jw_machine) +
        (desc->content_kind == JW_CONTENT_RAW_CARTRIDGE ? (size_t)JW_CARTRIDGE_MAX_BYTES : 0u);
    out->admission_available = 1;
    out->execution_available = 1;
    out->input_available = 1;
    /* Profile 6's descriptor accepts no attribute phrase, so every object-list
     * field its render path could produce faults (src/devices.c render_field).
     * Report no video rather than advertising a capability the machine cannot
     * deliver; a VMODE-enabling run must not read as a supported device. */
    out->video_available = id != JW_PROFILE_RAW_CARTRIDGE;
    out->audio_available = 1;
    out->logical_input_ports = 2;
    out->logical_input_mask = JW_PAD_MASK;
    out->max_video_width = out->video_available ? desc->width : 0u;
    out->max_video_height = out->video_available ? desc->height : 0u;
    out->media_available = id == JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM;
    return JW_OK;
}
jw_status jw_machine_create(const jw_config *config, jw_machine **out)
{
    const jw_profile_desc *desc;
    if (!out) return JW_INVALID_ARGUMENT;
    *out = NULL;
    if (!config) return JW_INVALID_ARGUMENT;
    if (config->api_version != JW_API_VERSION) return JW_UNSUPPORTED;
    desc = jw_profile_lookup(config->profile_id);
    if (!desc) return JW_UNSUPPORTED_PROFILE;
#ifdef JW_TESTING
    *out = jw_test_allocate(sizeof(jw_machine));
#else
    *out = calloc(1, sizeof(jw_machine));
#endif
    if (*out) {
        (*out)->profile_id = config->profile_id;
        jw_eeprom_erase((*out)->eeprom_cells);
        /* The raw cartridge owns a second buffer; profiles 1 to 5 pay nothing. */
        if (desc->content_kind == JW_CONTENT_RAW_CARTRIDGE) {
#ifdef JW_TESTING
            (*out)->cartridge = jw_test_allocate(JW_CARTRIDGE_MAX_BYTES);
#else
            (*out)->cartridge = calloc(1, JW_CARTRIDGE_MAX_BYTES);
#endif
            if (!(*out)->cartridge) {
                free(*out);
                *out = NULL;
                return JW_OUT_OF_MEMORY;
            }
            (*out)->cartridge_bytes = 0;
            (*out)->cartridge_capacity = JW_CARTRIDGE_MAX_BYTES;
            (*out)->cartridge_entry_offset = desc->entry_offset;
            (*out)->cartridge_initial_stack = desc->initial_stack;
        }
    }
    return *out ? JW_OK : JW_OUT_OF_MEMORY;
}
void jw_machine_destroy(jw_machine *machine)
{
    if (machine) {
        free(machine->handoff);
        free(machine->cartridge);
    }
    free(machine);
}

jw_status jw_machine_load_cartridge_handoff(jw_machine *machine, const uint8_t *bytes, size_t size)
{
    if (!machine || !bytes) return JW_INVALID_ARGUMENT;
    if (machine->profile_id != JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM) return JW_UNSUPPORTED_PROFILE;
    if (size > JW_HANDOFF_TIMED_CONTENT_BYTES) return JW_LIMIT_EXCEEDED;
    if (size < 4) return JW_MALFORMED_CONTENT;
    const int timed = !memcmp(bytes, "JWH2", 4);
    if (!timed && memcmp(bytes, "JWH1", 4)) return JW_UNSUPPORTED_FORMAT;
    const uint32_t header = timed ? JW_HANDOFF_TIMED_HEADER_BYTES : JW_HANDOFF_HEADER_BYTES;
    if (size != header + JW_ARENA_BYTES + JW_HANDOFF_ROM_BYTES) return JW_MALFORMED_CONTENT;

    const uint32_t sp = be32(bytes + 64), inactive_sp = be32(bytes + 68);
    const uint32_t pc = be32(bytes + 72), sr = be32(bytes + 76);
    const uint8_t *ram = bytes + header;
    if ((sp & 1u) || sp > JW_ARENA_BYTES || (inactive_sp & 1u) || inactive_sp > JW_ARENA_BYTES ||
        (pc & 1u) || pc < JW_HANDOFF_ROM_BASE || pc - JW_HANDOFF_ROM_BASE > JW_HANDOFF_ROM_BYTES - 2u ||
        (sr & ~UINT32_C(0x271f)) || be32(bytes + 80) || be32(ram) != sp || be32(ram + 4) != pc)
        return JW_MALFORMED_CONTENT;
    if (timed) {
        const uint8_t *timing = bytes + JW_HANDOFF_HEADER_BYTES;
        for (size_t n = 0; n < JW_TOM_TIMING_REGISTERS; ++n) {
            const uint16_t mask = n == JW_TOM_HP || n == JW_TOM_HVS ? 0x3ffu : 0x7ffu;
            if (be16(timing + 2*n) > mask) return JW_MALFORMED_CONTENT;
        }
        if (be16(timing + 2*JW_TOM_TIMING_REGISTERS) > 0x3ffu) return JW_MALFORMED_CONTENT;
        const uint16_t vi = (uint16_t)be16(timing + 2*(JW_TOM_TIMING_REGISTERS+1));
        if (vi > 0x7ffu || (vi && !(vi&1u))) return JW_MALFORMED_CONTENT;
    }

    uint8_t *handoff = malloc(size);
    if (!handoff) return JW_OUT_OF_MEMORY;
    memcpy(handoff, bytes, size);
    free(machine->handoff);
    machine->handoff = handoff;
    machine->handoff_header_bytes = header;
    jw_eeprom_erase(machine->eeprom_cells);
    return jw_machine_reset(machine);
}
/* Raw profile-6 admission: size, then magic, then structure, all before the
 * first write. The cartridge is its own storage; nothing here touches payload,
 * load_address or handoff. The descriptor is resolved by the only caller,
 * jw_machine_load, which reaches here only for a raw-cartridge profile, so no
 * lookup is repeated here. */
static jw_status load_raw_cartridge(jw_machine *machine, const uint8_t *bytes, size_t size)
{
    if (size > (size_t)machine->cartridge_capacity) return JW_LIMIT_EXCEEDED;
    if ((size >= 4 && (!memcmp(bytes, "JGD1", 4) || !memcmp(bytes, "JWH1", 4) ||
                       !memcmp(bytes, "JWH2", 4) || !memcmp(bytes, "\x7f" "ELF", 4))) ||
        (size >= 2 && !memcmp(bytes, "PK", 2)))
        return JW_UNSUPPORTED_FORMAT;
    if (size < (size_t)machine->cartridge_entry_offset + 2u) return JW_MALFORMED_CONTENT;
    /* No operation below this point can fail. Input must be disjoint from the
     * instance allocation, as documented by the public load contract. */
    memcpy(machine->cartridge, bytes, size);
    machine->cartridge_bytes = (uint32_t)size;
    jw_eeprom_erase(machine->eeprom_cells);
    memset(&machine->state, 0, sizeof(machine->state));
    machine->state.content = JW_LOADED;
    machine->state.load_address = 0;
    machine->state.payload_bytes = 0;
    machine->state.entry_address = JW_CARTRIDGE_BASE + machine->cartridge_entry_offset;
    machine->state.initial_stack = machine->cartridge_initial_stack;
    return jw_machine_reset(machine);
}
jw_status jw_machine_load(jw_machine *machine, const uint8_t *bytes, size_t size)
{
    uint32_t load, entry, stack, count;
    const jw_profile_desc *desc;
    if (!machine || !bytes) return JW_INVALID_ARGUMENT;
    desc = jw_profile_lookup(machine->profile_id);
    if (desc && desc->content_kind == JW_CONTENT_RAW_CARTRIDGE)
        return load_raw_cartridge(machine, bytes, size);
    if (size > JW_MAX_CONTENT_BYTES) return JW_LIMIT_EXCEEDED;
    if (size < 32) return JW_MALFORMED_CONTENT;
    if (memcmp(bytes, "JGD1", 4) || be16(bytes + 4) != 1) return JW_UNSUPPORTED_FORMAT;
    if (be16(bytes + 6) != 32) return JW_MALFORMED_CONTENT;
    if (be32(bytes + 8) != machine->profile_id) return JW_UNSUPPORTED_PROFILE;
    if (be32(bytes + 28) != 0) return JW_MALFORMED_CONTENT;
    count = be32(bytes + 24);
    if (count < 2 || count > JW_MAX_PAYLOAD_BYTES) return JW_LIMIT_EXCEEDED;
    if (size != 32 + (size_t)count) return JW_MALFORMED_CONTENT;
    load = be32(bytes + 12);
    entry = be32(bytes + 16);
    stack = be32(bytes + 20);
    if ((load & 1) || load < 0x1000 || load > JW_ARENA_BYTES || count > JW_ARENA_BYTES - load) return JW_MALFORMED_CONTENT;
    if ((entry & 1) || entry < load || entry - load > count - 2) return JW_MALFORMED_CONTENT;
    if ((stack & 1) || stack < 0x1004 || stack > JW_ARENA_BYTES) return JW_MALFORMED_CONTENT;
    /* No operation below this point can fail. Input must be disjoint from the
     * instance allocation, as documented by the public load contract. */
    free(machine->handoff);
    machine->handoff = NULL;
    machine->handoff_header_bytes = 0;
    memset(machine->payload, 0, sizeof(machine->payload));
    memcpy(machine->payload, bytes + 32, count);
    jw_eeprom_erase(machine->eeprom_cells);
    memset(&machine->state, 0, sizeof(machine->state));
    machine->state.content = JW_LOADED;
    machine->state.load_address = load;
    machine->state.payload_bytes = count;
    machine->state.entry_address = entry;
    machine->state.initial_stack = stack;
    return jw_machine_reset(machine);
}
/* Policy boot, not a retail reset. For profile 6 the non-handoff branch below
 * is the policy boot: PC, SP and SR come from the entry and stack values
 * load_raw_cartridge copied onto the machine, because the 68000's reset vectors
 * read the boot ROM this model does not execute. See docs/policy-boot.md. */
jw_status jw_machine_reset(jw_machine *machine)
{
    if (!machine) return JW_INVALID_ARGUMENT;
    if (machine->handoff) {
        const uint8_t *bytes = machine->handoff;
        memset(&machine->state, 0, sizeof(machine->state));
        machine->state.content = JW_LOADED;
        for (size_t n = 0; n < 8; ++n) machine->state.d[n] = be32(bytes + 4 + 4*n);
        for (size_t n = 0; n < 7; ++n) machine->state.a[n] = be32(bytes + 36 + 4*n);
        machine->state.sp = machine->state.initial_stack = be32(bytes + 64);
        machine->state.inactive_sp = be32(bytes + 68);
        machine->state.pc = machine->state.entry_address = be32(bytes + 72);
        machine->state.sr = be32(bytes + 76);
        memcpy(machine->ram, bytes + machine->handoff_header_bytes, sizeof(machine->ram));
        jw_devices_reset(machine);
        if (machine->handoff_header_bytes == JW_HANDOFF_TIMED_HEADER_BYTES) {
            const uint8_t *timing = bytes + JW_HANDOFF_HEADER_BYTES;
            for (size_t n = 0; n < JW_TOM_TIMING_REGISTERS; ++n)
                machine->devices.tom_timing[n] = (uint16_t)be16(timing + 2*n);
            machine->devices.tom_heq = (uint16_t)be16(timing + 2*JW_TOM_TIMING_REGISTERS);
            machine->devices.vi_compare = (uint16_t)be16(timing + 2*(JW_TOM_TIMING_REGISTERS+1));
        }
        return JW_OK;
    }
    memset(machine->ram, 0, sizeof(machine->ram));
    jw_devices_reset(machine);
    machine->state.pc = machine->state.entry_address;
    machine->state.sp = machine->state.initial_stack;
    machine->state.total_steps = 0;
    memset(machine->state.d, 0, sizeof(machine->state.d));
    memset(machine->state.a, 0, sizeof(machine->state.a));
    machine->state.sr = machine->state.content == JW_LOADED ? 0x2700 : 0;
    machine->state.stopped = 0;
    machine->state.video_olp=machine->state.video_mode=machine->state.video_phase=0;
    machine->state.video_fields=0;
    machine->state.audio_mode=machine->state.audio_divider=machine->state.audio_phase=0;
    machine->state.audio_pairs=0;
    memset(&machine->state.tom, 0, sizeof(machine->state.tom));
    machine->state.pads[0] = machine->state.pads[1] = 0;
    machine->state.retired_instructions = machine->state.interrupt_entries = 0;
    machine->state.idle_ticks = machine->state.virtual_ticks = 0;
    machine->state.fault = JW_FAULT_NONE;
    machine->state.fault_pc = machine->state.fault_address = 0;
    machine->state.fault_opcode = machine->state.fault_opcode_valid = 0;
    machine->state.inactive_sp = 0;
    machine->state.fault_processor = JW_PROCESSOR_68000;
    if (machine->state.content == JW_LOADED) {
        memcpy(machine->ram + machine->state.load_address, machine->payload, machine->state.payload_bytes);
    }
    return JW_OK;
}
jw_status jw_machine_inspect(const jw_machine *machine, jw_state *out)
{
    if (!out) return JW_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    if (!machine) return JW_INVALID_ARGUMENT;
    *out = machine->state;
    return JW_OK;
}
const char *jw_status_string(jw_status status)
{
    switch (status) {
    case JW_OK: return "ok";
    case JW_GUEST_FAULT: return "guest_fault";
    case JW_INVALID_ARGUMENT: return "invalid_argument";
    case JW_UNSUPPORTED: return "unsupported";
    case JW_MALFORMED_CONTENT: return "malformed_content";
    case JW_LIMIT_EXCEEDED: return "limit_exceeded";
    case JW_OUT_OF_MEMORY: return "out_of_memory";
    case JW_NOT_READY: return "not_ready";
    case JW_EXECUTION_UNAVAILABLE: return "execution_unavailable";
    case JW_UNSUPPORTED_FORMAT: return "unsupported_format";
    case JW_UNSUPPORTED_PROFILE: return "unsupported_profile";
    default: return "unknown_status";
    }
}

jw_status jw_machine_read_ram(const jw_machine *machine, uint32_t address, uint8_t *bytes, size_t count, size_t *copied)
{
    if (!copied) return JW_INVALID_ARGUMENT;
    *copied = 0;
    if (!machine || (!bytes && count) || count > 256 || address > JW_ARENA_BYTES || count > JW_ARENA_BYTES-address)
        return JW_INVALID_ARGUMENT;
    if (count) memcpy(bytes, machine->ram+address, count);
    *copied = count;
    return JW_OK;
}

/* The flat CPU test build routes no write to a device. */
#ifndef JW_TEST_FLAT_BUS
static void tom_write(jw_tom_state *tom, uint32_t address, uint32_t value, int *restarted)
{
    if (address == 0xf00050 || address == 0xf00052) {
        if (address == 0xf00050) tom->pit0 = value; else tom->pit1 = value;
        tom->period = tom->pit0 ? ((uint64_t)tom->pit0+1)*((uint64_t)tom->pit1+1) : 0;
        tom->countdown = tom->period;
        *restarted = 1;
    } else if (address == 0xf000e0) {
        tom->enabled = (value & 8) != 0;
        tom->object_enabled = (value & 4) != 0;
        if (value & 0x400) tom->object_pending = 0;
        if (value & 0x800) tom->pending = 0;
    } else if (address == 0xf000e2) tom->priority_restored = 1;
}
static void vi_write(jw_devices *devices, uint32_t value)
{
    devices->vi_enabled = (value & 1u) != 0;
    if (value & 0x0100u) devices->vi_pending = 0;
}
#endif
static void tom_tick(jw_tom_state *tom, int restarted)
{
    if (!tom->pit0 || restarted) return;
    if (--tom->countdown == 0) { tom->pending = 1; tom->countdown = tom->period; }
}
/* Decode into a small candidate and a bounded write list. No guest
 * instruction commits a register or memory write before all checks succeed. */
static int cpu_step(jw_machine *machine, const jw_input *input, int *timer_restarted)
{
    jw_state next = machine->state;
    uint32_t pc = next.pc, op = 0, address = pc, width = 0, value = 0;
    jw_fault fault = JW_FAULT_ADDRESS;
    int valid_opcode = 0, development = 0, pending = 0;
    jw_exception raised = {0, 0};
    jw_writes writes;
    unsigned i;
    const jw_profile_desc *profile = jw_profile_lookup(machine->profile_id);
    writes.count = 0;
    writes.eeprom_used = 0;
    writes.access = JW_ACCESS_NONE;
    writes.access_width = 0;
    next.pads[0] = input->pads[0]; next.pads[1] = input->pads[1];
    /* A profile with exceptions has a user mode: S may be clear. */
    if ((!profile->exceptions && (next.sr & 0x2000) == 0) || (next.sr & ~UINT32_C(0x271f))) { fault = JW_FAULT_STATUS; goto fail; }
    if (!mem_read_extent(machine, pc, 2)) goto fail;
    op = mem_read(machine, pc, 2); valid_opcode = 1;
    next.pc = pc+2;
    if (profile->exceptions) {
        if ((next.sr & 0x2000) == 0 && jw_word_privileged((uint16_t)op)) {
            /* The privilege violation comes before any decode or operand read and
             * stacks the address of the instruction itself. */
            raised.vector = 8; raised.pc = pc;
            pending = 1; development = 1;
        } else if (jw_word_line_a((uint16_t)op) || jw_word_line_f((uint16_t)op) || jw_word_illegal((uint16_t)op)) {
            /* Line-A, line-F and illegal words stack the address of the word. */
            raised.vector = jw_word_line_a((uint16_t)op) ? 10 : jw_word_line_f((uint16_t)op) ? 11 : 4;
            raised.pc = pc;
            pending = 1; development = 1;
        } else {
            int done = jw_exception_step(machine, &next, op, &address, &writes, &fault, &raised);
            if (done < 0) goto fail;
            if (done == 2) pending = 1;
            development = done > 0;
        }
    }
    if (!development && profile->development) {
        development = jw_development_step(machine, &next, op, &address, &writes, &fault);
        if (development < 0) {
            /* A zero divisor is an exception where the profile has them. */
            if (!profile->exceptions || fault != JW_FAULT_DIVIDE_BY_ZERO) goto fail;
            /* DIVS and DIVU clear C. Preserve the undefined N, Z and V bits. */
            next.sr &= ~UINT32_C(1);
            raised.vector = 5; raised.pc = next.pc;
            pending = 1; development = 1;
        }
    }
    if (pending && !jw_exception_enter(machine, &next, &writes, &raised, NULL, &address)) {
        fault = JW_FAULT_EXCEPTION_DELIVERY;
        goto fail;
    }
    if (development) {
        /* Candidate already validated; share the single commit path below. */
    } else if ((op & 0xf100) == 0x7000) {
        value = (op & 0x80) ? (op & 0xff) | UINT32_C(0xffffff00) : op & 0xff;
        next.d[(op >> 9) & 7] = value;
        jw_move_flags(&next, value, UINT32_C(0x80000000));
    } else if ((op & 0xfff8) == 0x23c0) {
        address = pc+2;
        if (!mem_read_extent(machine, address, 4)) goto fail;
        address = mem_read(machine, address, 4); width = 4;
        value = next.d[op & 7];
        if (!jw_bus_writable(machine, &writes, address, width, value)) goto fail;
        next.pc = pc+6;
        jw_move_flags(&next, value, UINT32_C(0x80000000));
    } else if (op == 0x33fc || op == 0x23fc) {
        uint32_t immediate_width = op == 0x33fc ? 2u : 4u;
        address = pc+2;
        if (!mem_read_extent(machine, address, immediate_width+4)) goto fail;
        value = mem_read(machine, address, immediate_width);
        address = mem_read(machine, pc+2+immediate_width, 4); width = immediate_width;
        if (!jw_bus_writable(machine, &writes, address, width, value)) goto fail;
        next.pc = pc+6+immediate_width;
        jw_move_flags(&next, value, width == 2 ? UINT32_C(0x8000) : UINT32_C(0x80000000));
    } else if ((op & 0xf1ff) == 0x3039 || (op & 0xf1ff) == 0x2039) {
        uint32_t n = (op >> 9) & 7, size = (op & 0x1000) ? 2u : 4u;
        address = pc+2;
        if (!mem_read_extent(machine, address, 4)) goto fail;
        address = mem_read(machine, address, 4);
        if (!jw_bus_read(machine, &next, &writes, address, size, &value)) goto fail;
        next.d[n] = size == 2 ? (next.d[n] & UINT32_C(0xffff0000)) | value : value;
        next.pc = pc+6;
        jw_move_flags(&next, value, size == 2 ? UINT32_C(0x8000) : UINT32_C(0x80000000));
    } else if ((op & 0xf1f8) == 0x5040 || (op & 0xf1f8) == 0x5080) {
        uint32_t n = op & 7, q = (op >> 9) & 7;
        uint32_t mask = (op & 0x80) ? UINT32_MAX : UINT32_C(0xffff);
        uint32_t old = next.d[n];
        if (!q) q = 8;
        value = (old+q) & mask;
        next.d[n] = (old & ~mask) | value;
        jw_arithmetic_flags(&next, old, q, value, mask, 0);
    } else if ((op & 0xfff8) == 0x0c40 || (op & 0xfff8) == 0x0c80) {
        uint32_t size = (op & 0x80) ? 4u : 2u;
        uint32_t mask = size == 2 ? UINT32_C(0xffff) : UINT32_MAX;
        /* The immediate is part of the instruction stream, not a data operand:
         * fetch it like every other immediate so a refused read sets no
         * data-access kind and cannot be converted to an address error. */
        address = pc+2;
        if (!mem_read_extent(machine, address, size)) goto fail;
        value = mem_read(machine, address, size);
        jw_arithmetic_flags(&next, next.d[op & 7], value, next.d[op & 7]-value, mask, 1);
        next.pc = pc+2+size;
    } else if ((op & 0xff00) == 0x6000 || (op & 0xff00) == 0x6600) {
        uint32_t displacement = op & 0xff, target;
        if (!displacement) {
            address = pc+2;
            if (!mem_read_extent(machine, address, 2)) goto fail;
            displacement = mem_read(machine, address, 2);
            if (displacement & 0x8000) displacement |= UINT32_C(0xffff0000);
            next.pc = pc+4;
        } else if (displacement & 0x80) displacement |= UINT32_C(0xffffff00);
        if ((op & 0xff00) == 0x6000 || !(next.sr & 4)) {
            target = pc+2+displacement; address = target;
            if (!mem_read_extent(machine, target, 2)) goto fail;
            next.pc = target;
        }
    } else if (op == 0x4e73) {
        uint32_t restored_pc, restored_sr;
        address = next.sp;
        if (!mem_extent(address, 6)) goto fail;
        restored_sr = mem_read(machine, address, 2); restored_pc = mem_read(machine, address+2, 4);
        if (!(restored_sr & 0x2000) || (restored_sr & ~UINT32_C(0x271f))) { fault = JW_FAULT_STATUS; goto fail; }
        address = restored_pc;
        if (!mem_read_extent(machine, address, 2)) goto fail;
        next.pc = restored_pc; next.sr = restored_sr; next.sp += 6;
    } else if (op == 0x4e72) {
        address = pc+2;
        if (!mem_read_extent(machine, address, 2)) goto fail;
        value = mem_read(machine, address, 2);
        /* Development profiles store unimplemented bits as zero, as the 68000
         * does; the diagnostic profile refuses them. */
        if (profile->development) value &= JW_SR_IMPLEMENTED;
        /* Only supervisor, no trace, no reserved SR bits in this profile. */
        if ((value & 0x2000) == 0 || (value & ~UINT32_C(0x271f))) { fault = JW_FAULT_STATUS; goto fail; }
        next.sr = value; next.pc = pc+4; next.stopped = 1;
    } else if (op != 0x4e71) { fault = JW_FAULT_UNSUPPORTED_OPCODE; goto fail; }
    if (width) jw_writes_add(&writes, address, width, value);
commit:
    for (i = 0; i < writes.count; ++i) {
        const jw_write *w = &writes.entry[i];
#ifdef JW_TEST_FLAT_BUS
        (void)timer_restarted;
        mem_write(machine, w->address, w->width, w->value);
#else
        if (mem_extent(w->address, w->width)) mem_write(machine, w->address, w->width, w->value);
        else if (w->address==0xf00050 || w->address==0xf00052 || w->address==0xf000e2)
            tom_write(&next.tom, w->address, w->value, timer_restarted);
        else if (w->address==0xf000e0) {
            tom_write(&next.tom, w->address, w->value, timer_restarted);
            if (machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM) vi_write(&machine->devices, w->value);
        }
        else jw_devices_write(machine, &next, w->address, w->width, w->value);
#endif
    }
#ifndef JW_TEST_FLAT_BUS
    if (writes.eeprom_used) {
        machine->devices.eeprom = writes.eeprom;
        jw_eeprom_apply(&machine->devices.eeprom, machine->eeprom_cells);
    }
#endif
    machine->state = next;
    return 1;
fail:
    /* Profile 5 converts a refused odd width>1 RAM data access into a vector-3
     * address error. Delivery is selected by profile id, never by the
     * exceptions flag: profile 4 carries the flag and must stay byte-identical.
     * An odd instruction fetch, an out-of-RAM even access and an odd device or
     * ROM access set no kind or fail the RAM bound, so they keep the fault. */
    if (fault == JW_FAULT_ADDRESS && machine->profile_id == JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM &&
        writes.access != JW_ACCESS_NONE && writes.access_width > 1u && (address & 1u) &&
        address < JW_ARENA_BYTES) {
        const jw_access kind = writes.access;
        jw_state frame_state = machine->state;   /* pre-instruction: no address-register side effect */
        jw_group0 group0;
        jw_exception aerr;
        uint32_t stacked = next.pc;
        if (stacked < pc + 2u) stacked = pc + 2u;
        if (stacked > pc + 10u) stacked = pc + 10u;
        aerr.vector = 3u; aerr.pc = stacked;
        group0.status_word = (kind == JW_ACCESS_READ ? UINT32_C(0x10) : 0u) |
                             ((frame_state.sr & UINT32_C(0x2000)) ? 5u : 1u);
        group0.access_address = address;
        group0.instruction = op;
        group0.stacked_pc = stacked;
        if (jw_exception_enter(machine, &frame_state, &writes, &aerr, &group0, &address)) {
            next = frame_state;
            goto commit;
        }
        fault = JW_FAULT_EXCEPTION_DELIVERY;
    }
    machine->state.fault = fault;
    machine->state.fault_processor = JW_PROCESSOR_68000;
    machine->state.fault_pc = pc;
    machine->state.fault_address = address;
    machine->state.fault_opcode = op;
    machine->state.fault_opcode_valid = (uint32_t)valid_opcode;
    return 0;
}
/* On a profile with exceptions the interrupt is vector 64: it enters supervisor
 * mode through the one entry function (so a user-mode interrupt pushes its frame
 * on the supervisor stack and banks the stack pointers), then raises the mask. A
 * failed entry changes nothing but the fault record. */
static int interrupt_enter(jw_machine *machine)
{
    jw_state next = machine->state;
    jw_writes writes;
    jw_exception raised;
    uint32_t address = next.sp, i;
    raised.vector = 64; raised.pc = next.pc;
    writes.count = 0;
    writes.eeprom_used = 0;
    writes.access = JW_ACCESS_NONE;
    writes.access_width = 0;
    if (!jw_exception_enter(machine, &next, &writes, &raised, NULL, &address)) {
        machine->state.fault = JW_FAULT_EXCEPTION_DELIVERY;
        machine->state.fault_processor = JW_PROCESSOR_68000;
        machine->state.fault_pc = machine->state.pc;
        machine->state.fault_address = address;
        machine->state.fault_opcode = machine->state.fault_opcode_valid = 0;
        return 0;
    }
    next.sr = (next.sr & ~UINT32_C(0x0700)) | 0x0200;
    next.stopped = 0; next.tom.priority_restored = 0;
    for (i = 0; i < writes.count; ++i) mem_write(machine, writes.entry[i].address, writes.entry[i].width, writes.entry[i].value);
    machine->state = next;
    return 1;
}
static int interrupt_step(jw_machine *machine)
{
    jw_state *s = &machine->state;
    if (jw_profile_lookup(machine->profile_id)->exceptions) return interrupt_enter(machine);
    uint32_t target = mem_read(machine, 0x100, 4), frame = s->sp-6, address = s->sp;
    if (s->sp < 6 || !mem_extent(frame, 6)) goto fail;
    address = target;
    if (!mem_read_extent(machine, target, 2)) goto fail;
    mem_write(machine, frame, 2, s->sr);
    mem_write(machine, frame+2, 4, s->pc);
    s->sp = frame; s->pc = target; s->sr = (s->sr & ~UINT32_C(0x8700)) | 0x2200;
    s->stopped = 0; s->tom.priority_restored = 0;
    return 1;
fail:
    s->fault = JW_FAULT_ADDRESS; s->fault_pc = s->pc; s->fault_address = address;
    s->fault_opcode = s->fault_opcode_valid = 0;
    s->fault_processor = JW_PROCESSOR_68000;
    return 0;
}
jw_status jw_machine_advance(jw_machine *machine, uint32_t steps, const jw_input *input, jw_advance_result *out)
{
    if (!out) return JW_INVALID_ARGUMENT;
    memset(out, 0, sizeof(*out));
    out->stop_reason = JW_STOP_ERROR;
    if (!machine || !input) out->status = JW_INVALID_ARGUMENT;
    else if (steps > JW_MAX_WORK_STEPS) out->status = JW_LIMIT_EXCEEDED;
    else if ((input->pads[0] | input->pads[1]) & ~JW_PAD_MASK) out->status = JW_INVALID_ARGUMENT;
    else if (machine->state.content != JW_LOADED) {
        out->status = JW_NOT_READY; out->stop_reason = JW_STOP_NOT_READY;
    } else if (steps == 0) {
        out->status = JW_OK; out->stop_reason = JW_STOP_NO_WORK;
    } else if (steps > UINT64_MAX-machine->state.total_steps ||
               steps > UINT64_MAX-machine->state.retired_instructions ||
               steps > UINT64_MAX-machine->state.interrupt_entries ||
               steps > UINT64_MAX-machine->state.idle_ticks ||
               steps > UINT64_MAX-machine->state.virtual_ticks ||
               steps > UINT64_MAX-machine->state.video_fields ||
               steps > UINT64_MAX-machine->state.audio_pairs) {
        out->status = JW_LIMIT_EXCEEDED;
    } else {
        out->status = JW_OK; out->stop_reason = JW_STOP_BUDGET;
        while (out->actual_steps < steps) {
            if (machine->state.fault) { out->status = JW_GUEST_FAULT; out->stop_reason = JW_STOP_GUEST_FAULT; break; }
            {
                int timer_restarted = 0;
                if (((machine->state.tom.enabled && machine->state.tom.pending) ||
                     (machine->profile_id == JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM && machine->devices.vi_enabled && machine->devices.vi_pending) ||
                     (machine->state.tom.object_enabled && machine->state.tom.object_pending)) && ((machine->state.sr >> 8) & 7) < 2) {
                    if (!interrupt_step(machine)) { out->status = JW_GUEST_FAULT; out->stop_reason = JW_STOP_GUEST_FAULT; break; }
                    ++machine->state.interrupt_entries; ++out->interrupt_entries;
                } else if (!machine->state.stopped) {
                    if (!cpu_step(machine, input, &timer_restarted)) { out->status = JW_GUEST_FAULT; out->stop_reason = JW_STOP_GUEST_FAULT; break; }
                    ++machine->state.retired_instructions; ++out->retired_instructions;
                } else if (machine->state.tom.pit0 || jw_devices_active(machine)) {
                    ++machine->state.idle_ticks; ++out->idle_ticks;
                } else { out->stop_reason = JW_STOP_WAITING; break; }
                machine->state.pads[0] = input->pads[0]; machine->state.pads[1] = input->pads[1];
                ++machine->state.total_steps; ++machine->state.virtual_ticks;
                ++out->actual_steps; ++out->virtual_ticks;
                /* The GPU runs after the 68000 action, so a start written in
                 * this step executes in it, and before the DSP. This order is
                 * emulator policy. A GPU fault keeps the counted step and ticks
                 * no device. */
                if (machine->gpu.go && !jw_risc_run(machine, &machine->gpu)) {
                    out->status = JW_GUEST_FAULT; out->stop_reason = JW_STOP_GUEST_FAULT; break;
                }
                /* The DSP runs after the 68000 action, so a start written in
                 * this step executes in it. This order is emulator policy. A
                 * DSP fault keeps the counted step and ticks no device. */
                if (machine->dsp.go && !jw_risc_run(machine, &machine->dsp)) {
                    out->status = JW_GUEST_FAULT; out->stop_reason = JW_STOP_GUEST_FAULT; break;
                }
                tom_tick(&machine->state.tom, timer_restarted);
                if (!jw_devices_tick(machine,out)) {out->status=JW_GUEST_FAULT;out->stop_reason=JW_STOP_GUEST_FAULT;break;}
                /* Complete PIT, video and serial, including authoritative faults,
                 * before yielding. A yield itself consumes no machine work. */
                if ((out->video.valid || out->audio.frames) &&
                    jw_profile_lookup(machine->profile_id)->development) {
                    out->stop_reason = JW_STOP_OUTPUT;
                    break;
                }
            }
        }
    }
    return out->status;
}
_Static_assert(JW_CARTRIDGE_SAVE_BYTES == 2u * JW_EEPROM_WORDS, "save image layout");

/* Whether this machine has a save to move: the profile, then loaded content. */
static jw_status save_available(const jw_machine *machine, jw_media_kind kind)
{
    if (kind != JW_MEDIA_CARTRIDGE_SAVE || machine->profile_id != JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM)
        return JW_UNSUPPORTED;
    return machine->state.content == JW_LOADED ? JW_OK : JW_NOT_READY;
}
static int media_kind_known(jw_media_kind kind)
{ return kind == JW_MEDIA_CARTRIDGE || kind == JW_MEDIA_CARTRIDGE_SAVE; }

jw_status jw_machine_media_import(jw_machine *machine, jw_media_kind kind, const uint8_t *bytes, size_t size)
{
    jw_status status;
    if (!machine || !media_kind_known(kind) || (!bytes && size)) return JW_INVALID_ARGUMENT;
    status = save_available(machine, kind);
    if (status != JW_OK) return status;
    if (size != JW_CARTRIDGE_SAVE_BYTES) return JW_MALFORMED_CONTENT;
    for (size_t n = 0; n < JW_EEPROM_WORDS; ++n)
        machine->eeprom_cells[n] = (uint16_t)be16(bytes + 2*n);
    return JW_OK;
}
jw_status jw_machine_media_export(const jw_machine *machine, jw_media_kind kind, uint8_t *bytes, size_t capacity, size_t *written)
{
    jw_status status;
    if (!written) return JW_INVALID_ARGUMENT;
    *written = 0;
    if (!machine || !media_kind_known(kind) || (!bytes && capacity)) return JW_INVALID_ARGUMENT;
    status = save_available(machine, kind);
    if (status != JW_OK) return status;
    if (capacity < JW_CARTRIDGE_SAVE_BYTES) return JW_LIMIT_EXCEEDED;
    for (size_t n = 0; n < JW_EEPROM_WORDS; ++n) {
        bytes[2*n] = (uint8_t)(machine->eeprom_cells[n] >> 8);
        bytes[2*n + 1] = (uint8_t)machine->eeprom_cells[n];
    }
    *written = JW_CARTRIDGE_SAVE_BYTES;
    return JW_OK;
}
jw_status jw_machine_snapshot_import(jw_machine *machine, const uint8_t *bytes, size_t size)
{
    if (!machine || (!bytes && size)) return JW_INVALID_ARGUMENT;
    return JW_UNSUPPORTED;
}
jw_status jw_machine_snapshot_export(const jw_machine *machine, uint8_t *bytes, size_t capacity, size_t *written)
{
    if (!written) return JW_INVALID_ARGUMENT;
    *written = 0;
    if (!machine || (!bytes && capacity)) return JW_INVALID_ARGUMENT;
    return JW_UNSUPPORTED;
}
