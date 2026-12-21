#include "jaggywar/jaggywar.h"
#include "guest_capture.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);return 1;}}while(0)
/* Semantic checker for the level-based menu_input fixture. It proves the guest
 * writes $807E, reads JOYSTICK/JOYBUTS through the bus before storing them,
 * programs both PIT words before the timer start, and that the checked state
 * long at $1204 and the full 160x120 frame follow the currently held input.
 * The independent picture() oracle is built from C geometry and palette rules,
 * never from guest instructions or captured output. The handler work is counted
 * from the source listing so the field schedule is derived, not copied. */
enum {W=160,H=120,STATE_ADDR=0x1204,PAYLOAD=39712,
      /* Boot field and the first PIT interrupt, mirrored from menu_input.cmake:
       * timer start 39585 + period 131072 + 1 = 170658. */
      BOOT_FIELD=39582,IRQ_FIRST=170658,PERIOD=131072,
      /* Field tick offset = base + erase step*prev_state + draw step*state +
       * one instruction per active control. Each erase/draw x-loop state step
       * adds its 4-instruction loop plus the 6-tick xy step (52+3*x/8). The
       * neutral path enable is 1235 and the field lands 63 ticks later. */
      OFFSET_BASE=1298,OFFSET_ERASE_PER_STATE=10,OFFSET_DRAW_PER_STATE=10,
      OFFSET_ACTIVE_BIT=1};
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
static void rect(uint32_t *p,unsigned x,unsigned y,unsigned w,unsigned h,uint32_t color)
{unsigned i,j;for(j=y;j<y+h;j++)for(i=x;i<x+w;i++)p[j*W+i]=color;}
/* Static border only: rows 16/115 x=4..155 and columns 4/155 y=17..114. */
static void border(uint32_t *p)
{
    memset(p,0,W*H*sizeof(*p));
    rect(p,4,16,152,1,0xffffff);rect(p,4,115,152,1,0xffffff);
    rect(p,4,17,1,98,0xffffff);rect(p,155,17,1,98,0xffffff);
}
/* A 16x16 cyan marker at x=8+16*state, y=24. */
static void picture(unsigned state,uint32_t *p)
{border(p);rect(p,8+16*state,24,16,16,0x00ffff);}
static unsigned decode(uint32_t mask)
{return (mask&JW_PAD_A?1u:0u)+(mask&JW_PAD_LEFT?2u:0u)+(mask&JW_PAD_RIGHT?4u:0u);}
static unsigned active_bits(uint32_t mask)
{return (mask&JW_PAD_A?1u:0u)+(mask&JW_PAD_LEFT?1u:0u)+(mask&JW_PAD_RIGHT?1u:0u);}
static unsigned field_offset(unsigned prev_state,unsigned state,unsigned bits)
{return OFFSET_BASE+OFFSET_ERASE_PER_STATE*prev_state+OFFSET_DRAW_PER_STATE*state+OFFSET_ACTIVE_BIT*bits;}
/* One update: run to the next PIT field with the mask, then assert the state
 * word, the source-counted field tick and the full frame. The wrong mode
 * perturbs one expected marker pixel on the A case so the checker must fail. */
static int case_update(guest_capture *c,unsigned *prev,uint32_t mask,unsigned update,int wrong)
{
    jw_input in={{mask,0}};
    unsigned state=decode(mask),bits=active_bits(mask),i;
    uint64_t expected_tick=(uint64_t)IRQ_FIRST+(uint64_t)(update-1u)*PERIOD+
        field_offset(*prev,state,bits);
    uint32_t expected[W*H];uint8_t b[4];const gc_field *f;
    CHECK(gc_until_field(c,JW_MAX_WORK_STEPS,&in)==GC_OK);
    f=&c->fields[c->field_count-1];
    if(!(f->width==W&&f->height==H&&f->stride==W&&f->index==update)){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: field shape/index update%u\n",update);return 1;
    }
    if(c->tick!=expected_tick){
        fprintf(stderr,"field schedule update%u: got %llu expected %llu\n",update,
            (unsigned long long)c->tick,(unsigned long long)expected_tick);return 1;
    }
    CHECK(gc_read(c,STATE_ADDR,b,sizeof(b))==GC_OK);
    if(be32(b)!=state){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: state update%u got %u expected %u\n",
            update,be32(b),state);return 1;
    }
    picture(state,expected);
    if(wrong&&state==1u)expected[24*W+24]=0x00ff00u; /* planted marker pixel */
    for(i=0;i<W*H;i++)if(f->pixels[i]!=expected[i]){
        if(wrong&&state==1u){
            fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: planted frame expectation differs\n");return 1;
        }
        fprintf(stderr,"pixel (%u,%u): got %06x expected %06x update %u\n",
            i%W,i/W,f->pixels[i],expected[i],update);return 1;
    }
    *prev=state;
    return 0;
}
static int standard(const uint8_t *image,size_t size,int wrong)
{
    guest_capture *c=calloc(1,sizeof(*c));
    jw_input neutral={{0,0}};
    unsigned prev=0,update=0;
    CHECK(c!=NULL);
    CHECK(gc_load(c,image,size,GC_MAX_WORK)==GC_OK);
    /* Boot field: border only (no marker yet), state word 0, field index 0. */
    CHECK(gc_until_field(c,JW_MAX_WORK_STEPS,&neutral)==GC_OK&&c->field_count==1);
    CHECK(c->tick==BOOT_FIELD);
    {
        uint32_t expected[W*H];const gc_field *f=&c->fields[0];unsigned i;
        border(expected);
        for(i=0;i<W*H;i++)if(f->pixels[i]!=expected[i]){
            fprintf(stderr,"boot pixel (%u,%u): got %06x expected %06x\n",
                i%W,i/W,f->pixels[i],expected[i]);gc_close(c);free(c);return 1;
        }
        CHECK(f->index==0);
    }
    {uint8_t b[4];CHECK(gc_read(c,STATE_ADDR,b,sizeof(b))==GC_OK&&be32(b)==0);}
    /* neutral, A, the neutral control after A, Left, Right, then a repeated A
     * hold. The second A must erase the first marker, leaving exactly one. */
    if(case_update(c,&prev,0,++update,wrong)){gc_close(c);free(c);return 1;}
    if(case_update(c,&prev,JW_PAD_A,++update,wrong)){gc_close(c);free(c);return 1;}
    if(case_update(c,&prev,0,++update,wrong)){gc_close(c);free(c);return 1;}
    if(case_update(c,&prev,JW_PAD_LEFT,++update,wrong)){gc_close(c);free(c);return 1;}
    if(case_update(c,&prev,JW_PAD_RIGHT,++update,wrong)){gc_close(c);free(c);return 1;}
    if(case_update(c,&prev,JW_PAD_A,++update,wrong)){gc_close(c);free(c);return 1;}
    if(case_update(c,&prev,JW_PAD_A,++update,wrong)){gc_close(c);free(c);return 1;}
    /* One field per PIT update: boot plus one per update, within the core bound. */
    CHECK(c->field_count==update+1u&&c->field_count<=8u);
    gc_close(c);free(c);return 0;
}
/* Linked extents declared half-open in menu_input.cmake. Mirrors test_game.c:
 * recorded-only mode makes no current assembler/map claim because the raw and
 * envelope identities are separately pinned by the recipe. */
static int linked_extents(const char *manifest)
{
    static const char *names[]={"_start","object_begin","object_end","state_begin",
        "state_end","scratch_begin","scratch_end","code_begin","code_end",
        "bitmap_begin","bitmap_end"};
    static const unsigned addresses[]={0x1000,0x1100,0x1118,0x1200,0x1240,
        0x1240,0x1244,0x1300,0x16c2,0x6000,0xab00};
    char line[1024],paths[2][1024]={{0}};unsigned actual=0,i,j;FILE *f=fopen(manifest,"r");CHECK(f);
    while(fgets(line,sizeof(line),f)){
        if(!strcmp(line,"actual_rebuild=true\n"))actual=1;
        for(i=0;i<2;i++){const char *key=i?"layout_map_b=":"layout_map_a=";size_t n=strlen(key);
            if(!strncmp(line,key,n)){size_t len=strcspn(line+n,"\r\n");CHECK(len<sizeof(paths[i]));memcpy(paths[i],line+n,len);paths[i][len]=0;}}
    }
    CHECK(!ferror(f)&&!fclose(f));
    if(!actual)return 0;
    for(i=0;i<2;i++){
        unsigned seen=0,section=0;unsigned long address,size;char symbol[80];
        f=fopen(paths[i],"r");CHECK(f);
        while(fgets(line,sizeof(line),f)){
            if(sscanf(line,".text %lx %lx",&address,&size)==2){
                CHECK(address==0x1000&&size==0x9b00&&size<=65536);section++;
            }
            if(sscanf(line," %lx %79s",&address,symbol)==2)
                for(j=0;j<11;j++)if(!strcmp(symbol,names[j])){
                    CHECK(address==addresses[j]&&!(seen&(1u<<j)));seen|=1u<<j;
                }
        }
        CHECK(!ferror(f)&&!fclose(f)&&section==1&&seen==2047);
    }
    return 0;
}
int main(int argc,char **argv)
{
    uint8_t image[JW_MAX_CONTENT_BYTES+1];size_t size;FILE *f;
    CHECK((argc==3||argc==4)&&(f=fopen(argv[1],"rb"))!=NULL);
    size=fread(image,1,sizeof(image),f);
    CHECK(!ferror(f)&&!fclose(f));
    CHECK(size==PAYLOAD);
    CHECK(!sequence(image));
    if(!strcmp(argv[2],"--limits")){
        CHECK(argc==4);
        CHECK(!linked_extents(argv[3]));
        return standard(image,size,0);
    }
    CHECK(argc==3&&(!strcmp(argv[2],"--check")||!strcmp(argv[2],"--expect-wrong")));
    return standard(image,size,!strcmp(argv[2],"--expect-wrong"));
}
