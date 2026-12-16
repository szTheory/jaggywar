#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "jaggywar/jaggywar.h"
#include "minimal_bytes.h"

#define JW_GUEST_HEADER_BYTES 32u
#define JW_GUEST_RAW_MIN_BYTES 2u

static void put_be16(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value >> 8);
    out[1] = (uint8_t)value;
}

static void put_be32(uint8_t *out, uint32_t value)
{
    out[0] = (uint8_t)(value >> 24);
    out[1] = (uint8_t)(value >> 16);
    out[2] = (uint8_t)(value >> 8);
    out[3] = (uint8_t)value;
}

static int write_bytes(const char *path, const uint8_t *bytes, size_t size)
{
    FILE *output;
    int failed = 0;
    output = fopen(path, "wb");
    if (!output) {
        fprintf(stderr, "guest wrapper: could not open output file\n");
        return 1;
    }
    if (fwrite(bytes, 1, size, output) != size ||
        ferror(output)) {
        fprintf(stderr, "guest wrapper: output write failed\n");
        failed = 1;
    }
    if (fclose(output) != 0) {
        fprintf(stderr, "guest wrapper: output close failed\n");
        failed = 1;
    }
    return failed;
}
static int write_envelope(const char *path, const uint8_t *payload, size_t size,
                          uint32_t profile, uint32_t load, uint32_t entry)
{
    uint8_t envelope[JW_MAX_CONTENT_BYTES];
    if (size < JW_GUEST_RAW_MIN_BYTES || size > JW_MAX_PAYLOAD_BYTES) {
        fprintf(stderr, "guest wrapper: raw payload size is outside 2..65536 bytes\n");
        return 1;
    }
    memset(envelope, 0, JW_GUEST_HEADER_BYTES);
    memcpy(envelope, "JGD1", 4);
    put_be16(envelope + 4, 1);
    put_be16(envelope + 6, JW_GUEST_HEADER_BYTES);
    put_be32(envelope + 8, profile);
    put_be32(envelope + 12, load);
    put_be32(envelope + 16, entry);
    put_be32(envelope + 20, 0x200000);
    put_be32(envelope + 24, (uint32_t)size);
    memcpy(envelope + JW_GUEST_HEADER_BYTES, payload, size);
    return write_bytes(path,envelope,JW_GUEST_HEADER_BYTES+size);
}

static int read_raw(const char *path, uint8_t *bytes, size_t *size)
{
    FILE *input = fopen(path, "rb");
    long end;
    size_t read_count;
    int extra, failed;

    if (!input) {
        fprintf(stderr, "guest wrapper: could not open raw input\n");
        return 1;
    }
    if (fseek(input, 0, SEEK_END) != 0 || (end = ftell(input)) < 0 ||
        end < (long)JW_GUEST_RAW_MIN_BYTES || end > (long)JW_MAX_PAYLOAD_BYTES ||
        fseek(input, 0, SEEK_SET) != 0) {
        fprintf(stderr, "guest wrapper: raw input has an invalid or oversized length\n");
        (void)fclose(input);
        return 1;
    }

    read_count = fread(bytes, 1, (size_t)end, input);
    extra = fgetc(input);
    failed = read_count != (size_t)end || extra != EOF || ferror(input);
    if (fclose(input) != 0) {
        fprintf(stderr, "guest wrapper: raw input close failed\n");
        failed = 1;
    }
    if (failed) {
        fprintf(stderr, "guest wrapper: raw input changed, ended early, or failed while reading\n");
        return 1;
    }
    *size = (size_t)end;
    return 0;
}

static int hex_digit(int c)
{
    if (c >= '0' && c <= '9') return c-'0';
    if (c >= 'a' && c <= 'f') return c-'a'+10;
    if (c >= 'A' && c <= 'F') return c-'A'+10;
    return -1;
}
static int whitespace(int c)
{ return c==' ' || c=='\t' || c=='\r' || c=='\n' || c=='\v' || c=='\f'; }
static int hex_get(FILE *input, size_t *work)
{
    if (*work>=4*JW_MAX_PAYLOAD_BYTES+1u) return -2;
    ++*work;return fgetc(input);
}
static int read_hex(const char *path, uint8_t *bytes, size_t *size)
{
    FILE *input=fopen(path,"rb");long length;size_t count=0,work=0;int c,hi,lo,failed=0;
    if (!input) {fprintf(stderr,"guest wrapper: could not open hex input\n");return 1;}
    /* Bound both byte count and whitespace work, before reading any tokens. */
    if (fseek(input,0,SEEK_END) || (length=ftell(input))<0 ||
        length>(long)(4*JW_MAX_PAYLOAD_BYTES) || fseek(input,0,SEEK_SET)) failed=1;
    while (!failed && (c=hex_get(input,&work))!=EOF) {
        if (whitespace(c)) continue;
        hi=hex_digit(c);lo=hex_digit(hex_get(input,&work));c=hex_get(input,&work);
        if (hi<0 || lo<0 || (c!=EOF && !whitespace(c)) || count==JW_MAX_PAYLOAD_BYTES) {failed=1;break;}
        bytes[count++]=(uint8_t)((hi<<4)|lo);
        if (c==EOF) break;
    }
    if (ferror(input) || count<JW_GUEST_RAW_MIN_BYTES) failed=1;
    if (fclose(input)) failed=1;
    if (failed) {fprintf(stderr,"guest wrapper: malformed or oversized hex input (exact two-digit bytes required)\n");return 1;}
    *size=count;return 0;
}

static int usage(void)
{
    fprintf(stderr, "usage: jw-wrap-guest --wrap RAW OUTPUT [OPTIONS] | --emit-recorded OUTPUT | --emit-hex HEX OUTPUT [RAW] [OPTIONS]\n"
                    "OPTIONS: [--profile 2|3|4|5] [--load ADDRESS] [--entry ADDRESS] (decimal)\n");
    return 2;
}

/* A refusal names its reason, a fixed string that never echoes the arguments,
 * on the line before the usage text. */
static int refuse(const char *reason)
{
    fprintf(stderr, "guest wrapper: %s\n", reason);
    return usage();
}

/* Unsigned decimal digits only. No header address exceeds the arena, so larger
 * values are refused before they can overflow. */
static int parse_address(const char *text, uint32_t *out)
{
    uint32_t value = 0;
    size_t n;
    for (n = 0; text[n]; ++n) {
        if (text[n] < '0' || text[n] > '9') return 0;
        value = value * 10 + (uint32_t)(text[n] - '0');
        if (value > JW_ARENA_BYTES) return 0;
    }
    *out = value;
    return n != 0;
}

/* The same load and entry bounds the loader applies, checked before any file
 * is written. size is already within the payload limit, far below the arena. */
static const char *loadable(uint32_t load, uint32_t entry, size_t size)
{
    if (load & 1) return "load address must be even";
    if (load < 0x1000) return "load address must be at least 4096";
    if (load > JW_ARENA_BYTES - size) return "payload does not fit in the arena at the load address";
    if (entry & 1) return "entry address must be even";
    if (entry < load) return "entry address is before the load address";
    if (entry - load > size - 2) return "entry address is past the last instruction word of the payload";
    return NULL;
}

int main(int argc, char **argv)
{
    uint8_t payload[JW_MAX_PAYLOAD_BYTES];
    size_t size;
    uint32_t profile = JW_PROFILE_DEVELOPMENT_DIRECT_LOAD;
    uint32_t load = 0x1000, entry = 0x1000;
    const char *reason;
    int i, selected = 0, loaded = 0, entered = 0;

    /* Trailing option pairs, in any order, set header values for --wrap and
     * --emit-hex. Each may appear once. */
    while (argc >= 4) {
        const char *name = argv[argc - 2], *value = argv[argc - 1];
        if (strcmp(name, "--profile") == 0 && !selected) {
            if (strcmp(value, "3") == 0)
                profile = JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_320X240;
            else if (strcmp(value, "4") == 0)
                profile = JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS;
            else if (strcmp(value, "5") == 0)
                profile = JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM;
            else if (strcmp(value, "2") != 0)
                return refuse("--profile must be 2, 3, 4 or 5");
            selected = 1;
        } else if (strcmp(name, "--load") == 0 && !loaded) {
            if (!parse_address(value, &load)) return refuse("--load must be a decimal address not above 2097152");
            loaded = 1;
        } else if (strcmp(name, "--entry") == 0 && !entered) {
            if (!parse_address(value, &entry)) return refuse("--entry must be a decimal address not above 2097152");
            entered = 1;
        } else
            break;
        argc -= 2;
    }
    /* No path may look like an option, so a misspelled or valueless option
     * cannot become an output file with the default header. */
    for (i = 2; i < argc; ++i)
        if (strncmp(argv[i], "--", 2) == 0)
            return refuse("option is unrecognized, repeated or missing its value");
    if (argc == 3 && !selected && !loaded && !entered &&
        strcmp(argv[1], "--emit-recorded") == 0) {
        return write_envelope(argv[2], jw_development_minimal_bytes,
                              JW_DEVELOPMENT_MINIMAL_PAYLOAD_BYTES, profile,
                              load, entry);
    }
    if (argc == 4 && strcmp(argv[1], "--wrap") == 0) {
        if (read_raw(argv[2], payload, &size) != 0) return 1;
        if ((reason = loadable(load, entry, size)) != NULL) return refuse(reason);
        return write_envelope(argv[3], payload, size, profile, load, entry);
    }
    if ((argc == 4 || argc == 5) && strcmp(argv[1], "--emit-hex") == 0) {
        if (read_hex(argv[2], payload, &size) != 0) return 1;
        if ((reason = loadable(load, entry, size)) != NULL) return refuse(reason);
        if (argc == 5 && write_bytes(argv[4], payload, size) != 0) return 1;
        return write_envelope(argv[3], payload, size, profile, load, entry);
    }

    return refuse("command or arguments not accepted");
}
