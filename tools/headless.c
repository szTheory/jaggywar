#ifndef _WIN32
#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#endif
#include "jaggywar/jaggywar.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if !defined(_WIN32) && !defined(JW_HOST_ADMISSION_UNAVAILABLE)
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

static int parse_u32(const char *text, uint32_t *out)
{
    uint32_t value = 0;
    size_t n;
    if (!text || !text[0]) return 0;
    for (n = 0; text[n]; ++n) {
        uint32_t digit;
        if (n >= 10 || text[n] < '0' || text[n] > '9') return 0;
        digit = (uint32_t)(text[n] - '0');
        if (value > (UINT32_MAX - digit) / 10) return 0;
        value = value * 10 + digit;
    }
    *out = value;
    return 1;
}

/* Open nonblocking before checking descriptor type, avoiding a stat/open race
 * that could otherwise turn an untrusted path into a blocking FIFO/device. */
static int read_content(const char *path, uint8_t *bytes, size_t capacity, size_t *size)
{
#if defined(_WIN32) || defined(JW_HOST_ADMISSION_UNAVAILABLE)
    /* No bounded Windows descriptor-opening path is qualified yet. Refuse
     * before touching the path, rather than risk opening a blocking pipe. */
    (void)path; (void)bytes; (void)capacity; (void)size;
    return -1;
#else
    FILE *file;
    int fd;
    struct stat info;
    fd = open(path, O_RDONLY | O_NONBLOCK);
    if (fd < 0) return 0;
    if (fstat(fd, &info) || !S_ISREG(info.st_mode)) { close(fd); return 0; }
    file = fdopen(fd, "rb");
    if (!file) { close(fd); return 0; }
    *size = fread(bytes, 1, capacity, file);
    if (ferror(file)) { (void)fclose(file); return 0; }
    return fclose(file) == 0;
#endif
}

/* A token that starts with "--" is an option, not a path. */
static int option_like(const char *text)
{
    return text && text[0]=='-' && text[1]=='-';
}
static const char *stop_name(jw_stop_reason reason)
{
    switch(reason) {
    case JW_STOP_NO_WORK: return "no_work";
    case JW_STOP_WAITING: return "waiting";
    case JW_STOP_BUDGET: return "budget";
    case JW_STOP_OUTPUT: return "output";
    case JW_STOP_GUEST_FAULT: return "guest_fault";
    case JW_STOP_NOT_READY: return "not_ready";
    default: return "error";
    }
}
static int hex_digit(char c)
{
    if(c>='0' && c<='9') return c-'0';
    if(c>='a' && c<='f') return c-'a'+10;
    if(c>='A' && c<='F') return c-'A'+10;
    return -1;
}
static int observation(const char *text,uint32_t *address,uint32_t *count)
{
    char first[11];const char *colon=strchr(text,':');size_t n;
    if(!colon) return 0;
    n=(size_t)(colon-text);if(!n || n>10) return 0;
    memcpy(first,text,n);first[n]=0;
    return parse_u32(first,address) && parse_u32(colon+1,count) && *count<=256 &&
        *address<=JW_ARENA_BYTES && *count<=JW_ARENA_BYTES-*address;
}
static int raw_shape(const jw_advance_result *result,const jw_profile *profile)
{
    const jw_video *v=&result->video;const jw_audio *a=&result->audio;
    /* A profile that reports no video (profile 6) has zero maximum dimensions.
     * Bounds are only meaningful when the result carries a valid field; a valid
     * field on a no-video profile is still refused by the first check. */
    if(v->valid) {
        size_t pixels;
        if(!profile->max_video_width || profile->max_video_width>76800 || !profile->max_video_height ||
           profile->max_video_height>76800/profile->max_video_width)return 0;
        pixels=(size_t)profile->max_video_width*profile->max_video_height;
        if(!v->pixels || !v->width || !v->height || v->width>profile->max_video_width || v->height>profile->max_video_height ||
           v->stride_pixels<v->width || v->stride_pixels>profile->max_video_width ||
           (v->height-1)>(pixels-v->width)/v->stride_pixels ||
           v->format!=JW_PIXELS_XRGB8888)return 0;
    }
    if(a->valid && (!a->samples || !a->frame_periods || !a->frames || a->frames>JW_MAX_AUDIO_FRAMES ||
       a->channels!=2 || a->format!=JW_AUDIO_S16_INTERLEAVED))return 0;
    return !((!v->valid && (v->pixels || v->width || v->height)) || (!a->valid && (a->frames || a->samples || a->frame_periods)));
}
static void print_raw(const jw_advance_result *result)
{
    const jw_video *v=&result->video;const jw_audio *a=&result->audio;size_t i;uint32_t x,y;
    printf(",\"video_format\":%u,\"video_width\":%" PRIu32 ",\"video_height\":%" PRIu32
           ",\"video_stride\":%zu,\"video_field_index\":%" PRIu64 ",\"video_interlaced\":%s,\"pixels\":[",
           (unsigned)v->format,v->width,v->height,v->stride_pixels,v->field_index,v->interlaced ? "true" : "false");
    /* JSON packs active rows; native stride is independently reported. */
    for(y=0;y<v->height;++y)for(x=0;x<v->width;++x)printf("%s%" PRIu32,(x || y) ? "," : "",v->pixels[y*v->stride_pixels+x]);
    printf("],\"audio_format\":%u,\"audio_frames\":%zu,\"audio_channels\":%" PRIu32
           ",\"audio_sample_rate\":%" PRIu32 ",\"audio_rate_numerator\":%" PRIu32 ",\"audio_rate_denominator\":%" PRIu32
           ",\"audio_ticks_per_frame\":%" PRIu32 ",\"audio_cadence_varies\":%s,\"samples\":[",
           (unsigned)a->format,a->frames,a->channels,a->sample_rate,a->rate_numerator,a->rate_denominator,a->ticks_per_frame,a->cadence_varies ? "true" : "false");
    for(i=0;i<2*a->frames;++i)printf("%s%d",i ? "," : "",(int)a->samples[i]);
    printf("],\"audio_frame_periods\":[");
    for(i=0;i<a->frames;++i)printf("%s%" PRIu32,i ? "," : "",a->frame_periods[i]);
    printf("]");
}
/* WAV is little-endian; the machine's byte order is not. */
static void put_le16(uint8_t *p,uint32_t value)
{ p[0]=(uint8_t)value;p[1]=(uint8_t)(value>>8); }
static void put_le32(uint8_t *p,uint32_t value)
{ p[0]=(uint8_t)value;p[1]=(uint8_t)(value>>8);p[2]=(uint8_t)(value>>16);p[3]=(uint8_t)(value>>24); }
/* The canonical 44-byte RIFF/WAVE header, PCM 16-bit stereo, then interleaved
 * signed little-endian pairs. Returns 0 on any file error. */
static int write_wav(const char *path,const int16_t *samples,size_t frames,uint32_t rate)
{
    uint8_t header[44];FILE *file;size_t i;const uint32_t data_bytes=(uint32_t)(4u*frames);
    if(frames>JW_MAX_AUDIO_FRAMES) return 0;
    memcpy(header,"RIFF",4);put_le32(header+4,36u+data_bytes);
    memcpy(header+8,"WAVE",4);memcpy(header+12,"fmt ",4);
    put_le32(header+16,16u);put_le16(header+20,1u);put_le16(header+22,2u);
    put_le32(header+24,rate);put_le32(header+28,rate*4u);
    put_le16(header+32,4u);put_le16(header+34,16u);
    memcpy(header+36,"data",4);put_le32(header+40,data_bytes);
    file=fopen(path,"wb");
    if(!file) return 0;
    if(fwrite(header,1,sizeof(header),file)!=sizeof(header)) { (void)fclose(file);return 0; }
    for(i=0;i<frames;++i) {
        uint8_t pair[4];
        put_le16(pair+0,(uint16_t)samples[2*i]);
        put_le16(pair+2,(uint16_t)samples[2*i+1]);
        if(fwrite(pair,1,sizeof(pair),file)!=sizeof(pair)) { (void)fclose(file);return 0; }
    }
    { int failed=ferror(file)!=0;if(fclose(file)!=0) failed=1;return !failed; }
}
static int run_guest(int argc,char **argv)
{
    uint32_t id,steps,address=0,count=0;uint8_t expected[256],observed[256];
    int capture=!strcmp(argv[1],"capture");
    jw_input input; jw_config config; jw_machine *machine=NULL;jw_profile profile;
    jw_advance_result result; jw_state state; jw_status status;
    uint8_t *bytes;size_t size=0,copied=0,i;int read_result,match=1,has_expectation;
    int wav=0,wav_written=0;const char *wav_path=NULL,*expect_hex=NULL;
    int16_t *wav_samples=NULL;uint32_t *wav_periods=NULL;size_t wav_frames=0;
    uint32_t wav_sample_rate=0,wav_rate_numerator=0,wav_rate_denominator=0,wav_channels=0,wav_ticks=0;
    uint32_t wav_actual=0,wav_retired=0,wav_interrupts=0,wav_idle=0,wav_virtual=0;
    jw_audio_format wav_format=JW_AUDIO_NONE;
    if((argc!=12 && argc!=14 && argc!=16 && argc!=18) || strcmp(argv[2],"--profile") ||
       strcmp(argv[4],"--content") || strcmp(argv[6],"--steps") || strcmp(argv[8],"--pad0") || strcmp(argv[10],"--pad1") ||
       !parse_u32(argv[3],&id) || !parse_u32(argv[7],&steps) || !parse_u32(argv[9],&input.pads[0]) || !parse_u32(argv[11],&input.pads[1])) {
        puts("{\"status\":\"usage_error\"}");return 2;
    }
    /* The ordered tail: [--wav PATH] then [--observe A:C [--expect HEX]]. */
    if(argc==14) {
        if(!strcmp(argv[12],"--wav")) {
            if(!capture || option_like(argv[13])) { puts("{\"status\":\"usage_error\"}");return 2; }
            wav=1;wav_path=argv[13];
        } else if(!strcmp(argv[12],"--observe")) {
            if(!observation(argv[13],&address,&count)) { puts("{\"status\":\"usage_error\"}");return 2; }
        } else { puts("{\"status\":\"usage_error\"}");return 2; }
    } else if(argc==16) {
        if(!strcmp(argv[12],"--wav")) {
            if(!capture || option_like(argv[13]) || strcmp(argv[14],"--observe") ||
               !observation(argv[15],&address,&count)) {
                puts("{\"status\":\"usage_error\"}");return 2;
            }
            wav=1;wav_path=argv[13];
        } else if(!strcmp(argv[12],"--observe")) {
            if(!observation(argv[13],&address,&count) || !count || strcmp(argv[14],"--expect") ||
               strlen(argv[15])!=2*(size_t)count) { puts("{\"status\":\"usage_error\"}");return 2; }
        } else { puts("{\"status\":\"usage_error\"}");return 2; }
    } else if(argc==18) {
        if(strcmp(argv[12],"--wav") || !capture || option_like(argv[13]) ||
           strcmp(argv[14],"--observe") || !observation(argv[15],&address,&count) || !count ||
           strcmp(argv[16],"--expect") || strlen(argv[17])!=2*(size_t)count) {
            puts("{\"status\":\"usage_error\"}");return 2;
        }
        wav=1;wav_path=argv[13];
    }
    has_expectation=(argc==16 && !strcmp(argv[14],"--expect")) || (argc==18 && !strcmp(argv[16],"--expect"));
    if(has_expectation) expect_hex=argc==18 ? argv[17] : argv[15];
    if(has_expectation) for(i=0;i<count;++i) {
        int high=hex_digit(expect_hex[2*i]),low=hex_digit(expect_hex[2*i+1]);
        if(high<0 || low<0) { puts("{\"status\":\"usage_error\"}");return 2; }
        expected[i]=(uint8_t)(high*16+low);
    }
    if(id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM && steps>JW_MAX_WORK_STEPS) {
        puts("{\"status\":\"limit_exceeded\",\"admitted\":false,\"executed\":false}");return 4;
    }
    config.api_version=JW_API_VERSION;config.profile_id=id;
    status=jw_machine_create(&config,&machine);
    if(status!=JW_OK) { printf("{\"status\":\"%s\",\"admitted\":false,\"executed\":false}\n",jw_status_string(status));return status==JW_OUT_OF_MEMORY ? 6 : 4; }
    /* Size the read buffer from the queried per-profile bound so a 2 MiB
     * profile-6 image is admitted whole instead of truncated at 65,569 bytes. */
    status=jw_profile_query(id,&profile);
    if(status!=JW_OK) { jw_machine_destroy(machine);puts("{\"status\":\"internal_error\"}");return 6; }
    bytes=malloc((size_t)profile.max_content_bytes+1);
    if(!bytes) { jw_machine_destroy(machine);puts("{\"status\":\"out_of_memory\"}");return 6; }
    read_result=read_content(argv[5],bytes,(size_t)profile.max_content_bytes+1,&size);
    if(read_result<=0) {
        free(bytes);jw_machine_destroy(machine);
        printf("{\"status\":\"%s\",\"admitted\":false,\"executed\":false}\n",read_result<0 ? "host_unavailable" : "io_error");return 3;
    }
    status=jw_machine_load(machine,bytes,size);free(bytes);
    if(status!=JW_OK) { jw_machine_destroy(machine);printf("{\"status\":\"%s\",\"admitted\":false,\"executed\":false}\n",jw_status_string(status));return 4; }
    if(wav) {
        wav_samples=malloc((size_t)JW_MAX_AUDIO_FRAMES*2u*sizeof(*wav_samples));
        wav_periods=malloc((size_t)JW_MAX_AUDIO_FRAMES*sizeof(*wav_periods));
        if(!wav_samples || !wav_periods) {
            free(wav_samples);free(wav_periods);jw_machine_destroy(machine);
            puts("{\"status\":\"out_of_memory\"}");return 6;
        }
        memset(&result,0,sizeof(result));
        result.status=JW_OK;result.stop_reason=JW_STOP_NO_WORK;
        /* One advance call yields at the first audio pair on a development
         * profile, so accumulate across calls until the step target. */
        for(;;) {
            uint32_t left;
            if(jw_machine_inspect(machine,&state)!=JW_OK) {
                free(wav_samples);free(wav_periods);jw_machine_destroy(machine);
                puts("{\"status\":\"internal_error\"}");return 6;
            }
            if(state.total_steps>=steps) break;
            left=(uint32_t)(steps-state.total_steps);
            status=jw_machine_advance(machine,left,&input,&result);
            /* Sum every call, including a faulting call's earlier work. */
            wav_actual+=result.actual_steps;
            wav_retired+=result.retired_instructions;
            wav_interrupts+=result.interrupt_entries;
            wav_idle+=result.idle_ticks;
            wav_virtual+=result.virtual_ticks;
            if(result.audio.frames>JW_MAX_AUDIO_FRAMES-wav_frames) {
                free(wav_samples);free(wav_periods);jw_machine_destroy(machine);
                /* The cap can only trip after a call returned pairs, so at
                 * least one instruction retired. */
                puts("{\"status\":\"limit_exceeded\",\"admitted\":true,\"executed\":true,\"wav_written\":false}");
                return 4;
            }
            for(i=0;i<result.audio.frames;++i) {
                memcpy(wav_samples+2*(wav_frames+i),result.audio.samples+2*i,2*sizeof(*wav_samples));
                wav_periods[wav_frames+i]=result.audio.frame_periods[i];
            }
            wav_frames+=result.audio.frames;
            if(result.audio.frames) {
                wav_sample_rate=result.audio.sample_rate;
                wav_rate_numerator=result.audio.rate_numerator;
                wav_rate_denominator=result.audio.rate_denominator;
                wav_channels=result.audio.channels;
                wav_ticks=result.audio.ticks_per_frame;
                wav_format=result.audio.format;
            }
            /* A faulting call may still carry complete pairs from earlier in
             * the call; they were copied above. */
            if(status!=JW_OK) break;
            if(result.stop_reason==JW_STOP_WAITING) break;
        }
    } else {
        status=jw_machine_advance(machine,steps,&input,&result);
    }
    if(jw_machine_inspect(machine,&state)!=JW_OK || jw_machine_read_ram(machine,address,observed,count,&copied)!=JW_OK || copied!=count) {
        free(wav_samples);free(wav_periods);jw_machine_destroy(machine);puts("{\"status\":\"internal_error\"}");return 6;
    }
    if(wav) {
        /* The JSON and the file report the accumulated stream, not the last
         * call's slice. An empty stream publishes no pointers: raw_shape treats
         * an invalid descriptor with samples or periods as an invariant break. */
        result.audio.samples=wav_frames ? wav_samples : NULL;
        result.audio.frames=wav_frames;
        result.audio.frame_periods=wav_frames ? wav_periods : NULL;
        result.audio.valid=wav_frames ? 1u : 0u;
        result.audio.sample_rate=wav_sample_rate;
        result.audio.rate_numerator=wav_rate_numerator;
        result.audio.rate_denominator=wav_rate_denominator;
        result.audio.channels=wav_channels;
        result.audio.ticks_per_frame=wav_ticks;
        result.audio.format=wav_format;
        result.actual_steps=wav_actual;
        result.retired_instructions=wav_retired;
        result.interrupt_entries=wav_interrupts;
        result.idle_ticks=wav_idle;
        result.virtual_ticks=wav_virtual;
    }
    if(capture && (jw_profile_query(id,&profile)!=JW_OK || !raw_shape(&result,&profile))) {
        free(wav_samples);free(wav_periods);jw_machine_destroy(machine);puts("{\"status\":\"internal_error\"}");return 6;
    }
    if(wav && status==JW_OK && wav_frames) {
        /* The WAV needs an integer rate. Floor is stated, not hidden: the
         * header carries the whole-number rate or the truncated fraction.
         * A capture with no frames writes no file; audio_valid stays false. */
        const uint32_t rate=result.audio.sample_rate ? result.audio.sample_rate :
            (result.audio.rate_denominator ? result.audio.rate_numerator/result.audio.rate_denominator : 0);
        if(!write_wav(wav_path,wav_samples,wav_frames,rate)) {
            free(wav_samples);free(wav_periods);jw_machine_destroy(machine);
            puts("{\"status\":\"io_error\"}");return 3;
        }
        wav_written=1;
    }
    if(has_expectation) match=memcmp(observed,expected,count)==0;
    printf("{\"status\":\"%s\",\"admitted\":true,\"executed\":%s,\"stop_reason\":\"%s\","
           "\"actual_steps\":%" PRIu32 ",\"retired_instructions\":%" PRIu32 ",\"interrupt_entries\":%" PRIu32
           ",\"idle_ticks\":%" PRIu32 ",\"virtual_ticks\":%" PRIu32 ",\"total_steps\":%" PRIu64
           ",\"pc\":%" PRIu32 ",\"sp\":%" PRIu32 ",\"sr\":%" PRIu32 ",\"pad0\":%" PRIu32 ",\"pad1\":%" PRIu32
           ",\"pit0\":%" PRIu32 ",\"pit1\":%" PRIu32 ",\"timer_period\":%" PRIu64 ",\"timer_countdown\":%" PRIu64
           ",\"timer_pending\":%" PRIu32 ",\"timer_enabled\":%" PRIu32 ",\"priority_restored\":%" PRIu32
           ",\"fault\":%u,\"fault_processor\":%" PRIu32 ",\"fault_pc\":%" PRIu32 ",\"fault_address\":%" PRIu32 ",\"fault_opcode\":%" PRIu32
           ",\"fault_opcode_valid\":%" PRIu32 ",\"video_valid\":%s,\"audio_valid\":%s,\"observed\":\"",
           jw_status_string(status),result.retired_instructions ? "true" : "false",stop_name(result.stop_reason),
           result.actual_steps,result.retired_instructions,result.interrupt_entries,result.idle_ticks,result.virtual_ticks,state.total_steps,
           state.pc,state.sp,state.sr,state.pads[0],state.pads[1],state.tom.pit0,state.tom.pit1,state.tom.period,state.tom.countdown,
           state.tom.pending,state.tom.enabled,state.tom.priority_restored,(unsigned)state.fault,state.fault_processor,state.fault_pc,state.fault_address,state.fault_opcode,state.fault_opcode_valid,result.video.valid ? "true" : "false",result.audio.valid ? "true" : "false");
    for(i=0;i<count;++i) printf("%02x",(unsigned)observed[i]);
    printf("\",\"expectation_checked\":%s,\"expectation_match\":%s,\"completed\":%s,\"bounded_capture\":%s,\"video_fields\":%" PRIu64 ",\"audio_pairs\":%" PRIu64,
           has_expectation ? "true" : "false",has_expectation && match ? "true" : "false",
           status==JW_OK && result.stop_reason==JW_STOP_WAITING ? "true" : "false",capture && status==JW_OK ? "true" : "false",state.video_fields,state.audio_pairs);
    if(capture)print_raw(&result);
    if(wav_written)printf(",\"wav_written\":true");
    puts("}");
    free(wav_samples);free(wav_periods);
    jw_machine_destroy(machine);
    if(fflush(stdout) || ferror(stdout))return 6;
    if(status==JW_GUEST_FAULT) return 7;
    if(status!=JW_OK) return status==JW_EXECUTION_UNAVAILABLE ? 5 : 4;
    if(result.stop_reason==JW_STOP_BUDGET && !capture) return 8;
    if(!match) return 6;
    return result.stop_reason==JW_STOP_WAITING || result.stop_reason==JW_STOP_NO_WORK || result.stop_reason==JW_STOP_OUTPUT || (capture && result.stop_reason==JW_STOP_BUDGET) ? 0 : 6;
}

int main(int argc, char **argv)
{
    uint32_t id;
    jw_profile profile;
    if (argc > 1 && (!strcmp(argv[1], "run") || !strcmp(argv[1], "capture"))) return run_guest(argc, argv);
    jw_status status;
    uint32_t steps = 0;
    int probe = argc > 1 && !strcmp(argv[1], "probe");
    if (argc == 2 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "help"))) {
        puts("Jaggywar experimental machine profiles\n"
             "  profile 1: jaggywar-diagnostic-ntsc (maximum video: 16x2)\n"
             "  profile 2: jaggywar-development-direct-load (maximum video: 160x120)\n"
             "  profile 3: jaggywar-development-direct-load-320x240 (maximum video: 320x240)\n"
             "  profile 4: jaggywar-development-direct-load-exceptions (maximum video: 160x120)\n"
             "  profile 5: jaggywar-development-direct-load-tom (maximum video: 160x120)\n"
             "  profile 6: jaggywar-raw-cartridge-policy-boot (no object-list video; admits a raw big-endian cartridge image, no envelope)\n"
             "usage: jaggywar-headless profile --profile {1|2|3|4|5|6}\n"
             "       jaggywar-headless admit --profile {1|2|3|4|5|6} --content PATH\n"
             "       jaggywar-headless probe --profile 1 --content PATH --steps N\n"
             "       jaggywar-headless run --profile {1|2|3|4|5|6} --content PATH --steps N --pad0 MASK --pad1 MASK [--observe ADDRESS:COUNT [--expect HEXBYTES]]\n"
             "       jaggywar-headless capture --profile {1|2|3|4|5|6} --content PATH --steps N --pad0 MASK --pad1 MASK [--wav PATH] [--observe ADDRESS:COUNT [--expect HEXBYTES]]");
        return 0;
    }
    if (((argc == 6 && !strcmp(argv[1], "admit")) ||
         (argc == 8 && probe && !strcmp(argv[6], "--steps") && parse_u32(argv[7], &steps))) && !strcmp(argv[2], "--profile") &&
        !strcmp(argv[4], "--content") && parse_u32(argv[3], &id)) {
        jw_config config = {JW_API_VERSION, id};
        jw_machine *machine = NULL;
        jw_state state;
        uint8_t *bytes;
        int read_result;
        size_t size = 0;
        status = jw_machine_create(&config, &machine);
        if (status != JW_OK) {
            printf("{\"status\":\"%s\",\"admitted\":false,\"executed\":false}\n", jw_status_string(status));
            return status == JW_OUT_OF_MEMORY ? 6 : 4;
        }
        /* Create precedes the file open, so an unsupported profile still
         * returns without touching the path; size the buffer from the queried
         * per-profile bound so profile 6's 2 MiB image is admitted whole. */
        status = jw_profile_query(id, &profile);
        if (status != JW_OK) { jw_machine_destroy(machine); puts("{\"status\":\"internal_error\"}"); return 6; }
        bytes = malloc((size_t)profile.max_content_bytes + 1);
        if (!bytes) { jw_machine_destroy(machine); puts("{\"status\":\"out_of_memory\"}"); return 6; }
        read_result = read_content(argv[5], bytes, (size_t)profile.max_content_bytes + 1, &size);
        if (read_result <= 0) {
            free(bytes); jw_machine_destroy(machine);
            printf("{\"status\":\"%s\",\"admitted\":false,\"executed\":false}\n", read_result < 0 ? "host_unavailable" : "io_error"); return 3;
        }
        status = jw_machine_load(machine, bytes, size);
        free(bytes);
        if (status != JW_OK) {
            jw_machine_destroy(machine);
            printf("{\"status\":\"%s\",\"admitted\":false,\"executed\":false}\n", jw_status_string(status)); return 4;
        }
        status = jw_machine_inspect(machine, &state);
        if (status == JW_OK && probe) {
            jw_input input = {{0, 0}};
            jw_advance_result result;
            status = jw_machine_advance(machine, steps, &input, &result);
            jw_machine_destroy(machine);
            printf("{\"status\":\"%s\",\"admitted\":true,\"actual_steps\":%" PRIu32
                   ",\"stop_reason\":%u,\"executed\":%s}\n", jw_status_string(status), result.actual_steps,
                   (unsigned)result.stop_reason, result.retired_instructions ? "true" : "false");
            return status == JW_OK ? 0 : status == JW_GUEST_FAULT ? 7 : status == JW_EXECUTION_UNAVAILABLE ? 5 : 4;
        }
        jw_machine_destroy(machine);
        if (status != JW_OK) { puts("{\"status\":\"internal_error\"}"); return 6; }
        printf("{\"status\":\"ok\",\"admitted\":true,\"profile_id\":%" PRIu32
               ",\"load\":%" PRIu32 ",\"pc\":%" PRIu32 ",\"sp\":%" PRIu32 ",\"executed\":false}\n",
               id, state.load_address, state.pc, state.sp);
        return 0;
    }
    if (argc != 4 || strcmp(argv[1], "profile") || strcmp(argv[2], "--profile") || !parse_u32(argv[3], &id)) {
        puts("{\"status\":\"usage_error\"}");
        return 2;
    }
    status = jw_profile_query(id, &profile);
    if (status != JW_OK) {
        printf("{\"status\":\"%s\"}\n", jw_status_string(status));
        return 4;
    }
    printf("{\"profile_id\":%" PRIu32 ",\"name\":\"%s\",\"arena_bytes\":%" PRIu32
           ",\"max_content_bytes\":%" PRIu32 ",\"max_work_steps\":%" PRIu32
           ",\"max_video_width\":%" PRIu32 ",\"max_video_height\":%" PRIu32
           ",\"admission\":%s,\"execution\":%s,\"video\":%s,\"audio\":%s}\n",
           profile.profile_id, profile.name, profile.arena_bytes, profile.max_content_bytes, profile.max_work_steps,
           profile.max_video_width, profile.max_video_height,
           profile.admission_available ? "true" : "false", profile.execution_available ? "true" : "false", profile.video_available ? "true" : "false", profile.audio_available ? "true" : "false");
    return 0;
}
