#include "machine_internal.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>

_Static_assert(CHAR_BIT == 8, "Jaggywar requires 8-bit bytes");
_Static_assert(sizeof(uint32_t) == 4 && sizeof(uint64_t) == 8, "integer widths");

#ifdef JW_TESTING
extern void *jw_test_allocate(size_t size);
#endif

static const jw_profile_desc profiles[] = {
    {JW_PROFILE_DIAGNOSTIC_NTSC, "jaggywar-diagnostic-ntsc", 16, 2, 0, 0, 0},
    {JW_PROFILE_DEVELOPMENT_DIRECT_LOAD, "jaggywar-development-direct-load", 160, 120, 1,
     UINT64_C(0x0000000280a0c000), UINT64_C(0x000100014050b000)},
    {JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_320X240, "jaggywar-development-direct-load-320x240", 320, 240, 1,
     UINT64_C(0x000000050140c000), 0}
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
    out->max_payload_bytes = JW_MAX_PAYLOAD_BYTES;
    out->max_content_bytes = JW_MAX_CONTENT_BYTES;
    out->max_work_steps = JW_MAX_WORK_STEPS;
    out->allocation_bytes = sizeof(jw_machine);
    out->admission_available = 1;
    out->execution_available = 1;
    out->input_available = 1;
    out->video_available = 1;
    out->audio_available = 1;
    out->logical_input_ports = 2;
    out->logical_input_mask = JW_PAD_MASK;
    out->max_video_width = desc->width;
    out->max_video_height = desc->height;
    return JW_OK;
}
jw_status jw_machine_create(const jw_config *config, jw_machine **out)
{
    if (!out) return JW_INVALID_ARGUMENT;
    *out = NULL;
    if (!config) return JW_INVALID_ARGUMENT;
    if (config->api_version != JW_API_VERSION) return JW_UNSUPPORTED;
    if (!jw_profile_lookup(config->profile_id)) return JW_UNSUPPORTED_PROFILE;
#ifdef JW_TESTING
    *out = jw_test_allocate(sizeof(jw_machine));
#else
    *out = calloc(1, sizeof(jw_machine));
#endif
    if (*out) (*out)->profile_id = config->profile_id;
    return *out ? JW_OK : JW_OUT_OF_MEMORY;
}
void jw_machine_destroy(jw_machine *machine) { free(machine); }
static uint32_t be16(const uint8_t *p)
{ return ((uint32_t)p[0] << 8) | (uint32_t)p[1]; }
static uint32_t be32(const uint8_t *p)
{ return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3]; }

jw_status jw_machine_load(jw_machine *machine, const uint8_t *bytes, size_t size)
{
    uint32_t load, entry, stack, count;
    if (!machine || !bytes) return JW_INVALID_ARGUMENT;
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
    memset(machine->payload, 0, sizeof(machine->payload));
    memcpy(machine->payload, bytes + 32, count);
    memset(&machine->state, 0, sizeof(machine->state));
    machine->state.content = JW_LOADED;
    machine->state.load_address = load;
    machine->state.payload_bytes = count;
    machine->state.entry_address = entry;
    machine->state.initial_stack = stack;
    return jw_machine_reset(machine);
}
jw_status jw_machine_reset(jw_machine *machine)
{
    if (!machine) return JW_INVALID_ARGUMENT;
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

static int ram_extent(uint32_t address, uint32_t width)
{
    return (width == 1 || !(address & 1)) && address < JW_ARENA_BYTES && width <= JW_ARENA_BYTES-address;
}
static int bus_read(const jw_machine *machine, const jw_state *candidate, uint32_t address, uint32_t width, uint32_t *value)
{
    if (ram_extent(address, width)) {
        *value = width == 1 ? machine->ram[address] : width == 2 ? be16(machine->ram+address) : be32(machine->ram+address);
        return 1;
    }
    if (width == 2 && address == 0xf000e0) { *value = (machine->state.tom.pending ? 8u : 0u) | (machine->state.tom.object_pending ? 4u : 0u); return 1; }
    return jw_devices_read(machine, candidate, address, width, value);
}
static int bus_writable(const jw_machine *machine, uint32_t address, uint32_t width, uint32_t value)
{
    if (ram_extent(address, width)) return 1;
    if (width != 2) return jw_devices_writable(machine,address,width,value);
    if (address == 0xf00050 || address == 0xf00052 || address == 0xf000e2) return 1;
    if (address == 0xf000e0) return !(value & ~UINT32_C(0x0c0c));
    return jw_devices_writable(machine, address, width, value);
}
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
static void tom_tick(jw_tom_state *tom, int restarted)
{
    if (!tom->pit0 || restarted) return;
    if (--tom->countdown == 0) { tom->pending = 1; tom->countdown = tom->period; }
}
static void store_be(uint8_t *p, uint32_t width, uint32_t value)
{
    uint32_t i;
    for (i = 0; i < width; ++i) p[i] = (uint8_t)(value >> (8*(width-1-i)));
}
static void move_flags(jw_state *s, uint32_t value, uint32_t sign)
{
    s->sr = (s->sr & ~UINT32_C(15)) | (value == 0 ? 4u : 0u) | (value & sign ? 8u : 0u);
}
static void arithmetic_flags(jw_state *s, uint32_t a, uint32_t b, uint32_t result, uint32_t mask, int subtract)
{
    uint32_t sign = (mask >> 1)+1, carry, overflow;
    a &= mask; b &= mask; result &= mask;
    carry = subtract ? a < b : b > mask-a;
    overflow = (subtract ? ((a ^ b) & (a ^ result)) : (~(a ^ b) & (a ^ result))) & sign;
    s->sr = (s->sr & ~UINT32_C(15)) | (result == 0 ? 4u : 0u) |
        (result & sign ? 8u : 0u) | (overflow ? 2u : 0u) | carry;
    if (!subtract) s->sr = (s->sr & ~UINT32_C(16)) | (carry ? 16u : 0u);
}
/* Exact development-profile additions. Return 0 for unsupported shapes, -1 for an
 * address fault, 1 for a validated candidate plus at most one staged write.
 * No instruction, including postincrement, mutates the machine here. */
static int development_step(const jw_machine *m, jw_state *s, uint32_t op,
                            uint32_t *address, uint32_t *width, uint32_t *value)
{
    uint32_t pc=s->pc-2,group=op>>12,n=(op>>9)&7,r=op&7,mode=(op>>3)&7;
    if (group>=1 && group<=3) {
        uint32_t size=group==1 ? 1u : group==3 ? 2u : 4u;
        uint32_t mask=size==1 ? 255u : size==2 ? 65535u : UINT32_MAX;
        uint32_t dest=(op>>6)&7,v;
        /* Only Dn↔Dn, #imm→Dn and Dn↔(An)/(An)+; no memory-copy,
         * MOVEA, A7 alias, index, displacement or absolute expansion. */
        if (dest==0) {
            if (mode==0) v=s->d[r]&mask;
            else if ((mode==2 || mode==3) && r<7) {
                *address=s->a[r];
                if (!bus_read(m,s,*address,size,&v)) return -1;
                if (mode==3) s->a[r]+=size;
            } else if (mode==7 && r==4) {
                uint32_t extension=size==1 ? 2u : size;
                *address=pc+2;
                if (!ram_extent(*address,extension)) return -1;
                v=(size==4 ? be32(m->ram+*address) : be16(m->ram+*address))&mask;
                s->pc+=extension;
            } else return 0;
            s->d[n]=(s->d[n]&~mask)|v;
        } else if ((dest==2 || dest==3) && n<7 && mode==0) {
            v=s->d[r]&mask;*address=s->a[n];
            if (!bus_writable(m,*address,size,v)) return -1;
            *width=size;*value=v;
            if (dest==3) s->a[n]+=size;
        } else return 0;
        move_flags(s,v,(mask>>1)+1);
    } else if (((op&0xf1ff)==0x41f9 || (op&0xf1f8)==0x41e8) && n<7) {
        uint32_t v;
        *address=pc+2;
        if ((op&0x3f)==0x39) {
            if (!ram_extent(*address,4)) return -1;
            v=be32(m->ram+*address);s->pc+=4;
        } else {
            if (r==7) return 0;
            if (!ram_extent(*address,2)) return -1;
            v=be16(m->ram+*address);
            if (v&0x8000) v|=UINT32_C(0xffff0000);
            v+=s->a[r];s->pc+=2;
        }
        s->a[n]=v;
    } else if ((op&0xf1f8)==0x5140 || (op&0xf1f8)==0x5180) {
        uint32_t q=n ? n : 8u,mask=(op&0x80) ? UINT32_MAX : 65535u,old=s->d[r],v=(old-q)&mask;
        s->d[r]=(old&~mask)|v;arithmetic_flags(s,old,q,v,mask,1);
        /* SUBQ copies borrow into X; CMPI deliberately preserves X. */
        s->sr=(s->sr&~UINT32_C(16))|((s->sr&1) ? 16u : 0u);
    } else if (((op&0xf1f8)==0x5088 || (op&0xf1f8)==0x5188) && r<7) {
        uint32_t q=n ? n : 8u;
        s->a[r]=(op&0x100) ? s->a[r]-q : s->a[r]+q;
    } else if ((op&0xfff8)==0x0240) {
        uint32_t v;
        *address=pc+2;if (!ram_extent(*address,2)) return -1;
        v=(s->d[r]&be16(m->ram+*address))&65535;
        s->d[r]=(s->d[r]&UINT32_C(0xffff0000))|v;
        move_flags(s,v,0x8000);s->pc+=2;
    } else if ((op&0xfff8)==0x51c8) {
        uint32_t displacement,v=(s->d[r]-1)&65535;
        *address=pc+2;if (!ram_extent(*address,2)) return -1;
        displacement=be16(m->ram+*address);
        if (displacement&0x8000) displacement|=UINT32_C(0xffff0000);
        s->d[r]=(s->d[r]&UINT32_C(0xffff0000))|v;
        s->pc=v==65535 ? pc+4 : pc+2+displacement;
    } else if (group==6) {
        uint32_t condition=(op>>8)&15,displacement=op&255;
        int taken, less = ((s->sr&8)!=0) != ((s->sr&2)!=0);
        if ((condition<2 || condition>7 || condition==6) && condition<12) return 0;
        if (!displacement) {
            *address=pc+2;if (!ram_extent(*address,2)) return -1;
            displacement=be16(m->ram+*address);
            if (displacement&0x8000) displacement|=UINT32_C(0xffff0000);
            s->pc=pc+4;
        } else if (displacement&128) displacement|=UINT32_C(0xffffff00);
        switch (condition) {
        case 2: taken=!(s->sr&5);break;
        case 3: taken=(s->sr&5)!=0;break;
        case 4: taken=!(s->sr&1);break;
        case 5: taken=(s->sr&1)!=0;break;
        case 7: taken=(s->sr&4)!=0;break;
        case 12: taken=!less;break;
        case 13: taken=less;break;
        case 14: taken=!(s->sr&4) && !less;break;
        default: taken=(s->sr&4)!=0 || less;break;
        }
        if (taken) s->pc=pc+2+displacement;
    } else return 0;
    /* A newly supported instruction validates its successor before any write;
     * the old profile's historic end-of-arena behavior remains unchanged. */
    if (!ram_extent(s->pc,2)) {*address=s->pc;return -1;}
    return 1;
}
/* Decode into a small candidate and one bounded staged write. No guest
 * instruction commits a register or memory write before all checks succeed. */
static int cpu_step(jw_machine *machine, const jw_input *input, int *timer_restarted)
{
    jw_state next = machine->state;
    uint32_t pc = next.pc, op = 0, address = pc, width = 0, value = 0;
    jw_fault fault = JW_FAULT_ADDRESS;
    int valid_opcode = 0, development = 0;
    const jw_profile_desc *profile = jw_profile_lookup(machine->profile_id);
    next.pads[0] = input->pads[0]; next.pads[1] = input->pads[1];
    if ((next.sr & 0x2000) == 0 || (next.sr & ~UINT32_C(0x271f))) { fault = JW_FAULT_STATUS; goto fail; }
    if (!ram_extent(pc, 2)) goto fail;
    op = be16(machine->ram+pc); valid_opcode = 1;
    next.pc = pc+2;
    if (profile && profile->development) {
        development=development_step(machine,&next,op,&address,&width,&value);
        if (development<0) goto fail;
    }
    if (development) {
        /* Candidate already validated; share the single commit path below. */
    } else if ((op & 0xf100) == 0x7000) {
        value = (op & 0x80) ? (op & 0xff) | UINT32_C(0xffffff00) : op & 0xff;
        next.d[(op >> 9) & 7] = value;
        move_flags(&next, value, UINT32_C(0x80000000));
    } else if ((op & 0xfff8) == 0x23c0) {
        address = pc+2;
        if (!ram_extent(address, 4)) goto fail;
        address = be32(machine->ram+address); width = 4;
        value = next.d[op & 7];
        if (!bus_writable(machine, address, width, value)) goto fail;
        next.pc = pc+6;
        move_flags(&next, value, UINT32_C(0x80000000));
    } else if (op == 0x33fc || op == 0x23fc) {
        uint32_t immediate_width = op == 0x33fc ? 2u : 4u;
        address = pc+2;
        if (!ram_extent(address, immediate_width+4)) goto fail;
        value = immediate_width == 2 ? be16(machine->ram+address) : be32(machine->ram+address);
        address = be32(machine->ram+pc+2+immediate_width); width = immediate_width;
        if (!bus_writable(machine, address, width, value)) goto fail;
        next.pc = pc+6+immediate_width;
        move_flags(&next, value, width == 2 ? UINT32_C(0x8000) : UINT32_C(0x80000000));
    } else if ((op & 0xf1ff) == 0x3039 || (op & 0xf1ff) == 0x2039) {
        uint32_t n = (op >> 9) & 7, size = (op & 0x1000) ? 2u : 4u;
        address = pc+2;
        if (!ram_extent(address, 4)) goto fail;
        address = be32(machine->ram+address);
        if (!bus_read(machine, &next, address, size, &value)) goto fail;
        next.d[n] = size == 2 ? (next.d[n] & UINT32_C(0xffff0000)) | value : value;
        next.pc = pc+6;
        move_flags(&next, value, size == 2 ? UINT32_C(0x8000) : UINT32_C(0x80000000));
    } else if ((op & 0xf1f8) == 0x5040 || (op & 0xf1f8) == 0x5080) {
        uint32_t n = op & 7, q = (op >> 9) & 7;
        uint32_t mask = (op & 0x80) ? UINT32_MAX : UINT32_C(0xffff);
        uint32_t old = next.d[n];
        if (!q) q = 8;
        value = (old+q) & mask;
        next.d[n] = (old & ~mask) | value;
        arithmetic_flags(&next, old, q, value, mask, 0);
    } else if ((op & 0xfff8) == 0x0c40 || (op & 0xfff8) == 0x0c80) {
        uint32_t size = (op & 0x80) ? 4u : 2u;
        uint32_t mask = size == 2 ? UINT32_C(0xffff) : UINT32_MAX;
        address = pc+2;
        if (!bus_read(machine, &next, address, size, &value)) goto fail;
        arithmetic_flags(&next, next.d[op & 7], value, next.d[op & 7]-value, mask, 1);
        next.pc = pc+2+size;
    } else if ((op & 0xff00) == 0x6000 || (op & 0xff00) == 0x6600) {
        uint32_t displacement = op & 0xff, target;
        if (!displacement) {
            address = pc+2;
            if (!ram_extent(address, 2)) goto fail;
            displacement = be16(machine->ram+address);
            if (displacement & 0x8000) displacement |= UINT32_C(0xffff0000);
            next.pc = pc+4;
        } else if (displacement & 0x80) displacement |= UINT32_C(0xffffff00);
        if ((op & 0xff00) == 0x6000 || !(next.sr & 4)) {
            target = pc+2+displacement; address = target;
            if (!ram_extent(target, 2)) goto fail;
            next.pc = target;
        }
    } else if (op == 0x4e73) {
        uint32_t restored_pc, restored_sr;
        address = next.sp;
        if (!ram_extent(address, 6)) goto fail;
        restored_sr = be16(machine->ram+address); restored_pc = be32(machine->ram+address+2);
        if (!(restored_sr & 0x2000) || (restored_sr & ~UINT32_C(0x271f))) { fault = JW_FAULT_STATUS; goto fail; }
        address = restored_pc;
        if (!ram_extent(address, 2)) goto fail;
        next.pc = restored_pc; next.sr = restored_sr; next.sp += 6;
    } else if (op == 0x4e72) {
        address = pc+2;
        if (!ram_extent(address, 2)) goto fail;
        value = be16(machine->ram+address);
        /* Only supervisor, no trace, no reserved SR bits in this profile. */
        if ((value & 0x2000) == 0 || (value & ~UINT32_C(0x271f))) { fault = JW_FAULT_STATUS; goto fail; }
        next.sr = value; next.pc = pc+4; next.stopped = 1;
    } else if (op != 0x4e71) { fault = JW_FAULT_UNSUPPORTED_OPCODE; goto fail; }
    if (width) {
        if (ram_extent(address, width)) store_be(machine->ram+address, width, value);
        else if (address==0xf00050 || address==0xf00052 || address==0xf000e0 || address==0xf000e2)
            tom_write(&next.tom, address, value, timer_restarted);
        else jw_devices_write(machine, &next, address, width, value);
    }
    machine->state = next;
    return 1;
fail:
    machine->state.fault = fault;
    machine->state.fault_pc = pc;
    machine->state.fault_address = address;
    machine->state.fault_opcode = op;
    machine->state.fault_opcode_valid = (uint32_t)valid_opcode;
    return 0;
}
static int interrupt_step(jw_machine *machine)
{
    jw_state *s = &machine->state;
    uint32_t target = be32(machine->ram+0x100), frame = s->sp-6, address = s->sp;
    if (s->sp < 6 || !ram_extent(frame, 6)) goto fail;
    address = target;
    if (!ram_extent(target, 2)) goto fail;
    store_be(machine->ram+frame, 2, s->sr);
    store_be(machine->ram+frame+2, 4, s->pc);
    s->sp = frame; s->pc = target; s->sr = (s->sr & ~UINT32_C(0x8700)) | 0x2200;
    s->stopped = 0; s->tom.priority_restored = 0;
    return 1;
fail:
    s->fault = JW_FAULT_ADDRESS; s->fault_pc = s->pc; s->fault_address = address;
    s->fault_opcode = s->fault_opcode_valid = 0;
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
                tom_tick(&machine->state.tom, timer_restarted);
                ++machine->state.total_steps; ++machine->state.virtual_ticks;
                ++out->actual_steps; ++out->virtual_ticks;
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
jw_status jw_machine_media_import(jw_machine *machine, jw_media_kind kind, const uint8_t *bytes, size_t size)
{
    if (!machine || kind != JW_MEDIA_CARTRIDGE || (!bytes && size)) return JW_INVALID_ARGUMENT;
    return JW_UNSUPPORTED;
}
jw_status jw_machine_media_export(const jw_machine *machine, jw_media_kind kind, uint8_t *bytes, size_t capacity, size_t *written)
{
    if (!written) return JW_INVALID_ARGUMENT;
    *written = 0;
    if (!machine || kind != JW_MEDIA_CARTRIDGE || (!bytes && capacity)) return JW_INVALID_ARGUMENT;
    return JW_UNSUPPORTED;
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
