#include "cpu.h"

int jw_bus_read(const jw_machine *machine, const jw_state *candidate, uint32_t address, uint32_t width, uint32_t *value)
{
    if (mem_extent(address, width)) {
        *value = mem_read(machine, address, width);
        return 1;
    }
#ifdef JW_TEST_FLAT_BUS
    (void)candidate; (void)value;
    return 0;
#else
    if (width == 2 && address == 0xf000e0) { *value = (machine->state.tom.pending ? 8u : 0u) | (machine->state.tom.object_pending ? 4u : 0u); return 1; }
    return jw_devices_read(machine, candidate, address, width, value);
#endif
}
int jw_bus_writable(const jw_machine *machine, uint32_t address, uint32_t width, uint32_t value)
{
#ifdef JW_TEST_FLAT_BUS
    (void)machine; (void)value;
    return mem_extent(address, width);
#else
    if (mem_extent(address, width)) return 1;
    if (width != 2) return jw_devices_writable(machine,address,width,value);
    if (address == 0xf00050 || address == 0xf00052 || address == 0xf000e2) return 1;
    if (address == 0xf000e0) return !(value & ~UINT32_C(0x0c0c));
    return jw_devices_writable(machine, address, width, value);
#endif
}
void jw_move_flags(jw_state *s, uint32_t value, uint32_t sign)
{
    s->sr = (s->sr & ~UINT32_C(15)) | (value == 0 ? 4u : 0u) | (value & sign ? 8u : 0u);
}
void jw_arithmetic_flags(jw_state *s, uint32_t a, uint32_t b, uint32_t result, uint32_t mask, int subtract)
{
    uint32_t sign = (mask >> 1)+1, carry, overflow;
    a &= mask; b &= mask; result &= mask;
    carry = subtract ? a < b : b > mask-a;
    overflow = (subtract ? ((a ^ b) & (a ^ result)) : (~(a ^ b) & (a ^ result))) & sign;
    s->sr = (s->sr & ~UINT32_C(15)) | (result == 0 ? 4u : 0u) |
        (result & sign ? 8u : 0u) | (overflow ? 2u : 0u) | carry;
    if (!subtract) s->sr = (s->sr & ~UINT32_C(16)) | (carry ? 16u : 0u);
}
static uint32_t sign_extend_word(uint32_t value)
{
    value &= 65535;
    return value & 0x8000 ? value | UINT32_C(0xffff0000) : value;
}
static uint32_t *address_register(jw_state *s, uint32_t n) { return n==7 ? &s->sp : &s->a[n]; }
/* SUB, SUBQ and NEG copy the borrow into X; CMP keeps X. */
static uint32_t subtract_extend(jw_state *s, uint32_t a, uint32_t b, uint32_t mask)
{
    uint32_t v=(a-b)&mask;
    jw_arithmetic_flags(s,a,b,v,mask,1);
    s->sr=(s->sr&~UINT32_C(16))|((s->sr&1) ? 16u : 0u);
    return v;
}
static uint32_t add_extend(jw_state *s, uint32_t a, uint32_t b, uint32_t mask)
{
    uint32_t v=(a+b)&mask;
    jw_arithmetic_flags(s,a,b,v,mask,0);
    return v;
}

/* Effective addresses used by MOVE: the mode field, with mode 7 split by its
 * register field. */
enum { EA_DN, EA_AN, EA_IND, EA_POST, EA_PRE, EA_DISP, EA_ABSL = 8, EA_IMM = 11 };
/* One row per accepted (size, source, destination). `a7` marks the pairs of the
 * pinned image, which take A7 as an ordinary operand. The other rows are older
 * forms and keep their A0-A6 limit. */
static const struct { uint8_t size, source, destination, a7; } moves[] = {
    {1,EA_DN,EA_DN,0}, {1,EA_IND,EA_DN,0}, {1,EA_POST,EA_DN,0}, {1,EA_IMM,EA_DN,0},
    {1,EA_DN,EA_IND,0}, {1,EA_DN,EA_POST,0}, {1,EA_DISP,EA_POST,1},
    {2,EA_DN,EA_DN,0}, {2,EA_IND,EA_DN,0}, {2,EA_POST,EA_DN,0}, {2,EA_IMM,EA_DN,0},
    {2,EA_DN,EA_IND,0}, {2,EA_DN,EA_POST,1}, {2,EA_DN,EA_ABSL,0}, {2,EA_DISP,EA_DN,1},
    {2,EA_IMM,EA_AN,1},
    {4,EA_DN,EA_DN,0}, {4,EA_AN,EA_DN,1}, {4,EA_IND,EA_DN,1}, {4,EA_POST,EA_DN,1},
    {4,EA_DISP,EA_DN,1}, {4,EA_IMM,EA_DN,0},
    {4,EA_DN,EA_IND,1}, {4,EA_DN,EA_POST,0}, {4,EA_DN,EA_PRE,1}, {4,EA_DN,EA_DISP,1},
    {4,EA_AN,EA_POST,1}, {4,EA_AN,EA_PRE,1}, {4,EA_AN,EA_DISP,1},
    {4,EA_DN,EA_AN,1}, {4,EA_AN,EA_AN,1},
};
/* MOVE and MOVEA. The source, including its extension words and register
 * update, is complete before the destination is formed. s->pc points at the
 * next extension word. */
static int move_step(const jw_machine *m, jw_state *s, uint32_t op,
                     uint32_t *address, jw_writes *writes)
{
    uint32_t size=(op>>12)==1 ? 1u : (op>>12)==3 ? 2u : 4u;
    uint32_t mask=size==1 ? 255u : size==2 ? 65535u : UINT32_MAX;
    uint32_t r=op&7,n=(op>>9)&7,mode=(op>>3)&7,dmode=(op>>6)&7,v;
    uint32_t source=mode<7 ? mode : 7+r,destination=dmode<7 ? dmode : 7+n;
    size_t i;
    for (i=0;i<sizeof(moves)/sizeof(moves[0]);++i)
        if (moves[i].size==size && moves[i].source==source && moves[i].destination==destination) break;
    if (i==sizeof(moves)/sizeof(moves[0])) return 0;
    if (!moves[i].a7 && ((source>=EA_AN && source<=EA_DISP && r==7) ||
                         (destination>=EA_AN && destination<=EA_DISP && n==7))) return 0;
    if (source==EA_DN) v=s->d[r]&mask;
    else if (source==EA_AN) v=*address_register(s,r)&mask;
    else if (source==EA_IMM) {
        uint32_t extension=size==1 ? 2u : size;
        *address=s->pc;
        if (!mem_extent(*address,extension)) return -1;
        v=mem_read(m,*address,extension)&mask;
        s->pc+=extension;
    } else {
        uint32_t *a=address_register(s,r);
        *address=*a;
        if (source==EA_DISP) {
            *address=s->pc;
            if (!mem_extent(*address,2)) return -1;
            *address=*a+sign_extend_word(mem_read(m,*address,2));
            s->pc+=2;
        }
        if (!jw_bus_read(m,s,*address,size,&v)) return -1;
        /* Byte steps keep A7 even. */
        if (source==EA_POST) *a+=size==1 && r==7 ? 2u : size;
    }
    if (destination==EA_AN) {
        /* MOVEA sign-extends a word and leaves the condition codes. */
        *address_register(s,n)=size==2 ? sign_extend_word(v) : v;
        return 1;
    }
    if (destination==EA_DN) s->d[n]=(s->d[n]&~mask)|v;
    else {
        uint32_t *a=address_register(s,n),step=size==1 && n==7 ? 2u : size,target;
        if (destination==EA_ABSL) {
            *address=s->pc;
            if (!mem_extent(*address,4)) return -1;
            target=mem_read(m,*address,4);s->pc+=4;
        } else if (destination==EA_DISP) {
            *address=s->pc;
            if (!mem_extent(*address,2)) return -1;
            target=*a+sign_extend_word(mem_read(m,*address,2));s->pc+=2;
        } else {
            if (destination==EA_PRE) *a-=step;
            target=*a;
            if (destination==EA_POST) *a+=step;
        }
        *address=target;
        if (!jw_bus_writable(m,*address,size,v)) return -1;
        jw_writes_add(writes,*address,size,v);
    }
    jw_move_flags(s,v,(mask>>1)+1);
    return 1;
}
/* The index value of a brief extension word; bits 10-8 are ignored. */
static uint32_t brief_offset(jw_state *s, uint32_t extension)
{
    uint32_t n=(extension>>12)&7,x=extension&0x8000 ? *address_register(s,n) : s->d[n];
    uint32_t displacement=extension&255;
    if (!(extension&0x800)) x=sign_extend_word(x);
    if (displacement&128) displacement|=UINT32_C(0xffffff00);
    return x+displacement;
}
/* MOVEM.L registers to -(An). The mask runs from A7 (bit 0) to D0 (bit 15) and
 * the base keeps its initial value until the last store is staged. Every
 * transfer requires RAM. */
static int movem_push(jw_state *s, uint32_t mask, uint32_t base,
                      uint32_t *address, jw_writes *writes)
{
    uint32_t *a=address_register(s,base),cursor=*a,i;
    for (i=0;i<16;++i) {
        if (!(mask&(1u<<i))) continue;
        cursor-=4;*address=cursor;
        if (!mem_extent(cursor,4)) return -1;
        jw_writes_add(writes,cursor,4,i<8 ? *address_register(s,7-i) : s->d[15-i]);
    }
    *a=cursor;
    return 1;
}
/* MOVEM.L (An)+ to registers. The mask runs from D0 (bit 0) to A7 (bit 15); the
 * base ends at the final address even when it is loaded too. */
static int movem_pop(const jw_machine *m, jw_state *s, uint32_t mask, uint32_t base,
                     uint32_t *address)
{
    uint32_t cursor=*address_register(s,base),i;
    for (i=0;i<16;++i) {
        uint32_t v;
        if (!(mask&(1u<<i))) continue;
        *address=cursor;
        if (!mem_extent(cursor,4)) return -1;
        v=mem_read(m,cursor,4);cursor+=4;
        if (i<8) s->d[i]=v;
        else *address_register(s,i-8)=v;
    }
    *address_register(s,base)=cursor;
    return 1;
}
/* <ea>,Rn forms. `opcode` is the line and operation mode; bit n of `modes`
 * accepts source mode n. */
static const struct { uint16_t opcode; uint8_t modes; } register_forms[] = {
    {0xd040,1<<EA_DN},                                             /* ADD.W */
    {0xd080,1<<EA_DN|1<<EA_AN|1<<EA_IND|1<<EA_DISP},               /* ADD.L */
    {0xd1c0,1<<EA_DN|1<<EA_AN},                                    /* ADDA.L */
    {0x9080,1<<EA_DN|1<<EA_AN},                                    /* SUB.L */
    {0x91c0,1<<EA_DN|1<<EA_AN},                                    /* SUBA.L */
    {0xb080,1<<EA_AN|1<<EA_DISP},                                  /* CMP.L */
    {0xb1c0,1<<EA_AN},                                             /* CMPA.L */
    {0xc080,1<<EA_DN|1<<EA_DISP},                                  /* AND.L */
    {0xc0c0,1<<EA_DN|1<<EA_DISP},                                  /* MULU.W */
    {0x80c0,1<<EA_DN},                                             /* DIVU.W */
};
/* DIVU.W Dn,Dn. A zero divisor faults before any host division. On overflow Dn
 * is unchanged, N and V are set and Z and C are cleared. */
static int divide_unsigned(jw_state *s, uint32_t n, uint32_t divisor,
                           uint32_t *address, jw_fault *fault_kind)
{
    uint32_t dividend=s->d[n],quotient;
    if (!divisor) {
        *address=s->pc-2;*fault_kind=JW_FAULT_DIVIDE_BY_ZERO;
        return -1;
    }
    if ((dividend>>16)>=divisor) {
        s->sr=(s->sr&~UINT32_C(15))|8u|2u;
        return 1;
    }
    quotient=dividend/divisor;
    s->d[n]=(dividend%divisor)<<16|quotient;
    jw_move_flags(s,quotient,0x8000);
    return 1;
}
static int register_step(const jw_machine *m, jw_state *s, uint32_t op,
                         uint32_t *address, jw_fault *fault_kind)
{
    uint32_t form=op&0xf1c0,n=(op>>9)&7,r=op&7,mode=(op>>3)&7,v;
    /* ADD.W, MULU.W and DIVU.W read a word source. */
    uint32_t size=(form&0x01c0)==0x0040 || (form&0x01c0)==0x00c0 ? 2u : 4u;
    uint32_t mask=size==2 ? 65535u : UINT32_MAX;
    size_t i;
    for (i=0;i<sizeof(register_forms)/sizeof(register_forms[0]);++i)
        if (register_forms[i].opcode==form && (register_forms[i].modes>>mode&1)) break;
    if (i==sizeof(register_forms)/sizeof(register_forms[0])) return 0;
    if (mode==EA_DN) v=s->d[r]&mask;
    else if (mode==EA_AN) v=*address_register(s,r)&mask;
    else {
        *address=*address_register(s,r);
        if (mode==EA_DISP) {
            *address=s->pc;
            if (!mem_extent(*address,2)) return -1;
            *address=*address_register(s,r)+sign_extend_word(mem_read(m,*address,2));
            s->pc+=2;
        }
        if (!jw_bus_read(m,s,*address,size,&v)) return -1;
    }
    switch (form) {
    case 0xd040: case 0xd080:
        s->d[n]=(s->d[n]&~mask)|add_extend(s,s->d[n],v,mask);break;
    case 0xd1c0: *address_register(s,n)+=v;break;
    case 0x9080: s->d[n]=subtract_extend(s,s->d[n],v,mask);break;
    case 0x91c0: *address_register(s,n)-=v;break;
    case 0xb080: jw_arithmetic_flags(s,s->d[n],v,s->d[n]-v,mask,1);break;
    case 0xc080: s->d[n]&=v;jw_move_flags(s,s->d[n],UINT32_C(0x80000000));break;
    case 0xc0c0:
        s->d[n]=(s->d[n]&UINT32_C(0xffff))*v;
        jw_move_flags(s,s->d[n],UINT32_C(0x80000000));break;
    case 0x80c0: return divide_unsigned(s,n,v,address,fault_kind);
    default: {
        uint32_t a=*address_register(s,n);
        jw_arithmetic_flags(s,a,v,a-v,mask,1);break;
    }
    }
    return 1;
}
/* ASR, LSR and LSL.L by immediate; a count field of zero means eight. C and X
 * take the last bit shifted out and V is cleared. */
static void shift_long(jw_state *s, uint32_t op)
{
    uint32_t r=op&7,count=(op>>9)&7,v=s->d[r],result,carry;
    if (!count) count=8;
    if (op&0x100) {
        carry=(v>>(32-count))&1;result=v<<count;
    } else {
        carry=(v>>(count-1))&1;result=v>>count;
        if (!(op&8) && (v&UINT32_C(0x80000000))) result|=~(UINT32_MAX>>count);
    }
    s->d[r]=result;
    jw_move_flags(s,result,UINT32_C(0x80000000));
    s->sr=(s->sr&~UINT32_C(16))|(carry ? 17u : 0u);
}
int jw_development_step(const jw_machine *m, jw_state *s, uint32_t op,
                        uint32_t *address, jw_writes *writes, jw_fault *fault_kind)
{
    uint32_t pc=s->pc-2,group=op>>12,n=(op>>9)&7,r=op&7,mode=(op>>3)&7;
    *fault_kind=JW_FAULT_ADDRESS;
    if (group>=1 && group<=3) {
        int moved=move_step(m,s,op,address,writes);
        if (moved<=0) return moved;
    } else if ((op&0xf1ff)==0x41f9 || (op&0xf1f8)==0x41e8 || (op&0xf1f8)==0x41f0) {
        /* LEA abs.L, d16(An) and d8(An,Xn). */
        uint32_t v;
        *address=pc+2;
        if (mode==7) {
            if (!mem_extent(*address,4)) return -1;
            v=mem_read(m,*address,4);s->pc+=4;
        } else {
            if (!mem_extent(*address,2)) return -1;
            v=mem_read(m,*address,2);
            v=*address_register(s,r)+(mode==5 ? sign_extend_word(v) : brief_offset(s,v));
            s->pc+=2;
        }
        *address_register(s,n)=v;
    } else if ((op&0xfff8)==0x4240) {
        s->d[r]&=UINT32_C(0xffff0000);
        jw_move_flags(s,0,0x8000);
    } else if ((op&0xfff8)==0x42a0) {
        /* CLR.L -(An). The store requires RAM. */
        uint32_t *a=address_register(s,r);
        *a-=4;*address=*a;
        if (!mem_extent(*address,4)) return -1;
        jw_writes_add(writes,*address,4,0);
        jw_move_flags(s,0,UINT32_C(0x80000000));
    } else if ((op&0xfff8)==0x4840) {
        uint32_t v=(s->d[r]<<16)|(s->d[r]>>16);
        s->d[r]=v;
        jw_move_flags(s,v,UINT32_C(0x80000000));
    } else if ((op&0xfff8)==0x4880 || (op&0xfff8)==0x48c0) {
        /* EXT.W (0x4880) and EXT.L (0x48c0) on Dn only; every other mode of
         * these opcodes is MOVEM and keeps faulting. */
        if (op&0x40) {
            s->d[r]=sign_extend_word(s->d[r]);
            jw_move_flags(s,s->d[r],UINT32_C(0x80000000));
        } else {
            const uint32_t v=(s->d[r]&0x80u) ? (s->d[r]&0xffu)|0xff00u : s->d[r]&0xffu;
            s->d[r]=(s->d[r]&UINT32_C(0xffff0000))|v;
            jw_move_flags(s,v,0x8000);
        }
    } else if ((op&0xf1f8)==0x5140 || (op&0xf1f8)==0x5180) {
        uint32_t q=n ? n : 8u,mask=(op&0x80) ? UINT32_MAX : 65535u;
        s->d[r]=(s->d[r]&~mask)|subtract_extend(s,s->d[r],q,mask);
    } else if ((op&0xf1f8)==0x5088 || (op&0xf1f8)==0x5188) {
        uint32_t q=n ? n : 8u,*a=address_register(s,r);
        *a=(op&0x100) ? *a-q : *a+q;
    } else if ((op&0xf1ff)==0x50b9) {
        /* ADDQ.L abs.L reads and writes RAM only. */
        uint32_t q=n ? n : 8u,v;
        *address=pc+2;if (!mem_extent(*address,4)) return -1;
        *address=mem_read(m,*address,4);s->pc+=4;
        if (!mem_extent(*address,4)) return -1;
        v=add_extend(s,mem_read(m,*address,4),q,UINT32_MAX);
        jw_writes_add(writes,*address,4,v);
    } else if ((op&0xfff8)==0x0640 || (op&0xfff8)==0x0680) {
        uint32_t size=(op&0x80) ? 4u : 2u,mask=size==2 ? 65535u : UINT32_MAX,v;
        *address=pc+2;if (!mem_extent(*address,size)) return -1;
        v=mem_read(m,*address,size);s->pc+=size;
        s->d[r]=(s->d[r]&~mask)|add_extend(s,s->d[r],v,mask);
    } else if ((op&0xfff8)==0x4400 || (op&0xfff8)==0x4480) {
        uint32_t mask=(op&0x80) ? UINT32_MAX : 255u;
        s->d[r]=(s->d[r]&~mask)|subtract_extend(s,0,s->d[r],mask);
    } else if ((op&0xfff8)==0x0280) {
        uint32_t v;
        *address=pc+2;if (!mem_extent(*address,4)) return -1;
        v=s->d[r]&mem_read(m,*address,4);s->d[r]=v;s->pc+=4;
        jw_move_flags(s,v,UINT32_C(0x80000000));
    } else if ((op&0xfff8)==0x4600) {
        uint32_t v=~s->d[r]&255;
        s->d[r]=(s->d[r]&~UINT32_C(255))|v;
        jw_move_flags(s,v,0x80);
    } else if ((op&0xfff8)==0x4a00) {
        jw_move_flags(s,s->d[r]&255,0x80);
    } else if ((op&0xfff8)==0x4a40) {
        jw_move_flags(s,s->d[r]&65535,0x8000);
    } else if ((op&0xfff8)==0x0800) {
        /* BTST #imm,Dn: only Z changes. */
        uint32_t bit;
        *address=pc+2;if (!mem_extent(*address,2)) return -1;
        bit=mem_read(m,*address,2)&31;s->pc+=2;
        s->sr=(s->sr&~UINT32_C(4))|((s->d[r]>>bit)&1 ? 0u : 4u);
    } else if ((op&0xf1f8)==0xe080 || (op&0xf1f8)==0xe088 || (op&0xf1f8)==0xe188) {
        shift_long(s,op);
    } else if (group==8 || group==9 || group==11 || group==12 || group==13) {
        int done=register_step(m,s,op,address,fault_kind);
        if (done<=0) return done;
    } else if ((op&0xfff8)==0x0240) {
        uint32_t v;
        *address=pc+2;if (!mem_extent(*address,2)) return -1;
        v=(s->d[r]&mem_read(m,*address,2))&65535;
        s->d[r]=(s->d[r]&UINT32_C(0xffff0000))|v;
        jw_move_flags(s,v,0x8000);s->pc+=2;
    } else if ((op&0xfff8)==0x51c8) {
        uint32_t displacement,v=(s->d[r]-1)&65535;
        *address=pc+2;if (!mem_extent(*address,2)) return -1;
        displacement=mem_read(m,*address,2);
        if (displacement&0x8000) displacement|=UINT32_C(0xffff0000);
        s->d[r]=(s->d[r]&UINT32_C(0xffff0000))|v;
        s->pc=v==65535 ? pc+4 : pc+2+displacement;
    } else if (op==0x4878 || op==0x4879) {
        /* PEA abs.W (sign-extended) and abs.L. The push requires RAM. */
        uint32_t size=op==0x4879 ? 4u : 2u,v;
        *address=pc+2;if (!mem_extent(*address,size)) return -1;
        v=mem_read(m,*address,size);
        if (size==2 && (v&0x8000)) v|=UINT32_C(0xffff0000);
        s->pc+=size;s->sp-=4;
        *address=s->sp;if (!mem_extent(*address,4)) return -1;
        jw_writes_add(writes,*address,4,v);
    } else if ((op&0xfff8)==0x48e0 || (op&0xfff8)==0x4cd8) {
        uint32_t mask;
        int moved;
        *address=pc+2;if (!mem_extent(*address,2)) return -1;
        mask=mem_read(m,*address,2);s->pc+=2;
        moved=op&0x0400 ? movem_pop(m,s,mask,r,address) : movem_push(s,mask,r,address,writes);
        if (moved<0) return -1;
    } else if ((op&0xfff8)==0x4e90 || op==0x4eb9) {
        /* JSR (An) and abs.L: the target is taken before the push. */
        uint32_t target;
        if (op==0x4eb9) {
            *address=pc+2;if (!mem_extent(*address,4)) return -1;
            target=mem_read(m,*address,4);s->pc+=4;
        } else target=*address_register(s,r);
        s->sp-=4;*address=s->sp;
        if (!mem_extent(*address,4)) return -1;
        jw_writes_add(writes,*address,4,s->pc);
        s->pc=target;
    } else if (op==0x4e75) {
        *address=s->sp;if (!mem_extent(*address,4)) return -1;
        s->pc=mem_read(m,*address,4);s->sp+=4;
    } else if (op==0x46fc) {
        /* MOVE #imm,SR: unimplemented bits read as zero; trace and user mode
         * stay unsupported. */
        uint32_t v;
        *address=pc+2;if (!mem_extent(*address,2)) return -1;
        v=mem_read(m,*address,2)&JW_SR_IMPLEMENTED;
        if ((v&0x2000)==0 || (v&0x8000)) {*fault_kind=JW_FAULT_STATUS;return -1;}
        s->sr=v;s->pc+=2;
    } else if (group==6) {
        uint32_t condition=(op>>8)&15,displacement=op&255;
        int taken, less = ((s->sr&8)!=0) != ((s->sr&2)!=0);
        /* BPL is taken only in its byte form. */
        if ((condition<2 || condition>7 || condition==6) && condition<12 &&
            !(condition==10 && displacement)) return 0;
        if (!displacement) {
            *address=pc+2;if (!mem_extent(*address,2)) return -1;
            displacement=mem_read(m,*address,2);
            if (displacement&0x8000) displacement|=UINT32_C(0xffff0000);
            s->pc=pc+4;
        } else if (displacement&128) displacement|=UINT32_C(0xffffff00);
        switch (condition) {
        case 2: taken=!(s->sr&5);break;
        case 3: taken=(s->sr&5)!=0;break;
        case 4: taken=!(s->sr&1);break;
        case 5: taken=(s->sr&1)!=0;break;
        case 7: taken=(s->sr&4)!=0;break;
        case 10: taken=!(s->sr&8);break;
        case 12: taken=!less;break;
        case 13: taken=less;break;
        case 14: taken=!(s->sr&4) && !less;break;
        default: taken=(s->sr&4)!=0 || less;break;
        }
        if (taken) s->pc=pc+2+displacement;
    } else return 0;
    /* A newly supported instruction validates its successor before any write;
     * the old profile's historic end-of-arena behavior remains unchanged. */
    if (!mem_extent(s->pc,2)) {*address=s->pc;return -1;}
    return 1;
}
