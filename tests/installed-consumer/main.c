/* Original independent public-API diagnostic consumer. No private headers. */
#define _POSIX_C_SOURCE 200809L
#include <jaggywar/jaggywar.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#define REQUIRE(x) do { if (!(x)) { fprintf(stderr,"semantic: %s\n",#x); return 0; } } while (0)
typedef struct observation {
    jw_state state;
    jw_video video; jw_audio audio;
    uint32_t pixels[32], period;
    int16_t samples[2];
    uint32_t fields, pairs;
} observation;

static int read_image(const char *path, uint8_t *bytes, size_t *size)
{
#ifdef _WIN32
    (void)path; (void)bytes; (void)size;
    fprintf(stderr,"host_unavailable\n"); return 0;
#else
    int fd=open(path,O_RDONLY|O_NONBLOCK), bad;
    struct stat st; FILE *f;
    if(fd<0) { fprintf(stderr,"host_io: open\n"); return 0; }
    if(fstat(fd,&st) || !S_ISREG(st.st_mode)) { close(fd); fprintf(stderr,"host_io: regular file required\n"); return 0; }
    f=fdopen(fd,"rb"); if(!f) { close(fd); return 0; }
    *size=fread(bytes,1,JW_MAX_CONTENT_BYTES+1u,f); bad=ferror(f);
    if(fclose(f)) bad=1;
    if(bad || *size>JW_MAX_CONTENT_BYTES) { fprintf(stderr,"host_io: bounded read\n"); return 0; }
    return 1;
#endif
}

static int parse_guest_d0(const char *text, uint32_t *value)
{
    uint32_t parsed = 0;
    const unsigned char *cursor = (const unsigned char *)text;
    if (!cursor || !*cursor) return 0;
    for (; *cursor; ++cursor) {
        uint32_t digit;
        if (*cursor < '0' || *cursor > '9') return 0;
        digit = (uint32_t)(*cursor - '0');
        if (parsed > 12u || (parsed == 12u && digit > 7u)) return 0;
        parsed = parsed * 10u + digit;
    }
    *value = parsed;
    return 1;
}

static uint32_t guest_be16(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 8) | bytes[1];
}

static uint32_t guest_be32(const uint8_t *bytes)
{
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
        ((uint32_t)bytes[2] << 8) | bytes[3];
}

static int development_profile_matches(const jw_profile *profile, uint32_t id, const char *name)
{
    return profile->profile_id == id && profile->name && strcmp(profile->name, name) == 0 &&
        profile->arena_bytes == JW_ARENA_BYTES && profile->max_payload_bytes == JW_MAX_PAYLOAD_BYTES &&
        profile->max_content_bytes == JW_MAX_CONTENT_BYTES && profile->max_work_steps == JW_MAX_WORK_STEPS &&
        profile->allocation_bytes > 0 && profile->admission_available == 1 &&
        profile->execution_available == 1 && profile->input_available == 1 &&
        profile->video_available == 1 && profile->audio_available == 1 &&
        profile->media_available == 0 && profile->snapshots_available == 0 &&
        profile->logical_input_ports == 2 && profile->logical_input_mask == JW_PAD_MASK &&
        profile->max_video_width == (id == 2 ? 160u : 16u) && profile->max_video_height == (id == 2 ? 120u : 2u);
}

static int development_profile_cleared(const jw_profile *profile)
{
    return profile->profile_id == 0 && profile->name == NULL && profile->arena_bytes == 0 &&
        profile->max_payload_bytes == 0 && profile->max_content_bytes == 0 &&
        profile->max_work_steps == 0 && profile->allocation_bytes == 0 &&
        profile->admission_available == 0 && profile->execution_available == 0 &&
        profile->input_available == 0 && profile->video_available == 0 &&
        profile->audio_available == 0 && profile->media_available == 0 &&
        profile->snapshots_available == 0 && profile->logical_input_ports == 0 &&
        profile->logical_input_mask == 0 && profile->max_video_width == 0 &&
        profile->max_video_height == 0;
}

static int development_consumer(int argc, char **argv)
{
    static const uint8_t expected_payload[8] = {0x70, 0x2a, 0x4e, 0x72, 0x27, 0x00, 0x00, 0x00};
    uint8_t image[JW_MAX_CONTENT_BYTES + 1u], payload[8];
    size_t size = 0, copied = 0, i;
    uint32_t expected_d0;
    jw_profile diagnostic, development, unknown;
    jw_config config;
    jw_machine *machine = NULL;
    jw_input input = {{0, 0}};
    jw_advance_result result;
    jw_state state;
    jw_status status;

    if (argc != 5 || strcmp(argv[3], "--expect-d0") != 0 ||
        !parse_guest_d0(argv[4], &expected_d0)) {
        fprintf(stderr, "usage: jaggywar-installed-client --development IMAGE --expect-d0 N (0..127)\n");
        return 2;
    }
    if (!read_image(argv[2], image, &size)) return 3;
    if (size != 40 || memcmp(image, "JGD1", 4) != 0 || guest_be16(image + 4) != 1 ||
        guest_be16(image + 6) != 32 || guest_be32(image + 8) != JW_PROFILE_DEVELOPMENT_DIRECT_LOAD ||
        guest_be32(image + 12) != 0x1000 || guest_be32(image + 16) != 0x1000 ||
        guest_be32(image + 20) != 0x200000 || guest_be32(image + 24) != 8 ||
        guest_be32(image + 28) != 0 || memcmp(image + 32, expected_payload, sizeof(expected_payload)) != 0) {
        fprintf(stderr, "development image failed the JGD1 source and layout checks\n");
        return 3;
    }

    memset(&diagnostic, 0xa5, sizeof(diagnostic));
    memset(&development, 0xa5, sizeof(development));
    memset(&unknown, 0xa5, sizeof(unknown));
    if (jw_profile_query(JW_PROFILE_DIAGNOSTIC_NTSC, &diagnostic) != JW_OK ||
        !development_profile_matches(&diagnostic, JW_PROFILE_DIAGNOSTIC_NTSC, "jaggywar-diagnostic-ntsc") ||
        jw_profile_query(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD, &development) != JW_OK ||
        !development_profile_matches(&development, JW_PROFILE_DEVELOPMENT_DIRECT_LOAD,
                                     "jaggywar-development-direct-load") ||
        jw_profile_query(UINT32_MAX, &unknown) != JW_UNSUPPORTED_PROFILE ||
        !development_profile_cleared(&unknown)) {
        fprintf(stderr, "installed consumer profile contract mismatch\n");
        return 4;
    }

    config.api_version = 1;
    config.profile_id = JW_PROFILE_DEVELOPMENT_DIRECT_LOAD;
    machine = (jw_machine *)(uintptr_t)1;
    if (jw_machine_create(&config, &machine) != JW_UNSUPPORTED || machine != NULL) {
        fprintf(stderr, "installed consumer API v1 refusal mismatch\n");
        return 4;
    }
    config.api_version = 2;
    machine = (jw_machine *)(uintptr_t)1;
    if (jw_machine_create(&config, &machine) != JW_UNSUPPORTED || machine != NULL) {
        fprintf(stderr, "installed consumer API v2 refusal mismatch\n");
        return 4;
    }
    config.api_version = UINT32_MAX;
    machine = (jw_machine *)(uintptr_t)1;
    if (jw_machine_create(&config, &machine) != JW_UNSUPPORTED || machine != NULL) {
        fprintf(stderr, "installed consumer unknown API refusal mismatch\n");
        return 4;
    }

    config.api_version = JW_API_VERSION;
    config.profile_id = JW_PROFILE_DEVELOPMENT_DIRECT_LOAD;
    if (jw_machine_create(&config, &machine) != JW_OK || !machine) {
        fprintf(stderr, "installed consumer could not create profile 2\n");
        return 4;
    }
    status = jw_machine_load(machine, image, size);
    if (status != JW_OK) {
        fprintf(stderr, "installed consumer could not admit the development image: %s\n", jw_status_string(status));
        jw_machine_destroy(machine);
        return 4;
    }
    if (jw_machine_read_ram(machine, 0x1000, payload, sizeof(payload), &copied) != JW_OK ||
        copied != sizeof(payload) || memcmp(payload, expected_payload, sizeof(payload)) != 0) {
        fprintf(stderr, "installed consumer RAM bytes differ from the admitted source image\n");
        jw_machine_destroy(machine);
        return 4;
    }
    status = jw_machine_advance(machine, 3, &input, &result);
    if (status != JW_OK || result.status != JW_OK || result.stop_reason != JW_STOP_WAITING ||
        result.actual_steps != 2 || result.retired_instructions != 2 || result.virtual_ticks != 2 ||
        result.interrupt_entries != 0 || result.idle_ticks != 0) {
        fprintf(stderr, "installed consumer development execution checkpoint mismatch\n");
        jw_machine_destroy(machine);
        return 4;
    }
    if (jw_machine_inspect(machine, &state) != JW_OK || state.content != JW_LOADED ||
        state.load_address != 0x1000 || state.payload_bytes != 8 || state.entry_address != 0x1000 ||
        state.initial_stack != 0x200000 || state.pc != 0x1006 || state.sp != 0x200000 ||
        state.sr != 0x2700 || state.stopped != 1 || state.total_steps != 2 ||
        state.retired_instructions != 2 || state.virtual_ticks != 2 || state.interrupt_entries != 0 ||
        state.idle_ticks != 0 || state.pads[0] != 0 || state.pads[1] != 0 ||
        state.fault != JW_FAULT_NONE || state.fault_pc != 0 || state.fault_address != 0 ||
        state.fault_opcode != 0 || state.fault_opcode_valid != 0 || state.video_olp != 0 ||
        state.video_mode != 0 || state.video_phase != 0 || state.video_fields != 0 ||
        state.audio_mode != 0 || state.audio_divider != 0 || state.audio_phase != 0 ||
        state.audio_pairs != 0 || state.tom.pit0 != 0 || state.tom.pit1 != 0 || state.tom.pending != 0 ||
        state.tom.enabled != 0 || state.tom.priority_restored != 0 || state.tom.object_pending != 0 ||
        state.tom.object_enabled != 0 || state.tom.period != 0 || state.tom.countdown != 0) {
        fprintf(stderr, "installed consumer public state differs from the literal development checkpoint\n");
        jw_machine_destroy(machine);
        return 4;
    }
    if (state.d[0] != 42) {
        fprintf(stderr, "installed consumer public D0 differs from the literal development checkpoint\n");
        jw_machine_destroy(machine);
        return 4;
    }
    for (i = 1; i < 8; ++i) {
        if (state.d[i] != 0) {
            fprintf(stderr, "installed consumer non-target data register changed\n");
            jw_machine_destroy(machine);
            return 4;
        }
    }
    for (i = 0; i < 7; ++i) {
        if (state.a[i] != 0) {
            fprintf(stderr, "installed consumer A0-A6 changed\n");
            jw_machine_destroy(machine);
            return 4;
        }
    }
    if (result.video.pixels || result.video.stride_pixels || result.video.width || result.video.height ||
        result.video.valid || result.video.interlaced || result.video.field_index ||
        result.video.format != JW_PIXELS_NONE || result.audio.samples || result.audio.frames ||
        result.audio.sample_rate || result.audio.channels || result.audio.valid ||
        result.audio.format != JW_AUDIO_NONE || result.audio.rate_numerator || result.audio.rate_denominator ||
        result.audio.ticks_per_frame || result.audio.cadence_varies || result.audio.frame_periods) {
        fprintf(stderr, "installed consumer guest unexpectedly produced raw A/V\n");
        jw_machine_destroy(machine);
        return 4;
    }
    if (state.d[0] != expected_d0) {
        fprintf(stderr, "JW_CONSUMER_SEMANTIC_MISMATCH: expected D0=%u but public state reports D0=%u\n",
                (unsigned)expected_d0, (unsigned)state.d[0]);
        jw_machine_destroy(machine);
        return 1;
    }
    printf("development checkpoint: profile=%u D0=%u PC=0x%08x SP=0x%08x SR=0x%04x retired=%u software_ticks=%u\n",
           (unsigned)JW_PROFILE_DEVELOPMENT_DIRECT_LOAD, (unsigned)state.d[0], (unsigned)state.pc,
           (unsigned)state.sp, (unsigned)state.sr, (unsigned)result.retired_instructions,
           (unsigned)result.virtual_ticks);
    if (fflush(stdout) || ferror(stdout)) {
        fprintf(stderr, "installed consumer could not write its result\n");
        jw_machine_destroy(machine);
        return 5;
    }
    jw_machine_destroy(machine);
    return 0;
}

static int capture(jw_machine *m, uint32_t steps, uint32_t pad, observation *o)
{
    jw_input input={{pad,0}}; jw_advance_result r; size_t i;
    REQUIRE(jw_machine_advance(m,steps,&input,&r)==JW_OK);
    REQUIRE(r.status==JW_OK && r.stop_reason==JW_STOP_BUDGET && r.actual_steps==steps && r.virtual_ticks==steps);
    REQUIRE(r.retired_instructions+r.interrupt_entries+r.idle_ticks==steps);
    if(r.video.valid) {
        REQUIRE(r.video.valid==1 && r.video.pixels && r.video.width==16 && r.video.height==2 && r.video.stride_pixels==16);
        REQUIRE(!r.video.interlaced && r.video.field_index==0 && r.video.format==JW_PIXELS_XRGB8888);
        for(i=0;i<32;i++) o->pixels[i]=r.video.pixels[i];
        o->video=r.video; o->video.pixels=NULL; o->fields++;
    } else REQUIRE(!r.video.pixels && !r.video.width && !r.video.height && !r.video.stride_pixels && !r.video.interlaced && !r.video.field_index && r.video.format==JW_PIXELS_NONE);
    if(r.audio.valid) {
        REQUIRE(r.audio.valid==1 && r.audio.samples && r.audio.frame_periods && r.audio.frames==1 && !o->pairs);
        REQUIRE(r.audio.channels==2 && r.audio.format==JW_AUDIO_S16_INTERLEAVED && r.audio.sample_rate==48000);
        REQUIRE(r.audio.rate_numerator==48000 && r.audio.rate_denominator==1 && r.audio.ticks_per_frame==64 && !r.audio.cadence_varies);
        o->samples[0]=r.audio.samples[0]; o->samples[1]=r.audio.samples[1]; o->period=r.audio.frame_periods[0]; o->audio=r.audio; o->audio.samples=NULL; o->audio.frame_periods=NULL; o->pairs++;
    } else REQUIRE(!r.audio.samples && !r.audio.frame_periods && !r.audio.frames && !r.audio.channels && !r.audio.sample_rate && !r.audio.rate_numerator && !r.audio.rate_denominator && !r.audio.ticks_per_frame && !r.audio.cadence_varies && r.audio.format==JW_AUDIO_NONE);
    return 1;
}

static int validate(jw_machine *m, uint32_t pad, observation *o)
{
    static const uint32_t expected[32]={
        0,0,0xff0000,0xff00,0xff,0xffffff,0xffff00,0xff00ff,0xffff,0,0,0,0,0,0,0,
        0,0,0,0xffff,0xff00ff,0xffff00,0xffffff,0xff,0xff00,0xff0000,0,0,0,0,0,0};
    static const uint8_t header[8]={0,0x11,0x30,2,0x22,0,0,0};
    jw_state *s=&o->state; uint8_t bytes[8]; size_t copied=0,i,written=99;
    REQUIRE(jw_machine_inspect(m,s)==JW_OK);
    REQUIRE(s->content==JW_LOADED && s->load_address==0x1000 && s->payload_bytes==794 && s->entry_address==0x1200 && s->initial_stack==0x200000);
    REQUIRE(s->pc==0x131a && s->sp==0x200000 && s->sr==0x2700 && s->stopped==1 && s->pads[0]==pad && !s->pads[1]);
    REQUIRE(s->total_steps==120 && s->virtual_ticks==120 && s->retired_instructions==30 && s->idle_ticks==90 && !s->interrupt_entries);
    REQUIRE(s->d[0]==(pad ? 0xfffdU : 0xffffU));
    for(i=1;i<8;i++) REQUIRE(!s->d[i]);
    REQUIRE(!s->tom.pit0 && !s->tom.pit1 && !s->tom.pending && !s->tom.enabled && !s->tom.priority_restored && !s->tom.period && !s->tom.countdown && s->tom.object_pending==1 && !s->tom.object_enabled);
    REQUIRE(s->video_olp==0x1100 && s->video_mode==7 && s->video_phase==29 && s->video_fields==1);
    REQUIRE(s->audio_mode==5 && !s->audio_divider && s->audio_phase==27 && s->audio_pairs==1);
    REQUIRE(s->fault==JW_FAULT_NONE && !s->fault_pc && !s->fault_address && !s->fault_opcode && !s->fault_opcode_valid);
    REQUIRE(o->fields==1 && o->pairs==1 && o->period==64);
    for(i=0;i<32;i++) REQUIRE(o->pixels[i]==((pad && (i==2 || i==25)) ? 0xffU : expected[i]));
    REQUIRE(o->samples[0]==(pad ? 8192 : 16384) && o->samples[1]==(pad ? -24576 : -16384));
    REQUIRE(jw_machine_read_ram(m,0x1100,bytes,8,&copied)==JW_OK && copied==8 && !memcmp(bytes,header,8));
    REQUIRE(jw_machine_media_export(m,JW_MEDIA_CARTRIDGE,NULL,0,&written)==JW_UNSUPPORTED && !written);
    written=99; REQUIRE(jw_machine_snapshot_export(m,NULL,0,&written)==JW_UNSUPPORTED && !written);
    return 1;
}

/* Cartridge save guests for profile 5: straight-line JGD1 programs, one
 * instruction per EEPROM action. A word access to $F15000 is a chip-select
 * pulse, one to $F14800 is a serial clock, and bit 0 of $F14000 is the chip's
 * data output. */
typedef struct guest_image {
    uint8_t bytes[JW_MAX_CONTENT_BYTES];
    size_t count; /* payload bytes */
} guest_image;

static void put_be(uint8_t *out, size_t width, uint32_t value)
{
    while(width--) { out[width]=(uint8_t)value; value>>=8; }
}

static void emit(guest_image *g, uint16_t word)
{
    put_be(g->bytes+32+g->count,2,word); g->count+=2;
}

/* One opcode with an absolute long operand. */
static void emit_absolute(guest_image *g, uint16_t op, uint32_t address)
{
    emit(g,op); emit(g,(uint16_t)(address>>16)); emit(g,(uint16_t)address);
}

/* MOVE.W #value,abs.L for each bit, most significant first. */
static void emit_bits(guest_image *g, uint32_t bits, unsigned count)
{
    while(count--) {
        emit(g,0x33fc); emit(g,(uint16_t)(bits>>count&1u)); emit(g,0x00f1); emit(g,0x4800);
    }
}

/* A chip-select pulse, then start bit, opcode and address. */
static void emit_command(guest_image *g, uint32_t command)
{
    emit_absolute(g,0x4a79,0xf15000); emit_bits(g,command,9);
}

/* Data output into D3 bit 0, then D3 to RAM. */
static void emit_status(guest_image *g, uint32_t address)
{
    emit_absolute(g,0x3639,0xf14000); emit(g,0x0243); emit(g,1); emit_absolute(g,0x33c3,address);
}

static void emit_write(guest_image *g, uint32_t address, uint16_t word)
{
    unsigned i;
    emit_command(g,0x140u|address); emit_bits(g,word,16);
    emit_absolute(g,0x4a79,0xf15000);
    emit_status(g,0x4004); /* busy */
    for(i=0;i<1100;i++) emit(g,0x4e71);
    emit_status(g,0x4006); /* ready */
}

/* Sixteen clocks, each sampled into D0 and shifted into Dn (1 or 2). */
static void emit_read(guest_image *g, uint32_t address, unsigned n)
{
    unsigned i;
    emit_command(g,0x180u|address);
    for(i=0;i<16;i++) {
        emit_absolute(g,0x4a79,0xf14800);
        emit_absolute(g,0x3039,0xf14000);
        emit(g,0x0240); emit(g,1);                 /* ANDI.W #1,D0 */
        emit(g,n==1 ? 0xd241 : 0xd442);            /* ADD.W Dn,Dn */
        emit(g,n==1 ? 0x8240 : 0x8440);            /* OR.W D0,Dn */
    }
}

static void finish_image(guest_image *g)
{
    emit(g,0x4e72); emit(g,0x2700);                /* STOP */
    memcpy(g->bytes,"JGD1",4); put_be(g->bytes+4,2,1); put_be(g->bytes+6,2,32);
    put_be(g->bytes+8,4,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM);
    put_be(g->bytes+12,4,0x1000); put_be(g->bytes+16,4,0x1000); put_be(g->bytes+20,4,0x200000);
    put_be(g->bytes+24,4,(uint32_t)g->count); put_be(g->bytes+28,4,0);
}

static int run_guest(jw_machine *m, uint32_t address, const uint8_t expected[4])
{
    jw_input input={{0,0}}; jw_advance_result r; uint8_t stored[4]; size_t copied=0;
    REQUIRE(jw_machine_advance(m,JW_MAX_WORK_STEPS,&input,&r)==JW_OK && r.stop_reason==JW_STOP_WAITING);
    REQUIRE(jw_machine_read_ram(m,address,stored,4,&copied)==JW_OK && copied==4);
    REQUIRE(!memcmp(stored,expected,4));
    return 1;
}

/* A save written by one machine is what a guest reads on another. Reset keeps
 * both a guest-written and an imported save. */
static int save_round_trip(void)
{
    static const uint8_t busy_ready[4]={0,0,0,1};
    static const uint8_t erased[4]={0xff,0xff,0xff,0xff};
    static const uint8_t written_words[4]={0x12,0x34,0xa5,0xc3};
    static guest_image writer, reader;
    const jw_config c={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    uint8_t save[JW_CARTRIDGE_SAVE_BYTES]={0}, kept[JW_CARTRIDGE_SAVE_BYTES]={0};
    jw_profile p; jw_machine *m=NULL; size_t n=99,i;

    REQUIRE(jw_profile_query(c.profile_id,&p)==JW_OK && p.media_available==1);
    emit_command(&writer,0x130u);                  /* EWEN */
    emit_write(&writer,0,0x1234); emit_write(&writer,63,0xa5c3);
    finish_image(&writer);
    emit_read(&reader,0,1); emit_read(&reader,63,2);
    emit_absolute(&reader,0x33c1,0x4000); emit_absolute(&reader,0x33c2,0x4002);
    finish_image(&reader);

    REQUIRE(jw_machine_create(&c,&m)==JW_OK);
    REQUIRE(jw_machine_media_export(m,JW_MEDIA_CARTRIDGE_SAVE,save,sizeof(save),&n)==JW_NOT_READY && !n);
    REQUIRE(jw_machine_media_import(m,JW_MEDIA_CARTRIDGE_SAVE,save,sizeof(save))==JW_NOT_READY);
    /* Without an import a guest reads erased words. */
    REQUIRE(jw_machine_load(m,reader.bytes,32+reader.count)==JW_OK);
    REQUIRE(run_guest(m,0x4000,erased));
    REQUIRE(jw_machine_load(m,writer.bytes,32+writer.count)==JW_OK);
    REQUIRE(run_guest(m,0x4004,busy_ready));
    REQUIRE(jw_machine_media_export(m,JW_MEDIA_CARTRIDGE_SAVE,save,sizeof(save),&n)==JW_OK && n==sizeof(save));
    REQUIRE(jw_machine_reset(m)==JW_OK);
    REQUIRE(jw_machine_media_export(m,JW_MEDIA_CARTRIDGE_SAVE,kept,sizeof(kept),&n)==JW_OK &&
            !memcmp(kept,save,sizeof(save)));
    jw_machine_destroy(m); m=NULL;
    REQUIRE(save[0]==0x12 && save[1]==0x34 && save[126]==0xa5 && save[127]==0xc3);
    for(i=2;i<126;i++) REQUIRE(save[i]==0xff);

    REQUIRE(jw_machine_create(&c,&m)==JW_OK);
    REQUIRE(jw_machine_load(m,reader.bytes,32+reader.count)==JW_OK);
    REQUIRE(jw_machine_media_import(m,JW_MEDIA_CARTRIDGE_SAVE,save,sizeof(save))==JW_OK);
    REQUIRE(run_guest(m,0x4000,written_words));
    REQUIRE(jw_machine_reset(m)==JW_OK);
    REQUIRE(run_guest(m,0x4000,written_words));
    jw_machine_destroy(m);
    return 1;
}

/* DSP guests for profile 5. The 68000 loads a program into DSP RAM, starts it
 * and reads two longs the program leaves there: the sum of 1000 down to 1 and
 * the number of loop iterations. */
static void emit_move_long(guest_image *g, uint32_t value, uint32_t address)
{
    emit(g,0x23fc); emit(g,(uint16_t)(value>>16)); emit(g,(uint16_t)value);
    emit(g,(uint16_t)(address>>16)); emit(g,(uint16_t)address);
}

/* Through D1: profile 5 does not accept a memory-to-memory long move. */
static void emit_dsp_results(guest_image *g)
{
    emit_absolute(g,0x2239,0xf1b104); emit(g,0x21c1); emit(g,0x3000);
    emit_absolute(g,0x2239,0xf1b108); emit(g,0x21c1); emit(g,0x3004);
}

static void emit_dsp_start(guest_image *g)
{
    static const uint32_t program[12]={
        0x980ab100,0x00f1a541,0x8c028c03,0x980bb104,0x00f10022,0x1821d7a1,
        0x0823bd62,0x088bbd63,0x980ca114,0x00f18c0d,0xbd8de400,0xe400e400};
    uint32_t i;
    for(i=0;i<12;i++) emit_move_long(g,program[i],0xf1b000+4*i);
    emit_move_long(g,1000,0xf1b100);
    emit_move_long(g,0x00050005,0xf1a10c);         /* D_END: word order */
    emit_move_long(g,0,0xf1a100);                  /* D_FLAGS */
    emit_move_long(g,0xf1b000,0xf1a110);           /* D_PC */
    emit_move_long(g,1,0xf1a114);                  /* D_CTRL: start */
}

/* The 68000 polls D_CTRL until the DSP has stopped itself. */
static void build_dsp_polling(guest_image *g)
{
    emit_dsp_start(g);
    emit_absolute(g,0x2039,0xf1a114);              /* MOVE.L D_CTRL,D0 */
    emit(g,0x0c80); emit(g,0); emit(g,0x2000);     /* CMPI.L #$2000,D0 */
    emit(g,0x66f2);                                /* BNE.S back */
    emit_dsp_results(g);
    finish_image(g);
}

/* The 68000 stops and the timer wakes it until the DSP has stopped itself. */
static void build_dsp_stopped(guest_image *g)
{
    size_t vector=g->count+2;                      /* handler address, set below */
    emit_move_long(g,0,0x100);
    emit(g,0x33fc); emit(g,999); emit(g,0x00f0); emit(g,0x0050);  /* PIT0 */
    emit(g,0x33fc); emit(g,0); emit(g,0x00f0); emit(g,0x0052);    /* PIT1 */
    emit(g,0x33fc); emit(g,8); emit(g,0x00f0); emit(g,0x00e0);    /* INT1: timer */
    emit_dsp_start(g);
    emit(g,0x4e72); emit(g,0x2000);                /* STOP #$2000 */
    emit(g,0x60fa);                                /* BRA.S to the STOP */
    put_be(g->bytes+32+vector,4,0x1000+(uint32_t)g->count);
    emit(g,0x33fc); emit(g,0x0808); emit(g,0x00f0); emit(g,0x00e0); /* acknowledge */
    emit(g,0x33fc); emit(g,0); emit(g,0x00f0); emit(g,0x00e2);
    emit_absolute(g,0x2039,0xf1a114);
    emit(g,0x0c80); emit(g,0); emit(g,0x2000);
    emit(g,0x6620);                                /* BNE.S to the RTE */
    emit(g,0x33fc); emit(g,0); emit(g,0x00f0); emit(g,0x0050);    /* timer off */
    emit_dsp_results(g);
    emit(g,0x4e72); emit(g,0x2700);                /* STOP #$2700 */
    emit(g,0x4e73);                                /* RTE */
    finish_image(g);
}

/* A fresh profile 5 machine, no cartridge handoff, run until it waits. */
static int run_dsp_guest(const guest_image *g, uint32_t *sum, uint32_t *count, uint64_t *retired)
{
    const jw_config c={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_input input={{0,0}}; jw_advance_result r={0}; jw_state s;
    jw_machine *m=NULL; uint8_t stored[8]; size_t copied=0; unsigned calls; int okay=0;
    if(jw_machine_create(&c,&m)==JW_OK && jw_machine_load(m,g->bytes,32+g->count)==JW_OK) {
        for(calls=0;calls<16 && r.stop_reason!=JW_STOP_WAITING;calls++)
            if(jw_machine_advance(m,JW_MAX_WORK_STEPS,&input,&r)!=JW_OK) break;
        if(r.stop_reason==JW_STOP_WAITING && jw_machine_inspect(m,&s)==JW_OK && s.fault==JW_FAULT_NONE &&
           jw_machine_read_ram(m,0x3000,stored,8,&copied)==JW_OK && copied==8) {
            *sum=guest_be32(stored); *count=guest_be32(stored+4);
            *retired=s.retired_instructions; okay=1;
        }
    }
    jw_machine_destroy(m);
    return okay;
}

/* 0 when both guests read expected_sum, 1 when only the sum differs, 8 for any
 * other failure. */
static int dsp_round_trip(uint32_t expected_sum)
{
    static guest_image polling, stopped;
    uint32_t sum[2], count[2]; uint64_t retired[2]; int i;
    polling.count=stopped.count=0;
    build_dsp_polling(&polling);
    build_dsp_stopped(&stopped);
    if(!run_dsp_guest(&polling,&sum[0],&count[0],&retired[0]) ||
       !run_dsp_guest(&stopped,&sum[1],&count[1],&retired[1]) ||
       count[0]!=1000 || count[1]!=1000 || retired[1]>=100) {
        fprintf(stderr,"semantic: DSP guest did not complete\n"); return 8;
    }
    for(i=0;i<2;i++) if(sum[i]!=expected_sum) {
        fprintf(stderr,"JW_CONSUMER_SEMANTIC_MISMATCH: expected DSP sum=%lu but guest read %lu\n",
                (unsigned long)expected_sum,(unsigned long)sum[i]);
        return 1;
    }
    return 0;
}

/* GPU guests for profile 5. The 68000 loads the original nine-long program
 * through the 32-bit alias, starts the GPU and reads the long it leaves at main
 * RAM 0x2004. */
static void emit_gpu_start(guest_image *g)
{
    static const uint32_t program[9]={
        0x98012000,0x0000a422,0x98030007,0x00000062,0x98042004,
        0x0000bc82,0x98052114,0x00f08c06,0xbca6e400};
    uint32_t i;
    for(i=0;i<9;i++) emit_move_long(g,program[i],0xf0b000+4*i);
    emit_move_long(g,5,0x2000);                    /* input */
    emit_move_long(g,0x00040004,0xf0210c);         /* G_END: BIG_INSTR both halves */
    emit_move_long(g,0,0xf02100);                  /* G_FLAGS */
    emit_move_long(g,0xf03000,0xf02110);           /* G_PC */
    emit_move_long(g,1,0xf02114);                  /* G_CTRL: start */
}

/* The 68000 polls G_CTRL until the GPU has stopped itself. */
static void build_gpu_polling(guest_image *g)
{
    emit_gpu_start(g);
    emit_absolute(g,0x2039,0xf02114);              /* MOVE.L G_CTRL,D0 */
    emit(g,0x0c80); emit(g,0); emit(g,0x2000);     /* CMPI.L #$2000,D0 */
    emit(g,0x66f2);                                /* BNE.S back */
    emit(g,0x4e72); emit(g,0x2700);                /* STOP #$2700 */
    finish_image(g);
}

/* A fresh profile 5 machine, no cartridge handoff, run until it waits; return
 * the long the GPU left at main RAM 0x2004. */
static int run_gpu_guest(const guest_image *g, uint32_t *value)
{
    const jw_config c={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_input input={{0,0}}; jw_advance_result r={0}; jw_state s;
    jw_machine *m=NULL; uint8_t stored[4]; size_t copied=0; unsigned calls; int okay=0;
    if(jw_machine_create(&c,&m)==JW_OK && jw_machine_load(m,g->bytes,32+g->count)==JW_OK) {
        for(calls=0;calls<16 && r.stop_reason!=JW_STOP_WAITING;calls++)
            if(jw_machine_advance(m,JW_MAX_WORK_STEPS,&input,&r)!=JW_OK) break;
        if(r.stop_reason==JW_STOP_WAITING && jw_machine_inspect(m,&s)==JW_OK && s.fault==JW_FAULT_NONE &&
           jw_machine_read_ram(m,0x2004,stored,4,&copied)==JW_OK && copied==4) {
            *value=guest_be32(stored); okay=1;
        }
    }
    jw_machine_destroy(m);
    return okay;
}

/* 0 when the guest reads expected_value, 1 when it reads something else, 8 for
 * any other failure. */
static int gpu_round_trip(uint32_t expected_value)
{
    static guest_image polling;
    uint32_t value=0;
    polling.count=0;
    build_gpu_polling(&polling);
    if(!run_gpu_guest(&polling,&value)) {
        fprintf(stderr,"semantic: GPU guest did not complete\n"); return 8;
    }
    if(value!=expected_value) {
        fprintf(stderr,"JW_CONSUMER_SEMANTIC_MISMATCH: expected GPU result=0x%08lx but guest read 0x%08lx\n",
                (unsigned long)expected_value,(unsigned long)value);
        return 1;
    }
    return 0;
}

static int parse_u32(const char *text, uint32_t *value)
{
    uint32_t parsed=0;
    if(!*text) return 0;
    for(;*text;++text) {
        uint32_t digit;
        if(*text<'0' || *text>'9') return 0;
        digit=(uint32_t)(*text-'0');
        if(parsed>(UINT32_MAX-digit)/10u) return 0;
        parsed=parsed*10u+digit;
    }
    *value=parsed;
    return 1;
}

static size_t state_values(const jw_state *s, uint64_t *v)
{
    v[0]=s->content;
    v[1]=s->load_address;
    v[2]=s->payload_bytes;
    v[3]=s->entry_address;
    v[4]=s->initial_stack;
    v[5]=s->pc;
    v[6]=s->sp;
    v[7]=s->total_steps;
    v[8]=s->d[0];
    v[9]=s->d[1];
    v[10]=s->d[2];
    v[11]=s->d[3];
    v[12]=s->d[4];
    v[13]=s->d[5];
    v[14]=s->d[6];
    v[15]=s->d[7];
    v[16]=s->sr;
    v[17]=s->stopped;
    v[18]=s->pads[0];
    v[19]=s->pads[1];
    v[20]=s->retired_instructions;
    v[21]=s->interrupt_entries;
    v[22]=s->idle_ticks;
    v[23]=s->virtual_ticks;
    v[24]=s->tom.pit0;
    v[25]=s->tom.pit1;
    v[26]=s->tom.pending;
    v[27]=s->tom.enabled;
    v[28]=s->tom.priority_restored;
    v[29]=s->tom.object_pending;
    v[30]=s->tom.object_enabled;
    v[31]=s->tom.period;
    v[32]=s->tom.countdown;
    v[33]=s->video_olp;
    v[34]=s->video_mode;
    v[35]=s->video_phase;
    v[36]=s->video_fields;
    v[37]=s->audio_mode;
    v[38]=s->audio_divider;
    v[39]=s->audio_phase;
    v[40]=s->audio_pairs;
    v[41]=s->fault;
    v[42]=s->fault_pc;
    v[43]=s->fault_address;
    v[44]=s->fault_opcode;
    v[45]=s->fault_opcode_valid;
    return 46;
}

static int equivalent(const observation *a, const observation *b)
{
    uint64_t av[64],bv[64]; size_t n=state_values(&a->state,av),i;
    REQUIRE(state_values(&b->state,bv)==n);
    for(i=0;i<n;i++) REQUIRE(av[i]==bv[i]);
    REQUIRE(!memcmp(a->pixels,b->pixels,sizeof(a->pixels)) && !memcmp(a->samples,b->samples,sizeof(a->samples)) && a->period==b->period && a->fields==b->fields && a->pairs==b->pairs);
    return 1;
}

static int host_now(uint64_t *value)
{
#ifdef _WIN32
    (void)value; return 0;
#else
    struct timespec t;
    if(clock_gettime(CLOCK_MONOTONIC,&t) || t.tv_sec<0 || t.tv_nsec<0 || t.tv_nsec>=1000000000L || (uint64_t)t.tv_sec>(UINT64_MAX-(uint64_t)t.tv_nsec)/1000000000U) return 0;
    *value=(uint64_t)t.tv_sec*1000000000U+(uint64_t)t.tv_nsec; return 1;
#endif
}

static int benchmark(const uint8_t *bytes, size_t size)
{
    uint64_t samples[5][4]={{0}},resolution=0,t[5]; size_t i,j; int adequate=1;
    jw_config c={JW_API_VERSION,JW_PROFILE_DIAGNOSTIC_NTSC};
#ifndef _WIN32
    struct timespec res;
    if(!clock_getres(CLOCK_MONOTONIC,&res) && res.tv_sec>=0 && res.tv_sec<=1 && res.tv_nsec>=0 && res.tv_nsec<1000000000L)
        resolution=(uint64_t)res.tv_sec*1000000000U+(uint64_t)res.tv_nsec;
#endif
    if(!resolution || !host_now(&t[0])) {
        printf("{\"workload\":\"diagnostic-av-released-120\",\"clock\":\"posix-monotonic\",\"status\":\"unsupported\",\"resolution_ns\":0,\"samples\":[]}"); return 1;
    }
    for(i=0;i<5;i++) {
        jw_machine *m=NULL; observation o={0}; int okay=0;
        if(!host_now(&t[0]) || jw_machine_create(&c,&m)!=JW_OK) goto sample_done;
        if(!host_now(&t[1]) || jw_machine_load(m,bytes,size)!=JW_OK) goto sample_done;
        if(!host_now(&t[2]) || !capture(m,120,0,&o)) goto sample_done;
        if(!host_now(&t[3]) || !validate(m,0,&o) || !host_now(&t[4])) goto sample_done;
        for(j=0;j<4;j++) {
            if(t[j+1]<t[j]) goto sample_done;
            samples[i][j]=t[j+1]-t[j];
            if(samples[i][j]<resolution) adequate=0;
        }
        okay=1;
sample_done:
        jw_machine_destroy(m);
        if(!okay) { fprintf(stderr,"baseline: sample %zu failed semantic/clock validation\n",i); return 0; }
        fprintf(stderr,"baseline sample %zu create/load/advance-consume/validate ns: %llu %llu %llu %llu\n",i,
          (unsigned long long)samples[i][0],(unsigned long long)samples[i][1],(unsigned long long)samples[i][2],(unsigned long long)samples[i][3]);
    }
    printf("{\"workload\":\"diagnostic-av-released-120\",\"clock\":\"posix-monotonic\",\"status\":\"%s\",\"resolution_ns\":%llu,\"compiler\":\"%s\",\"configuration\":\"%s\",\"system\":\"%s\",\"architecture\":\"%s\",\"samples\":[",
      adequate ? "measured" : "inadequate_resolution",(unsigned long long)resolution,JW_CONSUMER_COMPILER,JW_CONSUMER_CONFIG,JW_CONSUMER_SYSTEM,JW_CONSUMER_ARCH);
    for(i=0;i<5;i++) printf("%s{\"index\":%zu,\"semantic_checked\":true,\"steps\":120,\"retired\":30,\"fields\":1,\"pairs\":1,\"create_ns\":%llu,\"load_ns\":%llu,\"advance_consume_ns\":%llu,\"validation_ns\":%llu}",i ? "," : "",i,
      (unsigned long long)samples[i][0],(unsigned long long)samples[i][1],(unsigned long long)samples[i][2],(unsigned long long)samples[i][3]);
    printf("]}"); return 1;
}

static void print_observation(const char *name, uint32_t pad, const observation *o)
{
    size_t i,n; uint64_t values[64];
    printf("{\"name\":\"%s\",\"pad\":%u,\"steps\":%llu,\"retired\":%llu,\"idle\":%llu,\"interrupts\":%llu,\"pc\":%u,\"sp\":%u,\"sr\":%u,\"fields\":%u,\"pairs\":%u,\"width\":16,\"height\":2,\"stride\":16,\"video_format\":1,\"audio_format\":1,\"channels\":2,\"rate_numerator\":48000,\"rate_denominator\":1,\"period\":%u,\"pixels\":[",
      name,pad,(unsigned long long)o->state.total_steps,(unsigned long long)o->state.retired_instructions,(unsigned long long)o->state.idle_ticks,(unsigned long long)o->state.interrupt_entries,o->state.pc,o->state.sp,o->state.sr,o->fields,o->pairs,o->period);
    for(i=0;i<32;i++) printf("%s%u",i ? "," : "",o->pixels[i]);
    printf("],\"samples\":[%d,%d],\"state\":[",(int)o->samples[0],(int)o->samples[1]);
    n=state_values(&o->state,values);
    for(i=0;i<n;i++) printf("%s%llu",i ? "," : "",(unsigned long long)values[i]);
    printf("]}");
}

int main(int argc, char **argv)
{
    uint8_t bytes[JW_MAX_CONTENT_BYTES+1u]; size_t size; jw_machine *m=NULL;
    jw_config c={JW_API_VERSION,JW_PROFILE_DIAGNOSTIC_NTSC}; jw_profile p; observation o[5]={0}; int okay=0; size_t i,j;
    static const char *names[5]={"released","fresh","reset","chunked","a_only"};
    static const uint32_t chunks[5]={1,29,61,2,27};
    if (argc > 1 && !strcmp(argv[1], "--development")) return development_consumer(argc, argv);
    if (argc > 1 && !strcmp(argv[1], "--dsp-expect")) {
        uint32_t sum;
        if (argc != 3 || !parse_u32(argv[2], &sum)) { fprintf(stderr,"usage: jaggywar-installed-client --dsp-expect N\n"); return 2; }
        return dsp_round_trip(sum);
    }
    if (argc > 1 && !strcmp(argv[1], "--gpu-expect")) {
        uint32_t value;
        if (argc != 3 || !parse_u32(argv[2], &value)) { fprintf(stderr,"usage: jaggywar-installed-client --gpu-expect N\n"); return 2; }
        return gpu_round_trip(value);
    }
    if(argc!=2 && (argc!=3 || strcmp(argv[2],"--benchmark"))) { fprintf(stderr,"usage: jaggywar-installed-client IMAGE [--benchmark]\n"); return 2; }
    if(!read_image(argv[1],bytes,&size)) return 3;
    if(jw_profile_query(1,&p)!=JW_OK || strcmp(p.name,"jaggywar-diagnostic-ntsc") || !p.execution_available || !p.input_available || !p.video_available || !p.audio_available || p.media_available || p.snapshots_available) return 4;
    if(!save_round_trip()) return 7;
    int dsp=dsp_round_trip(500500);
    if(dsp) return dsp;
    int gpu=gpu_round_trip(0x0C);
    if(gpu) return gpu;
    if(jw_machine_create(&c,&m)!=JW_OK) return 4;
    if(jw_machine_load(m,bytes,size)!=JW_OK) { fprintf(stderr,"semantic: content refused\n"); goto done; }
    for(i=0;i<5;i++) {
        uint32_t pad=i==4 ? JW_PAD_A : 0;
        if(i==1) {
            jw_machine_destroy(m); m=NULL;
            if(jw_machine_create(&c,&m)!=JW_OK || jw_machine_load(m,bytes,size)!=JW_OK) goto done;
        } else if(i>1 && jw_machine_reset(m)!=JW_OK) goto done;
        if(i==3) {
            for(j=0;j<5;j++) if(!capture(m,chunks[j],pad,&o[i])) goto done;
        } else if(!capture(m,120,pad,&o[i])) goto done;
        if(!validate(m,pad,&o[i])) goto done;
        if(i>0 && i<4 && !equivalent(&o[0],&o[i])) goto done;
    }
    if(o[0].pixels[2]==o[4].pixels[2] || o[0].pixels[25]==o[4].pixels[25] || o[0].samples[0]==o[4].samples[0] || o[0].samples[1]==o[4].samples[1]) goto done;
    printf("{\"schema\":1,\"status\":\"ok\",\"stop\":\"budget\",\"completed\":false,\"cases\":[");
    for(i=0;i<5;i++) { if(i) printf(","); print_observation(names[i],i==4 ? JW_PAD_A : 0,&o[i]); }
    printf("]");
    if(argc==3) { printf(",\"baseline\":"); if(!benchmark(bytes,size)) goto done; }
    printf("}\n");
    okay=!ferror(stdout) && !fflush(stdout);
done:
    jw_machine_destroy(m); return okay ? 0 : 6;
}
