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
int jw_development_step(const jw_machine *m, jw_state *s, uint32_t op,
                        uint32_t *address, jw_writes *writes, jw_fault *fault_kind)
{
    uint32_t pc=s->pc-2,group=op>>12,n=(op>>9)&7,r=op&7,mode=(op>>3)&7;
    *fault_kind=JW_FAULT_ADDRESS;
    if (group>=1 && group<=3) {
        uint32_t size=group==1 ? 1u : group==3 ? 2u : 4u;
        uint32_t mask=size==1 ? 255u : size==2 ? 65535u : UINT32_MAX;
        uint32_t dest=(op>>6)&7,v;
        /* Only Dn↔Dn, #imm→Dn and Dn↔(An)/(An)+; no memory-copy,
         * MOVEA, A7 alias, index, displacement or absolute expansion. */
        if (dest==0) {
            if (mode==0) v=s->d[r]&mask;
            else if ((mode==2 || mode==3) && r<7) {
                *address=s->a[r];
                if (!jw_bus_read(m,s,*address,size,&v)) return -1;
                if (mode==3) s->a[r]+=size;
            } else if (mode==7 && r==4) {
                uint32_t extension=size==1 ? 2u : size;
                *address=pc+2;
                if (!mem_extent(*address,extension)) return -1;
                v=mem_read(m,*address,size==4 ? 4u : 2u)&mask;
                s->pc+=extension;
            } else return 0;
            s->d[n]=(s->d[n]&~mask)|v;
        } else if ((dest==2 || dest==3) && n<7 && mode==0) {
            v=s->d[r]&mask;*address=s->a[n];
            if (!jw_bus_writable(m,*address,size,v)) return -1;
            jw_writes_add(writes,*address,size,v);
            if (dest==3) s->a[n]+=size;
        } else return 0;
        jw_move_flags(s,v,(mask>>1)+1);
    } else if (((op&0xf1ff)==0x41f9 || (op&0xf1f8)==0x41e8) && n<7) {
        uint32_t v;
        *address=pc+2;
        if ((op&0x3f)==0x39) {
            if (!mem_extent(*address,4)) return -1;
            v=mem_read(m,*address,4);s->pc+=4;
        } else {
            if (r==7) return 0;
            if (!mem_extent(*address,2)) return -1;
            v=mem_read(m,*address,2);
            if (v&0x8000) v|=UINT32_C(0xffff0000);
            v+=s->a[r];s->pc+=2;
        }
        s->a[n]=v;
    } else if ((op&0xf1f8)==0x5140 || (op&0xf1f8)==0x5180) {
        uint32_t q=n ? n : 8u,mask=(op&0x80) ? UINT32_MAX : 65535u,old=s->d[r],v=(old-q)&mask;
        s->d[r]=(old&~mask)|v;jw_arithmetic_flags(s,old,q,v,mask,1);
        /* SUBQ copies borrow into X; CMPI deliberately preserves X. */
        s->sr=(s->sr&~UINT32_C(16))|((s->sr&1) ? 16u : 0u);
    } else if (((op&0xf1f8)==0x5088 || (op&0xf1f8)==0x5188) && r<7) {
        uint32_t q=n ? n : 8u;
        s->a[r]=(op&0x100) ? s->a[r]-q : s->a[r]+q;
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
    } else if (group==6) {
        uint32_t condition=(op>>8)&15,displacement=op&255;
        int taken, less = ((s->sr&8)!=0) != ((s->sr&2)!=0);
        if ((condition<2 || condition>7 || condition==6) && condition<12) return 0;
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
