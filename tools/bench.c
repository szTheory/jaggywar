/* Host CPU-time bench for original profile 5 workloads, public API only.
 * A developer tool: not installed, not a test, and without a timing threshold. */
#include <jaggywar/jaggywar.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define DEFAULT_STEPS UINT64_C(300000000)
#define SAMPLES 3
#define LOAD_ADDRESS UINT32_C(0x1000)
/* Emulator policy, not hardware timing: one work step is 9 system clocks. */
#define CLOCKS_PER_STEP 9

typedef struct workload {
    const char *name;
    uint16_t tail[2];
    size_t tail_words;
    uint32_t stops; /* the 68000 ends in STOP and idles */
    uint32_t dsp;   /* a DSP loop runs beside it */
} workload;

static const workload workloads[] = {
    {"p5-stop-video", {0x4e72, 0x2700}, 2, 1, 0}, /* STOP #$2700 */
    {"p5-busy-video", {0x60fe, 0}, 1, 0, 0},      /* branch to itself */
    {"p5-dsp-loop", {0x4e72, 0x2700}, 2, 1, 1},
};

static void put_be(uint8_t *out, size_t width, uint32_t value)
{
    while (width--) { out[width] = (uint8_t)value; value >>= 8; }
}

/* MOVE immediate to absolute long; width is 2 or 4 bytes. */
static size_t emit_move(uint8_t *out, size_t width, uint32_t value, uint32_t address)
{
    put_be(out, 2, width == 4 ? 0x23fc : 0x33fc);
    put_be(out + 2, width, value);
    put_be(out + 2 + width, 4, address);
    return 2 + width + 4;
}

/* Starts an endless DSP loop, ADDQ #1,R0 with a JR back to it and a NOP in the
 * delay slot, then stores D_CTRL at $3000 to show that the DSP is running. */
static size_t emit_dsp_loop(uint8_t *out)
{
    size_t count = 0;
    count += emit_move(out + count, 4, 0x0820d7c0, 0xf1b000);
    count += emit_move(out + count, 4, 0xe400e400, 0xf1b004);
    count += emit_move(out + count, 4, 0x00050005, 0xf1a10c); /* D_END: word order */
    count += emit_move(out + count, 4, 0xf1b000, 0xf1a110);   /* D_PC */
    count += emit_move(out + count, 4, 1, 0xf1a114);          /* D_CTRL: start */
    put_be(out + count, 2, 0x2039);                           /* MOVE.L D_CTRL,D0 */
    put_be(out + count + 2, 4, 0xf1a114);
    put_be(out + count + 6, 2, 0x23c0);                       /* MOVE.L D0,$3000 */
    put_be(out + count + 8, 4, 0x3000);
    return count + 12;
}

/* Builds a JGD1 image that turns video on over an empty object list. */
static size_t build_image(uint8_t *image, const workload *load)
{
    uint8_t *payload = image + 32;
    size_t count = 0, i;
    count += emit_move(payload + count, 4, 0, 0x2000);          /* stop object */
    count += emit_move(payload + count, 4, 4, 0x2004);
    count += emit_move(payload + count, 4, 0x20000000, 0xf00020); /* OLP = $2000, words swapped */
    count += emit_move(payload + count, 2, 7, 0xf00028);          /* VMODE */
    if (load->dsp) count += emit_dsp_loop(payload + count);
    for (i = 0; i < load->tail_words; ++i, count += 2)
        put_be(payload + count, 2, load->tail[i]);
    memcpy(image, "JGD1", 4);
    put_be(image + 4, 2, 1);
    put_be(image + 6, 2, 32);
    put_be(image + 8, 4, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    put_be(image + 12, 4, LOAD_ADDRESS);
    put_be(image + 16, 4, LOAD_ADDRESS); /* entry */
    put_be(image + 20, 4, 0x200000);     /* stack */
    put_be(image + 24, 4, (uint32_t)count);
    put_be(image + 28, 4, 0);
    return 32 + count;
}

/* Advances a loaded machine until at least target steps ran, then checks that
 * the timed work was the intended work. Returns NULL or the reason it was not. */
static const char *run(jw_machine *machine, const workload *load, uint64_t target,
                       uint64_t *steps, uint64_t *fields, double *seconds)
{
    jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_state state;
    clock_t before, after;

    *steps = 0;
    *fields = 0;
    before = clock();
    while (*steps < target) {
        if (jw_machine_advance(machine, JW_MAX_WORK_STEPS, &input, &result) != JW_OK)
            return "advance failed";
        if (result.stop_reason != JW_STOP_OUTPUT && result.stop_reason != JW_STOP_BUDGET)
            return "unexpected stop reason";
        if (!result.actual_steps) return "advance made no progress";
        *steps += result.actual_steps;
        if (result.video.valid) ++*fields;
    }
    after = clock();
    if (before == (clock_t)-1 || after == (clock_t)-1) return "CPU time unavailable";
    *seconds = (double)(after - before) / CLOCKS_PER_SEC;

    if (jw_machine_inspect(machine, &state) != JW_OK) return "inspect failed";
    if (state.fault != JW_FAULT_NONE) return "guest fault";
    if (!*fields) return "no video field";
    if (load->stops && (state.stopped != 1 || !state.idle_ticks)) return "68000 did not idle in STOP";
    if (!load->stops && (state.stopped || state.idle_ticks)) return "68000 did not stay busy";
    if (load->dsp) {
        uint8_t control[4];
        size_t copied = 0;
        if (jw_machine_read_ram(machine, 0x3000, control, sizeof(control), &copied) != JW_OK ||
            copied != sizeof(control) || !(control[3] & 1u)) return "DSP did not start";
    }
    return NULL;
}

static const char *sample(const workload *load, uint64_t target,
                          uint64_t *steps, uint64_t *fields, double *seconds)
{
    uint8_t image[192];
    size_t size = build_image(image, load);
    jw_config config = {JW_API_VERSION, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_machine *machine = NULL;
    const char *reason;

    if (jw_machine_create(&config, &machine) != JW_OK) return "create failed";
    reason = jw_machine_load(machine, image, size) == JW_OK
        ? run(machine, load, target, steps, fields, seconds) : "load failed";
    jw_machine_destroy(machine);
    return reason;
}

/* A positive decimal that fits in 64 bits. */
static int parse_steps(const char *text, uint64_t *out)
{
    uint64_t value = 0;
    for (; *text >= '0' && *text <= '9'; ++text) {
        uint64_t digit = (uint64_t)(*text - '0');
        if (value > (UINT64_MAX - digit) / 10) return 0;
        value = value * 10 + digit;
    }
    if (*text || !value) return 0;
    *out = value;
    return 1;
}

int main(int argc, char **argv)
{
    uint64_t target = DEFAULT_STEPS;
    size_t i;
    int n;

    if (argc > 2 || (argc == 2 && !parse_steps(argv[1], &target))) {
        fprintf(stderr, "usage: jaggywar-bench [STEPS]\n");
        return 2;
    }
    for (i = 0; i < sizeof(workloads) / sizeof(workloads[0]); ++i) {
        for (n = 1; n <= SAMPLES; ++n) {
            uint64_t steps = 0, fields = 0;
            double seconds = 0, guest_seconds;
            const char *reason = sample(&workloads[i], target, &steps, &fields, &seconds);
            if (reason) {
                fprintf(stderr, "bench: %s: %s\n", workloads[i].name, reason);
                return 1;
            }
            guest_seconds = (double)steps * CLOCKS_PER_STEP / JW_NTSC_SYSTEM_CLOCK_HZ;
            printf("workload=%s sample=%d steps=%" PRIu64 " fields=%" PRIu64
                   " cpu_s=%.3f ns_per_step=%.3f cpu_per_guest_s=%.6f\n",
                   workloads[i].name, n, steps, fields, seconds,
                   seconds * 1e9 / (double)steps, seconds / guest_seconds);
            if (fflush(stdout) || ferror(stdout)) return 1;
        }
    }
    return 0;
}
