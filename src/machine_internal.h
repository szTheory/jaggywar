#ifndef JW_MACHINE_INTERNAL_H
#define JW_MACHINE_INTERNAL_H
#include "jaggywar/jaggywar.h"

typedef struct jw_devices {
    uint32_t joystick;
    uint16_t palette[256];
    uint32_t pixels[19200];
    uint32_t tx[2], shifter[2], unconsumed[2], audio_restart;
    int16_t samples[2*JW_MAX_AUDIO_FRAMES];
    uint32_t periods[JW_MAX_AUDIO_FRAMES];
} jw_devices;

struct jw_machine {
    uint32_t profile_id;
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
