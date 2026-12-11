/* Original diagnostic emitter. No interpreter, imported assembler or assets. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct emitter { uint8_t bytes[512]; size_t size; int failed; } emitter;
static void word(emitter *e, uint32_t n)
{
    if(e->size>sizeof(e->bytes)-2 || n>65535) { e->failed=1; return; }
    e->bytes[e->size++]=(uint8_t)(n>>8); e->bytes[e->size++]=(uint8_t)n;
}
static void longword(emitter *e, uint32_t n) { word(e,n>>16); word(e,n&65535); }
static void branch(emitter *e, size_t op, size_t target)
{
    size_t distance;
    uint32_t displacement;
    if(op>e->size || e->size-op<4 || target>e->size || (op&1) || (target&1)) { e->failed=1; return; }
    if(target>=op+2) {
        distance=target-(op+2); if(distance>32767) { e->failed=1; return; }
        displacement=(uint32_t)distance;
    } else {
        distance=op+2-target; if(distance>32768) { e->failed=1; return; }
        displacement=(0x10000u-(uint32_t)distance)&65535;
    }
    e->bytes[op+2]=(uint8_t)(displacement>>8); e->bytes[op+3]=(uint8_t)displacement;
}
static int number(const char *s, uint32_t *out)
{
    uint32_t n=0; size_t i;
    if(!s[0]) return 0;
    for(i=0;s[i];++i) {
        if(i>=3 || s[i]<'0' || s[i]>'9') return 0;
        n=n*10+(uint32_t)(s[i]-'0');
    }
    if(n>127) return 0;
    *out=n; return 1;
}
static void cpu(emitter *e, uint32_t immediate)
{
    size_t conditional, failure;
    word(e,0x7000|immediate); word(e,0x5280); /* MOVEQ; ADDQ.L #1 */
    word(e,0x0c80); longword(e,immediate+1);
    conditional=e->size; word(e,0x6600); word(e,0);
    word(e,0x23c0); longword(e,0x1800);
    word(e,0x4e72); word(e,0x2700);
    failure=e->size; word(e,0x4afc); /* explicit fault if comparison fails */
    branch(e,conditional,failure);
}
static void move_word(emitter *e, uint32_t value, uint32_t address)
{ word(e,0x33fc); word(e,value); longword(e,address); }
static void move_long(emitter *e, uint32_t value, uint32_t address)
{ word(e,0x23fc); longword(e,value); longword(e,address); }
static void timer(emitter *e, uint32_t divisor)
{
    move_long(e,0x1040,0x100);
    move_word(e,1,0xf00052); move_word(e,8,0xf000e0); move_word(e,divisor,0xf00050);
    word(e,0x4e72); word(e,0x2000);
    move_long(e,0xc0de0001,0x1804); word(e,0x4e72); word(e,0x2700);
    while(e->size<0x40) word(e,0x4e71);
    move_long(e,0x12345675+divisor,0x1800);
    move_word(e,0,0xf00050); move_word(e,0x800,0xf000e0); move_word(e,0,0xf000e2);
    word(e,0x4e73);
}
int main(int argc, char **argv)
{
    emitter e={{0},0,0}, header={{0},0,0}; uint32_t immediate=127;
    FILE *f; int okay;
    if(argc==2 && !strcmp(argv[1],"--self-test")) {
        e.size=sizeof(e.bytes); word(&e,1); if(!e.failed) return 1;
        e.size=0; e.failed=0; word(&e,65536); if(!e.failed) return 1;
        e.size=4; e.failed=0; branch(&e,0,5); if(!e.failed) return 1;
        e.failed=0; branch(&e,0,0); if(e.failed || e.bytes[2]!=0xff || e.bytes[3]!=0xfe) return 1;
        return 0;
    }
    if((argc!=3 && argc!=4) || (strcmp(argv[1],"cpu") && strcmp(argv[1],"timer")) || (argc==4 && !number(argv[3],&immediate))) return 2;
    if(!strcmp(argv[1],"timer")) timer(&e,argc==4 ? immediate : 3);
    else cpu(&e,immediate);
    if(e.failed || !e.size) return 3;
    longword(&header,0x4a474431); word(&header,1); word(&header,32);
    longword(&header,1); longword(&header,0x1000); longword(&header,0x1000);
    longword(&header,0x200000); longword(&header,(uint32_t)e.size); longword(&header,0);
    f=fopen(argv[2],"wb"); if(!f) return 3;
    okay=fwrite(header.bytes,1,header.size,f)==header.size && fwrite(e.bytes,1,e.size,f)==e.size;
    if(fclose(f)) okay=0;
    return okay ? 0 : 3;
}
