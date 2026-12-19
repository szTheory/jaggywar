#include "tom_cry.h"
#include "cpu.h"
#include <string.h>

enum { JW_CRY_OBJECT_LIMIT = 64 };

typedef struct {
    uint32_t address;
    uint64_t header;
} cry_update;

static int ram_extent(uint32_t address, uint32_t bytes)
{
    return address <= JW_ARENA_BYTES && bytes <= JW_ARENA_BYTES - address;
}

static uint64_t read_phrase(const uint8_t *data)
{
    return ((uint64_t)be32(data) << 32) | be32(data + 4);
}

static uint32_t object_link(uint64_t header)
{
    return (uint32_t)((header >> 24) & 0x7ffffu) << 3;
}

static int horizontal_clock(const jw_devices *devices, uint16_t value)
{
    return (value & 0x3ffu) + ((value & 0x400u) ? devices->tom_timing[JW_TOM_HP] + 1 : 0);
}

static int cry_fault(jw_machine *machine, uint32_t address)
{
    machine->state.fault = JW_FAULT_DEVICE;
    machine->state.fault_processor = JW_PROCESSOR_68000;
    machine->state.fault_pc = machine->state.pc;
    machine->state.fault_address = address;
    machine->state.fault_opcode = machine->state.fault_opcode_valid = 0;
    return 0;
}

static int draw_bitmap(const jw_machine *machine, uint64_t header, uint64_t attrs,
                       uint32_t *pixels, int origin, int begin, int end, uint64_t *next)
{
    const uint32_t data = (uint32_t)(header >> 43) << 3;
    const uint32_t pitch = (uint32_t)(attrs >> 15) & 7u;
    const uint32_t count = (uint32_t)(attrs >> 28) & 0x3ffu;
    const uint32_t stride = (uint32_t)(attrs >> 18) & 0x3ffu;
    const uint32_t new_data = data + stride * 8;
    const uint32_t flags = (uint32_t)(attrs >> 45) & 7u;
    const int start_x = origin + (int)(attrs & 0xfffu) - ((attrs & 0x800u) ? 4096 : 0);
    if (((attrs >> 12) & 7u) != 3 || !count || (flags & 3u) ||
        ((attrs >> 49) & 0x3fu) || new_data > 0xfffff8u ||
        !ram_extent(data, (count - 1) * pitch * 8 + 8))
        return 0;

    const int bitmap_end = start_x + (int)(count * 8);
    if (begin < start_x) begin = start_x;
    if (end > bitmap_end) end = bitmap_end;
    for (int x = begin; x < end; ++x) {
        const uint32_t offset = (uint32_t)(x - start_x);
        const uint8_t index = machine->ram[data + (offset / 8) * pitch * 8 + offset % 8];
        if (index || !(flags & 4u))
            pixels[x] = jw_cry_rgb(machine->devices.palette[index]);
    }
    *next = ((header - (UINT64_C(1) << 14)) & ((UINT64_C(1) << 43) - 1)) |
        ((uint64_t)(new_data >> 3) << 43);
    return 1;
}

int jw_cry_scanline(jw_machine *machine, uint32_t vc, unsigned row, int origin_x)
{
    uint32_t pixels[JW_CRY_WIDTH];
    uint32_t visited[JW_CRY_OBJECT_LIMIT];
    cry_update updates[JW_CRY_OBJECT_LIMIT];
    unsigned used = 0, update_count = 0;
    uint32_t address = machine->state.video_olp;
    const jw_devices *devices = &machine->devices;
    if (row >= JW_CRY_HEIGHT || row >= JW_MAX_FIELD_PIXELS / JW_CRY_WIDTH ||
        origin_x < -2048 || origin_x > 2047)
        return cry_fault(machine, address);
    const int begin = origin_x > 0 ? origin_x : 0;
    const int length = horizontal_clock(devices, devices->tom_timing[JW_TOM_HDE]) -
        horizontal_clock(devices, devices->tom_timing[JW_TOM_HDB1]);
    const int end = origin_x + length / 4 < (int)JW_CRY_WIDTH ?
        origin_x + length / 4 : (int)JW_CRY_WIDTH;
    const uint32_t border = ((uint32_t)(devices->tom_bord1 & 255u) << 16) |
        ((uint32_t)(devices->tom_bord1 >> 8) << 8) | (devices->tom_bord2 & 255u);
    const uint32_t background = jw_cry_rgb(devices->tom_bg);
    for (int x = 0; x < (int)JW_CRY_WIDTH; ++x)
        pixels[x] = x >= begin && x < end ? background : border;

    /* Emulator policy (docs/native-contract.md, OLP): no manual says what the
     * hardware draws when the pointer lies outside RAM. On the handoff, where a
     * guest may set OLP before it builds its list, such a line is left empty. */
    if (machine->handoff && !(address & 7u) && !ram_extent(address, 8)) {
        memcpy(machine->devices.pixels + row * JW_CRY_WIDTH, pixels, sizeof(pixels));
        return 1;
    }

    while (used < JW_CRY_OBJECT_LIMIT) {
        if ((address & 7u) || !ram_extent(address, 8))
            return cry_fault(machine, address);
        for (unsigned i = 0; i < used; ++i)
            if (visited[i] == address)
                return cry_fault(machine, address);
        visited[used++] = address;
        const uint64_t header = read_phrase(machine->ram + address);
        const uint32_t ypos = (uint32_t)(header >> 3) & 0x7ffu;
        switch (header & 7u) {
        case 0: {
            if ((address & 15u) || !ram_extent(address, 16))
                return cry_fault(machine, address);
            if (vc >= ypos && ((header >> 14) & 0x3ffu)) {
                uint64_t next;
                const uint64_t attrs = read_phrase(machine->ram + address + 8);
                if (!draw_bitmap(machine, header, attrs, pixels, origin_x, begin, end, &next))
                    return cry_fault(machine, address);
                updates[update_count++] = (cry_update){address, next};
            }
            address = object_link(header);
            break;
        }
        case 3: {
            const uint32_t condition = (uint32_t)(header >> 14) & 7u;
            int taken;
            switch (condition) {
            case 0: taken = vc == ypos || ypos == 0x7ffu; break;
            case 1: taken = vc < ypos; break;
            case 2: taken = vc > ypos; break;
            default: return cry_fault(machine, address);
            }
            address = taken ? object_link(header) : address + 8;
            break;
        }
        case 4:
            for (unsigned i = 0; i < update_count; ++i) {
                uint8_t *dest = machine->ram + updates[i].address;
                store_be(dest, 4, (uint32_t)(updates[i].header >> 32));
                store_be(dest + 4, 4, (uint32_t)updates[i].header);
            }
            memcpy(machine->devices.pixels + row * JW_CRY_WIDTH, pixels, sizeof(pixels));
            if (header & 8u) machine->state.tom.object_pending = 1;
            return 1;
        default:
            return cry_fault(machine, address);
        }
    }
    return cry_fault(machine, address);
}
