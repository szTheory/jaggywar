#include "host_runtime.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"host audio line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static jw_audio event(int16_t *pair,uint32_t *period)
{
    jw_audio a={0};a.samples=pair;a.frames=1;a.sample_rate=1500;a.channels=2;a.valid=1;
    a.format=JW_AUDIO_S16_INTERLEAVED;a.rate_numerator=48000;a.rate_denominator=32;
    a.ticks_per_frame=2048;a.frame_periods=period;return a;
}
static int invalid(void)
{
    int16_t pair[2]={1234,-2345};uint32_t period=2048;jw_audio a=event(pair,&period),bad;
    jw_host_timeline t={0},before=t;
#define REFUSE(member,value) do {bad=a;bad.member=value;CHECK(!jw_host_audio_offer(&t,&bad,64));CHECK(!memcmp(&t,&before,sizeof(t)));}while(0)
    REFUSE(valid,2);REFUSE(valid,0);REFUSE(frames,0);REFUSE(frames,2);REFUSE(channels,1);
    REFUSE(format,JW_AUDIO_NONE);REFUSE(sample_rate,48000);REFUSE(rate_numerator,1500);
    REFUSE(rate_denominator,1);REFUSE(ticks_per_frame,64);REFUSE(cadence_varies,1);
    REFUSE(samples,NULL);REFUSE(frame_periods,NULL);
    period=64;CHECK(!jw_host_audio_offer(&t,&a,64));period=2048;
    CHECK(!jw_host_audio_offer(&t,&a,UINT64_MAX-2047));CHECK(!memcmp(&t,&before,sizeof(t)));
    t.cursor=2;CHECK(!jw_host_audio_offer(&t,&a,64));t.cursor=0;
    CHECK(jw_host_audio_offer(&t,&a,64));CHECK(!jw_host_audio_offer(&t,&a,2112));
#undef REFUSE
    return 0;
}
static bool equal(const int16_t *a,const int16_t *b,size_t frames)
{return memcmp(a,b,frames*4)==0;}
static int positions(uint64_t tick,size_t offset)
{
    int16_t pair[2]={1234,-2345},out[256]={0},expected[256]={0};uint32_t period=2048;
    jw_audio a=event(pair,&period);jw_host_timeline t={0},saved;jw_host_audio_commit_state commit;size_t frames,i;
    CHECK(jw_host_audio_offer(&t,&a,tick));saved=t;pair[0]=pair[1]=0;
    CHECK(jw_host_audio_prepare(&t,tick,128,out,128,&frames,&commit)==1);
    CHECK(!memcmp(&t,&saved,sizeof(t)));CHECK(frames==offset+32);
    for(i=offset;i<offset+32;i++){expected[i*2]=1234;expected[i*2+1]=-2345;}
    CHECK(equal(out,expected,frames));
    /* Wrong gap, raw-rate concatenation and indefinite-tail controls must
     * fail the same exact-frame comparator as the positive expectation. */
    out[0]=1234;CHECK(!equal(out,expected,frames));out[0]=0;
    out[(offset+1)*2]=0;CHECK(!equal(out,expected,frames));out[(offset+1)*2]=1234;
    jw_host_audio_commit(&t,&commit);CHECK(!t.pending&&t.cursor==offset+32);
    CHECK(jw_host_audio_prepare(&t,(offset+40)*64,128,out,128,&frames,&commit)==1);CHECK(frames==8);
    memset(expected,0,sizeof(expected));CHECK(equal(out,expected,frames));out[0]=1234;CHECK(!equal(out,expected,frames));
    return 0;
}
static int gaps(void)
{
    static int16_t capture[12000*2];int16_t pair[2]={1234,-2345},out[JW_HOST_QUEUE_MAX*2];uint32_t period=2048;
    jw_audio a=event(pair,&period);jw_host_timeline t={0};jw_host_audio_commit_state c;size_t n,total=0,i;int prepared;
    CHECK(jw_host_audio_prepare(&t,0,4096,out,4096,&n,&c)==1&&n==0);
    CHECK(jw_host_audio_offer(&t,&a,64));
    CHECK(jw_host_audio_prepare(&t,64,4096,out,4096,&n,&c)==1&&n==33);
    memcpy(capture,out,n*4);total+=n;jw_host_audio_commit(&t,&c);
    pair[0]=-32768;pair[1]=32767;CHECK(jw_host_audio_offer(&t,&a,640065));
    do{
        prepared=jw_host_audio_prepare(&t,700000,4096,out,2048,&n,&c);CHECK(prepared==1&&n&&n<=2048&&total+n<=12000);
        memcpy(capture+total*2,out,n*4);total+=n;jw_host_audio_commit(&t,&c);
    }while(t.pending);
    CHECK(jw_host_audio_prepare(&t,700000,4096,out,2048,&n,&c)==1);
    memcpy(capture+total*2,out,n*4);total+=n;jw_host_audio_commit(&t,&c);
    CHECK(total==10937);
    for(i=0;i<total;i++){
        int16_t left=0,right=0;
        if(i>=1&&i<33){left=1234;right=-2345;}
        if(i>=10002&&i<10034){left=-32768;right=32767;}
        CHECK(capture[i*2]==left&&capture[i*2+1]==right);
    }
    CHECK(!jw_host_audio_offer(&t,&a,640066));
    CHECK(jw_host_audio_prepare(&t,UINT64_C(1000000000),4096,out,4096,&n,&c)==1&&n==4096);
    for(i=0;i<n*2;i++)CHECK(out[i]==0);
    return 0;
}
static int bounds_and_enqueue(void)
{
    int16_t pair[2]={-123,456},out[JW_HOST_QUEUE_MAX*2];uint32_t period=2048;jw_audio a=event(pair,&period);
    jw_host_timeline t={0},saved;jw_host_audio_commit_state c;size_t n;SDL_AudioStream *stream,*convert;
    SDL_AudioSpec src={SDL_AUDIO_S16,2,48000},dst={SDL_AUDIO_F32,1,44100},queried;
    CHECK(jw_host_audio_offer(&t,&a,64));
    CHECK(jw_host_audio_prepare(&t,64,32,out,32,&n,&c)==1&&n==1&&!c.consume);jw_host_audio_commit(&t,&c);
    saved=t;CHECK(jw_host_audio_prepare(&t,64,31,out,4096,&n,&c)==JW_HOST_BACKPRESSURE&&n==0);
    CHECK(!memcmp(&t,&saved,sizeof(t)));CHECK(!jw_host_audio_prepare(&t,64,4097,out,4096,&n,&c));
    CHECK(!jw_host_audio_prepare(&t,64,4096,out,4097,&n,&c));
    CHECK(jw_host_audio_prepare(&t,64,32,out,32,&n,&c)==1&&n==32&&c.consume);
    CHECK(SDL_Init(SDL_INIT_AUDIO));
    stream=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&src,NULL,NULL);CHECK(stream);
    CHECK(SDL_GetAudioStreamFormat(stream,&queried,NULL));CHECK(queried.freq==48000&&queried.channels==2&&queried.format==SDL_AUDIO_S16);
    /* Real SDL refuses this put. The proposal must remain retryable. */
    CHECK(!jw_host_audio_put(NULL,&t,out,n,&c));CHECK(!memcmp(&t,&saved,sizeof(t)));
    CHECK(!jw_host_audio_put(stream,&t,out,4097,&c));CHECK(!memcmp(&t,&saved,sizeof(t)));
    CHECK(jw_host_audio_put(stream,&t,out,n,&c));
    CHECK(!t.pending&&t.cursor==33&&SDL_GetAudioStreamQueued(stream)==128);
    CHECK(SDL_ResumeAudioStreamDevice(stream));CHECK(SDL_PauseAudioStreamDevice(stream));
    SDL_DestroyAudioStream(stream);
    convert=SDL_CreateAudioStream(&src,&dst);CHECK(convert);
    CHECK(SDL_PutAudioStreamData(convert,out,(int)n*4));CHECK(SDL_FlushAudioStream(convert));
    CHECK(SDL_GetAudioStreamAvailable(convert)>0);CHECK(SDL_GetAudioStreamData(convert,out,sizeof(out))>0);
    SDL_DestroyAudioStream(convert);SDL_Quit();
    memset(&t,0,sizeof(t));CHECK(jw_host_audio_offer(&t,&a,UINT64_MAX-2048));
    t.cursor=t.start;CHECK(jw_host_audio_prepare(&t,UINT64_MAX,32,out,32,&n,&c)==1&&n==32);jw_host_audio_commit(&t,&c);
    CHECK(t.cursor==UINT64_MAX/64+1);
    return 0;
}
int main(void)
{
    CHECK(!invalid());CHECK(!positions(63,1));CHECK(!positions(64,1));CHECK(!positions(65,2));
    CHECK(!gaps());CHECK(!bounds_and_enqueue());
    puts("host audio: absolute gaps, nonaligned events, finite tails, cadence/overflow/copy and transactional enqueue passed");return 0;
}
