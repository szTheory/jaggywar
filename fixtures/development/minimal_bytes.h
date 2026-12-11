#ifndef JW_DEVELOPMENT_MINIMAL_BYTES_H
#define JW_DEVELOPMENT_MINIMAL_BYTES_H

#include <stddef.h>
#include <stdint.h>

/* Generated from the actual linked output of minimal.s; 6 instruction bytes plus 2 alignment bytes. */
static const uint8_t jw_development_minimal_bytes[] = {
    UINT8_C(0x70), UINT8_C(0x2a), UINT8_C(0x4e), UINT8_C(0x72), UINT8_C(0x27), UINT8_C(0x00), UINT8_C(0x00), UINT8_C(0x00)
};
#define JW_DEVELOPMENT_MINIMAL_CODE_BYTES 6u
#define JW_DEVELOPMENT_MINIMAL_PAYLOAD_BYTES (sizeof(jw_development_minimal_bytes))

#endif
