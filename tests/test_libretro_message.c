/* Host-side checks for the libretro message policy. The helper is header-only,
 * so this test compiles the exact same text selection, once-only predicate and
 * extended-versus-legacy choice the core uses, on every host. The two strings
 * are compared against independent literal copies, not against the helper. */
#include "jw_libretro_message.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/* The locked contract, byte for byte: U+2014 EM DASH is e2 80 94. */
static const char refusal_text[] =
    "Jaggywar: content refused \xe2\x80\x94 this core accepts JGD images only";
static const char fault_text[] =
    "Jaggywar: guest fault \xe2\x80\x94 the emulated machine stopped";

static int wrong_expectation(const char *marker)
{
    fprintf(stderr, "wrong_expectation: %s\n", marker);
    return 1;
}

static bool has_em_dash(const char *text)
{
    return text && strstr(text, "\xe2\x80\x94") != NULL;
}

static int text_checks(void)
{
    const char *refusal = jw_libretro_message_text(JW_LIBRETRO_MESSAGE_CONTENT_REFUSAL);
    const char *fault = jw_libretro_message_text(JW_LIBRETRO_MESSAGE_GUEST_FAULT);
    bool shown = false;

    if (!refusal || strcmp(refusal, refusal_text) != 0) {
        fprintf(stderr, "message policy: content refusal text differs\n");
        return 1;
    }
    if (!fault || strcmp(fault, fault_text) != 0) {
        fprintf(stderr, "message policy: guest fault text differs\n");
        return 1;
    }
    if (strcmp(refusal, fault) == 0) {
        fprintf(stderr, "message policy: refusal and fault are indistinguishable\n");
        return 1;
    }
    if (!has_em_dash(refusal) || !has_em_dash(fault)) {
        fprintf(stderr, "message policy: em dash bytes are missing\n");
        return 1;
    }
    if (jw_libretro_message_text((enum jw_libretro_message_kind)2) != NULL) {
        fprintf(stderr, "message policy: out-of-range kind returned text\n");
        return 1;
    }
    if (!jw_libretro_message_take(&shown)) {
        fprintf(stderr, "message policy: first take did not consume\n");
        return 1;
    }
    if (jw_libretro_message_take(&shown)) {
        fprintf(stderr, "message policy: repeated take re-emitted\n");
        return 1;
    }
    shown = false;
    if (!jw_libretro_message_take(&shown)) {
        fprintf(stderr, "message policy: clearing the flag did not re-arm\n");
        return 1;
    }
    if (jw_libretro_message_api(true) != JW_LIBRETRO_MESSAGE_API_EXT) {
        fprintf(stderr, "message policy: accepted extended call was not selected\n");
        return 1;
    }
    if (jw_libretro_message_api(false) != JW_LIBRETRO_MESSAGE_API_LEGACY) {
        fprintf(stderr, "message policy: refused extended call did not select the fallback\n");
        return 1;
    }
    return 0;
}

/* ---- planted-wrong controls ---- */

/* Returns 0 when the wrong expectation holds (the bug is present) and exits 1
 * with the marker when the correct code rejects it. */

static int wrong_refusal_text_control(void)
{
    static const char wrong[] =
        "Jaggywar: content refused \xe2\x80\x94 this core accepts images only";
    const char *refusal = jw_libretro_message_text(JW_LIBRETRO_MESSAGE_CONTENT_REFUSAL);
    if (refusal && strcmp(refusal, wrong) == 0)
        return 0;
    return wrong_expectation("refusal-text");
}

static int wrong_duplicate_control(void)
{
    bool shown = false;
    if (!jw_libretro_message_take(&shown))
        return 2;
    if (jw_libretro_message_take(&shown))
        return 0;
    return wrong_expectation("duplicate");
}

static int wrong_fallback_control(void)
{
    /* Planted-wrong: a refused extended call still selects the extended API. */
    if (jw_libretro_message_api(false) == JW_LIBRETRO_MESSAGE_API_EXT)
        return 0;
    return wrong_expectation("fallback");
}

static int wrong_em_dash_control(void)
{
    const char *refusal = jw_libretro_message_text(JW_LIBRETRO_MESSAGE_CONTENT_REFUSAL);
    const char *fault = jw_libretro_message_text(JW_LIBRETRO_MESSAGE_GUEST_FAULT);
    /* Planted-wrong: the texts use an ASCII hyphen and no U+2014. */
    bool wrong = refusal && fault &&
        strchr(refusal, '-') != NULL && strchr(fault, '-') != NULL &&
        !has_em_dash(refusal) && !has_em_dash(fault);
    if (wrong)
        return 0;
    return wrong_expectation("em-dash");
}

int main(int argc, char **argv)
{
    if (argc == 2 && strcmp(argv[1], "--wrong-refusal-text") == 0)
        return wrong_refusal_text_control();
    if (argc == 2 && strcmp(argv[1], "--wrong-duplicate") == 0)
        return wrong_duplicate_control();
    if (argc == 2 && strcmp(argv[1], "--wrong-fallback") == 0)
        return wrong_fallback_control();
    if (argc == 2 && strcmp(argv[1], "--wrong-em-dash") == 0)
        return wrong_em_dash_control();
    if (argc != 1)
        return 2;
    return text_checks();
}
