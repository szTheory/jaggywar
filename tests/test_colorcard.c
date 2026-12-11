#include "guest_capture.h"
#include <stdio.h>
#include <stdlib.h>

/* Source-derived software-step schedule for this guest. Filled from the
 * independent assembled control-flow count, not from emulator captures. */
enum {
    COLORCARD_STATE = 0x1700,
    COLORCARD_OBJECT = 0x1600,
    COLORCARD_PIT_PERIOD = 131072,
    COLORCARD_BOOT_FIELD_TICK = 12240,
    COLORCARD_PIT_START_TICK = 12256,
    COLORCARD_IRQ_TO_SAMPLE_TICKS = 8,
    COLORCARD_IRQ_TO_FIELD_TICKS = 202,
    COLORCARD_FIELD_TO_AUDIO_TICKS = 2059,
    COLORCARD_SAMPLE_PC = 0x119e,
    COLORCARD_MAIN_WAIT_PC = 0x117c,
    COLORCARD_SAMPLE_TO_FIELD_BUDGET = 256,
    COLORCARD_AUDIO_BUDGET = 4096,
    COLORCARD_SILENT_TAIL_TICKS = 4096
};

static uint32_t chart_chunk=257;
static int chart_wrong_state,chart_wrong_sample;
static guest_capture *chart_external;
static int chart_reset_existing;
static int (*chart_checkpoint)(guest_capture *,void *);
static void *chart_checkpoint_data;
static int semantic_mismatch(const char *detail)
{
    fprintf(stderr, "JW_GUEST_SEMANTIC_MISMATCH: %s\n", detail);
    return 1;
}

static int read_image(const char *path, uint8_t **bytes, size_t *size)
{
    FILE *file = fopen(path, "rb");
    long length;
    uint8_t *data;
    if (!file) return 0;
    if (fseek(file, 0, SEEK_END) != 0 || (length = ftell(file)) < 32 ||
        (unsigned long)length > JW_MAX_CONTENT_BYTES || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return 0;
    }
    data = (uint8_t *)malloc((size_t)length);
    if (!data) {
        fclose(file);
        return 0;
    }
    if (fread(data, 1, (size_t)length, file) != (size_t)length || fclose(file) != 0) {
        free(data);
        return 0;
    }
    *bytes = data;
    *size = (size_t)length;
    return 1;
}

static uint16_t read_be16(const uint8_t *bytes)
{
    return (uint16_t)(((uint16_t)bytes[0] << 8) | bytes[1]);
}

static int check_object_header(const guest_capture *capture, int consumed)
{
    static const uint8_t original[8] = {0x00,0x60,0x00,0x02,0xc2,0x1e,0x00,0x00};
    static const uint8_t rendered[8] = {0x00,0xab,0x00,0x02,0xc2,0x00,0x00,0x00};
    uint8_t actual[8];
    const uint8_t *expected = consumed ? rendered : original;
    if (gc_read(capture, COLORCARD_OBJECT, actual, sizeof(actual)) != GC_OK ||
        memcmp(actual, expected, sizeof(actual)) != 0) {
        fprintf(stderr,
            "color-card header: expected %02x%02x%02x%02x%02x%02x%02x%02x got %02x%02x%02x%02x%02x%02x%02x%02x\n",
            expected[0], expected[1], expected[2], expected[3],
            expected[4], expected[5], expected[6], expected[7],
            actual[0], actual[1], actual[2], actual[3],
            actual[4], actual[5], actual[6], actual[7]);
        return semantic_mismatch("object header was not consumed and restored at the field boundary");
    }
    return 0;
}

static uint32_t expected_pixel(uint32_t x, uint32_t y, int marker_blue)
{
    if (x >= 16 && x < 48 && y >= 24 && y < 56) return UINT32_C(0x00ff0000);
    if (x >= 56 && x < 88 && y >= 24 && y < 56) return UINT32_C(0x0000ff00);
    if (x >= 16 && x < 48 && y >= 64 && y < 96) return UINT32_C(0x000000ff);
    if (x >= 56 && x < 88 && y >= 64 && y < 96) return UINT32_C(0x00ffffff);
    if (x >= 104 && x < 120 && y >= 48 && y < 64)
        return marker_blue ? UINT32_C(0x000000ff) : UINT32_C(0x0000ff00);
    return UINT32_C(0x00000000);
}

static int check_field(const guest_capture *capture, size_t field_index,
                       int marker_blue, int wrong_first_pixel)
{
    const gc_field *field;
    uint32_t x, y;
    if (field_index >= capture->field_count)
        return semantic_mismatch("a required color-card field is missing");
    field = &capture->fields[field_index];
    if (field->width != 160 || field->height != 120 || field->stride != 160 ||
        field->index != field_index)
        return semantic_mismatch("color-card field geometry or sequence differs");
    for (y = 0; y < 120; ++y) {
        for (x = 0; x < 160; ++x) {
            uint32_t expected = expected_pixel(x, y, marker_blue);
            uint32_t actual = field->pixels[y * field->width + x];
            if (wrong_first_pixel && x == 16 && y == 24) expected ^= UINT32_C(0x00010101);
            if (actual != expected) {
                fprintf(stderr,
                    "JW_GUEST_SEMANTIC_MISMATCH: pixel (%u,%u) expected %06x got %06x\n",
                    (unsigned)x, (unsigned)y, (unsigned)expected, (unsigned)actual);
                return 1;
            }
        }
    }
    return 0;
}

static int check_state(const guest_capture *capture, uint16_t sample,
                       uint16_t previous, uint16_t sample_count)
{
    uint8_t bytes[6];
    if(chart_wrong_state&&sample_count==1)sample^=2;
    if (gc_read(capture, COLORCARD_STATE, bytes, sizeof(bytes)) != GC_OK)
        return semantic_mismatch("public color-card state could not be read");
    if (read_be16(bytes) != sample || read_be16(bytes + 2) != previous ||
        read_be16(bytes + 4) != sample_count) {
        fprintf(stderr,
            "JW_GUEST_SEMANTIC_MISMATCH: state expected %04x/%04x/%04x got %04x/%04x/%04x\n",
            sample, previous, sample_count, read_be16(bytes),
            read_be16(bytes + 2), read_be16(bytes + 4));
        return 1;
    }
    return 0;
}

static int check_machine_modes(guest_capture *capture, uint32_t video_mode,
                               uint32_t audio_mode, uint64_t fields,
                               uint64_t pairs)
{
    jw_state state;
    if (jw_machine_inspect(capture->machine, &state) != JW_OK)
        return semantic_mismatch("machine state inspection failed");
    if (state.video_mode != video_mode || state.audio_mode != audio_mode ||
        state.video_fields != fields || state.audio_pairs != pairs) {
        fprintf(stderr,
            "color-card modes: tick=%llu pc=%08x video=%u/%u audio=%u/%u fields=%llu/%llu pairs=%llu/%llu\n",
            (unsigned long long)capture->tick, state.pc, state.video_mode,
            video_mode, state.audio_mode, audio_mode,
            (unsigned long long)state.video_fields,
            (unsigned long long)fields,
            (unsigned long long)state.audio_pairs,
            (unsigned long long)pairs);
        return semantic_mismatch("device mode or output count differs");
    }
    return 0;
}

static int run_exact_without_output(guest_capture *capture, const jw_input *input,
                                    uint64_t steps)
{
    size_t events = capture->event_count;
    while (steps) {
        uint32_t chunk = steps > chart_chunk ? chart_chunk : (uint32_t)steps;
        if (gc_step(capture, chunk, input) != GC_OK ||
            capture->last_steps != chunk || capture->event_count != events)
            return semantic_mismatch("unexpected output or no progress inside a source-counted quiet window");
        steps -= chunk;
    }
    return 0;
}

static int run_to_tick_without_output(guest_capture *capture, const jw_input *input,
                                      uint64_t target_tick)
{
    if (target_tick < capture->tick)
        return semantic_mismatch("source-counted input boundary moved behind guest time");
    return run_exact_without_output(capture, input, target_tick - capture->tick);
}

static int check_timer_start(const guest_capture *capture)
{
    jw_state state;
    if (capture->tick != COLORCARD_PIT_START_TICK ||
        jw_machine_inspect(capture->machine, &state) != JW_OK ||
        state.total_steps != COLORCARD_PIT_START_TICK || state.pc != 0x116c ||
        state.tom.pit0 != 255 || state.tom.pit1 != 511 ||
        state.tom.period != COLORCARD_PIT_PERIOD ||
        state.tom.countdown != COLORCARD_PIT_PERIOD || state.tom.enabled ||
        state.tom.pending)
        return semantic_mismatch("PIT start values or source-derived timer start tick differ");
    return 0;
}

static int check_sample_boundary(const guest_capture *capture, uint64_t tick,
                                 uint16_t joybut, uint64_t interrupt_count)
{
    jw_state state;
    if (jw_machine_inspect(capture->machine, &state) != JW_OK)
        return semantic_mismatch("sample-boundary machine state inspection failed");
    if (capture->tick != tick ||
        state.total_steps != tick || state.pc != COLORCARD_SAMPLE_PC ||
        (uint16_t)state.d[3] != joybut || state.interrupt_entries != interrupt_count ||
        state.sp != 0x1ffffa || (state.sr & 0x2700) != 0x2200 ||
        (state.sr & 0x0c) != 0x08 ||
        state.tom.period != COLORCARD_PIT_PERIOD || state.tom.countdown != COLORCARD_PIT_PERIOD - 9 ||
        !state.tom.enabled || state.tom.pending) {
        fprintf(stderr,
            "color-card sample: expected tick=%llu joy=%04x irq=%llu got tick=%llu total=%llu pc=%08x d3=%04x irq=%llu sp=%08x sr=%04x pit=%u/%u period=%llu countdown=%llu enabled=%u pending=%u\n",
            (unsigned long long)tick, joybut, (unsigned long long)interrupt_count,
            (unsigned long long)capture->tick,
            (unsigned long long)state.total_steps, state.pc,
            (unsigned)(uint16_t)state.d[3],
            (unsigned long long)state.interrupt_entries, state.sp, state.sr,
            state.tom.pit0, state.tom.pit1,
            (unsigned long long)state.tom.period,
            (unsigned long long)state.tom.countdown,
            state.tom.enabled, state.tom.pending);
        return semantic_mismatch("row-0 JOYBUTS value, CPU boundary, or PIT-relative sample tick differs");
    }
    return 0;
}

static int check_rte_boundary(const guest_capture *capture, uint64_t tick,
                              uint64_t interrupt_count, uint64_t fields,
                              uint64_t pairs)
{
    jw_state state;
    if (capture->tick != tick || jw_machine_inspect(capture->machine, &state) != JW_OK ||
        state.total_steps != tick || state.pc != COLORCARD_MAIN_WAIT_PC ||
        state.sp != 0x200000 || state.sr != 0x2000 ||
        state.interrupt_entries != interrupt_count || state.tom.period != COLORCARD_PIT_PERIOD ||
        !state.tom.enabled || state.tom.pending || !state.tom.priority_restored ||
        state.video_mode || state.audio_mode || state.video_fields != fields ||
        state.audio_pairs != pairs)
        return semantic_mismatch("RTE/priority restoration or bounded periodic-IRQ return differs");
    return 0;
}

static int step_once_without_output(guest_capture *capture, const jw_input *input,
                                    gc_kind output_kind, uint64_t expected_tick,
                                    uint32_t video_mode, uint32_t audio_mode,
                                    uint64_t fields, uint64_t pairs)
{
    size_t events = capture->event_count;
    if (capture->tick + 1 != expected_tick ||
        gc_step(capture, 1, input) != GC_OK || capture->last_steps != 1 ||
        capture->event_count != events)
        return semantic_mismatch("the instruction immediately after an output was not silent");
    (void)output_kind;
    if (check_machine_modes(capture, video_mode, audio_mode, fields, pairs)) return 1;
    return 0;
}

static int wait_for_event(guest_capture *capture, const jw_input *input,
                          gc_kind expected_kind, uint64_t budget,
                          gc_event **event)
{
    uint64_t end = capture->tick + budget;
    size_t prior_events = capture->event_count;
    gc_status status;
    while (capture->event_count == prior_events) {
        uint64_t left;
        uint32_t chunk;
        if (capture->tick >= end)
            return semantic_mismatch("guest output missed its bounded event window");
        left = end - capture->tick;
        chunk = left > chart_chunk ? chart_chunk : (uint32_t)left;
        status = gc_step(capture, chunk, input);
        if (status != GC_OK && status == GC_NO_PROGRESS &&
            capture->last_stop == JW_STOP_WAITING)
            return semantic_mismatch("expected color-card field and marker were not published before guest WAITING");
        if (status != GC_OK) {
            jw_state state;
            if (jw_machine_inspect(capture->machine, &state) == JW_OK)
                fprintf(stderr,
                    "color-card capture: gc=%d api=%d stop=%d tick=%llu pc=%08x fault=%d address=%08x opcode=%04x\n",
                    status, capture->last_status, capture->last_stop,
                    (unsigned long long)capture->tick, state.pc, state.fault,
                    state.fault_address, state.fault_opcode);
            return semantic_mismatch("guest stopped, faulted, or exceeded bounded capture work");
        }
    }
    if (capture->event_count != prior_events + 1)
        return semantic_mismatch("unexpected simultaneous or extra public output");
    if (capture->events[prior_events].kind != expected_kind)
        return semantic_mismatch("audio/video output order differs from the color-card schedule");
    *event = &capture->events[prior_events];
    return 0;
}

static int check_audio_pair(const guest_capture *capture, const gc_event *event,
                            size_t pair_index, uint64_t expected_tick)
{
    const gc_pair *pair;
    if (event->tick != expected_tick || event->payload != pair_index ||
        pair_index >= capture->pair_count)
        return semantic_mismatch("single-pair event tick or sequence differs");
    pair = &capture->pairs[pair_index];
    if (pair->samples[0] != (chart_wrong_sample?-4096:4096) || pair->samples[1] != -4096 ||
        pair->period != 2048 || pair->rate_numerator != 48000 ||
        pair->rate_denominator != 32 || pair->sample_rate != 1500)
        return semantic_mismatch("literal stereo pair or N31 period differs");
    return 0;
}

static int run_colorcard(const char *path, int wrong_first_pixel)
{
    static guest_capture fallback;
    guest_capture *active=chart_external?chart_external:&fallback;
#define capture (*active)
    uint8_t *content = NULL;
    size_t content_size = 0;
    gc_event *event;
    jw_input input = {{0, 0}};
    uint64_t expected_tick;
    size_t step;
    const uint32_t inputs[6] = {0, JW_PAD_A, JW_PAD_A, 0, JW_PAD_A, JW_PAD_A};
    const uint16_t joybut_values[6] = {0xffff, 0xfffd, 0xfffd, 0xffff, 0xfffd, 0xfffd};
    const int marker_blue[6] = {0, 1, 1, 0, 1, 1};
    const size_t expected_pairs[6] = {0, 1, 1, 1, 2, 2};
    int result = 1;

    if (!read_image(path, &content, &content_size))
        return semantic_mismatch("image could not be read as a bounded JGD1 file");
    if ((chart_reset_existing?gc_reset(&capture):gc_load(&capture, content, content_size, GC_MAX_WORK)) != GC_OK) {
        free(content);
        return semantic_mismatch("image was refused by the generic profile-2 loader");
    }
    free(content);

    if (wait_for_event(&capture, &input, GC_VIDEO, 65536, &event)) goto done;
    if (check_field(&capture, 0, 0, wrong_first_pixel) ||
        event->tick != COLORCARD_BOOT_FIELD_TICK ||
        check_state(&capture, 0xffff, 0xffff, 0) ||
        check_object_header(&capture, 1) ||
        check_machine_modes(&capture, 7, 0, 1, 0)) goto done;
    if (wrong_first_pixel) {
        result = 0;
        goto done;
    }
    if (step_once_without_output(&capture, &input, GC_VIDEO, event->tick + 1,
                                 0, 0, 1, 0)) goto done;
    if (run_exact_without_output(&capture, &input, 6) ||
        check_object_header(&capture, 0) ||
        run_exact_without_output(&capture, &input, 9) ||
        check_timer_start(&capture)) goto done;
    if(chart_checkpoint&&chart_checkpoint(&capture,chart_checkpoint_data))goto done;

    for (step = 0; step < 6; ++step) {
        size_t field_index = step + 1;
        uint16_t joybut = joybut_values[step];
        size_t pairs_before_field = expected_pairs[step] -
            ((step == 1 || step == 4) ? 1u : 0u);
        uint64_t field_tick;
        input.pads[0] = inputs[step];
        expected_tick = COLORCARD_PIT_START_TICK +
            (uint64_t)(step + 1) * COLORCARD_PIT_PERIOD + 1 +
            COLORCARD_IRQ_TO_SAMPLE_TICKS;
        if (run_to_tick_without_output(&capture, &input, expected_tick) ||
            check_sample_boundary(&capture, expected_tick, joybut, step + 1)) goto done;
        expected_tick = COLORCARD_PIT_START_TICK +
            (uint64_t)(step + 1) * COLORCARD_PIT_PERIOD + 1 +
            COLORCARD_IRQ_TO_FIELD_TICKS;
        if (wait_for_event(&capture, &input, GC_VIDEO,
                           COLORCARD_SAMPLE_TO_FIELD_BUDGET, &event)) goto done;
        field_tick = event->tick;
        if (field_tick != expected_tick ||
            check_field(&capture, field_index, marker_blue[step], 0) ||
            check_state(&capture, joybut, joybut, (uint16_t)(step + 1)) ||
            check_object_header(&capture, 1) ||
            check_machine_modes(&capture, 7, 0, field_index + 1,
                                pairs_before_field)) goto done;
        if (step_once_without_output(&capture, &input, GC_VIDEO, field_tick + 1,
                                     0, 0, field_index + 1,
                                     pairs_before_field) ||
            run_exact_without_output(&capture, &input, 6) ||
            check_object_header(&capture, 0)) goto done;

        if (step == 1 || step == 4) {
            uint64_t audio_tick = field_tick + COLORCARD_FIELD_TO_AUDIO_TICKS;
            if (wait_for_event(&capture, &input, GC_AUDIO,
                               COLORCARD_AUDIO_BUDGET, &event) ||
                check_audio_pair(&capture, event, expected_pairs[step] - 1,
                                 audio_tick) ||
                check_machine_modes(&capture, 0, 5, field_index + 1,
                                    expected_pairs[step])) goto done;
            if (step_once_without_output(&capture, &input, GC_AUDIO,
                                         event->tick + 1, 0, 0,
                                         field_index + 1, expected_pairs[step])) goto done;
            if (run_exact_without_output(&capture, &input, 4) ||
                check_rte_boundary(&capture, field_tick + 2064,
                                   step + 1, field_index + 1,
                                   expected_pairs[step])) goto done;
        } else if (run_exact_without_output(&capture, &input, 6) ||
                   check_rte_boundary(&capture, field_tick + 13,
                                      step + 1, field_index + 1,
                                      expected_pairs[step])) goto done;
        if(chart_checkpoint&&chart_checkpoint(&capture,chart_checkpoint_data))goto done;
    }

    {
        size_t events = capture.event_count;
        uint64_t until = capture.tick + COLORCARD_SILENT_TAIL_TICKS;
        while (capture.tick < until) {
            uint64_t left = until - capture.tick;
            uint32_t chunk = left > chart_chunk ? chart_chunk : (uint32_t)left;
            if (gc_step(&capture, chunk, &input) != GC_OK ||
                capture.event_count != events)
                goto done;
        }
        if (capture.pair_count != 2 ||
            check_machine_modes(&capture, 0, 0, 7, 2)) goto done;
    }
    if(chart_checkpoint&&chart_checkpoint(&capture,chart_checkpoint_data))goto done;
    result = 0;
done:
    if(!chart_external)gc_close(&capture);
    if (result && !wrong_first_pixel)
        return semantic_mismatch("color-card field/state/audio assertions failed");
    return result;
#undef capture
}
int jw_chart_oracle_run(guest_capture *capture,const char *path,uint32_t chunk,int reset,
    int (*checkpoint)(guest_capture *,void *),void *data)
{
    int result;chart_external=capture;chart_chunk=chunk;chart_reset_existing=reset;
    chart_checkpoint=checkpoint;chart_checkpoint_data=data;result=run_colorcard(path,0);
    chart_external=NULL;chart_chunk=257;chart_reset_existing=0;chart_checkpoint=NULL;return result;
}

/* Build evidence only: these own chart symbols are checked in both clean
 * linker maps. No rendering/state/audio oracle is imported from another guest. */
static int check_link_maps(const char *manifest)
{
    static const char *symbols[] = {"_start", "colorcard_code_end",
        "colorcard_object", "colorcard_object_end", "colorcard_state",
        "colorcard_state_end", "colorcard_bitmap", "colorcard_bitmap_end"};
    static const unsigned long expected[] = {0x1000, 0x128e, 0x1600,
        0x1618, 0x1700, 0x1706, 0x6000, 0xab00};
    char line[1024], maps[2][1024] = {{0}};
    unsigned actual = 0, i, j;
    FILE *file = fopen(manifest, "r");
    if (!file) return semantic_mismatch("chart build manifest is missing");
    while (fgets(line, sizeof(line), file)) {
        if (!strcmp(line, "actual_rebuild=true\n")) actual = 1;
        for (i = 0; i < 2; ++i) {
            const char *key = i ? "layout_map_b=" : "layout_map_a=";
            size_t length = strlen(key);
            if (!strncmp(line, key, length)) {
                size_t count = strcspn(line + length, "\r\n");
                if (count >= sizeof(maps[i])) { fclose(file); return semantic_mismatch("chart map path exceeds bound"); }
                memcpy(maps[i], line + length, count); maps[i][count] = 0;
            }
        }
    }
    if (ferror(file) || fclose(file)) return semantic_mismatch("chart manifest read failed");
    /* Offline mode establishes recorded-byte semantics, without claiming a
     * new assembler run or looking up any tool. */
    if (!actual) return 0;
    for (i = 0; i < 2; ++i) {
        unsigned seen = 0, section = 0;
        unsigned long address, size;
        char name[80];
        file = fopen(maps[i], "r");
        if (!file) return semantic_mismatch("an actual chart link map is missing");
        while (fgets(line, sizeof(line), file)) {
            if (sscanf(line, ".text %lx %lx", &address, &size) == 2) {
                if (address != 0x1000 || size != 39680 || size > 65536) { fclose(file); return semantic_mismatch("chart linked payload extent differs"); }
                ++section;
            }
            if (sscanf(line, " %lx %79s", &address, name) == 2)
                for (j = 0; j < 8; ++j) if (!strcmp(name, symbols[j])) {
                    if (address != expected[j] || (seen & (1u << j))) { fclose(file); return semantic_mismatch("chart linked region differs or is duplicated"); }
                    seen |= 1u << j;
                }
        }
        if (ferror(file) || fclose(file) || section != 1 || seen != 255)
            return semantic_mismatch("chart linked regions are incomplete");
    }
    return 0;
}

static int headless_pixels(const char *path)
{
    FILE *file=fopen(path,"rb");long size;char *text,*cursor,*end;unsigned x,y;int result=1;
    if(!file||fseek(file,0,SEEK_END)||((size=ftell(file))<1)||size>1048576||fseek(file,0,SEEK_SET))return semantic_mismatch("headless output missing or oversized");
    text=malloc((size_t)size+1);if(!text){fclose(file);return 1;}
    if(fread(text,1,(size_t)size,file)!=(size_t)size||fclose(file)){free(text);return 1;}text[size]=0;
    cursor=strstr(text,"\"pixels\":[");if(!cursor)goto done;cursor+=strlen("\"pixels\":[");
    for(y=0;y<120;y++)for(x=0;x<160;x++){
        unsigned long value;while(*cursor==' '||*cursor=='\n'||*cursor=='\r'||*cursor=='\t')cursor++;
        value=strtoul(cursor,&end,10);if(end==cursor||value!=expected_pixel(x,y,0))goto done;cursor=end;
        if(x!=159||y!=119){if(*cursor!=',')goto done;cursor++;}
    }
    if(*cursor!=']')goto done;
    result=0;
done:free(text);return result?semantic_mismatch("headless full first field differs"):0;
}
#ifdef JW_ORACLE_ONLY
#define main jw_chart_cli_main
#endif
int main(int argc, char **argv)
{
    if(argc==4&&!strcmp(argv[2],"--headless")){if(run_colorcard(argv[1],0))return 1;return headless_pixels(argv[3]);}
    if(argc==3&&!strcmp(argv[2],"--wrong-state")){chart_wrong_state=1;return run_colorcard(argv[1],0);}
    if(argc==3&&!strcmp(argv[2],"--wrong-sample")){chart_wrong_sample=1;return run_colorcard(argv[1],0);}
    if ((argc != 3 && argc != 4) || (strcmp(argv[2], "--check") != 0 &&
                      strcmp(argv[2], "--expect-wrong") != 0)) {
        fprintf(stderr, "usage: %s IMAGE (--check|--expect-wrong)\n", argv[0]);
        return 2;
    }
    if (argc == 4 && check_link_maps(argv[3])) return 1;
    return run_colorcard(argv[1], strcmp(argv[2], "--expect-wrong") == 0);
}
