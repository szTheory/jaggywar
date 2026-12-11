#include "host_runtime.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"host video line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static const uint32_t colors[4]={0x00123456,0x00fedcba,0x0001ab7f,0x00c807e3};
static const uint8_t bytes[4][4]={{0x12,0x34,0x56,255},{0xfe,0xdc,0xba,255},{1,0xab,0x7f,255},{0xc8,7,0xe3,255}};
static unsigned pattern(unsigned x,unsigned y)
{
    if(y==0&&x==0)return 0;
    if(y==0&&x==159)return 1;
    if(y==119&&x==0)return 2;
    if(y==119&&x==159)return 3;
    return (x/8+y/8)%4;
}
static int shapes(void)
{
    uint32_t source[164*120];uint8_t out[JW_HOST_FRAME_BYTES],before[JW_HOST_FRAME_BYTES];
    jw_profile p={0};jw_video v={0},bad;unsigned x,y;
    p.max_video_width=164;p.max_video_height=120;
    for(y=0;y<120;y++)for(x=0;x<164;x++)source[y*164+x]=x<160?colors[pattern(x,y)]:0xdeadbeef;
    v.pixels=source;v.stride_pixels=164;v.width=160;v.height=120;v.valid=1;v.format=JW_PIXELS_XRGB8888;
    CHECK(jw_host_rgba(&v,&p,out,sizeof(out)));
    for(y=0;y<120;y++)for(x=0;x<160;x++)CHECK(!memcmp(out+(y*160+x)*4,bytes[pattern(x,y)],4));
    memcpy(before,out,sizeof(out));
#define REFUSE(member,value) do {bad=v;bad.member=value;CHECK(!jw_host_rgba(&bad,&p,out,sizeof(out)));CHECK(!memcmp(before,out,sizeof(out)));}while(0)
    REFUSE(valid,2);REFUSE(valid,0);REFUSE(pixels,NULL);REFUSE(width,159);REFUSE(height,119);
    REFUSE(format,JW_PIXELS_NONE);REFUSE(interlaced,1);REFUSE(stride_pixels,159);
    REFUSE(stride_pixels,SIZE_MAX);REFUSE(stride_pixels,165);
    CHECK(!jw_host_rgba(&v,&p,out,sizeof(out)-1));
    p.max_video_width=160;CHECK(!jw_host_rgba(&v,&p,out,sizeof(out)));
    p.max_video_width=UINT32_MAX;p.max_video_height=0;CHECK(!jw_host_rgba(&v,&p,out,sizeof(out)));
#undef REFUSE
    return 0;
}
static int pixels(SDL_Renderer *renderer,int width,int height,bool populated)
{
    SDL_Surface *raw,*rgba;SDL_FRect rect;int x,y;
    CHECK(SDL_GetRenderLogicalPresentationRect(renderer,&rect));
    CHECK(rect.x==(width==500?50.0f:0.0f)&&rect.y==0.0f&&rect.w==(width==500?400.0f:(float)width)&&rect.h==(float)height);
    /* ReadPixels clips to the current viewport. Disable logical coordinates
     * after drawing to inspect the entire target, including black bars. */
    CHECK(SDL_SetRenderLogicalPresentation(renderer,0,0,SDL_LOGICAL_PRESENTATION_DISABLED));
    raw=SDL_RenderReadPixels(renderer,NULL);
    CHECK(SDL_SetRenderLogicalPresentation(renderer,160,120,SDL_LOGICAL_PRESENTATION_LETTERBOX));
    CHECK(raw);rgba=SDL_ConvertSurface(raw,SDL_PIXELFORMAT_RGBA32);SDL_DestroySurface(raw);CHECK(rgba);
    CHECK(rgba->w==width&&rgba->h==height);
    for(y=0;y<height;y++)for(x=0;x<width;x++){
        int left=width==500?50:0,box_width=width==500?400:width;
        const uint8_t black[4]={0,0,0,255};const uint8_t *expected=black;
        const uint8_t *actual=(const uint8_t *)rgba->pixels+(size_t)y*rgba->pitch+(size_t)x*4;
        if(populated&&x>=left&&x<left+box_width){
            unsigned sx=(unsigned)((x-left)*160/box_width);
            unsigned sy=(unsigned)(y*120/height);expected=bytes[pattern(sx,sy)];
        }
        if(memcmp(actual,expected,4)){fprintf(stderr,"host video readback %dx%d pixel %d,%d got %u,%u,%u,%u\n",width,height,x,y,actual[0],actual[1],actual[2],actual[3]);SDL_DestroySurface(rgba);return 1;}
    }
    SDL_DestroySurface(rgba);return 0;
}
static int rendering(int width,int height)
{
    SDL_Surface *surface;SDL_Renderer *renderer;SDL_Texture *texture;
    uint8_t rgba[JW_HOST_FRAME_BYTES];unsigned x,y;
    surface=SDL_CreateSurface(width,height,SDL_PIXELFORMAT_RGBA32);CHECK(surface);
    renderer=SDL_CreateSoftwareRenderer(surface);CHECK(renderer);
    CHECK(SDL_SetRenderLogicalPresentation(renderer,160,120,SDL_LOGICAL_PRESENTATION_LETTERBOX));
    texture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,160,120);CHECK(texture);
    CHECK(SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_NEAREST));
    CHECK(jw_host_draw(renderer,texture,false));CHECK(!pixels(renderer,width,height,false));CHECK(SDL_RenderPresent(renderer));
    for(y=0;y<120;y++)for(x=0;x<160;x++)memcpy(rgba+(y*160+x)*4,bytes[pattern(x,y)],4);
    CHECK(SDL_UpdateTexture(texture,NULL,rgba,160*4));
    CHECK(jw_host_draw(renderer,texture,true));CHECK(!pixels(renderer,width,height,true));CHECK(SDL_RenderPresent(renderer));
    /* Retained texture redraw, with no machine or guest call in this seam. */
    CHECK(jw_host_draw(renderer,texture,true));CHECK(!pixels(renderer,width,height,true));CHECK(SDL_RenderPresent(renderer));
    SDL_DestroyTexture(texture);SDL_DestroyRenderer(renderer);SDL_DestroySurface(surface);return 0;
}
int main(void)
{
    CHECK(!shapes());CHECK(SDL_Init(SDL_INIT_VIDEO));
    CHECK(!rendering(160,120));CHECK(!rendering(320,240));CHECK(!rendering(500,300));
    SDL_Quit();puts("host video: exact RGBA, bounded padded extents, complete nearest letterbox and retained redraw passed");return 0;
}
