#include "machine_internal.h"
#include "tom_cry.h"
#include <string.h>

/* Logical standard-pad map. Data is active low. No physical debounce, host
 * controller mapping or accessory behavior is implied. Bit 0 of JOYSTICK is the
 * cartridge EEPROM's data output on profile 5 and a pull-up elsewhere. */
static uint32_t selected_keys(uint32_t pads,uint32_t row,int buttons)
{
    static const uint32_t data[4][4]={
        {JW_PAD_UP,JW_PAD_DOWN,JW_PAD_LEFT,JW_PAD_RIGHT},
        {JW_PAD_STAR,JW_PAD_7,JW_PAD_4,JW_PAD_1},
        {JW_PAD_0,JW_PAD_8,JW_PAD_5,JW_PAD_2},
        {JW_PAD_HASH,JW_PAD_9,JW_PAD_6,JW_PAD_3}};
    static const uint32_t action[4]={JW_PAD_A,JW_PAD_B,JW_PAD_C,JW_PAD_OPTION};
    uint32_t value=buttons ? 3u : 15u,i;
    if(buttons) {
        if(pads&action[row]) value&=~2u;
        if(row==0 && (pads&JW_PAD_PAUSE)) value&=~1u;
    } else for(i=0;i<4;++i) if(pads&data[row][i]) value&=~(1u<<i);
    return value;
}
void jw_devices_reset(jw_machine *machine)
{
    memset(&machine->devices,0,sizeof(machine->devices));
    memset(&machine->dsp,0,sizeof(machine->dsp));
    /* The GPU instance is zeroed whole before it is tagged, so a reset machine
     * and a freshly loaded one agree byte for byte. */
    memset(&machine->gpu,0,sizeof(machine->gpu));
    machine->gpu.variant = JW_RISC_GPU;
}

/* The opt-in handoff stores the TOM startup timing words. A longword on the
 * 68000 bus is two big-endian word writes. Check both before committing either. */
#define JW_TOM_TIMING_BASE UINT32_C(0xf0002e)
#define JW_TOM_TIMING_LAST (JW_TOM_TIMING_BASE + 2u * (JW_TOM_TIMING_REGISTERS - 1u))
#define JW_TOM_VI_ADDR UINT32_C(0xf0004e)

/* TRM rev. 8 and SRM "SMODE". INTERNAL|WSEN runs the 16-bit transmitter, the
 * only transmission modeled. RISING, FALLING and EVERYWORD enable the DSP's
 * sound interrupt request on the serial edges and leave transmission unchanged,
 * so every accepted non-zero value transmits alike. */
#define JW_SMODE_TRANSMIT UINT32_C(0x05)
#define JW_SMODE_RISING UINT32_C(0x08)
#define JW_SMODE_FALLING UINT32_C(0x10)
#define JW_SMODE_EVERYWORD UINT32_C(0x20)
#define JW_SMODE_INTERRUPTS (JW_SMODE_RISING | JW_SMODE_FALLING | JW_SMODE_EVERYWORD)

static int vi_value_valid(const jw_devices *devices,uint32_t value)
{
    const uint16_t period=devices->tom_timing[JW_TOM_VP];
    return value<=(period ? period : 0x7ffu) && (value&1u);
}

static int timing_word_valid(const jw_devices *devices,uint32_t address,uint32_t value)
{
    return address!=JW_TOM_VI_ADDR || vi_value_valid(devices,value&0x7ffu);
}

static void timing_word_write(jw_devices *devices,uint32_t address,uint32_t value)
{
    if(address==JW_TOM_VI_ADDR) devices->vi_compare=(uint16_t)(value&0x7ffu);
    else {
        const uint32_t index=(address-JW_TOM_TIMING_BASE)/2;
        devices->tom_timing[index]=(uint16_t)(value&(index==JW_TOM_HP || index==JW_TOM_HVS ? 0x3ffu : 0x7ffu));
        if(index==JW_TOM_HP) devices->tom_h=(uint16_t)(devices->tom_h%(devices->tom_timing[index]+1u));
    }
}

/* TRM rev. 8 "External CPU Access": DSP local RAM is accessed as long words.
 * Mapped on profile 5, also while the DSP runs. */
static int dsp_ram_long(const jw_machine *machine,uint32_t address,uint32_t width)
{
    return machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM &&
        width==4 && !(address&3) && address>=JW_DSP_RAM_BASE &&
        address-JW_DSP_RAM_BASE<4u*JW_DSP_RAM_WORDS;
}
/* One 16-bit JOYSTICK word. TRM rev. 8 pp.95-96: bit 15 enables the low-eight
 * row outputs, a zero selector bit activates that row, and unqualified unused
 * bits are high. JOYBUTS bit4=1 is diagnostic NTSC policy. Bit 0 stays 1 here;
 * the CPU bus replaces it with the EEPROM's data output on profile 5. */
static uint32_t joystick_word(const jw_machine *machine,const jw_state *candidate,uint32_t address)
{
    uint32_t control=machine->devices.joystick,port,row,result=0xffff;
    if(address==0xf14000 && (control&0x8000)) result=(result&0xff00)|(control&0xfe)|1u;
    if(control&0x8000) for(port=0;port<2;++port) for(row=0;row<4;++row) {
        uint32_t bit=port ? 7-row : row;
        if(!(control&(1u<<bit))) {
            uint32_t shift=address==0xf14000 ? 8+port*4 : port*2;
            uint32_t mask=(address==0xf14000 ? 15u : 3u)<<shift;
            result&=~mask | (selected_keys(candidate->pads[port],row,address==0xf14002)<<shift);
        }
    }
    return result;
}
int jw_devices_read(const jw_machine *machine,const jw_state *candidate,uint32_t address,uint32_t width,uint32_t *value)
{
    if(width==2 && address>=0xf00400 && address<=0xf007fe && !(address&1)) {
        *value=machine->devices.palette[((address-0xf00400)&0x1ff)/2];return 1;
    }
    if(dsp_ram_long(machine,address,width)) {
        *value=machine->dsp.ram[(address-JW_DSP_RAM_BASE)/4];return 1;
    }
    /* TRM rev. 8 pp.110-111 "DSP Control/Status Register": version 2 in bits
     * 12-15, the sound interrupt latch in bit 7 and DSPGO in bit 0. No other
     * bit is modeled. */
    if(width==4 && address==JW_DSP_CTRL_ADDRESS && machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM) {
        *value=0x2000u|machine->dsp.latch<<7|machine->dsp.go;return 1;
    }
    /* TRM rev. 8 printed pp.61-62 "GPU Control/Status Register": VERSION 2 in
     * bits 12-15, the stored control bits and the live GPUGO in bit 0. The
     * broad read-back of the strobe and status bits is emulator policy. */
    if(width==4 && address==JW_GPU_CTRL_ADDRESS && machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM) {
        *value=(JW_GPU_CTRL_VERSION<<12)|machine->gpu.ctrl|machine->gpu.go;return 1;
    }
    /* TRM rev. 8 "External CPU Access": the GPU local RAM is 16-bit read/write
     * at 0xf03000. Offset 0 is the high half and offset 2 the low half, the
     * order BIG_INSTR fetches in. The measured 32-bit read at this view returns
     * the whole aligned long; it is accepted only when the address and its four
     * bytes are inside the 4 KiB window, so the last long is 0xf03ffc. */
    if(width==4 && !(address&3) && address>=JW_GPU_RAM_BASE &&
       address-JW_GPU_RAM_BASE<4u*JW_GPU_RAM_WORDS &&
       machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM) {
        *value=machine->gpu.ram[(address-JW_GPU_RAM_BASE)/4u];return 1;
    }
    if(width==2 && !(address&1) && address>=JW_GPU_RAM_BASE &&
       address-JW_GPU_RAM_BASE<4u*JW_GPU_RAM_WORDS &&
       machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM) {
        const uint32_t offset=address-JW_GPU_RAM_BASE;
        const uint32_t word=machine->gpu.ram[offset/4u];
        *value=(offset&2u) ? (word&0xffffu) : (word>>16);
        return 1;
    }
    /* A long read returns both JOYSTICK words in one value. Only the aligned
     * long is accepted; a long read at JOYBUTS stays refused. */
    if(width==4 && address==0xf14000) {
        *value=(joystick_word(machine,candidate,0xf14000)<<16)|joystick_word(machine,candidate,0xf14002);return 1;
    }
    if(width!=2 || (address!=0xf14000 && address!=0xf14002)) return 0;
    *value=joystick_word(machine,candidate,address);return 1;
}
int jw_devices_writable(const jw_machine *machine,uint32_t address,uint32_t width,uint32_t value)
{
    const int tom_profile=machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM;
    if(dsp_ram_long(machine,address,width)) return 1;
    if(tom_profile) {
        if(width==2 && address==0xf00028)
            return (value==0 || value==7 || value==0x87 || (machine->handoff && value==JW_TOM_CRY_MODE)) &&
                (!machine->state.video_mode || value==0 || value==machine->state.video_mode);
        if(width==2 && address==0xf0004e)
            return machine->handoff ? vi_value_valid(&machine->devices,value) :
                !machine->state.video_mode && value>=1 && value<=239 && (value&1);
        /* Border colour: TRM rev. 8 sets no video-disabled condition. Only
         * the handoff CRY beam has been given the enabled write. */
        const int border_open=!machine->state.video_mode ||
            (machine->handoff && machine->state.video_mode==JW_TOM_CRY_MODE);
        if(width==2 && address==0xf0002a) return border_open;
        if(width==2 && address==0xf0002c) return border_open && !(value&0xff00);
        if(width==2 && address==0xf00058) return 1;
        /* The DSP's end, flags, program counter and control registers. The
         * 68000 may set them only while the DSP is stopped, except D_END:
         * TRM rev. 8 pp.109-110 states no idle condition for that write. The
         * full 32 bits are stored and the value is checked at the next DSP
         * fetch (src/dsp.c), so a BIG_INSTR-clear value faults the DSP there,
         * not this write. */
        if(width==4) {
            const int idle=!machine->dsp.go;
            if(address==JW_DSP_END_ADDRESS) return 1;
            if(address==JW_DSP_PC_ADDRESS) return idle;
            if(address==JW_DSP_FLAGS_ADDRESS) return idle && !value;
            if(address==JW_DSP_CTRL_ADDRESS) return idle && value<=1;
        }
        /* The GPU's end, flags, program counter and control registers. The
         * 68000 may set them only while the GPU is stopped, except the measured
         * zero long G_CTRL write, which is accepted while the GPU runs and
         * stops it; a nonzero running write still faults. */
        if(width==4) {
            const int idle=!machine->gpu.go;
            if(address==JW_GPU_END_ADDRESS || address==JW_GPU_PC_ADDRESS) return idle;
            if(address==JW_GPU_FLAGS_ADDRESS) return idle && !value;
            if(address==JW_GPU_CTRL_ADDRESS) return idle || value==0;
        }
        /* The GPU local RAM: the 32-bit write-only alias. A read, a narrower
         * write and an unaligned write fall through to refusal. */
        if(width==4 && !(address&3) && address>=JW_GPU_RAM_ALIAS &&
           address-JW_GPU_RAM_ALIAS<4u*JW_GPU_RAM_WORDS) return 1;
        /* The measured 32-bit write at the 16-bit external view: two word
         * cycles at the base and the next word. Accepted only when aligned and
         * wholly inside the 4 KiB window; the last long is 0xf03ffc. The read
         * at this view is pinned by the matching read branch. */
        if(width==4 && !(address&3) && address>=JW_GPU_RAM_BASE &&
           address-JW_GPU_RAM_BASE<4u*JW_GPU_RAM_WORDS) return 1;
        /* The 16-bit external view at 0xf03000: even addresses only. The last
         * word is 0xf03ffe; 0xf03fff and 0xf04000 are outside. */
        if(width==2 && !(address&1) && address>=JW_GPU_RAM_BASE &&
           address-JW_GPU_RAM_BASE<4u*JW_GPU_RAM_WORDS) return 1;
        if(machine->handoff) {
            if(address>=JW_TOM_TIMING_BASE && address<=JW_TOM_TIMING_LAST && !(address&1)) {
                if(width==2) return timing_word_valid(&machine->devices,address,value);
                if(width==4)
                    return timing_word_valid(&machine->devices,address,value>>16) &&
                        timing_word_valid(&machine->devices,address+2,value&0xffffu);
            }
            if(width==2 && address==0xf00054) return value<=0x3ffu;
            if(width==4 && address==0xf0002a) return border_open && !(value&0xff00);
            if(width==4 && address==0xf00058) return !(value&0xffffu);
        }
    }
    if(width==4 && (address==JW_LTXD_ADDRESS || address==JW_RTXD_ADDRESS)) {
        /* Profile 5 plays the low 16 bits, so a sign-extended sample is
         * accepted. A long write replaces a word that has not been
         * transferred yet; the next transfer sends the latest value. TRM
         * rev. 8 p.92 restricts software: the registers "may only be updated
         * when the previous contents have been transferred to the shift
         * register". The manual gives no hardware result for a violating
         * write, so accept-and-replace is emulator policy. The pinned
         * reference stores the new value; that is corroboration only. */
        return tom_profile || value<=65535;
    }
    if(width==4 && address==0xf1a150)return value<=255;
    if(width==4 && address==0xf1a154)
        return value==0 || value==JW_SMODE_TRANSMIT ||
            (tom_profile && (value&~JW_SMODE_INTERRUPTS)==JW_SMODE_TRANSMIT);
    if(width==4 && address==0xf00020) {
        uint32_t pointer=(value<<16)|(value>>16);
        /* TRM rev. 8 "OLP": a phrase address the Object Processor uses when
         * it fetches, so the CRY beam checks the extent there. A guest may set
         * it before it has built the list. */
        if(machine->handoff && machine->state.video_mode==JW_TOM_CRY_MODE)
            return !(pointer&7);
        return !machine->state.video_mode && !(pointer&15) && pointer<=JW_ARENA_BYTES-24;
    }
    /* Accepted and discarded by the development profiles: the compiled
     * workload stops Tom and Jerry (G_CTRL, D_CTRL) and sets the background
     * (BG). No GPU or background behavior is modeled. Profile 5 has handled
     * D_CTRL above. */
    if(width==4 && (address==0xf02114 || address==JW_DSP_CTRL_ADDRESS))
        return !value && jw_profile_lookup(machine->profile_id)->development;
    /* The palette is a 16-bit device; a 32-bit write is two word cycles at the
     * base address and the next entry, as the measured long write requires. A
     * byte write and a long write that would run past the last word stay
     * refused. The write branch mirrors these bounds so an unvalidated caller
     * cannot split a long at $F007FE or an odd address and wrap its low word
     * onto entry zero. */
    if(width==4 && !(address&1) && address>=0xf00400 && address<=0xf007fc) return 1;
    if(width!=2) return 0;
    if(address==0xf00058) return jw_profile_lookup(machine->profile_id)->development;
    if(address==0xf00028) return value==0 || value==7;
    if(address>=0xf00400 && address<=0xf007fe && !(address&1)) return 1;
    return address==0xf14000 && !(value&~UINT32_C(0x81ff));
}
void jw_devices_write(jw_machine *machine,jw_state *candidate,uint32_t address,uint32_t width,uint32_t value)
{
    if(address==0xf14000) machine->devices.joystick=value;
    else if(address==0xf00020) candidate->video_olp=(value<<16)|(value>>16);
    else if(address==0xf00028) {
        if(machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM) {
            if(!machine->state.video_mode && value) {
                machine->devices.tom_h=machine->devices.tom_v=0;
                machine->devices.vi_pending=0;
            } else if(machine->state.video_mode && value==0) machine->devices.vi_pending=0;
        }
        candidate->video_mode=value;candidate->video_phase=0;
    }
    else if(address==0xf0002a && machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM) {
        machine->devices.tom_bord1=(uint16_t)(width==4 ? value>>16 : value);
        if(width==4) machine->devices.tom_bord2=(uint16_t)value;
    }
    else if(address==0xf0002c && machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM)
        machine->devices.tom_bord2=(uint16_t)value;
    else if(address==0xf00058 && machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM)
        machine->devices.tom_bg=(uint16_t)(width==4 ? value>>16 : value);
    else if(address==0xf0004e && machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM)
        machine->devices.vi_compare=(uint16_t)value;
    else if(address>=JW_TOM_TIMING_BASE && address<=JW_TOM_TIMING_LAST) {
        timing_word_write(&machine->devices,address,width==4 ? value>>16 : value);
        if(width==4) timing_word_write(&machine->devices,address+2,value&0xffffu);
    }
    else if(address==0xf00054) machine->devices.tom_heq=(uint16_t)value;
    else if(address==JW_GPU_END_ADDRESS) machine->gpu.data_org=value;
    else if(address==JW_GPU_PC_ADDRESS) {
        machine->gpu.pc=value;machine->gpu.pc_set=1;
    }
    else if(address==JW_GPU_FLAGS_ADDRESS) jw_risc_write_flags(&machine->gpu,0);
    else if(address==JW_GPU_CTRL_ADDRESS) {
        /* GPUGO is the execution gate; the documented control bits are stored
         * for read-back. Assigning the whole value to go would start the GPU on
         * a stop write such as the measured 0x00000008. The measured zero long
         * write while the GPU runs is accepted and stops it, clearing the
         * execution state like the GPU's own stop so a stale delay slot cannot
         * survive; a nonzero running write is refused above. The clear runs only
         * when the write actually stopped a running GPU, so a zero write while
         * stopped keeps its pre-measurement behavior. */
        const uint32_t was_running=machine->gpu.go;
        machine->gpu.go=value&1u;
        machine->gpu.ctrl=value&JW_GPU_CTRL_CONTROL_MASK;
        if(value==0 && was_running) {
            machine->gpu.pc=0;
            machine->gpu.slot=0;
            machine->gpu.target=0;
            machine->gpu.last_ls=0;
            machine->gpu.pc_set=0;
        }
    }
    else if(width==4 && !(address&3) && address>=JW_GPU_RAM_BASE &&
            address-JW_GPU_RAM_BASE<4u*JW_GPU_RAM_WORDS &&
            machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM)
        machine->gpu.ram[(address-JW_GPU_RAM_BASE)/4u]=value;
    else if(width==2 && !(address&1) && address>=JW_GPU_RAM_BASE &&
            address-JW_GPU_RAM_BASE<4u*JW_GPU_RAM_WORDS) {
        const uint32_t offset=address-JW_GPU_RAM_BASE;
        uint32_t *word=&machine->gpu.ram[offset/4u];
        *word=(offset&2u) ? (*word&0xffff0000u)|(value&0xffffu)
                          : (*word&0xffffu)|(value<<16);
    }
    else if(width==4 && !(address&3) && address>=JW_GPU_RAM_ALIAS &&
            address-JW_GPU_RAM_ALIAS<4u*JW_GPU_RAM_WORDS)
        machine->gpu.ram[(address-JW_GPU_RAM_ALIAS)/4u]=value;
    else if(address==JW_DSP_END_ADDRESS) machine->dsp.data_org=value;
    else if(address==JW_DSP_FLAGS_ADDRESS) /* Only zero: the latch stays. */
        machine->dsp.flags=machine->dsp.imask=machine->dsp.enable=machine->dsp.regpage=0;
    else if(address==JW_DSP_PC_ADDRESS) machine->dsp.pc=value;
    else if(address==JW_DSP_CTRL_ADDRESS) machine->dsp.go=value;
    else if(address>=JW_DSP_RAM_BASE && address-JW_DSP_RAM_BASE<4u*JW_DSP_RAM_WORDS)
        machine->dsp.ram[(address-JW_DSP_RAM_BASE)/4]=value;
    else if(address>=0xf00400 && address<=0xf007fe && !(address&1) &&
            (width==2 || (width==4 && address<=0xf007fc))) {
        const uint32_t index=((address-0xf00400)&0x1ff)/2;
        machine->devices.palette[index]=(uint16_t)(width==4 ? value>>16 : value);
        if(width==4) machine->devices.palette[(index+1)&0xff]=(uint16_t)value;
    }
    else if(address==JW_LTXD_ADDRESS || address==JW_RTXD_ADDRESS) {
        uint32_t channel=address==JW_LTXD_ADDRESS ? 0u : 1u;
        machine->devices.tx[channel]=value&0xffffu;machine->devices.unconsumed[channel]=1;
    } else if(address==0xf1a150 || address==0xf1a154) {
        if(address==0xf1a150)candidate->audio_divider=value;else candidate->audio_mode=value;
        candidate->audio_phase=0;machine->devices.audio_restart=1;
        machine->devices.shifter[0]=machine->devices.shifter[1]=0;
        machine->devices.unconsumed[0]=machine->devices.unconsumed[1]=1;
    }
}

static uint64_t phrase(const uint8_t *p)
{
    uint64_t n=0;unsigned i;
    for(i=0;i<8;++i)n=(n<<8)|p[i];
    return n;
}
static void put_phrase(uint8_t *p,uint64_t n)
{
    unsigned i;for(i=0;i<8;++i)p[i]=(uint8_t)(n>>(56-8*i));
}
static int extent(uint32_t address,uint32_t size)
{ return address<=JW_ARENA_BYTES && size<=JW_ARENA_BYTES-address; }
static uint32_t rgb(uint16_t color)
{
    uint32_t r=(color>>11)&31,b=(color>>6)&31,g=color&63;
    return (((r<<3)|(r>>2))<<16)|(((g<<2)|(g>>4))<<8)|((b<<3)|(b>>2));
}
static uint32_t rgb16_zero_fill(uint16_t color)
{
    return ((uint32_t)(color&0xf800)<<8)|((uint32_t)(color&0x003f)<<10)|((uint32_t)(color&0x07c0)>>3);
}
static int render_field(jw_machine *machine,jw_advance_result *out)
{
    jw_state *s=&machine->state;
    const jw_profile_desc *profile=jw_profile_lookup(machine->profile_id);
    uint32_t address=s->video_olp,data,height,x,y,i,staged[32]={0};
    uint64_t header,attrs,stop,new_header;
    int header_read=0;
    if(machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM) {
        uint32_t border=((uint32_t)(machine->devices.tom_bord1&0xff)<<16)|
            ((uint32_t)(machine->devices.tom_bord1>>8)<<8)|(machine->devices.tom_bord2&0xff);
        if((address&15) || !extent(address,24))goto fail;
        header=phrase(machine->ram+address);header_read=1;
        if(header==4) {
            for(y=0;y<profile->height;++y)for(x=0;x<profile->width;++x) {
                uint32_t color;
                if(x<16 || x>=144 || y<5 || y>=115) color=0;
                else if(x>=32 && x<128 && y>=8 && y<112) color=rgb16_zero_fill(machine->devices.tom_fill);
                else color=border;
                machine->devices.pixels[y*profile->width+x]=color;
            }
            ++s->video_fields;s->video_phase=0;
            out->video.pixels=machine->devices.pixels;out->video.width=profile->width;out->video.height=profile->height;
            out->video.stride_pixels=profile->width;out->video.valid=1;out->video.format=JW_PIXELS_XRGB8888;
            out->video.field_index=s->video_fields-1;
            if(s->video_mode&0x80) machine->devices.tom_fill=machine->devices.tom_bg;
            return 1;
        }
    }
    if((address&15) || !extent(address,24))goto fail;
    if(!header_read)header=phrase(machine->ram+address);
    attrs=phrase(machine->ram+address+8);stop=phrase(machine->ram+address+16);
    height=(uint32_t)((header>>14)&1023);data=(uint32_t)(header>>43)<<3;x=(uint32_t)(attrs&4095);
    if(profile->development) {
        const uint32_t field_pixels=profile->width*profile->height;
        /* A zero table phrase means the shape is not offered, so a zero guest
         * attribute phrase must not match the direct path either; profile 6
         * offers no direct phrase and reports zero. */
        const int direct=profile->rgb16_attrs && attrs==profile->rgb16_attrs;
        /* A zero table phrase means the shape is not offered, so a zero
         * guest attribute phrase must not match it. */
        const int indexed=profile->indexed_attrs && attrs==profile->indexed_attrs;
        const uint32_t source_bytes=direct ? 2*field_pixels : field_pixels;
        if((header&UINT64_C(0x7ffffffffff))!=(((uint64_t)(address+16)/8)<<24|(uint64_t)profile->height<<14))goto fail;
        address+=8;
        /* Atari TRM rev. 8: contiguous depth 3 uses 20 phrases per row,
         * depth 4 uses 40 at 160 pixels and 80 at 320. The opaque RGB16
         * shape has no object flags set. */
        if(!direct && !indexed)goto fail;
        address+=8;
        if(stop!=4)goto fail;
        address=data;
        if(!extent(data,source_bytes))goto fail;
        /* Exact list and full source are now preflighted. Conversion cannot
         * fail and uses per-instance storage, not a large stack staging array.
         * Keep source intact until all pixels have been read (it may overlap
         * the descriptor), then commit the single consumed-header writeback. */
        if(!direct) {
            for(i=0;i<field_pixels;++i)machine->devices.pixels[i]=rgb(machine->devices.palette[machine->ram[data+i]]);
        } else {
            for(i=0;i<field_pixels;++i) {
                const uint8_t *p=machine->ram+data+2*i;
                uint32_t color=((uint32_t)p[0]<<8)|p[1];
                /* RGB16 uses R5/B5/G6 from MSB to LSB and zero-fills
                 * the lower bits of each output component. */
                machine->devices.pixels[i]=rgb16_zero_fill((uint16_t)color);
            }
        }
        new_header=(header&~((UINT64_C(0x1fffff)<<43)|(UINT64_C(0x3ff)<<14)))|((uint64_t)((data+source_bytes)>>3)<<43);
        put_phrase(machine->ram+s->video_olp,new_header);
        ++s->video_fields;s->video_phase=0;
        out->video.pixels=machine->devices.pixels;out->video.width=profile->width;out->video.height=profile->height;
        out->video.stride_pixels=profile->width;out->video.valid=1;out->video.format=JW_PIXELS_XRGB8888;
        out->video.field_index=s->video_fields-1;
        return 1;
    }
    if((header&0x3fff) || height>2 || ((header>>24)&0x7ffff)*8!=address+16)goto fail;
    address+=8;
    if((attrs&~UINT64_C(0xfff))!=UINT64_C(0x1004b000) || x>8)goto fail;
    address+=8;
    if(stop!=4 && stop!=12)goto fail;
    for(y=0;y<height;++y) {
        address=data+y*8;
        if(!extent(address,8))goto fail;
        for(i=0;i<8;++i)staged[y*16+x+i]=rgb(machine->devices.palette[machine->ram[address+i]]);
    }
    /* All field reads and destinations have been validated. Only this bounded
     * event commits pixels and the single header writeback together. */
    new_header=header&~((UINT64_C(0x1fffff)<<43)|(UINT64_C(0x3ff)<<14));
    new_header|=(uint64_t)((data+height*8)>>3)<<43;
    put_phrase(machine->ram+s->video_olp,new_header);
    memcpy(machine->devices.pixels,staged,sizeof(staged));
    if(stop&8)s->tom.object_pending=1;
    ++s->video_fields;s->video_phase=0;
    out->video.pixels=machine->devices.pixels;out->video.width=16;out->video.height=2;
    out->video.stride_pixels=16;out->video.valid=1;out->video.format=JW_PIXELS_XRGB8888;
    out->video.field_index=s->video_fields-1;
    return 1;
fail:
    s->fault=JW_FAULT_DEVICE;s->fault_pc=s->pc;s->fault_address=address;
    s->fault_opcode=s->fault_opcode_valid=0;
    s->fault_processor=JW_PROCESSOR_68000;
    return 0;
}
int jw_devices_active(const jw_machine *machine)
{ return machine->state.video_mode!=0 || machine->state.audio_mode!=0 || machine->dsp.go!=0 || machine->gpu.go!=0; }
static int16_t signed_word(uint32_t word)
{
    int32_t value=word<32768 ? (int32_t)word : (int32_t)word-65536;
    return (int16_t)value;
}
static int audio_tick(jw_machine *machine,jw_advance_result *out)
{
    jw_state *s=&machine->state;jw_devices *d=&machine->devices;
    /* The serial clock follows the system clock on profile 5. The earlier
     * profiles keep one unit per work step. */
    const int system_clocked=machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM;
    const uint32_t increment=system_clocked ? JW_SYSTEM_CLOCKS_PER_STEP : 1u;
    const uint32_t period=64*(s->audio_divider+1);
    const uint32_t before=s->audio_phase;
    uint32_t after=before+increment;
    if(d->audio_restart) {d->audio_restart=0;return 1;}
    if(!s->audio_mode)return 1;
    /* The sound interrupt latches on the rising edge at the half period and on
     * the falling edge at the full one, whether or not the DSP runs or takes it.
     * EVERYWORD latching on both, with no delay after the edge, is emulator
     * policy. */
    if(before<period/2 && after>=period/2) {
        d->shifter[1]=d->tx[1];d->unconsumed[1]=0;
        if(s->audio_mode&(JW_SMODE_RISING|JW_SMODE_EVERYWORD)) machine->dsp.latch=1;
    }
    if(after>=period) {
        size_t frame=out->audio.frames;
        const uint32_t numerator=system_clocked ? JW_NTSC_SYSTEM_CLOCK_HZ : 48000u;
        const uint32_t denominator=system_clocked ? period : s->audio_divider+1;
        if(frame>=JW_MAX_AUDIO_FRAMES) {
            s->fault=JW_FAULT_DEVICE;s->fault_pc=s->pc;s->fault_address=0xf1a154;
            s->fault_opcode=s->fault_opcode_valid=0;
            s->fault_processor=JW_PROCESSOR_68000;return 0;
        }
        after-=period; /* The remainder carries into the next pair. */
        if(s->audio_mode&(JW_SMODE_FALLING|JW_SMODE_EVERYWORD)) machine->dsp.latch=1;
        /* TRM rev. 8 p.92 labels LTXD the left transmit word of the I2S
         * interface, and the amended Software Reference V10 (printed p.79) says
         * the console's DAC outputs are swapped. Profile 5 plays the DAC
         * outputs, so LTXD is on the right; not checked on hardware. */
        d->samples[2*frame+(system_clocked?1:0)]=signed_word(d->tx[0]);
        d->samples[2*frame+(system_clocked?0:1)]=signed_word(d->shifter[1]);
        d->periods[frame]=(period+after)/increment;d->shifter[0]=d->tx[0];d->unconsumed[0]=0;
        if(!frame) {
            out->audio.samples=d->samples;out->audio.frame_periods=d->periods;
            out->audio.valid=1;out->audio.channels=2;out->audio.format=JW_AUDIO_S16_INTERLEAVED;
            out->audio.rate_numerator=numerator;out->audio.rate_denominator=denominator;
            out->audio.ticks_per_frame=period%increment ? 0 : period/increment;
            out->audio.sample_rate=numerator%denominator ? 0 : numerator/denominator;
        } else if(out->audio.cadence_varies || out->audio.rate_denominator!=denominator) {
            out->audio.cadence_varies=1;out->audio.rate_numerator=out->audio.rate_denominator=0;
            out->audio.ticks_per_frame=out->audio.sample_rate=0;
        }
        ++out->audio.frames;++s->audio_pairs;
    }
    s->audio_phase=after;
    return 1;
}
static int cry_beam_tick(jw_machine *machine,jw_advance_result *out)
{
    jw_devices *d=&machine->devices;
    jw_state *s=&machine->state;
    const unsigned period=(d->tom_timing[JW_TOM_HP]&0x03ffu)+1u;
    const unsigned limit=d->tom_timing[JW_TOM_VP];
    /* Diagnostic clock ratio. Preserve programmed edge order with nine
     * video counter steps per guest tick. CPU execution is still synthetic. */
    const unsigned clocks=period>=JW_SYSTEM_CLOCKS_PER_STEP ? JW_SYSTEM_CLOCKS_PER_STEP : 1u;
    d->tom_h=(uint16_t)(d->tom_h+clocks);
    if(d->tom_h<period) return 1;
    d->tom_h=(uint16_t)(d->tom_h-period);
    const unsigned vc=d->tom_v;
    const unsigned top=d->tom_timing[JW_TOM_VDB];
    const unsigned blank=d->tom_timing[JW_TOM_VBB];
    const unsigned display_end=d->tom_timing[JW_TOM_VDE];
    const unsigned bottom=blank>top && blank<display_end ? blank : display_end;
    if(vc>=top && vc<bottom && ((vc-top)&1u)==0) {
        const unsigned row=(vc-top)/2u;
        const int left=125;
        const int origin=((int)(d->tom_timing[JW_TOM_HDB1]&1023u)-left)/4;
        if(row<JW_CRY_HEIGHT && !jw_cry_scanline(machine,vc,row,origin))
            return 0;
    }
    if(vc<limit) d->tom_v++;
    else {
        const unsigned end=bottom<=limit ? bottom : limit+1u;
        const unsigned lines=end>top ? (end-top+1u)/2u : 0;
        if(lines<JW_CRY_HEIGHT)
            memset(d->pixels+lines*JW_CRY_WIDTH,0,
                   (JW_CRY_HEIGHT-lines)*JW_CRY_WIDTH*sizeof(d->pixels[0]));
        d->tom_v=0; ++d->tom_fields;
        out->video.pixels=d->pixels;
        out->video.width=JW_CRY_WIDTH;out->video.height=JW_CRY_HEIGHT;
        out->video.stride_pixels=JW_CRY_WIDTH;out->video.valid=1;
        out->video.format=JW_PIXELS_XRGB8888;
        out->video.field_index=s->video_fields++;
    }
    if(d->vi_compare && d->tom_v==d->vi_compare) d->vi_pending=1;
    return 1;
}

int jw_devices_tick(jw_machine *machine,jw_advance_result *out)
{
    jw_eeprom_tick(&machine->devices.eeprom);
    if(machine->handoff && machine->state.video_mode==JW_TOM_CRY_MODE) {
        if(!cry_beam_tick(machine,out))return 0;
    } else if(machine->profile_id==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM && machine->state.video_mode) {
        jw_devices *d=&machine->devices;
        uint64_t previous_fields=d->tom_fields;
        if(++d->tom_h==80) {
            d->tom_h=0;
            if(++d->tom_v==240) { d->tom_v=0; ++d->tom_fields; }
            if(d->vi_compare && d->tom_v==d->vi_compare) d->vi_pending=1;
        }
        if(d->tom_fields!=previous_fields && !render_field(machine,out))return 0;
    }
    if(machine->profile_id!=JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM && machine->state.video_mode) {
        if(machine->state.video_phase==63) {
            if(!render_field(machine,out))return 0;
        } else ++machine->state.video_phase;
    }
    return audio_tick(machine,out);
}
