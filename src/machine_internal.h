#ifndef JW_MACHINE_INTERNAL_H
#define JW_MACHINE_INTERNAL_H
#include "jaggywar/jaggywar.h"
#include "cartridge_handoff.h"

/* Pixel storage for the largest profile field (320x240). */
#define JW_MAX_FIELD_PIXELS UINT32_C(76800)

typedef struct jw_profile_desc {
    uint32_t id;
    const char *name;
    uint32_t width, height;
    int development;        /* Extended CPU forms and output yield. */
    uint64_t rgb16_attrs;   /* Object attribute phrase, zero if not offered. */
    uint64_t indexed_attrs; /* Object attribute phrase, zero if not offered. */
    int exceptions;         /* Guest-visible exception delivery, user mode and the extra privileged and trap forms. */
} jw_profile_desc;
/* NULL for an unsupported profile ID. Static library storage. Never NULL for a
 * live instance's profile_id, which jw_machine_create validates. */
const jw_profile_desc *jw_profile_lookup(uint32_t id);

typedef struct jw_devices {
    uint32_t joystick;
    /* Profile 5's deterministic synthetic TOM beam. Not part of the public ABI. */
    uint16_t tom_h, tom_v, vi_compare;
    uint64_t tom_fields;
    uint32_t vi_pending, vi_enabled;
    uint16_t tom_bord1, tom_bord2, tom_bg, tom_fill;
    uint16_t palette[256];
    uint32_t pixels[JW_MAX_FIELD_PIXELS];
    uint32_t tx[2], shifter[2], unconsumed[2], audio_restart;
    int16_t samples[2*JW_MAX_AUDIO_FRAMES];
    uint32_t periods[JW_MAX_AUDIO_FRAMES];
} jw_devices;

struct jw_machine {
    uint32_t profile_id;
    uint8_t *handoff;
    jw_state state;
    jw_devices devices;
    uint8_t ram[JW_ARENA_BYTES];
    uint8_t payload[JW_MAX_PAYLOAD_BYTES];
};
int jw_devices_active(const jw_machine *machine);
int jw_devices_tick(jw_machine *machine, jw_advance_result *out);
void jw_devices_reset(jw_machine *machine);
int jw_devices_read(const jw_machine *machine, const jw_state *candidate, uint32_t address, uint32_t width, uint32_t *value);
int jw_devices_writable(const jw_machine *machine, uint32_t address, uint32_t width, uint32_t value);
void jw_devices_write(jw_machine *machine, jw_state *candidate, uint32_t address, uint32_t width, uint32_t value);
#endif
