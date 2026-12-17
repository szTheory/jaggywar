#include "jaggywar/jaggywar.h"
#include "guest_capture.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);return 1;}}while(0)
/* Original oracle: rules and geometric masks, never guest instructions/assets. */
enum {W=160,H=120,PERIOD=131072,BOOT_FIELD=39858,TIMER_START=39861,IRQ_FIRST=TIMER_START+PERIOD+1};
typedef struct game {unsigned updates,mode,paddle,x,y,score,misses,lane,held,event;} game;
static const unsigned lanes[8]={80,24,128,104,128,40,120,56};
static const uint8_t digits[10][5]={{7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},{7,4,7,1,7},{7,4,7,5,7},{7,1,2,2,2},{7,5,7,5,7},{7,5,7,1,7}};
static const uint8_t s_glyph[5]={7,4,7,1,7},m_glyph[5]={5,7,7,5,5},a_glyph[5]={2,5,7,5,5},x_glyph[5]={17,10,4,10,17};
static const int16_t catch_samples[8]={8192,-8192,0,0,-8192,8192,0,0};
static const int16_t miss_samples[4]={-4096,4096,4096,-4096};
static uint32_t game_chunk=JW_MAX_WORK_STEPS;
static int game_keep,game_reset_existing;
static int (*game_checkpoint)(guest_capture *,void *);
static void *game_checkpoint_data;
static void transition(game *g,uint32_t mask)
{
    unsigned a=(mask&JW_PAD_A)!=0;g->updates++;g->event=0;
    if(g->mode!=1){if(a&&!g->held){g->mode=1;g->paddle=72;g->x=80;g->y=24;g->score=g->misses=g->lane=0;}}
    else{
        unsigned dir=mask&(JW_PAD_LEFT|JW_PAD_RIGHT);
        if(dir==JW_PAD_LEFT&&g->paddle>8)g->paddle-=8;
        if(dir==JW_PAD_RIGHT&&g->paddle<136)g->paddle+=8;
        g->y+=8;
        if(g->y==88){
            if(g->x<g->paddle+16&&g->paddle<g->x+8){if(g->score<99)g->score++;g->event=1;}
            else{g->misses++;g->event=2;}
            if(g->misses==3){g->mode=2;g->y=0;}
            else{g->lane=(g->lane+1)%8;g->x=lanes[g->lane];g->y=24;}
        }
    }
    g->held=a;
}
static void rect(uint32_t *p,unsigned x,unsigned y,unsigned w,unsigned h,uint32_t color)
{unsigned i,j;for(j=y;j<y+h;j++)for(i=x;i<x+w;i++)p[j*W+i]=color;}
static void glyph(uint32_t *p,unsigned x,unsigned y,const uint8_t *rows,unsigned w,uint32_t color)
{unsigned i,j;for(j=0;j<5;j++)for(i=0;i<w;i++)if(rows[j]&(1u<<(w-1-i)))p[(y+j)*W+x+i]=color;}
static void picture(const game *g,uint32_t *p)
{
    memset(p,0,W*H*sizeof(*p));rect(p,4,16,152,1,0xffffff);rect(p,4,115,152,1,0xffffff);rect(p,4,17,1,98,0xffffff);rect(p,155,17,1,98,0xffffff);
    glyph(p,88,4,s_glyph,3,0xffff00);glyph(p,92,4,digits[g->score/10],3,0xffff00);glyph(p,96,4,digits[g->score%10],3,0xffff00);
    glyph(p,124,4,m_glyph,3,0xff0000);glyph(p,128,4,digits[0],3,0xff0000);glyph(p,132,4,digits[g->misses],3,0xff0000);
    if(!g->mode)glyph(p,12,5,a_glyph,3,0xffffff);
    else{rect(p,g->paddle,96,16,4,0x00ffff);if(g->mode==1)rect(p,g->x,g->y,8,8,0xffff00);else glyph(p,76,52,x_glyph,5,0xff0000);}
}
static unsigned be32(const uint8_t *p)
{return (unsigned)p[0]<<24|(unsigned)p[1]<<16|(unsigned)p[2]<<8|p[3];}
static unsigned smaller(unsigned a,unsigned b){return a<b?a:b;}
/* Instruction counts from catch.s macros, independently summed here. A pixel
 * rect costs h*(1+2*w+1); copyglyph35; xy4+3*x/8+2*y; paddle2+3*x/8.
 * digit37+2*min(n+1,9); HUD159+6*tens+2*(digit comparisons+miss comparisons).
 * Branches count one instruction whether taken or not. */
static unsigned hud_work(unsigned score,unsigned misses)
{return 159+6*(score/10)+2*(smaller(score/10+1,9)+smaller(score%10+1,9)+smaller(misses+1,3));}
static unsigned field_offset(const game *old,const game *g,uint32_t mask)
{
    unsigned n=13,a=(mask&JW_PAD_A)!=0,dir=mask&(JW_PAD_LEFT|JW_PAD_RIGHT);
    if(old->mode){n+=142+3*(old->paddle/8);if(old->mode==1)n+=149+3*(old->x/8)+2*old->y;}
    n+=3;
    if(old->mode==1){
        n+=dir==JW_PAD_LEFT?(old->paddle==8?6:9):dir==JW_PAD_RIGHT?(old->paddle==136?8:10):6;
        n+=5;
        if(g->event){
            n+=2+2*smaller(old->lane+1,7)+(old->lane==7);
            n+=g->paddle<=old->x-16?2:g->paddle>=old->x+8?4:5;
            n+=g->event==1?(old->score==99?4:7):6;
            if(g->mode==2)n+=60;
            else n+=8+2*smaller(g->lane+1,7)+(g->lane==7)+(g->lane==0);
            n+=hud_work(g->score,g->misses);
        }
    }else{n+=2;if(a){n+=3;if(!old->held)n+=276;}}
    n+=a?4:5;n+=3;
    if(g->mode){n+=142+3*(g->paddle/8);if(g->mode==1)n+=149+3*(g->x/8)+2*g->y;}
    return n+3+63;
}
static int field_state(guest_capture *c,const game *g)
{
    uint32_t expected[W*H];uint8_t b[48];unsigned i;
    const gc_field *f=&c->fields[c->field_count-1];picture(g,expected);
    CHECK(f->width==W&&f->height==H&&f->stride==W&&f->index==g->updates);
    for(i=0;i<W*H;i++)if(f->pixels[i]!=expected[i]){fprintf(stderr,"pixel (%u,%u): got %06x expected %06x update %u\n",i%W,i/W,f->pixels[i],expected[i],g->updates);return 1;}
    /* Literal edge/clearing sentinels complement the complete rule image. */
    CHECK(f->pixels[16*W+4]==0xffffff&&f->pixels[115*W+155]==0xffffff&&f->pixels[15*W+4]==0&&f->pixels[116*W+155]==0&&f->pixels[100*W+80]==0);
    CHECK(gc_read(c,0x1200,b,sizeof(b))==GC_OK);
    {unsigned values[12]={g->updates,g->mode,g->paddle,g->x,g->y,g->score,g->misses,g->lane,g->held,g->event,0,0};
     for(i=0;i<10;i++)if(be32(b+i*4)!=values[i]){fprintf(stderr,"state word %u: got %u expected %u\n",i,be32(b+i*4),values[i]);return 1;}}
    return 0;
}
static int start(guest_capture *c,const uint8_t *image,size_t size,game *g)
{
    jw_input input={{0,0}};gc_status status;
    memset(g,0,sizeof(*g));g->paddle=72;g->x=80;g->y=24;
    CHECK((game_reset_existing?gc_reset(c):gc_load(c,image,size,GC_MAX_WORK))==GC_OK);status=gc_until_field(c,game_chunk,&input);
    if(status!=GC_OK||!c->field_count){fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: catch title full field absent\n");return 1;}
    CHECK(c->tick==BOOT_FIELD&&c->pair_count==0&&!field_state(c,g));return 0;
}
/* Each run drains the cue and RTE before changing input. Capture counters are
 * per-update windows; machine state/time never reset during long rule tests. */
static int update(guest_capture *c,game *g,uint32_t mask)
{
    jw_input in={{mask,0}};size_t pairs=c->pair_count;unsigned n,j,offset;game old=*g;jw_state s;uint64_t base,irq,field,finish;
    CHECK(jw_machine_inspect(c->machine,&s)==JW_OK);base=s.total_steps-c->tick;
    transition(g,mask);offset=field_offset(&old,g,mask);irq=IRQ_FIRST+(uint64_t)(g->updates-1)*PERIOD;field=irq+offset;
    CHECK(gc_run(c,(uint32_t)(irq+2-base-c->tick),game_chunk,&in)==GC_OK);
    CHECK(jw_machine_inspect(c->machine,&s)==JW_OK&&s.pc==0x183e&&s.sp==0x1ffffa&&(s.sr&0x700)==0x200);
    CHECK(gc_step(c,1,&in)==GC_OK&&jw_machine_inspect(c->machine,&s)==JW_OK);
    CHECK((s.d[4]&65535)==(0xff7fu&~((mask&JW_PAD_LEFT?0x400u:0)|(mask&JW_PAD_RIGHT?0x800u:0))));
    CHECK(gc_step(c,1,&in)==GC_OK&&jw_machine_inspect(c->machine,&s)==JW_OK&&(s.d[5]&65535)==(mask&JW_PAD_A?0xfffdu:0xffffu));
    CHECK(gc_until_field(c,game_chunk,&in)==GC_OK&&!field_state(c,g));
    if(base+c->tick!=field){fprintf(stderr,"field schedule update%u: got %llu expected %llu offset%u\n",g->updates,(unsigned long long)(base+c->tick),(unsigned long long)field,offset);return 1;}
    n=g->event==1?32:g->event==2?16:0;
    CHECK(gc_step(c,1,&in)==GC_OK&&jw_machine_inspect(c->machine,&s)==JW_OK&&!s.video_mode);
    for(j=0;j<n;j++){
        size_t seen=c->pair_count;do{CHECK(gc_step(c,game_chunk,&in)==GC_OK);}while(c->pair_count==seen);CHECK(c->pair_count==seen+1);
        {const gc_pair *p=&c->pairs[seen];const int16_t *v=g->event==1?catch_samples:miss_samples;unsigned z=g->event==1?8:4;
         CHECK(p->samples[0]==v[(2*j)%z]&&p->samples[1]==v[(2*j+1)%z]&&p->period==2048&&p->rate_numerator==48000&&p->rate_denominator==32&&p->sample_rate==1500);}
        CHECK(base+c->tick==field+15+(uint64_t)(j+1)*2048);
    }
    if(n)CHECK(gc_step(c,1,&in)==GC_OK&&jw_machine_inspect(c->machine,&s)==JW_OK&&!s.audio_mode);
    finish=field+(n?15+(uint64_t)n*2048+4:6);
    CHECK(finish<irq+PERIOD-1&&finish>=base+c->tick);
    CHECK(gc_run(c,(uint32_t)(finish-base-c->tick),game_chunk,&in)==GC_OK&&c->pair_count==pairs+n);
    CHECK(jw_machine_inspect(c->machine,&s)==JW_OK&&!s.audio_mode&&!s.video_mode&&!s.tom.pending&&s.tom.priority_restored&&s.sp==0x200000&&s.interrupt_entries==g->updates);
    CHECK(s.total_steps==finish&&(s.sr&0x700)==0&&s.tom.period==PERIOD);
    /* Bound capture storage without losing copied data before assertions. */
    if(game_checkpoint)CHECK(!game_checkpoint(c,game_checkpoint_data));
    if(!game_keep){c->event_count=c->field_count=c->pair_count=0;c->tick=0;}return 0;
}
/* Separate oracle entry point; caller supplies only logical input and generic
 * capture checkpoints. No game state or expected art is exported to chart. */
int jw_game_oracle_run(guest_capture *c,const uint8_t *image,size_t size,uint32_t chunk,int reset,
    const uint32_t *masks,size_t count,int (*checkpoint)(guest_capture *,void *),void *data)
{
    game g;size_t i;game_chunk=chunk;game_keep=1;game_reset_existing=reset;
    game_checkpoint=checkpoint;game_checkpoint_data=data;
    CHECK(!start(c,image,size,&g));if(checkpoint)CHECK(!checkpoint(c,data));
    for(i=0;i<count;i++)CHECK(!update(c,&g,masks[i]));
    game_chunk=JW_MAX_WORK_STEPS;game_keep=game_reset_existing=0;game_checkpoint=NULL;return 0;
}
static int schedule_bound(void)
{
    static const uint32_t masks[]={0,JW_PAD_A,JW_PAD_LEFT,JW_PAD_RIGHT,JW_PAD_LEFT|JW_PAD_RIGHT,JW_PAD_A|JW_PAD_LEFT};
    unsigned p,l,score,m,k,worst=0;
    for(p=8;p<=136;p+=8)for(l=0;l<8;l++)for(score=0;score<=99;score++)for(m=0;m<3;m++)for(k=0;k<6;k++){
        game a={0,1,p,lanes[l],80,score,m,l,0,0},b=a;unsigned n;
        transition(&b,masks[k]);n=field_offset(&a,&b,masks[k])+(b.event==1?15+32*2048+4:b.event==2?15+16*2048+4:6);
        if(n>worst)worst=n;
    }
    CHECK(worst==66926&&worst<PERIOD-1);printf("Source-derived worst handler bound %u ticks, deadline %u\n",worst,PERIOD-1);return 0;
}
static int standard(const uint8_t *image,size_t size,int wrong)
{
    guest_capture *c=calloc(1,sizeof(*c));game g;unsigned i;CHECK(c&&!start(c,image,size,&g));
    if(c->fields[0].pixels[5*W+13]!=(wrong?0xff0000u:0xffffffu)){fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: requested title pixel differs\n");gc_close(c);free(c);return 1;}
    for(i=0;i<42;i++){uint32_t m=i==0||i==41?JW_PAD_A:(i>=9&&i<=14?JW_PAD_LEFT:0);CHECK(!update(c,&g,m));
        if(i==8)CHECK(g.score==1&&g.x==24&&g.y==24);
        if(i==16)CHECK(g.score==2&&g.x==128&&g.y==24);
        if(i==40)CHECK(g.mode==2&&g.score==2&&g.misses==3);
        if(i==41)CHECK(g.mode==1&&g.score==0&&g.misses==0&&g.paddle==72&&g.x==80&&g.y==24);
    }
    gc_close(c);free(c);return 0;
}
static int reachable_maximum(guest_capture *c,game *g)
{
    /* Independent round-boundary reachability: 17 paddle positions, at most
     * eight moves per falling ball. A terminal third miss never expands.
     * Store a witness path and exercise it with actual logical input below. */
    unsigned char seen[25][4][17]={{{0}}},prev_p[25][4][17]={{{0}}},prev_m[25][4][17]={{{0}}};
    unsigned r,m,p,q,best=0,br=0,bm=0,bp=0,path[25],rounds,wraps=0;
    seen[0][0][8]=1; /* x72 =8+8*8 */
    for(r=0;r<24;r++)for(m=0;m<3;m++)for(p=0;p<17;p++)if(seen[r][m][p]){
        for(q=0;q<17;q++)if((p>q?p-q:q-p)<=8){unsigned x=8+8*q,ball=lanes[r%8],nm=m+!(ball<x+16&&x<ball+8),score=r+1-nm;
            if(!seen[r+1][nm][q]){seen[r+1][nm][q]=1;prev_p[r+1][nm][q]=(unsigned char)p;prev_m[r+1][nm][q]=(unsigned char)m;}
            if(score>best||(score==best&&r+1>br)){best=score;br=r+1;bm=nm;bp=q;}
        }
    }
    for(m=0;m<3;m++)for(p=0;p<17;p++)CHECK(!seen[24][m][p]);
    CHECK(best<99&&br>=8);rounds=br;
    for(r=br;r>0;r--){unsigned pp=prev_p[r][bm][bp],pm=prev_m[r][bm][bp];path[r-1]=8+8*bp;bp=pp;bm=pm;}
    for(r=0;r<rounds;r++){unsigned i;for(i=0;i<8;i++){
        uint32_t mask=g->paddle<path[r]?JW_PAD_RIGHT:g->paddle>path[r]?JW_PAD_LEFT:0;
        CHECK(!update(c,g,mask));
    }if(g->lane==0&&g->mode==1)wraps++;}
    CHECK(g->score==best&&wraps>0);
    printf("Independent reachable maximum score %u, witness rounds %u, wraps %u; score99 is unreachable under selected rules\n",best,rounds,wraps);
    return 0;
}
static int limits(const uint8_t *image,size_t size)
{
    guest_capture *c=calloc(1,sizeof(*c));game g;unsigned i;CHECK(c&&!start(c,image,size,&g));
    /* A held through waiting/play/game-over cannot restart. */
    CHECK(!update(c,&g,0)&&!update(c,&g,JW_PAD_A));
    for(i=0;i<24;i++)CHECK(!update(c,&g,JW_PAD_A|JW_PAD_LEFT));
    CHECK(g.paddle==8&&g.mode==2);
    CHECK(!update(c,&g,JW_PAD_A)&&g.mode==2);CHECK(!update(c,&g,0)&&!update(c,&g,JW_PAD_A)&&g.mode==1);
    for(i=0;i<8;i++)CHECK(!update(c,&g,JW_PAD_LEFT|JW_PAD_RIGHT));
    CHECK(g.paddle==72&&g.score==1);
    for(i=0;i<16;i++)CHECK(!update(c,&g,JW_PAD_RIGHT));
    CHECK(g.paddle==136);
    /* Fresh logical restart, then two strict touching-edge misses: ball80
     * vs paddle64 (right80), and ball24 vs paddle32 (left32). */
    while(g.mode==1)CHECK(!update(c,&g,0));
    CHECK(!update(c,&g,0)&&!update(c,&g,JW_PAD_A));
    CHECK(!update(c,&g,JW_PAD_LEFT));
    for(i=0;i<7;i++)CHECK(!update(c,&g,0));
    CHECK(g.misses==1);
    for(i=0;i<4;i++)CHECK(!update(c,&g,JW_PAD_LEFT));
    for(i=0;i<4;i++)CHECK(!update(c,&g,0));
    CHECK(g.misses==2);
    while(g.mode==1)CHECK(!update(c,&g,0));
    CHECK(!update(c,&g,0)&&!update(c,&g,JW_PAD_A));
    CHECK(!reachable_maximum(c,&g)&&!schedule_bound());gc_close(c);free(c);return 0;
}
static int linked_extents(const char *manifest)
{
    static const char *names[]={"_start","object_begin","object_end","state_begin","state_end","scratch_begin","scratch_end","code_begin","code_end","assets_begin","assets_end","bitmap_begin","bitmap_end"};
    static const unsigned addresses[]={0x1000,0x1100,0x1118,0x1200,0x1230,0x1240,0x1244,0x1300,0x2ab4,0x2ab4,0x2c8c,0x6000,0xab00};
    char line[1024],paths[2][1024]={{0}};unsigned actual=0,i,j;FILE *f=fopen(manifest,"r");CHECK(f);
    while(fgets(line,sizeof(line),f)){
        if(!strcmp(line,"actual_rebuild=true\n"))actual=1;
        for(i=0;i<2;i++){const char *key=i?"layout_map_b=":"layout_map_a=";size_t n=strlen(key);
            if(!strncmp(line,key,n)){size_t len=strcspn(line+n,"\r\n");CHECK(len<sizeof(paths[i]));memcpy(paths[i],line+n,len);paths[i][len]=0;}}
    }
    CHECK(!ferror(f)&&!fclose(f));
    /* Recorded-only mode makes no current assembler/map claim. Its exact raw
     * bytes and layout are separately fixed by the recipe identity checks. */
    if(!actual)return 0;
    for(i=0;i<2;i++){unsigned seen=0,section=0;unsigned long address,size;char symbol[80];f=fopen(paths[i],"r");CHECK(f);
        while(fgets(line,sizeof(line),f)){
            if(sscanf(line,".text %lx %lx",&address,&size)==2){CHECK(address==0x1000&&size==0x9b00&&size<=65536);section++;}
            if(sscanf(line," %lx %79s",&address,symbol)==2)for(j=0;j<13;j++)if(!strcmp(symbol,names[j])){CHECK(address==addresses[j]&&!(seen&(1u<<j)));seen|=1u<<j;}
        }
        CHECK(!ferror(f)&&!fclose(f)&&section==1&&seen==8191);
    }
    return 0;
}
#ifdef JW_ORACLE_ONLY
#define main jw_game_cli_main
#endif
int main(int argc,char **argv)
{
    uint8_t image[JW_MAX_CONTENT_BYTES+1];size_t size;FILE *f;CHECK((argc==3||argc==4)&&(f=fopen(argv[1],"rb"))!=NULL);
    size=fread(image,1,sizeof(image),f);CHECK(!ferror(f)&&!fclose(f));
    CHECK(size==39712);
    {unsigned address,reads=0;
     for(address=0x1300;address+6<=0x2ab4;address+=2){const uint8_t *p=image+32+address-0x1000;unsigned op=(unsigned)p[0]<<8|p[1];
        if((op&0xf1ff)==0x3039&&(be32(p+2)==0xf14000||be32(p+2)==0xf14002)){CHECK(address==(reads?0x1844u:0x183eu));reads++;}}
     CHECK(reads==2);}
    if(!strcmp(argv[2],"--limits")){if(argc==4)CHECK(!linked_extents(argv[3]));return limits(image,size);}
    CHECK(!strcmp(argv[2],"--check")||!strcmp(argv[2],"--expect-wrong"));return standard(image,size,!strcmp(argv[2],"--expect-wrong"));
}
