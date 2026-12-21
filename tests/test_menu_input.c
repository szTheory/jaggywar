#include "jaggywar/jaggywar.h"
#include "guest_capture.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);return 1;}}while(0)
/* Minimal semantic checker for the level-based menu_input fixture. It proves
 * the guest writes $807E, reads JOYSTICK/JOYBUTS through the bus before storing
 * them, programs both PIT words before the timer start, and changes the checked
 * state long at $1204 from neutral (0) to A-held (1) after one PIT update. The
 * full frame, Left/Right, repeat-hold, one-frame-per-run and linked extents are
 * Plan 02. */
enum {W=160,H=120,STATE_ADDR=0x1204,PAYLOAD=39712};
static unsigned be32(const uint8_t *p)
{return (unsigned)p[0]<<24|(unsigned)p[1]<<16|(unsigned)p[2]<<8|p[3];}
/* Static source-order proof. The payload starts at linked 0x1000, so the code
 * extent 0x1300..0x5000 is scanned at header offset 32+offset. */
static int sequence(const uint8_t *image)
{
    long write_off=-1,joy_read=-1,buttons_read=-1,pit_hi=-1,pit_lo=-1,timer=-1;
    size_t i;
    for(i=32u+0x300u;i+8u<=32u+0x5000u;i+=2u){
        unsigned op=((unsigned)image[i]<<8)|image[i+1];
        if(image[i]==0x33&&image[i+1]==0xfc){
            unsigned imm=((unsigned)image[i+2]<<8)|image[i+3];
            unsigned long address=be32(image+i+4);
            if(imm==0x807e&&address==0xf14000ul)write_off=(long)i;
            if(imm==0x01ff&&address==0xf00052ul)pit_hi=(long)i;
            if(imm==0x00ff&&address==0xf00050ul)pit_lo=(long)i;
            if(imm==0x0008&&address==0xf000e0ul)timer=(long)i;
        }
        if((op&0xf1ffu)==0x3039u){
            unsigned long address=be32(image+i+2);
            if(address==0xf14000ul)joy_read=(long)i;
            if(address==0xf14002ul)buttons_read=(long)i;
        }
    }
    if(write_off<0||joy_read<0||buttons_read<0||pit_hi<0||pit_lo<0||timer<0){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: input or PIT sequence absent\n");return 1;
    }
    if(!(write_off<joy_read&&joy_read<buttons_read)){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: input sample order differs\n");return 1;
    }
    if(!(pit_hi<pit_lo&&pit_lo<timer)){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: PIT programming order differs\n");return 1;
    }
    return 0;
}
static int standard(const uint8_t *image,size_t size,int wrong)
{
    guest_capture *c=calloc(1,sizeof(*c));
    jw_input neutral={{0,0}},held={{JW_PAD_A,0}};
    uint8_t b[4];unsigned expected=wrong?0u:1u;
    CHECK(c!=NULL);
    CHECK(gc_load(c,image,size,GC_MAX_WORK)==GC_OK);
    CHECK(gc_until_field(c,JW_MAX_WORK_STEPS,&neutral)==GC_OK&&c->field_count==1);
    CHECK(gc_read(c,STATE_ADDR,b,sizeof(b))==GC_OK&&be32(b)==0);
    CHECK(gc_until_field(c,JW_MAX_WORK_STEPS,&held)==GC_OK&&c->field_count==2);
    CHECK(gc_read(c,STATE_ADDR,b,sizeof(b))==GC_OK);
    if(be32(b)!=expected){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: planted state expectation differs\n");
        gc_close(c);free(c);return 1;
    }
    gc_close(c);free(c);return 0;
}
int main(int argc,char **argv)
{
    uint8_t image[JW_MAX_CONTENT_BYTES+1];size_t size;FILE *f;
    CHECK((argc==3)&&(f=fopen(argv[1],"rb"))!=NULL);
    size=fread(image,1,sizeof(image),f);
    CHECK(!ferror(f)&&!fclose(f));
    CHECK(size==PAYLOAD);
    CHECK(!sequence(image));
    CHECK(!strcmp(argv[2],"--check")||!strcmp(argv[2],"--expect-wrong"));
    return standard(image,size,!strcmp(argv[2],"--expect-wrong"));
}
