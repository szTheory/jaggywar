#include <jaggywar/jaggywar.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Independent installed acceptance client. Only the public API is used.
 * Rules/art and instruction counts below are authored from catch.s/catch.cmake,
 * not a machine capture or the project's private test transport/oracle. */
#define REQUIRE(expr) do { if (!(expr)) { fprintf(stderr, "JW_GAMEPLAY_REFUSED line=%d condition=%s\n", __LINE__, #expr); exit(2); } } while (0)
enum { WIDTH=160, HEIGHT=120, PIXELS=19200, MAX_EVENTS=4096 };
typedef struct {
    unsigned update, phase, paddle, ball_x, ball_y, score, misses, lane, a, cue;
} Rules;
typedef struct {
    jw_machine *machine;
    uint64_t tick;
    unsigned fields, pairs, events;
    uint32_t pixels[PIXELS];
    int16_t stereo[2];
    unsigned video, audio;
} Client;
static const unsigned lane_x[]={80,24,128,104,128,40,120,56};
/* Rows are textual 3x5 glyphs. The art specification uses cyan paddle,
 * yellow ball/score, red misses/end mark, and a white border/title prompt. */
static const char *numbers[]={"111101101101111","010110010010111","111001111100111",
    "111001111001111","101101111001001","111100111001111","111100111101111",
    "111001010010010","111101111101111","111101111001111"};
static void stamp(uint32_t *canvas,unsigned x,unsigned y,unsigned width,const char *bits,uint32_t ink)
{
    unsigned row,col;
    for(row=0;row<5;row++) for(col=0;col<width;col++)
        canvas[(y+row)*WIDTH+x+col]=bits[row*width+col]=='1'?ink:0;
}
static void expected_picture(const Rules *r,uint32_t *canvas)
{
    unsigned x,y;
    memset(canvas,0,PIXELS*sizeof(*canvas));
    for(x=4;x<156;x++) canvas[16*WIDTH+x]=canvas[115*WIDTH+x]=0xffffff;
    for(y=17;y<115;y++) canvas[y*WIDTH+4]=canvas[y*WIDTH+155]=0xffffff;
    stamp(canvas,88,4,3,"111100111001111",0xffff00);
    stamp(canvas,92,4,3,numbers[r->score/10],0xffff00);
    stamp(canvas,96,4,3,numbers[r->score%10],0xffff00);
    stamp(canvas,124,4,3,"101111111101101",0xff0000);
    stamp(canvas,128,4,3,numbers[0],0xff0000);
    stamp(canvas,132,4,3,numbers[r->misses],0xff0000);
    if(r->phase==0) stamp(canvas,12,5,3,"010101111101101",0xffffff);
    else {
        for(y=96;y<100;y++) for(x=r->paddle;x<r->paddle+16;x++) canvas[y*WIDTH+x]=0xffff;
        if(r->phase==1) {
            for(y=r->ball_y;y<r->ball_y+8;y++) for(x=r->ball_x;x<r->ball_x+8;x++) canvas[y*WIDTH+x]=0xffff00;
        } else stamp(canvas,76,52,5,"1000101010001000101010001",0xff0000);
    }
}
static Rules next_rules(Rules old,uint32_t buttons)
{
    Rules n=old;
    n.update++;
    n.cue=0;
    n.a=(buttons&JW_PAD_A)!=0;
    if(old.phase==1) {
        switch(buttons&(JW_PAD_LEFT|JW_PAD_RIGHT)) {
        case JW_PAD_LEFT: if(n.paddle>8) n.paddle-=8; break;
        case JW_PAD_RIGHT: if(n.paddle<136) n.paddle+=8; break;
        default: break;
        }
        n.ball_y+=8;
        if(n.ball_y==88) {
            if(n.paddle<n.ball_x+8 && n.ball_x<n.paddle+16) { n.cue=1; if(n.score<99) n.score++; }
            else { n.cue=2; n.misses++; }
            if(n.misses==3) { n.phase=2; n.ball_y=0; }
            else { n.lane=(n.lane+1)%8; n.ball_x=lane_x[n.lane]; n.ball_y=24; }
        }
    } else if(n.a && !old.a) {
        n.phase=1; n.paddle=72; n.ball_x=80; n.ball_y=24;
        n.score=0; n.misses=0; n.lane=0;
    }
    return n;
}
static unsigned cap(unsigned n,unsigned limit) { return n<limit?n:limit; }
static unsigned paddle_work(unsigned p) { return 2+3*(p/8)+140; }
static unsigned ball_work(unsigned x,unsigned y) { return 4+3*(x/8)+2*y+145; }
static unsigned hud_work(const Rules *r)
{
    return 159+6*(r->score/10)+2*(cap(r->score/10+1,9)+cap(r->score%10+1,9)+cap(r->misses+1,3));
}
/* Count executed source paths: handler/sample/store13, mode dispatch3,
 * paddle rect140 + address(2+3*p/8), ball rect145 + xy(4+3*x/8+2*y),
 * draw edge4/5 + mode3, publish3 and enable-to-field63.
 * Collision compares2/lane, strict overlap2/4/5; spawn dispatch2/lane.
 * These are software instructions/IRQ/idle steps, never silicon cycles. */
static unsigned field_delay(Rules before,Rules after,uint32_t input)
{
    unsigned count=13+3+3+63;
    unsigned direction=input&(JW_PAD_LEFT|JW_PAD_RIGHT);
    if(before.phase) {
        count+=paddle_work(before.paddle);
        if(before.phase==1) count+=ball_work(before.ball_x,before.ball_y);
    }
    if(before.phase==1) {
        if(direction==JW_PAD_LEFT) count+=before.paddle==8?6:9;
        else if(direction==JW_PAD_RIGHT) count+=before.paddle==136?8:10;
        else count+=6;
        count+=5;
        if(after.cue) {
            count+=2+2*cap(before.lane+1,7)+(before.lane==7);
            count+=after.paddle<=before.ball_x-16?2:(after.paddle>=before.ball_x+8?4:5);
            count+=after.cue==1?(before.score==99?4:7):6;
            if(after.phase==2) count+=60;
            else count+=8+2*cap(after.lane+1,7)+(after.lane==7)+(after.lane==0);
            count+=hud_work(&after);
        }
    } else {
        count+=2;
        if(after.a) count+=3+(!before.a?276:0);
    }
    count+=(after.a?4:5)+3;
    if(after.phase) {
        count+=paddle_work(after.paddle);
        if(after.phase==1) count+=ball_work(after.ball_x,after.ball_y);
    }
    return count;
}
static jw_state inspect(Client *c)
{
    jw_state state;
    REQUIRE(jw_machine_inspect(c->machine,&state)==JW_OK);
    REQUIRE(state.total_steps==c->tick && state.virtual_ticks==c->tick && state.fault==JW_FAULT_NONE);
    REQUIRE(state.content==JW_LOADED && state.pads[1]==0);
    return state;
}
/* Copy each borrowed buffer immediately. No payload pointer survives a call. */
static void advance(Client *c,unsigned budget,uint32_t mask)
{
    jw_input input={{mask,0}};
    jw_advance_result result;
    unsigned i;
    REQUIRE(budget>0 && budget<=JW_MAX_WORK_STEPS && c->tick+budget<=64000000);
    REQUIRE(jw_machine_advance(c->machine,budget,&input,&result)==JW_OK && result.status==JW_OK);
    REQUIRE(result.actual_steps>0 && result.actual_steps<=budget && result.virtual_ticks==result.actual_steps);
    REQUIRE(result.actual_steps==result.retired_instructions+result.interrupt_entries+result.idle_ticks);
    REQUIRE(result.stop_reason==JW_STOP_OUTPUT || result.stop_reason==JW_STOP_BUDGET);
    c->tick+=result.actual_steps; c->video=result.video.valid; c->audio=result.audio.valid;
    REQUIRE(c->video<=1 && c->audio<=1 && !(c->video && c->audio));
    if(c->video) {
        REQUIRE(c->fields<64 && c->events<MAX_EVENTS);
        REQUIRE(result.stop_reason==JW_STOP_OUTPUT && result.video.pixels && result.video.width==WIDTH && result.video.height==HEIGHT);
        REQUIRE(result.video.stride_pixels==WIDTH && result.video.format==JW_PIXELS_XRGB8888 && !result.video.interlaced && result.video.field_index==c->fields);
        memcpy(c->pixels,result.video.pixels,sizeof(c->pixels)); c->fields++; c->events++;
    }
    if(c->audio) {
        REQUIRE(c->events<MAX_EVENTS && result.stop_reason==JW_STOP_OUTPUT);
        REQUIRE(result.audio.samples && result.audio.frame_periods && result.audio.frames==1);
        REQUIRE(result.audio.channels==2 && result.audio.format==JW_AUDIO_S16_INTERLEAVED && result.audio.sample_rate==1500);
        REQUIRE(result.audio.rate_numerator==48000 && result.audio.rate_denominator==32 && result.audio.ticks_per_frame==2048 && !result.audio.cadence_varies);
        for(i=0;i<1;i++) REQUIRE(result.audio.frame_periods[i]==2048);
        memcpy(c->stereo,result.audio.samples,sizeof(c->stereo)); c->pairs++; c->events++;
    }
    (void)inspect(c);
}
static void quiet_until(Client *c,uint64_t target,uint32_t mask)
{
    REQUIRE(target>=c->tick);
    while(c->tick<target) {
        uint64_t left=target-c->tick;
        advance(c,(unsigned)(left>JW_MAX_WORK_STEPS?JW_MAX_WORK_STEPS:left),mask);
        REQUIRE(!c->video && !c->audio);
    }
    REQUIRE(c->tick==target);
}
static void check_field(Client *c,const Rules *r,uint64_t when,uint32_t mask)
{
    uint32_t expected[PIXELS]; uint8_t memory[48]; size_t copied=0; unsigned i;
    unsigned words[]={r->update,r->phase,r->paddle,r->ball_x,r->ball_y,r->score,r->misses,r->lane,r->a,r->cue,
        r->update?(0xff7f&~((mask&JW_PAD_LEFT?0x400:0)|(mask&JW_PAD_RIGHT?0x800:0))):0,
        r->update?(mask&JW_PAD_A?0xfffd:0xffff):0};
    REQUIRE(when>c->tick);
    quiet_until(c,when-1,mask); advance(c,1,mask);
    REQUIRE(c->video && !c->audio && c->fields==r->update+1);
    expected_picture(r,expected);
    for(i=0;i<PIXELS;i++) REQUIRE(c->pixels[i]==expected[i]);
    REQUIRE(jw_machine_read_ram(c->machine,0x1200,memory,sizeof(memory),&copied)==JW_OK && copied==sizeof(memory));
    for(i=0;i<12;i++) {
        uint32_t word=((uint32_t)memory[4*i]<<24)|((uint32_t)memory[4*i+1]<<16)|((uint32_t)memory[4*i+2]<<8)|memory[4*i+3];
        REQUIRE(word==words[i]);
    }
}
static int replay(const char *path,int changed,int wrong)
{
    Client client={0}; Rules rules={0,0,72,80,24,0,0,0,0,0};
    jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD}; jw_profile profile;
    unsigned sample; size_t size; uint8_t *image; FILE *file;
    REQUIRE(jw_profile_query(config.profile_id,&profile)==JW_OK && profile.execution_available && profile.input_available && profile.video_available && profile.audio_available);
    REQUIRE(profile.max_content_bytes<=JW_MAX_CONTENT_BYTES && profile.max_work_steps==JW_MAX_WORK_STEPS);
    image=malloc((size_t)profile.max_content_bytes+1); REQUIRE(image);
    file=fopen(path,"rb"); REQUIRE(file);
    size=fread(image,1,(size_t)profile.max_content_bytes+1,file);
    REQUIRE(!ferror(file) && fclose(file)==0 && size>0 && size<=profile.max_content_bytes);
    REQUIRE(jw_machine_create(&config,&client.machine)==JW_OK);
    REQUIRE(jw_machine_load(client.machine,image,size)==JW_OK); free(image);
    check_field(&client,&rules,39858,0);
    for(sample=0;sample<42;sample++) {
        uint32_t mask=sample==0||sample==41?JW_PAD_A:(sample>=9&&sample<=14?JW_PAD_LEFT:0);
        Rules before=rules; uint64_t irq=170934+(uint64_t)sample*131072,field,finish; unsigned pairs,j;
        if(changed && sample==9) mask=JW_PAD_RIGHT;
        rules=next_rules(before,mask);
        quiet_until(&client,irq+2,mask);
        { jw_state s=inspect(&client); REQUIRE(s.pc==0x183e && s.sp==0x1ffffa && (s.sr&0x700)==0x200); }
        quiet_until(&client,irq+3,mask);
        REQUIRE((inspect(&client).d[4]&65535)==(0xff7fu&~((mask&JW_PAD_LEFT?0x400u:0)|(mask&JW_PAD_RIGHT?0x800u:0))));
        quiet_until(&client,irq+4,mask);
        REQUIRE((inspect(&client).d[5]&65535)==(mask&JW_PAD_A?0xfffdu:0xffffu));
        field=irq+field_delay(before,rules,mask);
        check_field(&client,&rules,field,mask);
        quiet_until(&client,field+1,mask); REQUIRE(inspect(&client).video_mode==0);
        pairs=rules.cue==1?32:rules.cue==2?16:0;
        for(j=0;j<pairs;j++) {
            uint64_t tick=field+15+(uint64_t)(j+1)*2048; int left,right;
            quiet_until(&client,tick-1,mask); advance(&client,1,mask);
            REQUIRE(client.audio && !client.video);
            if(rules.cue==1) { left=j%4==0?8192:j%4==2?-8192:0; right=-left; }
            else { left=j%2==0?-4096:4096; right=-left; }
            REQUIRE(client.stereo[0]==left && client.stereo[1]==right);
        }
        finish=field+(pairs?15+(uint64_t)pairs*2048+4:6);
        quiet_until(&client,finish,mask);
        { jw_state s=inspect(&client);
          REQUIRE(!s.audio_mode && !s.video_mode && !s.tom.pending && s.tom.priority_restored && s.sp==0x200000);
          REQUIRE(s.interrupt_entries==sample+1 && (s.sr&0x700)==0 && s.tom.period==131072 && s.video_fields==client.fields && s.audio_pairs==client.pairs); }
        if(sample==8) REQUIRE(rules.score==1 && rules.ball_x==24);
        if(sample==9) REQUIRE(rules.paddle==(changed?80u:64u));
        if(sample==16) REQUIRE(rules.score==(changed?1u:2u) && rules.ball_x==128 && rules.cue==(changed?2u:1u));
        if(changed && sample==32) REQUIRE(rules.phase==2 && rules.misses==3 && rules.score==1 && rules.cue==2);
        if(sample==40) REQUIRE(rules.phase==2 && rules.misses==3 && rules.score==(changed?1u:2u));
    }
    REQUIRE(client.fields==43 && client.pairs==(changed?80u:112u) && client.events==(changed?123u:155u));
    REQUIRE(rules.phase==1 && rules.paddle==72 && rules.ball_x==80 && rules.ball_y==24 && rules.score==0 && rules.misses==0 && rules.lane==0 && rules.a==1);
    jw_machine_destroy(client.machine);
    /* The deliberate bad literal is reached only after all normal assertions,
     * including restart and every output event. It never emits success JSON. */
    if(wrong && rules.score!=1) {
        fprintf(stderr,"JW_GAMEPLAY_SEMANTIC_MISMATCH replay_complete samples=42 fields=%u pairs=%u events=%u final_score=%u expected_score=1\n",
            client.fields,client.pairs,client.events,rules.score);
        return 1;
    }
    printf("{\"schema\":1,\"status\":\"passed\",\"api_version\":2,\"profile_id\":2,\"mode\":\"%s\",\"fields\":%u,\"pairs\":%u,\"events\":%u,\"samples\":42,\"full_pixels_checked\":true,\"state_checked\":true,\"cadence_checked\":true,\"ordered_events_checked\":true,\"final\":{\"update\":%u,\"phase\":%u,\"paddle\":%u,\"ball_x\":%u,\"ball_y\":%u,\"score\":%u,\"misses\":%u,\"lane\":%u,\"a\":%u}%s}\n",
        changed?"changed-input":"standard",client.fields,client.pairs,client.events,rules.update,rules.phase,rules.paddle,rules.ball_x,rules.ball_y,rules.score,rules.misses,rules.lane,rules.a,
        changed?",\"first_divergence_update\":10,\"changed_miss_update\":17,\"game_over_update\":33":"");
    return 0;
}
int main(int argc,char **argv)
{
    if(argc!=3 || (strcmp(argv[2],"--check") && strcmp(argv[2],"--expect-wrong") && strcmp(argv[2],"--changed-input"))) {
        fputs("JW_GAMEPLAY_USAGE\n",stderr); return 2;
    }
    return replay(argv[1],!strcmp(argv[2],"--changed-input"),!strcmp(argv[2],"--expect-wrong"));
}
