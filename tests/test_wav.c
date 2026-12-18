/* Reads the WAV written by `jaggywar-headless capture --wav` and compares it
 * with the hand-derived tone expectation: the canonical 44-byte RIFF/WAVE
 * header, then 40 interleaved signed 16-bit little-endian frames. The
 * expectation comes from the shared tables and the pair formula, never from the
 * file. The three --expect-wrong-* modes run the correct comparison first and
 * then require the same comparison against one deliberately wrong expectation
 * to be rejected. */
#include "dsp_tone_tables.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define WAV_FRAMES 40u
#define WAV_SAMPLES (2u * WAV_FRAMES)
#define WAV_SIZE (44u + 4u * WAV_FRAMES)

static uint32_t le16(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8;
}
static uint32_t le32(const uint8_t *p)
{
    return le16(p) | le16(p + 2) << 16;
}
/* The low 16 bits are the sample; sign-extend without an implementation-
 * defined cast, as the tone test does. */
static int sample_of(uint32_t word)
{
    return (int)((word & 0xffffu) ^ 0x8000u) - 0x8000;
}
/* PCM 1, two channels, 20774 Hz, 83096 byte rate, block align 4, 16 bits,
 * 160 data bytes, 204-byte file. */
static int header_matches(const uint8_t *bytes)
{
    return !memcmp(bytes, "RIFF", 4) && le32(bytes + 4) == 196u &&
        !memcmp(bytes + 8, "WAVE", 4) && !memcmp(bytes + 12, "fmt ", 4) &&
        le32(bytes + 16) == 16u && le16(bytes + 20) == 1u && le16(bytes + 22) == 2u &&
        le32(bytes + 24) == 20774u && le32(bytes + 28) == 83096u &&
        le16(bytes + 32) == 4u && le16(bytes + 34) == 16u &&
        !memcmp(bytes + 36, "data", 4) && le32(bytes + 40) == 160u;
}
/* Frame 1 is silent; frame m is table entry (m - 2) mod 16. */
static void expected_pcm(int32_t *out)
{
    unsigned m;
    out[0] = 0;
    out[1] = 0;
    for (m = 2; m <= WAV_FRAMES; ++m) {
        out[2u * m - 2u] = sample_of(dsp_tone_left[(m - 2u) % 16u]);
        out[2u * m - 1u] = sample_of(dsp_tone_right[(m - 2u) % 16u]);
    }
}
/* Exact equality, no tolerance. `shift` rotates the expected stream by one
 * int16, `swap` exchanges the expected channels and `offset` adds one unit;
 * all three are zero for the real check. Returns 0 and reports the first
 * mismatch. */
static int compare_pcm(const uint8_t *bytes, unsigned shift, int swap, int offset)
{
    int32_t expected[WAV_SAMPLES];
    unsigned i;
    expected_pcm(expected);
    for (i = 0; i < WAV_SAMPLES; ++i) {
        const int got = sample_of(le16(bytes + 44u + 2u * i));
        const int32_t wanted = shift ? expected[(i + shift) % WAV_SAMPLES]
            : swap ? expected[i ^ 1u] : expected[i] + offset;
        if (got != wanted) {
            printf("wav: mismatch sample %u (got %d wanted %ld)\n", i, got, (long)wanted);
            return 0;
        }
    }
    return 1;
}

int main(int argc, char **argv)
{
    uint8_t bytes[WAV_SIZE + 1u];
    const char *control = NULL;
    unsigned shift = 0;
    int swap = 0, offset = 0, failed;
    FILE *file;
    size_t size;

    if (argc < 2 || argc > 3) {
        fprintf(stderr, "usage: jw-test-wav PATH [--expect-wrong-shift|"
                        "--expect-wrong-swap|--expect-wrong-offset]\n");
        return 2;
    }
    if (argc == 3) {
        if (!strcmp(argv[2], "--expect-wrong-shift")) {
            control = "wav-shift";
            shift = 1;
        } else if (!strcmp(argv[2], "--expect-wrong-swap")) {
            control = "wav-swap";
            swap = 1;
        } else if (!strcmp(argv[2], "--expect-wrong-offset")) {
            control = "wav-offset";
            offset = 1;
        } else {
            fprintf(stderr, "usage: jw-test-wav PATH [--expect-wrong-shift|"
                            "--expect-wrong-swap|--expect-wrong-offset]\n");
            return 2;
        }
    }
    file = fopen(argv[1], "rb");
    if (!file) {
        fprintf(stderr, "wav: cannot open %s\n", argv[1]);
        return 1;
    }
    /* One byte more than the file may be, so a longer file is rejected. */
    size = fread(bytes, 1, sizeof(bytes), file);
    failed = ferror(file) != 0;
    if (fclose(file) != 0) failed = 1;
    if (failed) {
        fprintf(stderr, "wav: read error\n");
        return 1;
    }
    if (size != WAV_SIZE) {
        fprintf(stderr, "wav: size %zu, wanted %u\n", size, WAV_SIZE);
        return 1;
    }
    if (!header_matches(bytes)) {
        fprintf(stderr, "wav: header mismatch\n");
        return 1;
    }
    if (!compare_pcm(bytes, 0, 0, 0)) return 1;
    if (!control) {
        puts("wav: ok");
        return 0;
    }
    /* The real comparison passed; the wrong one must not. */
    if (compare_pcm(bytes, shift, swap, offset)) {
        fprintf(stderr, "wav: %s was not rejected\n", control);
        return 2;
    }
    fprintf(stderr, "wrong_expectation: %s\n", control);
    return 1;
}
