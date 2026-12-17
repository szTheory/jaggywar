/* Instruction inventory of the recorded compiled image. The flat image written
 * by jaggywar-wrap-guest from fixtures/compiled/hello.hex is decoded from its
 * first byte, and every instruction must match an entry of the pair table that
 * tests/test_cpu_pairs.c also uses. The table gives each pair's length, so the
 * walk needs no second decoder. The constants below were measured from the
 * recorded image.
 *
 * Usage: jw-test-compiled-image RAW LOAD ENTRY RESULT [--drop-pair NAME | --expect-wrong]
 * RAW is the flat image; LOAD, ENTRY and RESULT are decimal addresses. The
 * flags are negative controls. */
#include "cpu_pairs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_IMAGE 65536u
#define HEADER_BYTES 8u
/* Measured from the recorded image. */
#define EXPECT_INSTRUCTIONS 251u
#define EXPECT_CODE_BYTES 748u   /* where the last instruction ends; the rest is zero */
#define EXPECT_PAIRS_USED 85u

static int usage(void)
{
    fputs("usage: jw-test-compiled-image RAW LOAD ENTRY RESULT [--drop-pair NAME | --expect-wrong]\n", stderr);
    return 2;
}

static int parse_number(const char *text, unsigned long *value)
{
    char *end;
    if (!*text) return 0;
    *value = strtoul(text, &end, 10);
    return !*end;
}

static uint16_t word_at(const uint8_t *image, size_t offset)
{
    return (uint16_t)((image[offset] << 8) | image[offset + 1]);
}

int main(int argc, char **argv)
{
    static uint8_t image[MAX_IMAGE + 1];
    static pair table[PAIRS];
    unsigned char used[PAIRS] = {0};
    unsigned long load, entry, result;
    unsigned expect_instructions = EXPECT_INSTRUCTIONS;
    size_t size, count = PAIRS, offset = 0, i, j;
    unsigned instructions = 0, distinct = 0;
    FILE *file;

    if (argc != 5 && argc != 6 && argc != 7) return usage();
    if (!parse_number(argv[2], &load) || !parse_number(argv[3], &entry) || !parse_number(argv[4], &result))
        return usage();
    memcpy(table, pairs, sizeof(table));
    if (argc == 6) {
        if (strcmp(argv[5], "--expect-wrong")) return usage();
        ++expect_instructions;
    } else if (argc == 7) {
        if (strcmp(argv[5], "--drop-pair")) return usage();
        for (j = 0; j < count && strcmp(table[j].name, argv[6]); ++j) {}
        if (j == count) return usage();
        memmove(&table[j], &table[j + 1], (count - j - 1) * sizeof(table[0]));
        --count;
    }

    file = fopen(argv[1], "rb");
    if (!file) { fprintf(stderr, "JW_IMAGE_READ: cannot open the image\n"); return 1; }
    size = fread(image, 1, sizeof(image), file);
    fclose(file);
    if (size > MAX_IMAGE || size < 4) { fprintf(stderr, "JW_IMAGE_READ: image size %lu is not accepted\n", (unsigned long)size); return 1; }

    while (offset + 2 <= size) {
        uint16_t word = word_at(image, offset);
        const pair *found = NULL;
        /* First match in table order wins. */
        for (j = 0; j < count; ++j)
            if (pair_matches(&table[j], word)) { found = &table[j]; break; }
        if (!found) break;
        if (offset + (size_t)found->words * 2 > size) break;
        /* Names are unique, so the original index marks use even after a drop. */
        for (i = 0; i < PAIRS; ++i) if (pairs[i].name == found->name) used[i] = 1;
        ++instructions;
        if (!strcmp(found->name, "braw")) {
            long displacement = (int16_t)word_at(image, offset + 2);
            long target = (long)offset + 2 + displacement;
            long after = (long)offset + 4;
            if (target > after) {
                /* crt0 branches over an 8-byte header inside the text. */
                if ((unsigned long)offset + load != entry || target - after != HEADER_BYTES ||
                    (size_t)target > size || memcmp(image + after, "JCRT", 4) ||
                    (unsigned long)word_at(image, (size_t)after + 4) != (result >> 16) ||
                    (unsigned long)word_at(image, (size_t)after + 6) != (result & 0xffff)) {
                    fprintf(stderr, "JW_IMAGE_HEADER: unexpected data after the branch at %08lx\n", load + (unsigned long)offset);
                    return 1;
                }
                offset = (size_t)target;
                continue;
            }
        }
        offset += (size_t)found->words * 2;
    }

    if (offset != EXPECT_CODE_BYTES) {
        fprintf(stderr, "JW_IMAGE_PAIR_MISSING: no listed pair matches word %04x at %08lx\n",
                offset + 2 <= size ? word_at(image, offset) : 0u, load + (unsigned long)offset);
        return 1;
    }
    for (i = offset; i < size; ++i)
        if (image[i]) {
            fprintf(stderr, "JW_IMAGE_DATA_AFTER_CODE: nonzero byte at %08lx after the code ends at %08lx\n",
                    load + (unsigned long)i, load + (unsigned long)offset);
            return 1;
        }
    if (instructions != expect_instructions) {
        fprintf(stderr, "JW_IMAGE_COUNT: %u instructions, expected %u\n", instructions, expect_instructions);
        return 1;
    }
    for (i = 0; i < PAIRS; ++i) distinct += used[i];
    if (distinct != EXPECT_PAIRS_USED) {
        fprintf(stderr, "JW_IMAGE_PAIRS: %u distinct pairs, expected %u\n", distinct, (unsigned)EXPECT_PAIRS_USED);
        return 1;
    }
    printf("compiled image: %u instructions, %lu code bytes, %u of %lu pairs\n", instructions,
           (unsigned long)offset, distinct, (unsigned long)PAIRS);
    return 0;
}
