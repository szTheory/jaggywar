#ifndef JW_CARTRIDGE_HANDOFF_H
#define JW_CARTRIDGE_HANDOFF_H

#include "jaggywar/jaggywar.h"

#define JW_HANDOFF_HEADER_BYTES 84u
#define JW_HANDOFF_TIMED_HEADER_BYTES 120u
#define JW_HANDOFF_ROM_BASE UINT32_C(0x800000)
#define JW_HANDOFF_ROM_BYTES UINT32_C(0x200000)
#define JW_HANDOFF_CONTENT_BYTES (JW_HANDOFF_HEADER_BYTES + JW_ARENA_BYTES + JW_HANDOFF_ROM_BYTES)
#define JW_HANDOFF_TIMED_CONTENT_BYTES (JW_HANDOFF_TIMED_HEADER_BYTES + JW_ARENA_BYTES + JW_HANDOFF_ROM_BYTES)

/* The raw-cartridge map: the same window base, its own admitted length. Reads
 * are bounded by the loaded size, never by this maximum. */
#define JW_CARTRIDGE_BASE UINT32_C(0x800000)
#define JW_CARTRIDGE_MAX_BYTES UINT32_C(0x200000)

/* Internal diagnostic path. JWH1 holds big-endian D0-D7, A0-A6, active and
 * inactive SP, PC, SR and a reserved zero word, followed by 2 MiB of launch
 * RAM and 2 MiB of cartridge ROM. JWH2 inserts sixteen big-endian TOM timing
 * words (HP through VEE), HEQ and VI before RAM. Only the TOM development profile
 * accepts these formats. Reset clears devices, then restores any timing seed.
 * The guest still configures and enables video. */
jw_status jw_machine_load_cartridge_handoff(jw_machine *machine, const uint8_t *bytes, size_t size);

#endif
