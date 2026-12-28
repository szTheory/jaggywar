#include "cpu.h"
#include "cpu_operand.h"

#ifndef JW_TEST_FLAT_BUS
/* The cartridge EEPROM strobes, present on every machine of the TOM
 * development profile: a word access to one is a serial clock, to the other a
 * chip-select pulse. */
#define JW_EEPROM_CLOCK UINT32_C(0xf14800)
#define JW_EEPROM_SELECT UINT32_C(0xf15000)
#define JW_EEPROM_END UINT32_C(0xf16000)

static int has_eeprom(const jw_machine *machine)
{ return machine->profile_id == JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM; }

static int eeprom_address(const jw_machine *machine, uint32_t address)
{ return has_eeprom(machine) && address >= JW_EEPROM_CLOCK && address < JW_EEPROM_END; }

static jw_eeprom *staged_eeprom(const jw_machine *machine, jw_writes *writes)
{
    if (!writes->eeprom_used) {
        writes->eeprom = machine->devices.eeprom;
        writes->eeprom_used = 1;
    }
    return &writes->eeprom;
}
/* `data` is the written word, or NULL for a read. Returns 0 to refuse. */
static int eeprom_strobe(const jw_machine *machine, jw_writes *writes, uint32_t address, uint32_t width,
                         const uint32_t *data)
{
    jw_eeprom *chip;
    if (width != 2 || (address != JW_EEPROM_CLOCK && address != JW_EEPROM_SELECT)) return 0;
    chip = staged_eeprom(machine, writes);
    if (address == JW_EEPROM_SELECT) {
        jw_eeprom_pulse(chip);
        return 1;
    }
    return data ? jw_eeprom_clock_write(chip, machine->eeprom_cells, *data & 1u) : jw_eeprom_clock_read(chip);
}
#endif

int jw_bus_read(const jw_machine *machine, const jw_state *candidate, jw_writes *writes, uint32_t address,
                uint32_t width, uint32_t *value)
{
    if (mem_read_extent(machine, address, width)) {
        *value = mem_read(machine, address, width);
        return 1;
    }
#ifdef JW_TEST_FLAT_BUS
    (void)candidate; (void)value;
    writes->access = JW_ACCESS_READ; writes->access_width = width;
    return 0;
#else
    if (width == 2 && address == 0xf000e0) {
        *value = (machine->state.tom.pending ? 8u : 0u) |
            (machine->state.tom.object_pending ? 4u : 0u) |
            (machine->profile_id == JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM && machine->devices.vi_pending ? 1u : 0u);
        return 1;
    }
    if (eeprom_address(machine, address)) {
        *value = 0;
        if (!eeprom_strobe(machine, writes, address, width, NULL)) {
            writes->access = JW_ACCESS_READ; writes->access_width = width;
            return 0;
        }
        return 1;
    }
    if (!jw_devices_read(machine, candidate, address, width, value)) {
        writes->access = JW_ACCESS_READ; writes->access_width = width;
        return 0;
    }
    /* A cartridge's EEPROM drives bit 0 of the JOYSTICK word. A width-2 read
     * returns that word alone; a width-4 read returns (JOYSTICK << 16) | JOYBUTS,
     * so the bit is at 16 there and bit 0 would be JOYBUTS bit 0 (Pause). */
    if (has_eeprom(machine) && address == 0xf14000) {
        const uint32_t bit = width == 4 ? (UINT32_C(1) << 16) : UINT32_C(1);
        const uint32_t data = jw_eeprom_do(writes->eeprom_used ? &writes->eeprom : &machine->devices.eeprom);
        *value = (*value & ~bit) | (data ? bit : 0u);
    }
    return 1;
#endif
}
int jw_bus_writable(const jw_machine *machine, jw_writes *writes, uint32_t address, uint32_t width,
                    uint32_t value)
{
#ifdef JW_TEST_FLAT_BUS
    (void)machine; (void)value;
    if (mem_extent(address, width)) return 1;
    writes->access = JW_ACCESS_WRITE; writes->access_width = width;
    return 0;
#else
    if (mem_extent(address, width)) return 1;
    if (eeprom_address(machine, address)) {
        if (eeprom_strobe(machine, writes, address, width, &value)) return 1;
        writes->access = JW_ACCESS_WRITE; writes->access_width = width;
        return 0;
    }
    if (width != 2) {
        if (jw_devices_writable(machine,address,width,value)) return 1;
        writes->access = JW_ACCESS_WRITE; writes->access_width = width;
        return 0;
    }
    if (address == 0xf00050 || address == 0xf00052 || address == 0xf000e2) return 1;
    if (address == 0xf000e0) {
        uint32_t mask = machine->profile_id == JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM ? UINT32_C(0x0d0d) : UINT32_C(0x0c0c);
        if (!(value & ~mask)) return 1;
        writes->access = JW_ACCESS_WRITE; writes->access_width = width;
        return 0;
    }
    if (jw_devices_writable(machine, address, width, value)) return 1;
    writes->access = JW_ACCESS_WRITE; writes->access_width = width;
    return 0;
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
enum { EA_DN, EA_AN, EA_IND, EA_POST, EA_PRE, EA_DISP, EA_INDEX, EA_ABSW, EA_ABSL,
       EA_PCDISP, EA_PCINDEX, EA_IMM };
/* One row per accepted (size, source, destination). `a7` marks forms
 * which take A7 as an ordinary operand. The other rows are older
 * forms and keep their A0-A6 limit. */
static const struct { uint8_t size, source, destination, a7; } moves[] = {
    {1,EA_DN,EA_DN,0}, {1,EA_IND,EA_DN,0}, {1,EA_POST,EA_DN,0}, {1,EA_IMM,EA_DN,0},
    {1,EA_PRE,EA_DN,1}, {1,EA_DISP,EA_DN,1}, {1,EA_PCINDEX,EA_DN,1},
    {1,EA_DN,EA_IND,0}, {1,EA_DN,EA_POST,0}, {1,EA_DN,EA_DISP,1}, {1,EA_DISP,EA_POST,1}, {1,EA_POST,EA_POST,1},
    {2,EA_DN,EA_DN,0}, {2,EA_IND,EA_DN,0}, {2,EA_POST,EA_DN,1}, {2,EA_IMM,EA_DN,0},
    {2,EA_DN,EA_IND,0}, {2,EA_DN,EA_POST,1}, {2,EA_DN,EA_PRE,1}, {2,EA_DN,EA_DISP,1}, {2,EA_DN,EA_ABSL,0}, {2,EA_DISP,EA_DN,1},
    {2,EA_POST,EA_POST,1}, {2,EA_PRE,EA_POST,1},
    {2,EA_IMM,EA_AN,1}, {2,EA_IMM,EA_DISP,1},
    {4,EA_DN,EA_DN,0}, {4,EA_AN,EA_DN,1}, {4,EA_IND,EA_DN,1}, {4,EA_POST,EA_DN,1},
    {4,EA_DISP,EA_DN,1}, {4,EA_PCDISP,EA_DN,1}, {4,EA_IMM,EA_DN,0},
    {4,EA_DN,EA_IND,1}, {4,EA_DN,EA_POST,0}, {4,EA_DN,EA_PRE,1}, {4,EA_DN,EA_DISP,1},
    {4,EA_IMM,EA_POST,1}, {4,EA_IMM,EA_DISP,1}, {4,EA_POST,EA_ABSW,1}, {4,EA_POST,EA_ABSL,1},
    {4,EA_AN,EA_IND,1}, {4,EA_AN,EA_POST,1}, {4,EA_AN,EA_PRE,1}, {4,EA_AN,EA_DISP,1},
    {4,EA_IND,EA_AN,1}, {4,EA_POST,EA_AN,1}, {4,EA_DISP,EA_AN,1}, {4,EA_INDEX,EA_AN,1}, {4,EA_PCDISP,EA_AN,1},
    {4,EA_DISP,EA_PRE,1}, {4,EA_DISP,EA_DISP,1},
    {4,EA_POST,EA_POST,1}, {4,EA_POST,EA_DISP,1},
    {4,EA_DN,EA_AN,1}, {4,EA_AN,EA_AN,1},
    /* The other MOVEA sources (PRM section 4 "MOVEA"). */
    {4,EA_PRE,EA_AN,1}, {4,EA_ABSW,EA_AN,1}, {4,EA_ABSL,EA_AN,1}, {4,EA_PCINDEX,EA_AN,1},
    {4,EA_IMM,EA_AN,1},
    {2,EA_DN,EA_AN,1}, {2,EA_AN,EA_AN,1}, {2,EA_IND,EA_AN,1}, {2,EA_POST,EA_AN,1},
    {2,EA_PRE,EA_AN,1}, {2,EA_DISP,EA_AN,1}, {2,EA_INDEX,EA_AN,1}, {2,EA_ABSW,EA_AN,1},
    {2,EA_ABSL,EA_AN,1}, {2,EA_PCDISP,EA_AN,1}, {2,EA_PCINDEX,EA_AN,1},
    /* Register sources to absolute destinations. */
    {1,EA_DN,EA_ABSW,1}, {1,EA_DN,EA_ABSL,1},
    {2,EA_DN,EA_ABSW,1}, {2,EA_AN,EA_ABSW,1}, {2,EA_AN,EA_ABSL,1},
    {4,EA_DN,EA_ABSW,1}, {4,EA_AN,EA_ABSW,1}, {4,EA_AN,EA_ABSL,1},
    /* Immediate sources to the other memory destinations. */
    {1,EA_IMM,EA_IND,1}, {1,EA_IMM,EA_POST,1}, {1,EA_IMM,EA_PRE,1}, {1,EA_IMM,EA_DISP,1},
    {1,EA_IMM,EA_ABSW,1}, {1,EA_IMM,EA_ABSL,1},
    {2,EA_IMM,EA_IND,1}, {2,EA_IMM,EA_POST,1}, {2,EA_IMM,EA_PRE,1}, {2,EA_IMM,EA_ABSW,1},
    {4,EA_IMM,EA_IND,1}, {4,EA_IMM,EA_PRE,1}, {4,EA_IMM,EA_ABSW,1},
    /* The other sources of a data register destination. */
    {1,EA_ABSW,EA_DN,1}, {1,EA_ABSL,EA_DN,1}, {1,EA_PCDISP,EA_DN,1}, {1,EA_INDEX,EA_DN,1},
    {2,EA_AN,EA_DN,1}, {2,EA_PRE,EA_DN,1}, {2,EA_INDEX,EA_DN,1}, {2,EA_ABSW,EA_DN,1},
    {2,EA_PCDISP,EA_DN,1}, {2,EA_PCINDEX,EA_DN,1},
    {4,EA_PRE,EA_DN,1}, {4,EA_INDEX,EA_DN,1}, {4,EA_ABSW,EA_DN,1}, {4,EA_PCINDEX,EA_DN,1},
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
        if (!mem_read_extent(m,*address,extension)) return -1;
        v=mem_read(m,*address,extension)&mask;
        s->pc+=extension;
    } else if (source==EA_ABSW || source==EA_ABSL) {
        const uint32_t width=source==EA_ABSW ? 2u : 4u;
        *address=s->pc;
        if (!mem_read_extent(m,*address,width)) return -1;
        const uint32_t target=mem_read(m,*address,width);s->pc+=width;
        *address=width==2 ? sign_extend_word(target) : target;
        if (!jw_bus_read(m,s,writes,*address,size,&v)) return -1;
    } else {
        uint32_t *a=address_register(s,r);
        if (source==EA_PRE) *a-=size==1 && r==7 ? 2u : size;
        *address=*a;
        if (source==EA_DISP || source==EA_INDEX || source==EA_PCDISP || source==EA_PCINDEX) {
            *address=s->pc;
            if (!mem_read_extent(m,*address,2)) return -1;
            const uint32_t extension=mem_read(m,*address,2);
            const uint32_t displacement=(source==EA_INDEX || source==EA_PCINDEX) ?
                jw_op_brief(s,extension) : sign_extend_word(extension);
            *address=(source==EA_PCDISP || source==EA_PCINDEX ? *address : *a)+displacement;
            s->pc+=2;
        }
        if (!jw_bus_read(m,s,writes,*address,size,&v)) return -1;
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
        if (destination==EA_ABSW || destination==EA_ABSL) {
            const uint32_t width=destination==EA_ABSW ? 2u : 4u;
            *address=s->pc;
            if (!mem_read_extent(m,*address,width)) return -1;
            target=mem_read(m,*address,width);s->pc+=width;
            if (width==2) target=sign_extend_word(target);
        } else if (destination==EA_DISP) {
            *address=s->pc;
            if (!mem_read_extent(m,*address,2)) return -1;
            target=*a+sign_extend_word(mem_read(m,*address,2));s->pc+=2;
        } else {
            if (destination==EA_PRE) *a-=step;
            target=*a;
            if (destination==EA_POST) *a+=step;
        }
        *address=target;
        if (!jw_bus_writable(m,writes,*address,size,v)) return -1;
        jw_writes_add(writes,*address,size,v);
    }
    jw_move_flags(s,v,(mask>>1)+1);
    return 1;
}
/* MOVEM.W/L registers to -(An). The mask runs from A7 (bit 0) to D0 (bit 15) and
 * the base keeps its initial value until the last store is staged. Every
 * transfer requires RAM. */
static int movem_push(jw_state *s, uint32_t mask, uint32_t base, uint32_t size,
                      uint32_t *address, jw_writes *writes)
{
    uint32_t *a=address_register(s,base),cursor=*a,i;
    for (i=0;i<16;++i) {
        if (!(mask&(1u<<i))) continue;
        cursor-=size;*address=cursor;
        if (!mem_extent(cursor,size)) {
            writes->access=JW_ACCESS_WRITE;writes->access_width=size;
            return -1;
        }
        jw_writes_add(writes,cursor,size,i<8 ? *address_register(s,7-i) : s->d[15-i]);
    }
    *a=cursor;
    return 1;
}
/* MOVEM (An)+ and d16(An) to registers. The mask runs from D0 (bit 0) to A7
 * (bit 15). A word transfer is sign-extended into the full register. The base
 * register ends at the final address only for the postincrement form. */
static int movem_pop(const jw_machine *m, jw_state *s, uint32_t mask, uint32_t base,
                     uint32_t size, int postincrement, uint32_t start, uint32_t *address,
                     jw_writes *writes)
{
    uint32_t cursor=start,i;
    for (i=0;i<16;++i) {
        uint32_t v;
        if (!(mask&(1u<<i))) continue;
        *address=cursor;
        if (!mem_cartridge_extent(m,cursor,size)) {
            writes->access=JW_ACCESS_READ;writes->access_width=size;
            return -1;
        }
        v=mem_read(m,cursor,size);
        if (size==2) v=sign_extend_word(v);
        cursor+=size;
        if (i<8) s->d[i]=v;
        else *address_register(s,i-8)=v;
    }
    if (postincrement) *address_register(s,base)=cursor;
    return 1;
}
/* MOVEM.W/L registers to d16(An). The mask runs from D0 (bit 0) to A7 (bit 15)
 * at increasing addresses, the opposite of movem_push. The base register keeps
 * its initial value: only the cursor advances, and it is not written back. A
 * word transfer stores the low half of each register. Every transfer requires
 * RAM. */
static int movem_store(jw_state *s, uint32_t mask, uint32_t start, uint32_t size,
                       uint32_t *address, jw_writes *writes)
{
    uint32_t cursor=start,i;
    for (i=0;i<16;++i) {
        uint32_t v;
        if (!(mask&(1u<<i))) continue;
        *address=cursor;
        if (!mem_extent(cursor,size)) {
            writes->access=JW_ACCESS_WRITE;writes->access_width=size;
            return -1;
        }
        v=i<8 ? s->d[i] : *address_register(s,i-8);
        if (size==2) v&=0xffffu;
        jw_writes_add(writes,cursor,size,v);
        cursor+=size;
    }
    return 1;
}
/* <ea>,Rn forms. `opcode` is the line and operation mode; bit n of `modes`
 * accepts source mode n. */
static const struct { uint16_t opcode; uint8_t modes; } register_forms[] = {
    {0xd000,1<<EA_DN},                                             /* ADD.B */
    {0xd040,1<<EA_DN|1<<EA_DISP},                                   /* ADD.W */
    {0xd080,1<<EA_DN|1<<EA_AN|1<<EA_IND|1<<EA_DISP},               /* ADD.L */
    {0xd1c0,1<<EA_DN|1<<EA_AN},                                    /* ADDA.L */
    {0x9000,1<<EA_DN|1<<EA_DISP},                                  /* SUB.B */
    {0x9040,1<<EA_POST},                                           /* SUB.W */
    {0x9080,1<<EA_DN|1<<EA_AN},                                    /* SUB.L */
    {0x91c0,1<<EA_DN|1<<EA_AN},                                    /* SUBA.L */
    {0xb000,1<<EA_POST},                                           /* CMP.B */
    {0xb040,1<<EA_DN|1<<EA_AN|1<<EA_DISP},                         /* CMP.W */
    {0xb080,1<<EA_AN|1<<EA_DISP},                                  /* CMP.L */
    {0xb1c0,1<<EA_AN},                                             /* CMPA.L */
    {0xc0c0,1<<EA_DN|1<<EA_DISP|1<<7},                             /* MULU.W */
    {0x80c0,1<<EA_DN|1<<7},                                        /* DIVU.W */
};
/* DIVU.W Dn,Dn. A zero divisor faults at the instruction address before any
 * host division. On overflow Dn is unchanged, N and V are set and Z and C are
 * cleared. */
static int divide_unsigned(jw_state *s, uint32_t n, uint32_t divisor,
                           uint32_t instruction, uint32_t *address, jw_fault *fault_kind)
{
    uint32_t dividend=s->d[n],quotient;
    if (!divisor) {
        *address=instruction;*fault_kind=JW_FAULT_DIVIDE_BY_ZERO;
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
/* ADD.B/W/L Dn,<ea> and SUB.B/W/L Dn,<ea> (PRM section 4 "ADD" and "SUB"). The
 * source data register is added to or subtracted from the destination memory
 * operand, which is read from RAM and staged back at the same address. The
 * low six bits select the destination effective address; only the
 * memory-alterable group is accepted, so an ADDX/SUBX register, an immediate
 * and a PC-relative destination stay refused. `subtract` selects SUB. */
static const struct { uint16_t opcode; uint8_t subtract; } memory_forms[] = {
    {0xd100,0}, {0xd140,0}, {0xd180,0},                            /* ADD.B/W/L */
    {0x9100,1}, {0x9140,1}, {0x9180,1},                            /* SUB.B/W/L */
};
static int register_step(const jw_machine *m, jw_state *s, uint32_t op,
                         uint32_t *address, jw_writes *writes, jw_fault *fault_kind)
{
    /* The instruction address, before any extension word is consumed, so a
     * divide-by-zero reports the instruction and not its source word. */
    const uint32_t instruction=s->pc-2;
    uint32_t form=op&0xf1c0,n=(op>>9)&7,r=op&7,mode=(op>>3)&7,v;
    size_t i;
    /* CMP with an immediate effective address has a different encoding than CMPI. */
    if ((op&0xf1ff)==0xb03c || (op&0xf1ff)==0xb07c || (op&0xf1ff)==0xb0bc) {
        const uint32_t size=1u<<((op>>6)&3);
        const uint32_t width=size==1 ? 2u : size;
        const uint32_t mask=jw_op_mask(size);
        *address=s->pc;
        if (!mem_read_extent(m,*address,width)) return -1;
        v=mem_read(m,*address,width)&mask;
        s->pc+=width;
        jw_arithmetic_flags(s,s->d[n],v,s->d[n]-v,mask,1);
        return 1;
    }
    /* ADDA.W and ADDA.L with an immediate source (PRM section 4 "ADDA"): a
     * word is sign-extended, the whole register changes, no flag does. */
    if ((op&0xf0ff)==0xd0fc) {
        const uint32_t width=(op&0x100) ? 4u : 2u;
        *address=s->pc;
        if (!mem_read_extent(m,*address,width)) return -1;
        v=mem_read(m,*address,width);
        s->pc+=width;
        *address_register(s,n)+=width==2 ? sign_extend_word(v) : v;
        return 1;
    }
    /* ADD.B/W/L Dn,<ea> and SUB.B/W/L Dn,<ea>: the destination is resolved as
     * a memory-alterable operand, read from RAM (a device destination faults
     * here rather than being bus-read twice), combined with the source data
     * register and staged at the same address and size. `(An)+` steps after
     * the access, `-(An)` before, and a byte step on A7 is two. A failed
     * resolve, read or write returns -1 so the candidate commits nothing. The
     * size comes from the opmode bits, not the `<ea>,Dn` formula below. */
    for (i=0;i<sizeof(memory_forms)/sizeof(memory_forms[0]);++i) {
        jw_operand dest;
        uint32_t old,result,size,mask;
        int resolved;
        if (form!=memory_forms[i].opcode) continue;
        size=1u<<((op>>6)&3);
        mask=jw_op_mask(size);
        resolved=jw_op_resolve(m,s,mode,r,size,JW_EA_MEMORY_ALTERABLE,&dest,address);
        if (resolved<=0) return resolved<0 ? -1 : 0;
        *address=dest.address;
        if (!jw_op_read(m,writes,dest.address,size,&old,address)) return -1;
        result=memory_forms[i].subtract ? subtract_extend(s,old,s->d[n],mask)
                                        : add_extend(s,old,s->d[n],mask);
        if (!jw_op_write(writes,dest.address,size,result,address)) return -1;
        return 1;
    }
    /* The word forms and MULU/DIVU consume a word source. */
    uint32_t size=form==0x9000 || form==0xb000 || form==0xd000 ? 1u :
        (form&0x01c0)==0x0040 || (form&0x01c0)==0x00c0 ? 2u : 4u;
    uint32_t mask=jw_op_mask(size);
    for (i=0;i<sizeof(register_forms)/sizeof(register_forms[0]);++i)
        if (register_forms[i].opcode==form && (register_forms[i].modes>>mode&1)) break;
    if (i==sizeof(register_forms)/sizeof(register_forms[0])) return 0;
    if (mode==7) {
        /* The immediate source: only the immediate sub-form (r==4) is
         * implemented; absolute, PC-relative and indexed sources stay
         * unimplemented. */
        if (r!=4) return 0;
        *address=s->pc;
        if (!mem_read_extent(m,*address,2)) return -1;
        v=mem_read(m,*address,2)&mask;
        s->pc+=2;
    } else if (mode==EA_DN) v=s->d[r]&mask;
    else if (mode==EA_AN) v=*address_register(s,r)&mask;
    else {
        *address=*address_register(s,r);
        if (mode==EA_DISP) {
            *address=s->pc;
            if (!mem_read_extent(m,*address,2)) return -1;
            *address=*address_register(s,r)+sign_extend_word(mem_read(m,*address,2));
            s->pc+=2;
        }
        if (!jw_bus_read(m,s,writes,*address,size,&v)) return -1;
        if (mode==EA_POST) *address_register(s,r)+=size==1 && r==7 ? 2u : size;
    }
    switch (form) {
    case 0xd000: case 0xd040: case 0xd080:
        s->d[n]=(s->d[n]&~mask)|add_extend(s,s->d[n],v,mask);break;
    case 0xd1c0: *address_register(s,n)+=v;break;
    case 0x9000: case 0x9040: case 0x9080:
        s->d[n]=(s->d[n]&~mask)|subtract_extend(s,s->d[n],v,mask);break;
    case 0x91c0: *address_register(s,n)-=v;break;
    case 0xb000: case 0xb040: case 0xb080:
        jw_arithmetic_flags(s,s->d[n],v,s->d[n]-v,mask,1);break;
    case 0xc0c0:
        s->d[n]=(s->d[n]&UINT32_C(0xffff))*v;
        jw_move_flags(s,s->d[n],UINT32_C(0x80000000));break;
    case 0x80c0: return divide_unsigned(s,n,v,instruction,address,fault_kind);
    default: {
        uint32_t a=*address_register(s,n);
        jw_arithmetic_flags(s,a,v,a-v,mask,1);break;
    }
    }
    return 1;
}
/* The eight shifts and rotates (PRM ASL through ROXR). A register form shifts the
 * low byte, word or long of a data register by an immediate count (field 0 means
 * 8) or by the value of a data register modulo 64; only the sized low part of the
 * register changes. The memory form is a word in memory-alterable space shifted
 * by one bit; it is a read-modify-write and requires RAM. The arithmetic is
 * jw_op_shift. Bit 11 set in the memory form is a bit-field opcode of later
 * processors and stays unsupported. */
static int shift_step(const jw_machine *m, jw_state *s, uint32_t op, uint32_t *address,
                      jw_writes *writes)
{
    const int left=(op&0x100)!=0;
    if ((op&0x00c0)==0x00c0) {
        jw_operand o;
        uint32_t old,result;
        int resolved;
        if ((op&0x0800) || !jw_op_allows((op>>3)&7,op&7,JW_EA_MEMORY_ALTERABLE)) return 0;
        resolved=jw_op_resolve(m,s,(op>>3)&7,op&7,2,JW_EA_MEMORY_ALTERABLE,&o,address);
        if (resolved<=0) return resolved<0 ? -1 : 0;
        *address=o.address;
        if (!jw_op_read(m,writes,o.address,2,&old,address)) return -1;
        result=jw_op_shift(s,old,1,(op>>9)&3,left,2);
        return jw_op_write(writes,o.address,2,result,address) ? 1 : -1;
    } else {
        const uint32_t size=1u<<((op>>6)&3),mask=jw_op_mask(size),n=(op>>9)&7,r=op&7;
        const uint32_t count=(op&0x20) ? s->d[n]&63u : (n ? n : 8u);
        const uint32_t result=jw_op_shift(s,s->d[r],count,(op>>3)&3,left,size);
        s->d[r]=(s->d[r]&~mask)|result;
        return 1;
    }
}
/* The register and stack shaped forms of the integer breadth work: ADDX, SUBX,
 * ABCD, SBCD, EXG, MOVEP, LINK, UNLK, BSR, RTR and ANDI, ORI and EORI to CCR.
 * Each is matched by exact masks so no unlisted neighbour is accepted. */
static int breadth_match(uint32_t op)
{
    const uint32_t line = op&0xf1f8;
    switch (line) {
    case 0xd100: case 0xd108: case 0xd140: case 0xd148: case 0xd180: case 0xd188:
    case 0x9100: case 0x9108: case 0x9140: case 0x9148: case 0x9180: case 0x9188:
    case 0xc100: case 0xc108: case 0x8100: case 0x8108:
    case 0xc140: case 0xc148: case 0xc188:
    case 0x0108: case 0x0148: case 0x0188: case 0x01c8:
        return 1;
    }
    return (op&0xfff8)==0x4e50 || (op&0xfff8)==0x4e58 || (op&0xff00)==0x6100 ||
           op==0x4e77 || op==0x023c || op==0x003c || op==0x0a3c;
}
/* ADDX, SUBX, ABCD and SBCD. Both operands are read before the destination is
 * written; in the -(Ay),-(Ax) form the source register is decremented first. */
static int extended_step(const jw_machine *m, jw_state *s, uint32_t op,
                         uint32_t *address, jw_writes *writes)
{
    const uint32_t line=op&0xf1f8,n=(op>>9)&7,r=op&7,memory=(op&8)!=0;
    const int decimal=line==0xc100 || line==0xc108 || line==0x8100 || line==0x8108;
    const int subtract=(op>>12)==9 || (op>>12)==8;
    const uint32_t size=decimal ? 1u : 1u<<((op>>6)&3);
    uint32_t source,destination,result,target=0;
    if (memory) {
        *address=jw_op_predecrement(s,r,size);
        if (!jw_op_read(m,writes,*address,size,&source,address)) return -1;
        target=jw_op_predecrement(s,n,size);
        *address=target;
        if (!jw_op_read(m,writes,target,size,&destination,address)) return -1;
    } else {
        source=s->d[r];destination=s->d[n];
    }
    result=decimal ? jw_op_decimal(s,destination,source,subtract)
                   : jw_op_extended(s,destination,source,size,subtract);
    if (memory) return jw_op_write(writes,target,size,result,address) ? 1 : -1;
    s->d[n]=(s->d[n]&~jw_op_mask(size))|(result&jw_op_mask(size));
    return 1;
}
/* MOVEP moves alternate bytes, high-order first, from An plus a signed 16-bit
 * displacement; an odd base is legal. Every target is validated before the
 * first byte is staged, so a failing last byte commits nothing. */
static int movep_step(const jw_machine *m, jw_state *s, uint32_t op, uint32_t *address,
                      jw_writes *writes)
{
    const uint32_t n=(op>>9)&7,r=op&7,count=(op&0x40) ? 4u : 2u,to_memory=op&0x80;
    uint32_t base,i,value=0;
    *address=s->pc;
    if (!mem_read_extent(m,*address,2)) return -1;
    base=*jw_op_an(s,r)+jw_op_sign16(mem_read(m,*address,2));
    s->pc+=2;
    if (to_memory) {
        for (i=0;i<count;++i)
            if (!mem_extent(base+2*i,1)) {*address=base+2*i;return -1;}
        for (i=0;i<count;++i)
            jw_writes_add(writes,base+2*i,1,s->d[n]>>(8*(count-1-i)));
    } else {
        for (i=0;i<count;++i) {
            uint32_t byte;
            if (!jw_op_read(m,writes,base+2*i,1,&byte,address)) return -1;
            value=(value<<8)|byte;
        }
        s->d[n]=count==4 ? value : (s->d[n]&UINT32_C(0xffff0000))|value;
    }
    return 1;
}
/* LINK, UNLK, BSR, RTR and the CCR immediates. */
static int stack_step(const jw_machine *m, jw_state *s, uint32_t op, uint32_t *address,
                      jw_writes *writes)
{
    const uint32_t pc=s->pc-2,r=op&7;
    uint32_t value,other;
    if ((op&0xfff8)==0x4e50) {
        *address=s->pc;
        if (!mem_read_extent(m,*address,2)) return -1;
        other=jw_op_sign16(mem_read(m,*address,2));
        s->pc+=2;
        value=*jw_op_an(s,r);
        s->sp-=4;
        if (!jw_op_write(writes,s->sp,4,value,address)) return -1;
        *jw_op_an(s,r)=s->sp;
        s->sp+=other;
    } else if ((op&0xfff8)==0x4e58) {
        const uint32_t base=*jw_op_an(s,r);
        if (!jw_op_read(m,writes,base,4,&value,address)) return -1;
        if (r==7) s->sp=value;
        else {s->sp=base+4;s->a[r]=value;}
    } else if ((op&0xff00)==0x6100) {
        uint32_t displacement=op&255,resume=pc+2;
        if (!displacement) {
            *address=pc+2;
            if (!mem_read_extent(m,*address,2)) return -1;
            displacement=jw_op_sign16(mem_read(m,*address,2));
            resume=pc+4;
        } else displacement=jw_op_sign8(displacement);
        s->sp-=4;
        if (!jw_op_write(writes,s->sp,4,resume,address)) return -1;
        s->pc=pc+2+displacement;
    } else if (op==0x4e77) {
        uint32_t word;
        if (!jw_op_read(m,writes,s->sp,2,&word,address)) return -1;
        if (!jw_op_read(m,writes,s->sp+2,4,&value,address)) return -1;
        s->sr=(s->sr&~UINT32_C(31))|(word&31);
        s->sp+=6;
        s->pc=value;
    } else {
        /* The immediate is the low byte of the extension word; only the five
         * condition-code bits change. */
        *address=s->pc;
        if (!mem_read_extent(m,*address,2)) return -1;
        other=mem_read(m,*address,2)&31;
        s->pc+=2;
        value=s->sr&31;
        value=op==0x023c ? value&other : op==0x003c ? value|other : value^other;
        s->sr=(s->sr&~UINT32_C(31))|(value&31);
    }
    return 1;
}
static int breadth_step(const jw_machine *m, jw_state *s, uint32_t op, uint32_t *address,
                        jw_writes *writes)
{
    const uint32_t line=op&0xf1f8;
    if (line==0xc140 || line==0xc148 || line==0xc188) {
        /* EXG swaps the whole registers: Dn,Dn, An,An or Dn,An. */
        const uint32_t n=(op>>9)&7,r=op&7;
        uint32_t held;
        if (line==0xc140) {held=s->d[n];s->d[n]=s->d[r];s->d[r]=held;}
        else if (line==0xc148) {held=*jw_op_an(s,n);*jw_op_an(s,n)=*jw_op_an(s,r);*jw_op_an(s,r)=held;}
        else {held=s->d[n];s->d[n]=*jw_op_an(s,r);*jw_op_an(s,r)=held;}
        return 1;
    }
    if (line==0x0108 || line==0x0148 || line==0x0188 || line==0x01c8) return movep_step(m,s,op,address,writes);
    if (line==0xd100 || line==0xd108 || line==0xd140 || line==0xd148 || line==0xd180 ||
        line==0xd188 || line==0x9100 || line==0x9108 || line==0x9140 || line==0x9148 ||
        line==0x9180 || line==0x9188 || line==0xc100 || line==0xc108 || line==0x8100 || line==0x8108)
        return extended_step(m,s,op,address,writes);
    return stack_step(m,s,op,address,writes);
}
/* OR, AND, EOR and NOT in byte, word and long over their effective-address
 * groups (PRM 4-150, 4-15, 4-100, 4-148), the immediate forms ORI, ANDI and EORI
 * to a data-alterable destination, and DIVS.W over the data modes. The modes
 * the manual does not allow, including the register-direct memory encodings
 * that encode other instructions are left to their own decoder or refused. */
static int logic_match(uint32_t op)
{
    const uint32_t group=op>>12,opmode=(op>>6)&7,size_bits=(op>>6)&3;
    if (group==8) return opmode!=3;
    if (group==12) return opmode!=3 && opmode!=7;
    if (group==11) return opmode>=4 && opmode<=6;
    if (group==0) return ((op&0xff00)==0x0000 || (op&0xff00)==0x0200 || (op&0xff00)==0x0a00) && size_bits!=3;
    return (op&0xff00)==0x4600 && size_bits!=3;
}
/* A data or address register or an immediate comes from the operand itself; a
 * memory source goes through the bus so it may be a device register. */
static int operand_source(const jw_machine *m, jw_state *s, const jw_operand *o, uint32_t size,
                          uint32_t *value, uint32_t *address, jw_writes *writes)
{
    const uint32_t mask=jw_op_mask(size);
    if (o->kind==JW_OPERAND_DN) *value=s->d[o->reg]&mask;
    else if (o->kind==JW_OPERAND_AN) *value=*jw_op_an(s,o->reg)&mask;
    else if (o->kind==JW_OPERAND_IMMEDIATE) *value=o->value;
    else {
        *address=o->address;
        if (!jw_bus_read(m,s,writes,o->address,size,value)) return 0;
    }
    return 1;
}
/* DIVS.W: a 32-bit dividend by a 16-bit divisor into a 16-bit quotient and
 * remainder. All arithmetic is on 64-bit signed values, so 0x80000000 divided by
 * -1 is an ordinary overflow case and never reaches a host trap. A zero divisor
 * faults at the instruction address before anything is committed. On overflow
 * the destination is unchanged, V and N are set and Z and C are cleared; the
 * manual leaves N and Z undefined there and this follows the corpus. */
static int divide_signed(jw_state *s, uint32_t n, uint32_t divisor_bits, uint32_t pc,
                         uint32_t *address, jw_fault *fault_kind)
{
    int64_t dividend=(int64_t)s->d[n],divisor=(int64_t)(divisor_bits&65535u),quotient,remainder;
    if (!divisor) {
        *address=pc;*fault_kind=JW_FAULT_DIVIDE_BY_ZERO;
        return -1;
    }
    if (dividend>=INT64_C(0x80000000)) dividend-=INT64_C(0x100000000);
    if (divisor>=INT64_C(0x8000)) divisor-=INT64_C(0x10000);
    quotient=dividend/divisor;remainder=dividend%divisor;
    if (quotient>32767 || quotient<-32768) {
        s->sr=(s->sr&~UINT32_C(15))|8u|2u;
        return 1;
    }
    s->d[n]=(((uint32_t)remainder&65535u)<<16)|((uint32_t)quotient&65535u);
    jw_move_flags(s,(uint32_t)quotient&65535u,0x8000);
    return 1;
}
static int logic_step(const jw_machine *m, jw_state *s, uint32_t op, uint32_t pc,
                      uint32_t *address, jw_writes *writes, jw_fault *fault_kind)
{
    const uint32_t group=op>>12,n=(op>>9)&7,r=op&7,mode=(op>>3)&7,opmode=(op>>6)&7;
    const int immediate=group==0,unary=group==4,divide=group==8 && opmode==7;
    const int to_register=(group==8 || group==12) && opmode<3;
    const uint32_t size=divide ? 2u : 1u<<(immediate || unary ? (op>>6)&3 : opmode&3);
    const uint32_t mask=jw_op_mask(size),sign=(mask>>1)+1;
    const uint32_t allowed=to_register || divide ? JW_EA_DATA :
        (group==8 || group==12) ? JW_EA_MEMORY_ALTERABLE : JW_EA_DATA_ALTERABLE;
    const uint32_t operation=immediate ? (op>>8)&15 : group;   /* 0 OR, 2 AND, 10 EOR; 8 OR, 12 AND, 11 EOR */
    jw_operand first,second;
    uint32_t a,b,result;
    int resolved;
    if (!jw_op_allows(mode,r,allowed)) return 0;
    if (divide) {
        if (jw_op_resolve(m,s,mode,r,size,allowed,&first,address)<=0) return -1;
        if (!operand_source(m,s,&first,size,&a,address,writes)) return -1;
        return divide_signed(s,n,a,pc,address,fault_kind);
    }
    if (immediate) {
        /* The immediate precedes the destination's extension words. */
        if (jw_op_resolve(m,s,7,4,size,JW_EA_MASK(JW_EA_IMM),&first,address)<=0) return -1;
        a=first.value;
        resolved=jw_op_resolve(m,s,mode,r,size,allowed,&second,address);
    } else if (unary) {
        resolved=jw_op_resolve(m,s,mode,r,size,allowed,&second,address);
        a=0;
    } else if (to_register) {
        resolved=jw_op_resolve(m,s,mode,r,size,allowed,&first,address);
        if (resolved<=0) return resolved<0 ? -1 : 0;
        if (!operand_source(m,s,&first,size,&a,address,writes)) return -1;
        second.kind=JW_OPERAND_DN;second.reg=n;
        resolved=1;
    } else {
        a=s->d[n]&mask;
        resolved=jw_op_resolve(m,s,mode,r,size,allowed,&second,address);
    }
    if (resolved<=0) return resolved<0 ? -1 : 0;
    if (second.kind==JW_OPERAND_DN) b=s->d[second.reg]&mask;
    else {
        /* Read-modify-write destinations are RAM only. */
        *address=second.address;
        if (!jw_op_read(m,writes,second.address,size,&b,address)) return -1;
    }
    if (unary) result=~b&mask;
    else if (operation==0 || operation==8) result=(a|b)&mask;
    else if (operation==2 || operation==12) result=(a&b)&mask;
    else result=(a^b)&mask;
    if (second.kind==JW_OPERAND_DN) s->d[second.reg]=(s->d[second.reg]&~mask)|result;
    else if (!jw_op_write(writes,second.address,size,result,address)) return -1;
    jw_move_flags(s,result,sign);
    return 1;
}
/* NEGX, NBCD, TAS, Scc, BTST, BCHG, BCLR, BSET, JMP, MULS, MOVE to CCR and TRAPV.
 * Each form is matched by its exact mask; the resolver refuses every mode the
 * manual does not list for the instruction (nothing consumed, so the word stays
 * unsupported). */
static int unary_match(uint32_t op)
{
    const uint32_t mode=(op>>3)&7;
    if ((op&0xf100)==0x0100) return mode!=1;                 /* dynamic bit operations; mode 1 is MOVEP */
    return (op&0xff00)==0x0800 ||                            /* static bit operations */
           ((op&0xff00)==0x4000 && (op&0xc0)!=0xc0) ||       /* NEGX; 0x40c0 is MOVE from SR */
           (op&0xffc0)==0x4800 || (op&0xffc0)==0x4ac0 || op==0x4e76 ||
           ((op&0xf0c0)==0x50c0 && mode!=1) ||               /* Scc; mode 1 is DBcc */
           (op&0xffc0)==0x4ec0 || (op&0xf1c0)==0xc1c0 || (op&0xffc0)==0x44c0;
}
/* The sixteen conditions of the manual (PRM Table 3-19) from the four condition
 * code bits C=1, V=2, Z=4, N=8. Written out here; the branch code of
 * jw_development_step is not shared. */
static int condition_true(uint32_t sr, uint32_t condition)
{
    const int c=(sr&1)!=0,v=(sr&2)!=0,z=(sr&4)!=0,n=(sr&8)!=0;
    switch (condition) {
    case 0: return 1;                    /* T  */
    case 1: return 0;                    /* F  */
    case 2: return !c && !z;             /* HI */
    case 3: return c || z;               /* LS */
    case 4: return !c;                   /* CC */
    case 5: return c;                    /* CS */
    case 6: return !z;                   /* NE */
    case 7: return z;                    /* EQ */
    case 8: return !v;                   /* VC */
    case 9: return v;                    /* VS */
    case 10: return !n;                  /* PL */
    case 11: return n;                   /* MI */
    case 12: return n==v;                /* GE */
    case 13: return n!=v;                /* LT */
    case 14: return !z && n==v;          /* GT */
    default: return z || n!=v;           /* LE */
    }
}
/* NEGX, NBCD, TAS and Scc: one data-alterable operand read, changed and written
 * back. A memory operand is a read-modify-write and requires RAM, so a
 * device register is never read and written in one instruction. */
static int rmw_unary_step(const jw_machine *m, jw_state *s, uint32_t op, uint32_t *address,
                          jw_writes *writes)
{
    const uint32_t mode=(op>>3)&7,r=op&7,negx=(op&0xff00)==0x4000;
    const uint32_t size=negx ? 1u<<((op>>6)&3) : 1u,mask=jw_op_mask(size);
    jw_operand o={0};
    uint32_t old,result;
    int resolved=jw_op_resolve(m,s,mode,r,size,JW_EA_DATA_ALTERABLE,&o,address);
    if (resolved<=0) return resolved<0 ? -1 : 0;
    if (o.kind==JW_OPERAND_DN) old=s->d[o.reg]&mask;
    else {
        *address=o.address;
        if (!jw_op_read(m,writes,o.address,size,&old,address)) return -1;
    }
    if (negx) result=jw_op_extended(s,0,old,size,1);
    else if ((op&0xffc0)==0x4800) result=jw_op_decimal(s,0,old,1);
    else if ((op&0xffc0)==0x4ac0) {
        /* TAS: N and Z from the byte, V and C cleared, X kept; then bit 7 is set.
         * The read and the write are an ordinary RAM read then RAM write: what a
         * locked cycle does on the devices of this machine is not claimed. */
        jw_move_flags(s,old,0x80);
        result=old|0x80;
    } else result=condition_true(s->sr,(op>>8)&15) ? 0xffu : 0u;   /* Scc: flags unchanged */
    if (o.kind==JW_OPERAND_DN) s->d[o.reg]=(s->d[o.reg]&~mask)|(result&mask);
    else if (!jw_op_write(writes,o.address,size,result,address)) return -1;
    return 1;
}
/* BTST, BCHG, BCLR and BSET. The bit number comes from Dn (dynamic) or from the
 * low byte of the extension word that precedes the destination's extension
 * words (static). It is reduced before use: modulo 32 on a data register, modulo
 * 8 on memory or an immediate byte. Only Z changes, to the complement of the
 * tested bit. BTST does not write, so its memory byte may be read from a device;
 * the others are read-modify-write and require RAM. */
static int bit_step(const jw_machine *m, jw_state *s, uint32_t op, uint32_t *address, jw_writes *writes)
{
    const uint32_t mode=(op>>3)&7,r=op&7,kind=(op>>6)&3,dynamic=(op&0x0100)!=0;
    const uint32_t allowed=kind ? JW_EA_DATA_ALTERABLE :
        dynamic ? JW_EA_DATA : (JW_EA_DATA&~JW_EA_MASK(JW_EA_IMM));
    jw_operand number,o;
    uint32_t bit,old,result;
    int resolved;
    if (!jw_op_allows(mode,r,allowed)) return 0;
    if (dynamic) bit=s->d[(op>>9)&7];
    else {
        if (jw_op_resolve(m,s,7,4,1,JW_EA_MASK(JW_EA_IMM),&number,address)<=0) return -1;
        bit=number.value;
    }
    resolved=jw_op_resolve(m,s,mode,r,1,allowed,&o,address);
    if (resolved<=0) return resolved<0 ? -1 : 0;
    if (o.kind==JW_OPERAND_DN) {bit&=31;old=s->d[o.reg];}
    else if (o.kind==JW_OPERAND_IMMEDIATE) {bit&=7;old=o.value;}
    else {
        bit&=7;*address=o.address;
        if (kind ? !jw_op_read(m,writes,o.address,1,&old,address) : !jw_bus_read(m,s,writes,o.address,1,&old)) return -1;
    }
    s->sr=(s->sr&~UINT32_C(4))|((old>>bit)&1 ? 0u : 4u);
    if (!kind) return 1;
    result=kind==1 ? old^(UINT32_C(1)<<bit) : kind==2 ? old&~(UINT32_C(1)<<bit) : old|(UINT32_C(1)<<bit);
    if (o.kind==JW_OPERAND_DN) s->d[o.reg]=result;
    else if (!jw_op_write(writes,o.address,1,result&255,address)) return -1;
    return 1;
}
/* A signed 16-bit value as a host integer, without relying on a conversion of an
 * out-of-range unsigned value. */
static int32_t signed16(uint32_t value)
{
    return (int32_t)(value&0x7fff)-(int32_t)(value&0x8000);
}
/* JMP, MULS.W, MOVE to CCR and TRAPV. */
static int jump_step(const jw_machine *m, jw_state *s, uint32_t op, uint32_t pc, uint32_t *address,
                     jw_writes *writes, jw_fault *fault_kind)
{
    const uint32_t mode=(op>>3)&7,r=op&7,n=(op>>9)&7;
    jw_operand o;
    uint32_t value;
    int resolved;
    if (op==0x4e76) {
        /* V clear: only the PC advances. V set takes the TRAPV exception, which
         * belongs to the later exception work; until then the instruction
         * faults as an unsupported opcode at its own address with nothing changed. */
        if (!(s->sr&2)) return 1;
        *address=pc;*fault_kind=JW_FAULT_UNSUPPORTED_OPCODE;
        return -1;
    }
    if ((op&0xffc0)==0x4ec0) {
        /* The target is an address, never read from; nothing is pushed. */
        resolved=jw_op_resolve(m,s,mode,r,4,JW_EA_CONTROL,&o,address);
        if (resolved<=0) return resolved<0 ? -1 : 0;
        s->pc=o.address;
        return 1;
    }
    resolved=jw_op_resolve(m,s,mode,r,2,JW_EA_DATA,&o,address);
    if (resolved<=0) return resolved<0 ? -1 : 0;
    if (!operand_source(m,s,&o,2,&value,address,writes)) return -1;
    if ((op&0xffc0)==0x44c0) {
        /* Only the low five bits, the condition codes, are written. */
        s->sr=(s->sr&~UINT32_C(31))|(value&31);
        return 1;
    }
    /* MULS.W: signed 16 by 16 to 32 bits; the product is at most 2^30. */
    value=(uint32_t)(signed16(value)*signed16(s->d[n]));
    s->d[n]=value;
    jw_move_flags(s,value,UINT32_C(0x80000000));
    return 1;
}
static int unary_step(const jw_machine *m, jw_state *s, uint32_t op, uint32_t pc, uint32_t *address,
                      jw_writes *writes, jw_fault *fault_kind)
{
    if ((op&0xf100)==0x0100 || (op&0xff00)==0x0800) return bit_step(m,s,op,address,writes);
    if ((op&0xff00)==0x4000 || (op&0xffc0)==0x4800 || (op&0xffc0)==0x4ac0 || (op&0xf0c0)==0x50c0)
        return rmw_unary_step(m,s,op,address,writes);
    return jump_step(m,s,op,pc,address,writes,fault_kind);
}
int jw_development_step(const jw_machine *m, jw_state *s, uint32_t op,
                        uint32_t *address, jw_writes *writes, jw_fault *fault_kind)
{
    uint32_t pc=s->pc-2,group=op>>12,n=(op>>9)&7,r=op&7,mode=(op>>3)&7;
    *fault_kind=JW_FAULT_ADDRESS;
    if (group>=1 && group<=3) {
        int moved=move_step(m,s,op,address,writes);
        if (moved<=0) return moved;
    } else if ((op&0xf1f8)==0xb108) {
        /* CMPM.B resolves the source before the destination, including when
         * the same address register supplies both byte addresses. */
        uint32_t src,dst;
        uint32_t *a=address_register(s,r),*b=address_register(s,n);
        *address=*a;
        if (!jw_bus_read(m,s,writes,*address,1,&src)) return -1;
        *a+=r==7 ? 2u : 1u;
        *address=*b;
        if (!jw_bus_read(m,s,writes,*address,1,&dst)) return -1;
        *b+=n==7 ? 2u : 1u;
        jw_arithmetic_flags(s,dst,src,dst-src,255u,1);
    } else if (breadth_match(op)) {
        int done=breadth_step(m,s,op,address,writes);
        if (done<=0) return done;
    } else if (logic_match(op)) {
        int done=logic_step(m,s,op,pc,address,writes,fault_kind);
        if (done<=0) return done;
    } else if (unary_match(op)) {
        int done=unary_step(m,s,op,pc,address,writes,fault_kind);
        if (done<=0) return done;
    } else if ((op&0xf1c0)==0x41c0) {
        /* LEA over the control modes (PRM section 4 "LEA"). */
        jw_operand o;
        int resolved=jw_op_resolve(m,s,mode,r,4,JW_EA_CONTROL,&o,address);
        if (resolved<=0) return resolved<0 ? -1 : 0;
        *address_register(s,n)=o.address;
    } else if ((op&0xff00)==0x4200 && (op&0x00c0)!=0x00c0) {
        /* CLR over the data alterable modes (PRM section 4 "CLR"); a memory
         * destination writes RAM only. */
        const uint32_t size=1u<<((op>>6)&3);
        jw_operand o;
        int resolved=jw_op_resolve(m,s,mode,r,size,JW_EA_DATA_ALTERABLE,&o,address);
        if (resolved<=0) return resolved<0 ? -1 : 0;
        if (o.kind==JW_OPERAND_DN) s->d[r]&=~jw_op_mask(size);
        else {
            *address=o.address;
            if (!jw_op_write(writes,o.address,size,0,address)) return -1;
        }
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
    } else if ((op&0xf1f8)==0x5000) {
        uint32_t q=n ? n : 8u;
        s->d[r]=(s->d[r]&~UINT32_C(255))|add_extend(s,s->d[r],q,255u);
    } else if ((op&0xf1f8)==0x5100 || (op&0xf1f8)==0x5140 || (op&0xf1f8)==0x5180) {
        uint32_t q=n ? n : 8u,mask=jw_op_mask(1u<<((op>>6)&3));
        s->d[r]=(s->d[r]&~mask)|subtract_extend(s,s->d[r],q,mask);
    } else if ((op&0xf1f8)==0x5048 || (op&0xf1f8)==0x5088 || (op&0xf1f8)==0x5188) {
        uint32_t q=n ? n : 8u,*a=address_register(s,r);
        *a=(op&0x100) ? *a-q : *a+q;
    } else if (group==5 && (op&0x00c0)!=0x00c0 && jw_op_allows(mode,r,JW_EA_MEMORY_ALTERABLE)) {
        /* ADDQ and SUBQ to memory (PRM section 4); RAM only. */
        const uint32_t size=1u<<((op>>6)&3),q=n ? n : 8u;
        jw_operand o;
        uint32_t v;
        int resolved=jw_op_resolve(m,s,mode,r,size,JW_EA_MEMORY_ALTERABLE,&o,address);
        if (resolved<=0) return resolved<0 ? -1 : 0;
        *address=o.address;
        if (!jw_op_read(m,writes,o.address,size,&v,address)) return -1;
        v=(op&0x100) ? subtract_extend(s,v,q,jw_op_mask(size)) : add_extend(s,v,q,jw_op_mask(size));
        if (!jw_op_write(writes,o.address,size,v,address)) return -1;
    } else if ((op&0xfff8)==0x0640 || (op&0xfff8)==0x0680) {
        uint32_t size=(op&0x80) ? 4u : 2u,mask=size==2 ? 65535u : UINT32_MAX,v;
        *address=pc+2;if (!mem_read_extent(m,*address,size)) return -1;
        v=mem_read(m,*address,size);s->pc+=size;
        s->d[r]=(s->d[r]&~mask)|add_extend(s,s->d[r],v,mask);
    } else if ((op&0xfff8)==0x0440) {
        /* SUBI.W #imm,Dn (PRM section 4): the 16-bit immediate extension word is
         * subtracted from the low word of the data register; the upper word is
         * preserved. X and C are the borrow, N and Z the result, V the signed
         * overflow. The extension word is read before the register changes, so a
         * failed read commits nothing. */
        uint32_t imm;
        *address=pc+2;
        if (!mem_read_extent(m,*address,2)) return -1;
        imm=mem_read(m,*address,2);
        s->pc+=2;
        s->d[r]=(s->d[r]&UINT32_C(0xffff0000))|subtract_extend(s,s->d[r],imm,0xffffu);
    } else if ((op&0xfff8)==0x4400 || (op&0xfff8)==0x4480) {
        uint32_t mask=(op&0x80) ? UINT32_MAX : 255u;
        s->d[r]=(s->d[r]&~mask)|subtract_extend(s,0,s->d[r],mask);
    } else if ((op&0xfff8)==0x0c68 || (op&0xfff8)==0x0c90) {
        const uint32_t size=(op&0x80) ? 4u : 2u;
        uint32_t src,dst;
        *address=s->pc;
        if (!mem_read_extent(m,*address,size)) return -1;
        src=mem_read(m,*address,size);s->pc+=size;
        if (mode==EA_DISP) {
            *address=s->pc;
            if (!mem_read_extent(m,*address,2)) return -1;
            *address=*address_register(s,r)+sign_extend_word(mem_read(m,*address,2));s->pc+=2;
        } else *address=*address_register(s,r);
        if (!jw_bus_read(m,s,writes,*address,size,&dst)) return -1;
        jw_arithmetic_flags(s,dst,src,dst-src,jw_op_mask(size),1);
    } else if ((op&0xff00)==0x4a00 && (op&0x00c0)!=0x00c0) {
        /* TST over the data alterable modes (PRM section 4 "TST"); it writes
         * nothing, so its memory operand may be read from a device. */
        const uint32_t size=1u<<((op>>6)&3);
        jw_operand o;
        uint32_t v;
        int resolved=jw_op_resolve(m,s,mode,r,size,JW_EA_DATA_ALTERABLE,&o,address);
        if (resolved<=0) return resolved<0 ? -1 : 0;
        if (o.kind==JW_OPERAND_DN) v=s->d[r]&jw_op_mask(size);
        else {
            *address=o.address;
            if (!jw_bus_read(m,s,writes,o.address,size,&v)) return -1;
        }
        jw_move_flags(s,v,(jw_op_mask(size)>>1)+1);
    } else if (group==14) {
        int done=shift_step(m,s,op,address,writes);
        if (done<=0) return done;
    } else if (group==8 || group==9 || group==11 || group==12 || group==13) {
        int done=register_step(m,s,op,address,writes,fault_kind);
        if (done<=0) return done;
    } else if ((op&0xfff8)==0x51c8) {
        uint32_t displacement,v=(s->d[r]-1)&65535;
        *address=pc+2;if (!mem_read_extent(m,*address,2)) return -1;
        displacement=mem_read(m,*address,2);
        if (displacement&0x8000) displacement|=UINT32_C(0xffff0000);
        s->d[r]=(s->d[r]&UINT32_C(0xffff0000))|v;
        s->pc=v==65535 ? pc+4 : pc+2+displacement;
    } else if (op==0x4878 || op==0x4879 || op==0x487a ||
               (op&0xfff8)==0x4850 || (op&0xfff8)==0x4868) {
        /* Compute the effective address before changing SP, then write it to the stack. */
        uint32_t v;
        if (mode==2) v=*address_register(s,r);
        else {
            uint32_t size=op==0x4879 ? 4u : 2u;
            *address=pc+2;if (!mem_read_extent(m,*address,size)) return -1;
            v=mem_read(m,*address,size);
            if (size==2) v=sign_extend_word(v);
            if (mode==EA_DISP) v+=*address_register(s,r);
            if (op==0x487a) v+=*address;
            s->pc+=size;
        }
        s->sp-=4;
        *address=s->sp;
        if (!mem_extent(*address,4)) {
            writes->access=JW_ACCESS_WRITE;writes->access_width=4;
            return -1;
        }
        jw_writes_add(writes,*address,4,v);
    } else if ((op&0xfff8)==0x48a0 || (op&0xfff8)==0x48e0 || (op&0xfff8)==0x4cd8 ||
               (op&0xfff8)==0x4ca8 || (op&0xfff8)==0x4ce8) {
        uint32_t mask;
        int moved;
        if ((op&0xfff8)==0x4ca8 || (op&0xfff8)==0x4ce8) {
            /* MOVEM.W/L d16(An),regs: the displacement precedes the mask and
             * the base register keeps its value. */
            const uint32_t size=(op&0x0040) ? 4u : 2u;
            uint32_t start;
            *address=pc+2;if (!mem_read_extent(m,*address,2)) return -1;
            start=*address_register(s,r)+sign_extend_word(mem_read(m,*address,2));
            *address=pc+4;if (!mem_read_extent(m,*address,2)) return -1;
            mask=mem_read(m,*address,2);s->pc+=4;
            moved=movem_pop(m,s,mask,r,size,0,start,address,writes);
        } else {
            *address=pc+2;if (!mem_read_extent(m,*address,2)) return -1;
            mask=mem_read(m,*address,2);s->pc+=2;
            moved=op&0x0400 ? movem_pop(m,s,mask,r,4,1,*address_register(s,r),address,writes) :
                movem_push(s,mask,r,(op&0x0040) ? 4u : 2u,address,writes);
        }
        if (moved<0) return -1;
    } else if ((op&0xfff8)==0x48a8 || (op&0xfff8)==0x48e8) {
        /* MOVEM.W/L regs,d16(An): the register list mask precedes the
         * displacement and the base register keeps its value. Both extension
         * words are read and validated before any write is staged. */
        const uint32_t size=(op&0x0040) ? 4u : 2u;
        uint32_t mask,start;
        *address=pc+2;if (!mem_read_extent(m,*address,2)) return -1;
        mask=mem_read(m,*address,2);
        *address=pc+4;if (!mem_read_extent(m,*address,2)) return -1;
        start=*address_register(s,r)+sign_extend_word(mem_read(m,*address,2));s->pc+=4;
        if (movem_store(s,mask,start,size,address,writes)<0) return -1;
    } else if ((op&0xfff8)==0x4e90 || op==0x4eb9 || op==0x4eba) {
        /* JSR (An), abs.L and d16(PC): the target is taken before the push. */
        uint32_t target;
        if (op==0x4eb9) {
            *address=pc+2;if (!mem_read_extent(m,*address,4)) return -1;
            target=mem_read(m,*address,4);s->pc+=4;
        } else if (op==0x4eba) {
            *address=pc+2;if (!mem_read_extent(m,*address,2)) return -1;
            target=pc+2+sign_extend_word(mem_read(m,*address,2));s->pc+=2;
        } else target=*address_register(s,r);
        s->sp-=4;*address=s->sp;
        if (!mem_extent(*address,4)) {
            writes->access=JW_ACCESS_WRITE;writes->access_width=4;
            return -1;
        }
        jw_writes_add(writes,*address,4,s->pc);
        s->pc=target;
    } else if (op==0x4e75) {
        *address=s->sp;
        if (!mem_extent(*address,4)) {
            writes->access=JW_ACCESS_READ;writes->access_width=4;
            return -1;
        }
        s->pc=mem_read(m,*address,4);s->sp+=4;
    } else if (op==0x46fc) {
        /* MOVE #imm,SR: unimplemented bits read as zero; trace and user mode
         * stay unsupported. */
        uint32_t v;
        *address=pc+2;if (!mem_read_extent(m,*address,2)) return -1;
        v=mem_read(m,*address,2)&JW_SR_IMPLEMENTED;
        if ((v&0x2000)==0 || (v&0x8000)) {*fault_kind=JW_FAULT_STATUS;return -1;}
        s->sr=v;s->pc+=2;
    } else if (group==6) {
        uint32_t condition=(op>>8)&15,displacement=op&255;
        int taken, less = ((s->sr&8)!=0) != ((s->sr&2)!=0);
        /* This arm returns 0 for conditions 0, 1, 6, 8 and 9: BRA and BNE
         * fall through to the machine fallback, BSR is handled by the stack
         * forms, and BVC and BVS stay unsupported. BPL and BMI accept both
         * their byte and 16-bit displacement forms. */
        if (condition<2 || condition==6 || condition==8 || condition==9) return 0;
        if (!displacement) {
            *address=pc+2;if (!mem_read_extent(m,*address,2)) return -1;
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
        case 11: taken=(s->sr&8)!=0;break;
        case 12: taken=!less;break;
        case 13: taken=less;break;
        case 14: taken=!(s->sr&4) && !less;break;
        default: taken=(s->sr&4)!=0 || less;break;
        }
        if (taken) s->pc=pc+2+displacement;
    } else return 0;
    /* A newly supported instruction validates its successor before any write;
     * the old profile's historic end-of-arena behavior remains unchanged. */
    if (!mem_read_extent(m,s->pc,2)) {*address=s->pc;return -1;}
    return 1;
}

/* One byte of the frame the entry is about to write, or of memory where the
 * frame does not reach: the manual pushes the frame before it reads the
 * vector, so a frame that overlaps the vector slot is what the read sees. The
 * six-byte frame holds the status register at its lower address and then the
 * program counter; the group-0 frame holds seven words in Fig. 6-7 order. */
static uint32_t frame_byte(const jw_machine *m, uint32_t address, uint32_t frame, jw_frame_kind kind,
                           const jw_group0 *group0, uint32_t stacked_sr, uint32_t stacked_pc)
{
    if (kind==JW_FRAME_GROUP0) {
        if (address>=frame && address<frame+2u) return (group0->status_word>>(8u*(1u-(address-frame))))&255u;
        if (address>=frame+2u && address<frame+6u) return (group0->access_address>>(8u*(5u-(address-frame))))&255u;
        if (address>=frame+6u && address<frame+8u) return (group0->instruction>>(8u*(7u-(address-frame))))&255u;
        if (address>=frame+8u && address<frame+10u) return (stacked_sr>>(8u*(9u-(address-frame))))&255u;
        if (address>=frame+10u && address<frame+14u) return (stacked_pc>>(8u*(13u-(address-frame))))&255u;
    } else {
        if (address>=frame && address<frame+2u) return (stacked_sr>>(8u*(1u-(address-frame))))&255u;
        if (address>=frame+2u && address<frame+6u) return (stacked_pc>>(8u*(3u-(address-frame-2u))))&255u;
    }
    return mem_read(m,address,1);
}
/* Exception entry (profiles with the exceptions flag). The processor enters
 * supervisor mode first (S set, T cleared, the stack pointers swapped when it
 * came from user mode), then stages the frame below the supervisor stack
 * pointer; the handler comes from vector*4 after the frame is pushed. A NULL
 * group-0 payload stages the six-byte status register and program counter of
 * every vector but 3; a payload stages the 14-byte group-0 frame of a vector-3
 * address error. A frame that cannot be written to RAM or a handler that cannot
 * be fetched refuses the whole entry. */
int jw_exception_enter(const jw_machine *m, jw_state *s, jw_writes *writes,
                       const jw_exception *raised, const jw_group0 *group0,
                       uint32_t *fault_address)
{
    const uint32_t slot=raised->vector*4u,stacked=s->sr;
    const jw_frame_kind kind=group0 ? JW_FRAME_GROUP0 : JW_FRAME_SIX;
    const uint32_t frame_size=kind==JW_FRAME_GROUP0 ? 14u : 6u;
    const uint32_t stacked_pc=kind==JW_FRAME_GROUP0 ? group0->stacked_pc : raised->pc;
    uint32_t sp,frame,handler=0,i;
    jw_set_sr(s,(stacked|UINT32_C(0x2000))&~UINT32_C(0x8000));
    sp=s->sp;
    if ((sp&1u) || sp<frame_size || !mem_extent(sp-frame_size,frame_size)) {*fault_address=sp;return 0;}
    frame=sp-frame_size;
    for (i=0;i<4u;++i) handler=(handler<<8)|frame_byte(m,slot+i,frame,kind,group0,stacked,stacked_pc);
    if ((handler&1u) || !mem_read_extent(m,handler,2u)) {*fault_address=handler;return 0;}
    writes->count=0;
    writes->access=JW_ACCESS_NONE;writes->access_width=0;
    if (kind==JW_FRAME_GROUP0) {
        /* The aborted instruction's staged chip state does not commit either. */
        writes->eeprom_used=0;
        jw_writes_add(writes,frame+10u,4,stacked_pc);
        jw_writes_add(writes,frame+8u,2,stacked);
        jw_writes_add(writes,frame+6u,2,group0->instruction);
        jw_writes_add(writes,frame+2u,4,group0->access_address);
        jw_writes_add(writes,frame,2,group0->status_word);
    } else {
        jw_writes_add(writes,frame,2,stacked);
        jw_writes_add(writes,frame+2u,4,raised->pc);
    }
    s->sp=frame;s->pc=handler;
    return 1;
}
/* The successor of a newly supported instruction must be fetchable. */
static int successor_ok(const jw_machine *m, const jw_state *s, uint32_t *address)
{
    if (mem_read_extent(m,s->pc,2)) return 1;
    *address=s->pc;
    return 0;
}
/* TRAP #n, TRAPV with V set and CHK.W raise exceptions; the stacked program
 * counter is the address after the instruction including its extension words.
 * CHK sets N from the sign of the low word of Dn and clears Z, V and C on both
 * paths (the manual leaves Z, V and C undefined; the pinned corpus fixes them).
 * The supervisor forms run here too, in supervisor mode only: ORI, ANDI and EORI
 * to SR, MOVE to and from SR, MOVE USP, STOP and RTE. A result with T set, or
 * a restored one with bits outside T, S, the interrupt mask and the condition
 * codes, is refused with the status fault; bits the 68000 does not implement
 * read as zero. Every change of S goes through jw_set_sr. */
int jw_exception_step(const jw_machine *m, jw_state *s, uint32_t op,
                      uint32_t *address, jw_writes *writes, jw_fault *fault_kind, jw_exception *raised)
{
    const uint32_t mode=(op>>3)&7u,r=op&7u;
    *fault_kind=JW_FAULT_ADDRESS;
    if ((op&0xfff0)==0x4e40) {
        raised->vector=32u+(op&15u);raised->pc=s->pc;
        return 2;
    }
    if (op==0x4e76) {
        if (!(s->sr&2)) return 0;
        raised->vector=7;raised->pc=s->pc;
        return 2;
    }
    if ((op&0xf1c0)==0x4180) {
        jw_operand o;
        uint32_t bound;
        int32_t low,limit;
        int resolved=jw_op_resolve(m,s,mode,r,2,JW_EA_DATA,&o,address);
        if (resolved<=0) return resolved<0 ? -1 : 0;
        if (!operand_source(m,s,&o,2,&bound,address,writes)) return -1;
        low=signed16(s->d[(op>>9)&7]);limit=signed16(bound);
        s->sr=(s->sr&~UINT32_C(15))|(low<0 ? 8u : 0u);
        if (low<0 || low>limit) {
            raised->vector=6;raised->pc=s->pc;
            return 2;
        }
        return successor_ok(m,s,address) ? 1 : -1;
    }
    if (op==0x007c || op==0x027c || op==0x0a7c) {
        uint32_t immediate,value;
        if (!mem_read_extent(m,s->pc,2)) {*address=s->pc;return -1;}
        immediate=mem_read(m,s->pc,2);s->pc+=2;
        value=op==0x007c ? s->sr|immediate : op==0x027c ? s->sr&immediate : s->sr^immediate;
        value&=JW_SR_IMPLEMENTED;
        if (value&0x8000) {*fault_kind=JW_FAULT_STATUS;return -1;}
        jw_set_sr(s,value);
        return successor_ok(m,s,address) ? 1 : -1;
    }
    if ((op&0xffc0)==0x46c0) {
        jw_operand o;
        uint32_t value;
        int resolved=jw_op_resolve(m,s,mode,r,2,JW_EA_DATA,&o,address);
        if (resolved<=0) return resolved<0 ? -1 : 0;
        if (!operand_source(m,s,&o,2,&value,address,writes)) return -1;
        value&=JW_SR_IMPLEMENTED;
        if (value&0x8000) {*fault_kind=JW_FAULT_STATUS;return -1;}
        jw_set_sr(s,value);
        return successor_ok(m,s,address) ? 1 : -1;
    }
    if ((op&0xffc0)==0x40c0) {
        /* MOVE from SR is not privileged on the MC68000. A data register keeps
         * its upper word; memory takes a word that requires RAM. */
        jw_operand o;
        const uint32_t value=s->sr&JW_SR_IMPLEMENTED;
        int resolved=jw_op_resolve(m,s,mode,r,2,JW_EA_DATA_ALTERABLE,&o,address);
        if (resolved<=0) return resolved<0 ? -1 : 0;
        if (o.kind==JW_OPERAND_DN) s->d[o.reg]=(s->d[o.reg]&UINT32_C(0xffff0000))|value;
        else if (!jw_op_write(writes,o.address,2,value,address)) return -1;
        return successor_ok(m,s,address) ? 1 : -1;
    }
    if ((op&0xfff0)==0x4e60) {
        /* MOVE USP: the user stack pointer is the one not in use. */
        if (op&8u) *jw_op_an(s,r&7u)=s->inactive_sp;
        else s->inactive_sp=*jw_op_an(s,r&7u);
        return successor_ok(m,s,address) ? 1 : -1;
    }
    if (op==0x4e72) {
        uint32_t value;
        if (!mem_read_extent(m,s->pc,2)) {*address=s->pc;return -1;}
        value=mem_read(m,s->pc,2)&JW_SR_IMPLEMENTED;s->pc+=2;
        if (value&0x8000) {*fault_kind=JW_FAULT_STATUS;return -1;}
        jw_set_sr(s,value);
        s->stopped=1;
        return successor_ok(m,s,address) ? 1 : -1;
    }
    if (op==0x4e73) {
        uint32_t restored_sr,restored_pc;
        *address=s->sp;
        if (!mem_extent(*address,6)) {
            /* The six-byte frame read is a data access: record its kind and
             * extent so a profile-5 RTE at an odd SSP converts to vector 3 and
             * then refuses the delivery, exactly as RTS and the other stack
             * forms do. */
            writes->access=JW_ACCESS_READ;writes->access_width=6u;
            return -1;
        }
        restored_sr=mem_read(m,*address,2);restored_pc=mem_read(m,*address+2u,4);
        if (restored_sr&~UINT32_C(0x271f)) {*fault_kind=JW_FAULT_STATUS;return -1;}
        *address=restored_pc;
        if (!mem_read_extent(m,restored_pc,2)) return -1;
        s->sp+=6u;s->pc=restored_pc;
        jw_set_sr(s,restored_sr);
        return 1;
    }
    return 0;
}
