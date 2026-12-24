#ifndef JW_TEST_MACHINE_COMPARE_H
#define JW_TEST_MACHINE_COMPARE_H

#include "machine_internal.h"
#include <string.h>

/* Compare meaningful machine state without depending on struct padding. The
 * EEPROM serial state and the DSP state are all uint32_t fields, so they have
 * none. */
static int same_machine(const jw_machine *a, const jw_machine *b)
{
    size_t i;
    if (a->profile_id != b->profile_id) return 0;
    for (i = 0; i < 7; ++i) {
        if (a->state.a[i] != b->state.a[i]) return 0;
    }
    return a->state.content == b->state.content &&
        a->state.load_address == b->state.load_address &&
        a->state.payload_bytes == b->state.payload_bytes &&
        a->state.entry_address == b->state.entry_address &&
        a->state.initial_stack == b->state.initial_stack &&
        a->state.pc == b->state.pc && a->state.sp == b->state.sp &&
        a->state.total_steps == b->state.total_steps &&
        memcmp(a->state.d, b->state.d, sizeof(a->state.d)) == 0 &&
        a->state.sr == b->state.sr && a->state.stopped == b->state.stopped &&
        a->state.pads[0] == b->state.pads[0] && a->state.pads[1] == b->state.pads[1] &&
        a->state.retired_instructions == b->state.retired_instructions &&
        a->state.interrupt_entries == b->state.interrupt_entries &&
        a->state.idle_ticks == b->state.idle_ticks &&
        a->state.virtual_ticks == b->state.virtual_ticks &&
        a->state.tom.pit0 == b->state.tom.pit0 && a->state.tom.pit1 == b->state.tom.pit1 &&
        a->state.tom.pending == b->state.tom.pending && a->state.tom.enabled == b->state.tom.enabled &&
        a->state.tom.priority_restored == b->state.tom.priority_restored &&
        a->state.tom.object_pending == b->state.tom.object_pending &&
        a->state.tom.object_enabled == b->state.tom.object_enabled &&
        a->state.tom.period == b->state.tom.period && a->state.tom.countdown == b->state.tom.countdown &&
        a->state.video_olp == b->state.video_olp && a->state.video_mode == b->state.video_mode &&
        a->state.video_phase == b->state.video_phase && a->state.video_fields == b->state.video_fields &&
        a->state.audio_mode == b->state.audio_mode && a->state.audio_divider == b->state.audio_divider &&
        a->state.audio_phase == b->state.audio_phase && a->state.audio_pairs == b->state.audio_pairs &&
        a->state.fault == b->state.fault && a->state.fault_pc == b->state.fault_pc &&
        a->state.fault_address == b->state.fault_address && a->state.fault_opcode == b->state.fault_opcode &&
        a->state.fault_opcode_valid == b->state.fault_opcode_valid &&
        a->state.inactive_sp == b->state.inactive_sp &&
        a->state.fault_processor == b->state.fault_processor &&
        a->devices.joystick == b->devices.joystick &&
        a->devices.tom_h == b->devices.tom_h && a->devices.tom_v == b->devices.tom_v &&
        a->devices.tom_fields == b->devices.tom_fields &&
        a->devices.vi_pending == b->devices.vi_pending &&
        !memcmp(a->devices.palette, b->devices.palette, sizeof(a->devices.palette)) &&
        !memcmp(a->devices.pixels, b->devices.pixels, sizeof(a->devices.pixels)) &&
        !memcmp(a->devices.tx, b->devices.tx, sizeof(a->devices.tx)) &&
        !memcmp(a->devices.shifter, b->devices.shifter, sizeof(a->devices.shifter)) &&
        !memcmp(a->devices.unconsumed, b->devices.unconsumed, sizeof(a->devices.unconsumed)) &&
        a->devices.audio_restart == b->devices.audio_restart &&
        !memcmp(a->devices.samples, b->devices.samples, sizeof(a->devices.samples)) &&
        !memcmp(a->devices.periods, b->devices.periods, sizeof(a->devices.periods)) &&
        !memcmp(&a->devices.eeprom, &b->devices.eeprom, sizeof(a->devices.eeprom)) &&
        !memcmp(&a->dsp, &b->dsp, sizeof(a->dsp)) &&
        !memcmp(&a->gpu, &b->gpu, sizeof(a->gpu)) &&
        !memcmp(a->eeprom_cells, b->eeprom_cells, sizeof(a->eeprom_cells)) &&
        !memcmp(a->ram, b->ram, sizeof(a->ram)) &&
        !memcmp(a->payload, b->payload, sizeof(a->payload)) &&
        /* The cartridge pointer aliases, so the byte-identity evidence depends
         * on a deep snapshot on the other side; a shallow copy would compare
         * this buffer with itself. The whole capacity is compared, and the
         * entry and stack copied from the descriptor, so a refusal that mutated
         * a byte past the admitted length or an entry field is caught too. */
        a->cartridge_bytes == b->cartridge_bytes &&
        a->cartridge_capacity == b->cartridge_capacity &&
        a->cartridge_entry_offset == b->cartridge_entry_offset &&
        a->cartridge_initial_stack == b->cartridge_initial_stack &&
        ((a->cartridge == NULL) == (b->cartridge == NULL)) &&
        (!a->cartridge || !b->cartridge ||
         !memcmp(a->cartridge, b->cartridge, a->cartridge_capacity));
}

#endif
