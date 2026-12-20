/* Internal libretro message policy: the two fixed user-visible strings, the
 * once-per-occurrence predicate and the extended-versus-legacy API choice.
 * Header-only and static inline, so it exports no symbol and is not part of the
 * public API. The text is fixed at compile time; no guest or content bytes reach
 * a message. */
#ifndef JW_LIBRETRO_MESSAGE_H
#define JW_LIBRETRO_MESSAGE_H

#include <stdbool.h>
#include <stddef.h>

enum jw_libretro_message_kind {
    JW_LIBRETRO_MESSAGE_CONTENT_REFUSAL = 0,
    JW_LIBRETRO_MESSAGE_GUEST_FAULT = 1
};

static inline const char *jw_libretro_message_text(enum jw_libretro_message_kind kind)
{
    switch (kind) {
    case JW_LIBRETRO_MESSAGE_CONTENT_REFUSAL:
#ifdef JW_LIBRETRO_CARTRIDGE_HANDOFF
        /* The handoff build also admits JWH cartridge images, so the JGD-only
         * wording would be false there. */
        return "Jaggywar: content refused — this core accepts JGD or JWH images only";
#else
        return "Jaggywar: content refused — this core accepts JGD images only";
#endif
    case JW_LIBRETRO_MESSAGE_GUEST_FAULT:
        return "Jaggywar: guest fault — the emulated machine stopped";
    }
    return NULL;
}

/* True only for the first call of an occurrence; a repeated call is suppressed
 * until the lifecycle resets the flag. */
static inline bool jw_libretro_message_take(bool *shown)
{
    if (*shown)
        return false;
    *shown = true;
    return true;
}

enum jw_libretro_message_api {
    JW_LIBRETRO_MESSAGE_API_EXT = 0,
    JW_LIBRETRO_MESSAGE_API_LEGACY = 1
};

/* The extended call is the default; a refused extended call selects the legacy
 * fallback. */
static inline enum jw_libretro_message_api jw_libretro_message_api(bool ext_accepted)
{
    return ext_accepted ? JW_LIBRETRO_MESSAGE_API_EXT : JW_LIBRETRO_MESSAGE_API_LEGACY;
}

#endif
