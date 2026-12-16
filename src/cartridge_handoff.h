#ifndef JW_CARTRIDGE_HANDOFF_H
#define JW_CARTRIDGE_HANDOFF_H

#include "jaggywar/jaggywar.h"

#define JW_HANDOFF_HEADER_BYTES 84u
#define JW_HANDOFF_ROM_BASE UINT32_C(0x800000)
#define JW_HANDOFF_ROM_BYTES UINT32_C(0x200000)
#define JW_HANDOFF_CONTENT_BYTES (JW_HANDOFF_HEADER_BYTES + JW_ARENA_BYTES + JW_HANDOFF_ROM_BYTES)

/* Internal diagnostic path. JWH1 holds big-endian D0-D7, A0-A6, active and
 * inactive SP, PC, SR and a reserved zero word, followed by 2 MiB of launch
 * RAM and 2 MiB of cartridge ROM. Only the TOM development profile accepts
 * it. A reset restores this handoff with fresh device state. */
jw_status jw_machine_load_cartridge_handoff(jw_machine *machine, const uint8_t *bytes, size_t size);

#endif
