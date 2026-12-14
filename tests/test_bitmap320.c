/* Public-API check of the authored 320x240 guest. Expected values come from the
 * guest source listing and RGB16 component arithmetic, not from the renderer. */
#include "jaggywar/jaggywar.h"
#include <stdio.h>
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

static int check(const char *path,int wrong)
{
    FILE *f=fopen(path,"rb");static uint8_t image[JW_MAX_CONTENT_BYTES+1];size_t size;
    jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_320X240};
    jw_machine *m=NULL;jw_advance_result r;jw_input input={{0,0}};jw_state s;
    CHECK(f);size=fread(image,1,sizeof(image),f);CHECK(!ferror(f) && !fclose(f) && size==644);
    CHECK(jw_machine_create(&config,&m)==JW_OK && jw_machine_load(m,image,size)==JW_OK);
    CHECK(jw_machine_advance(m,JW_MAX_WORK_STEPS,&input,&r)==JW_OK && r.stop_reason==JW_STOP_OUTPUT);
    CHECK(r.actual_steps==FIELD_STEP);
    if(field(&r.video,wrong)){jw_machine_destroy(m);return 1;}
    CHECK(jw_machine_advance(m,JW_MAX_WORK_STEPS,&input,&r)==JW_OK && r.stop_reason==JW_STOP_WAITING && !r.video.valid);
    CHECK(jw_machine_inspect(m,&s)==JW_OK && !s.fault && !s.video_mode && s.video_fields==1);
    jw_machine_destroy(m);return 0;
}

int main(int argc,char **argv)
{
    CHECK(argc==3 && (!strcmp(argv[2],"--check") || !strcmp(argv[2],"--expect-wrong")));
    return check(argv[1],!strcmp(argv[2],"--expect-wrong"));
}
