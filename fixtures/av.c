/* Original standalone 68000 A/V diagnostic emitter. No core linkage or assets
 * imported from another project. Literal words follow the documented hand trace. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct emitter {uint8_t bytes[2048];size_t n;int failed;} emitter;
_Static_assert(0x130<=0x200,"Object/source data ends before guest code");
static void word(emitter *e,uint32_t n)
{
    if(e->n>sizeof(e->bytes)-2 || n>65535){e->failed=1;return;}
    e->bytes[e->n++]=(uint8_t)(n>>8);e->bytes[e->n++]=(uint8_t)n;
}
static void longword(emitter *e,uint32_t n){word(e,n>>16);word(e,n&65535);}
static void mw(emitter *e,uint32_t value,uint32_t address){word(e,0x33fc);word(e,value);longword(e,address);}
static void ml(emitter *e,uint32_t value,uint32_t address){word(e,0x23fc);longword(e,value);longword(e,address);}
static void fixup(emitter *e,size_t op,size_t target)
{
    size_t distance;uint32_t displacement;
    if(op>e->n || e->n-op<4 || target>e->n || (op&1) || (target&1)){e->failed=1;return;}
    if(target>=op+2){distance=target-op-2;if(distance>32767){e->failed=1;return;}displacement=(uint32_t)distance;}
    else {distance=op+2-target;if(distance>32768){e->failed=1;return;}displacement=(0x10000-(uint32_t)distance)&65535;}
    e->bytes[op+2]=(uint8_t)(displacement>>8);e->bytes[op+3]=(uint8_t)displacement;
}
static void guest(emitter *e,unsigned variant,int fault)
{
    uint16_t palette[]={0x003f,0x07c0,0xffff,0xf83f,0xffc0,0x07ff,0};
    size_t conditional,jump,otherwise,common;unsigned i;
    if(variant)palette[0]=0x07ff;
    for(i=0;i<7;++i)mw(e,palette[i],0xf00404+2*i);
    ml(e,0x00112002,0x1100);ml(e,0x22008000,0x1104);ml(e,0,0x1108);ml(e,0x1004b002,0x110c);
    ml(e,0,0x1110);ml(e,12,0x1114);
    ml(e,0x01020304,0x1120);ml(e,0x05060708,0x1124);ml(e,0x08070605,0x1128);ml(e,0x04030201,0x112c);
    ml(e,0x11000000,0xf00020); /* OLP register-specific word swap, disabled */
    mw(e,0x807e,0xf14000);word(e,0x3039);longword(e,0xf14002);
    word(e,0x0c40);word(e,0xfffd); /* controlled A-only versus released vector */
    conditional=e->n;word(e,0x6600);word(e,0);
    mw(e,0x07c0,0xf00402);ml(e,variant ? 0x1000 : 0x2000,0xf1a148);ml(e,0xa000,0xf1a14c);
    jump=e->n;word(e,0x6000);word(e,0);
    otherwise=e->n;
    mw(e,0xf800,0xf00402);ml(e,variant ? 0x3000 : 0x4000,0xf1a148);ml(e,0xc000,0xf1a14c);word(e,0x4e71);
    common=e->n;ml(e,0,0xf1a150);mw(e,7,0xf00028);ml(e,5,0xf1a154);
    if(fault) {
        size_t loop=e->n,branch;
        word(e,0x3039);longword(e,0xf000e0);word(e,0x0c40);word(e,4);
        branch=e->n;word(e,0x6600);word(e,0);fixup(e,branch,loop);
        ml(e,0x1004b009,0x110c); /* unsupported XPOS after a complete first field */
    }
    word(e,0x4e72);word(e,0x2700);
    fixup(e,conditional,otherwise);fixup(e,jump,common);
}
int main(int argc,char **argv)
{
    emitter e={{0},0x200,0},header={{0},0,0};FILE *f;int okay,fault=0;unsigned variant=0;
    if(argc==2 && !strcmp(argv[1],"--self-test")) {
        e.n=sizeof(e.bytes);word(&e,1);if(!e.failed)return 1;
        e.n=0;e.failed=0;word(&e,65536);if(!e.failed)return 1;
        e.n=4;e.failed=0;fixup(&e,0,5);if(!e.failed)return 1;
        e.failed=0;fixup(&e,0,0);return e.failed || e.bytes[2]!=0xff || e.bytes[3]!=0xfe;
    }
    if(argc!=2 && argc!=3)return 2;
    if(argc==3){if(!strcmp(argv[2],"fault"))fault=1;else {if(strcmp(argv[2],"0") && strcmp(argv[2],"1"))return 2;variant=(unsigned)(argv[2][0]-'0');}}
    guest(&e,variant,fault);if(e.failed || e.n<=0x200)return 3;
    longword(&header,0x4a474431);word(&header,1);word(&header,32);longword(&header,1);
    longword(&header,0x1000);longword(&header,0x1200);longword(&header,0x200000);longword(&header,(uint32_t)e.n);longword(&header,0);
    f=fopen(argv[1],"wb");if(!f)return 3;
    okay=fwrite(header.bytes,1,header.n,f)==header.n && fwrite(e.bytes,1,e.n,f)==e.n;
    if(fclose(f))okay=0;
    return okay ? 0 : 3;
}
