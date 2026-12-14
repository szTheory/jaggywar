/* Public-API check of the authored 320x240 guest. Expected values come from the
 * guest source listing and RGB16 component arithmetic, not from the renderer. */
#include "jaggywar/jaggywar.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do {if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);return 1;}}while(0)

/* 4 setup + 240 rows of 962 + 4 corner writes + OLP + enable = 230890
 * instructions. The field follows 63 ticks after the video enable. */
enum {FIELD_STEP=230890+63,WIDTH=320,HEIGHT=240};

/* The guest stores 7*index modulo 65536, then overwrites the four corners.
 * RGB16 holds red in bits 15-11, blue in 10-6 and green in 5-0. */
static uint32_t expected_pixel(uint32_t x,uint32_t y)
{
    uint32_t v=(7u*(y*320u+x))&0xffffu;
    if(x==0 && y==0)v=0xf800;
    if(x==319 && y==0)v=0x003f;
    if(x==0 && y==239)v=0x07c0;
    if(x==319 && y==239)v=0x8220;
    return ((v>>11)&31)*8u*65536u+(v&63)*4u*256u+((v>>6)&31)*8u;
}

static int field(const jw_video *v,int wrong)
{
    uint32_t x,y;
    CHECK(v->valid && v->pixels && v->width==WIDTH && v->height==HEIGHT && v->stride_pixels==WIDTH);
    CHECK(v->format==JW_PIXELS_XRGB8888 && !v->interlaced && v->field_index==0);
    for(y=0;y<HEIGHT;++y)for(x=0;x<WIDTH;++x){
        uint32_t expected=expected_pixel(x,y),actual=v->pixels[y*v->stride_pixels+x];
        if(wrong && x==17 && y==101)expected^=1;
        if(actual!=expected){
            fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: pixel (%u,%u) is %06x, expected %06x\n",
                (unsigned)x,(unsigned)y,(unsigned)actual,(unsigned)expected);
            return 1;
        }
    }
    return 0;
}

/* Advances in requests of at most chunk steps to the output stop, then checks
 * the accumulated step, the whole field and the consumed descriptor header. */
static int run_to_field(jw_machine *m,uint32_t chunk,int wrong)
{
    /* HEIGHT 0 and DATA advanced by 153600 bytes to 0x45800. */
    static const uint8_t consumed[8]={0x04,0x58,0x00,0x02,0x22,0x00,0x00,0x00};
    jw_advance_result r;jw_input input={{0,0}};uint32_t steps=0;uint8_t header[8];size_t copied=0;
    do{
        uint32_t left=JW_MAX_WORK_STEPS-steps;
        CHECK(left && jw_machine_advance(m,left<chunk ? left : chunk,&input,&r)==JW_OK && r.actual_steps);
        steps+=r.actual_steps;
        CHECK(r.stop_reason==JW_STOP_OUTPUT || (r.stop_reason==JW_STOP_BUDGET && !r.video.valid));
    }while(r.stop_reason!=JW_STOP_OUTPUT);
    CHECK(steps==FIELD_STEP);
    if(field(&r.video,wrong))return 1;
    CHECK(jw_machine_read_ram(m,0x1100,header,sizeof(header),&copied)==JW_OK && copied==sizeof(header));
    CHECK(!memcmp(header,consumed,sizeof(header)));
    return 0;
}

static int refused(uint32_t profile,const uint8_t *image,size_t size)
{
    jw_config config={JW_API_VERSION,profile};jw_machine *m=NULL;
    CHECK(jw_machine_create(&config,&m)==JW_OK);
    CHECK(jw_machine_load(m,image,size)==JW_UNSUPPORTED_PROFILE);
    jw_machine_destroy(m);return 0;
}

static int check(const char *path,int wrong)
{
    static const uint32_t chunks[]={1,17,257};
    FILE *f=fopen(path,"rb");static uint8_t image[JW_MAX_CONTENT_BYTES+1];size_t size;unsigned i;
    jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_320X240};
    jw_machine *m=NULL;jw_advance_result r;jw_input input={{0,0}};jw_state s;
    CHECK(f);size=fread(image,1,sizeof(image),f);CHECK(!ferror(f) && !fclose(f) && size==644);
    CHECK(jw_machine_create(&config,&m)==JW_OK && jw_machine_load(m,image,size)==JW_OK);
    if(run_to_field(m,JW_MAX_WORK_STEPS,wrong)){jw_machine_destroy(m);return 1;}
    CHECK(jw_machine_advance(m,JW_MAX_WORK_STEPS,&input,&r)==JW_OK && r.stop_reason==JW_STOP_WAITING && !r.video.valid);
    CHECK(jw_machine_inspect(m,&s)==JW_OK && !s.fault && !s.video_mode && s.video_fields==1);
    CHECK(jw_machine_reset(m)==JW_OK && !run_to_field(m,JW_MAX_WORK_STEPS,0));
    jw_machine_destroy(m);
    for(i=0;i<sizeof(chunks)/sizeof(chunks[0]);++i){
        m=NULL;
        CHECK(jw_machine_create(&config,&m)==JW_OK && jw_machine_load(m,image,size)==JW_OK);
        CHECK(!run_to_field(m,chunks[i],0));
        jw_machine_destroy(m);
    }
    CHECK(!refused(JW_PROFILE_DIAGNOSTIC_NTSC,image,size));
    CHECK(!refused(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD,image,size));
    return 0;
}

/* Compares every pixel of a jaggywar-headless capture report with the oracle. */
static int headless_pixels(const char *path)
{
    static const char key[]="\"pixels\":[";
    static char text[1048576+1];
    FILE *f=fopen(path,"rb");size_t size;char *cursor,*end;uint32_t x,y;
    CHECK(f);size=fread(text,1,sizeof(text),f);CHECK(!ferror(f) && !fclose(f) && size<sizeof(text));
    text[size]=0;
    cursor=strstr(text,key);
    if(!cursor){fputs("JW_GUEST_SEMANTIC_MISMATCH: headless pixel array missing\n",stderr);return 1;}
    cursor+=sizeof(key)-1;
    for(y=0;y<HEIGHT;++y)for(x=0;x<WIDTH;++x){
        unsigned long value=strtoul(cursor,&end,10);
        char after=(x==WIDTH-1 && y==HEIGHT-1) ? ']' : ',';
        if(end==cursor || value!=expected_pixel(x,y) || *end!=after){
            fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: headless pixel differs at (%u,%u)\n",(unsigned)x,(unsigned)y);
            return 1;
        }
        cursor=end+1;
    }
    return 0;
}

int main(int argc,char **argv)
{
    if(argc==4 && !strcmp(argv[2],"--headless"))return headless_pixels(argv[3]);
    CHECK(argc==3 && (!strcmp(argv[2],"--check") || !strcmp(argv[2],"--expect-wrong")));
    return check(argv[1],!strcmp(argv[2],"--expect-wrong"));
}
