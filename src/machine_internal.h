#ifndef JW_MACHINE_INTERNAL_H
#define JW_MACHINE_INTERNAL_H
#include "jaggywar/jaggywar.h"
#include "cartridge_handoff.h"
#include "eeprom.h"

/* Pixel storage includes the 352x240 diagnostic CRY aperture. */
#define JW_MAX_FIELD_PIXELS UINT32_C(84480)

enum {
    JW_TOM_HP, JW_TOM_HBB, JW_TOM_HBE, JW_TOM_HS, JW_TOM_HVS,
    JW_TOM_HDB1, JW_TOM_HDB2, JW_TOM_HDE, JW_TOM_VP, JW_TOM_VBB,
    JW_TOM_VBE, JW_TOM_VS, JW_TOM_VDB, JW_TOM_VDE, JW_TOM_VEB, JW_TOM_VEE,
    JW_TOM_TIMING_REGISTERS
};
#define JW_TOM_CRY_MODE UINT32_C(0x06c1)
/* System clocks in one work step, shared by serial audio and the CRY beam. This
 * is emulator policy, not hardware bus timing. */
#define JW_SYSTEM_CLOCKS_PER_STEP 9u
/* DSP instructions executed in one work step. A count of instructions, chosen
 * as emulator policy; it is not bus or pipeline time. */
#define JW_DSP_INSTRUCTIONS_PER_STEP 9u
/* DSP local RAM, in long words (TRM rev. 8 "Memory Map"). */
/* DSP registers: flags, big/little-endian, program counter, control/status. */
#define JW_DSP_FLAGS_ADDRESS UINT32_C(0xf1a100)
#define JW_DSP_END_ADDRESS UINT32_C(0xf1a10c)
#define JW_DSP_PC_ADDRESS UINT32_C(0xf1a110)
#define JW_DSP_CTRL_ADDRESS UINT32_C(0xf1a114)
#define JW_DSP_RAM_BASE UINT32_C(0xf1b000)
#define JW_DSP_RAM_WORDS UINT32_C(2048)
/* The D_FLAGS bits the emulator accepts in a write: Z, C, N, IMASK, the sound
 * interrupt enable (5), its latch clear (10) and REGPAGE (14) (TRM rev. 8
 * pp.108-109). */
#define JW_DSP_FLAGS_MASK UINT32_C(0x442f)
/* The serial transmit words. TRM rev. 8 p.92 calls them left and right. */
#define JW_LTXD_ADDRESS UINT32_C(0xf1a148)
#define JW_RTXD_ADDRESS UINT32_C(0xf1a14c)

/* The RISC variants share one interpreter. JW_RISC_DSP is 0 so a zeroed instance
 * is the DSP. */
#define JW_RISC_DSP UINT32_C(0)
#define JW_RISC_GPU UINT32_C(1)
/* The handler column of the per-variant opcode tables. A shared row falls
 * through to the one instruction switch; any other id is the variant's own
 * instruction and faults as that variant. The GPU implements only its locked
 * subset, so every other GPU row is unimplemented. */
#define JW_RISC_HANDLER_SHARED UINT32_C(0)
#define JW_RISC_HANDLER_UNIMPLEMENTED UINT32_C(1)
/* The declarative rule columns of the per-variant opcode table. Shared rows
 * still execute through the one switch; these name the rule each row carries
 * so the table states the variant difference instead of hiding it in code.
 * The seam test reads the columns; the emulator does not branch on them. */
enum {
    FLAG_RESULT, FLAG_Z_ONLY, FLAG_UNCHANGED,
    R1_SOURCE, R1_QUICK_1_32, R1_SIGNED_5, R1_ZERO, R1_SUBOP_0_1, R1_POINTER, R1_OFFSET,
    IMM_NONE, IMM_TWO_WORDS_LOW_FIRST, IMM_SIGNED_5, IMM_QUICK_1_32
};
/* The column selector for jw_risc_op_rule. */
enum { JW_RISC_RULE_FLAGS, JW_RISC_RULE_REG1, JW_RISC_RULE_IMMEDIATE };
/* GPU registers and local RAM (TRM rev. 8 "Memory Map"): the register block
 * mirrors the DSP's at 0xf02100, and local RAM is 1024 longs from 0xf03000.
 * The 68000 reaches the registers directly and local RAM through the 16-bit
 * view at 0xf03000 (with an aligned 32-bit read and write inside the window),
 * the 32-bit write-only alias at 0xf0b000, or the GPU's own address space. */
#define JW_GPU_REG_BASE UINT32_C(0xf02100)
#define JW_GPU_FLAGS_ADDRESS UINT32_C(0xf02100)
#define JW_GPU_END_ADDRESS UINT32_C(0xf0210c)
#define JW_GPU_PC_ADDRESS UINT32_C(0xf02110)
#define JW_GPU_CTRL_ADDRESS UINT32_C(0xf02114)
/* TRM rev. 8 printed pp.61-62 "GPU Control/Status Register": VERSION (bits
 * 12-15) reads 2. The stored control bits are every documented bit except
 * GPUGO (bit 0), the unused bit 5 and the VERSION field. Broad read-back of the
 * strobe and status bits is emulator policy. */
#define JW_GPU_CTRL_VERSION UINT32_C(2)
#define JW_GPU_CTRL_CONTROL_MASK UINT32_C(0x0fde) /* bits 1-4 and 6-11 */
#define JW_GPU_RAM_BASE UINT32_C(0xf03000)
#define JW_GPU_RAM_WORDS UINT32_C(1024)
#define JW_GPU_RAM_ALIAS UINT32_C(0xf0b000)
/* GPU instructions executed in one work step; the DSP's count, as emulator
 * policy. */
#define JW_GPU_INSTRUCTIONS_PER_STEP 9u

/* How jw_machine_load admits content: the versioned JGD1/JWH envelopes of
 * profiles 1 to 5, or one raw big-endian cartridge image. */
enum jw_content_kind { JW_CONTENT_ENVELOPE = 0, JW_CONTENT_RAW_CARTRIDGE = 1 };

typedef struct jw_profile_desc {
    uint32_t id;
    const char *name;
    uint32_t width, height;
    int development;        /* Extended CPU forms and output yield. */
    uint64_t rgb16_attrs;   /* Object attribute phrase, zero if not offered. */
    uint64_t indexed_attrs; /* Object attribute phrase, zero if not offered. */
    int exceptions;         /* Guest-visible exception delivery, user mode and the extra privileged and trap forms. */
    enum jw_content_kind content_kind; /* Envelope parser or raw cartridge admission. */
    uint32_t entry_offset;  /* Offset of the entry word within admitted content. */
    uint32_t initial_stack; /* Supervisor stack pointer installed by load. */
    uint32_t max_content_bytes; /* Largest admitted content size. */
    uint32_t max_payload_bytes; /* Largest envelope payload, zero if not offered. */
} jw_profile_desc;
/* NULL for an unsupported profile ID. Static library storage. Never NULL for a
 * live instance's profile_id, which jw_machine_create validates. */
const jw_profile_desc *jw_profile_lookup(uint32_t id);

typedef struct jw_devices {
    uint32_t joystick;
    /* Profile 5's deterministic synthetic TOM beam. Not part of the public ABI. */
    uint16_t tom_h, tom_v, vi_compare;
    uint64_t tom_fields;
    uint32_t vi_pending, vi_enabled;
    uint16_t tom_bord1, tom_bord2, tom_bg, tom_fill;
    uint32_t tom_timing[JW_TOM_TIMING_REGISTERS], tom_heq;
    uint16_t palette[256];
    uint32_t pixels[JW_MAX_FIELD_PIXELS];
    uint32_t tx[2], shifter[2], unconsumed[2], audio_restart;
    int16_t samples[2*JW_MAX_AUDIO_FRAMES];
    uint32_t periods[JW_MAX_AUDIO_FRAMES];
    jw_eeprom eeprom;   /* cartridge EEPROM serial state */
} jw_devices;

/* JERRY DSP and TOM GPU RISC state. One type serves both variants; `variant`
 * selects the behavior descriptor. Every member is uint32_t, so there is no
 * padding and whole-instance comparison is exact. flags holds Z in bit 0, C in
 * bit 1 and N in bit 2 (TRM rev. 8 p.108). slot is 1 after a jump that was not
 * taken, 2 after a taken one and 0 otherwise. imask, enable and latch are 0 or
 * 1: the interrupt mask, the sound interrupt enable and its pending latch
 * (pp.108-111). ALU results overwrite flags, so these are kept apart from it.
 * The multiply-accumulate sum is 40 bits: acc is its low 32 and the low 8 bits
 * of acc_hi its top (p.99). mac is 1 while an IMULTN group is open. mtxc and
 * mtxa are D_MTXC and, as an offset into local RAM, D_MTXA; mod is D_MOD,
 * divctrl D_DIVCTRL and remain D_REMAIN (pp.109, 111). last_ls is 1 when the
 * last instruction executed was a load or store outside a delay slot and no
 * interrupt entry has followed it (p.42; the exceptions are emulator policy). r
 * is register bank 0 and bank1 the other; regpage is D_FLAGS bit 14
 * (pp.42-43). int_ena and int_latch are the GPU's five interrupt enables and
 * latches; they stay zero on the DSP. ram is sized for the DSP's 2048 longs;
 * the GPU uses its first JW_GPU_RAM_WORDS. pc_set is 1 after the 68000 wrote
 * the GPU's G_PC and 0 after reset, the GPU's own stop, or a measured zero
 * running G_CTRL write that stops the GPU, so a start without a fresh program
 * counter faults. ctrl is the profile-5 G_CTRL control bits the
 * 68000 wrote, masked to the documented set; the live GPUGO stays in go, so a
 * stored bit 0 cannot survive a self-stop. variant is last. */
typedef struct jw_risc {
    uint32_t r[32], pc, flags, go, slot, target, data_org, imask, enable, latch, acc, mac;
    uint32_t bank1[32], regpage;
    uint32_t acc_hi, mtxc, mtxa, mod, divctrl, remain, last_ls;
    uint32_t int_ena[5], int_latch[5];
    uint32_t ram[JW_DSP_RAM_WORDS];
    uint32_t pc_set;
    uint32_t ctrl;
    uint32_t variant;
} jw_risc;

struct jw_machine {
    uint32_t profile_id;
    uint8_t *handoff;
    uint32_t handoff_header_bytes;
    /* Profile 6's own storage: admitted raw cartridge bytes, its capacity and
     * the entry/stack copied from the descriptor at create. Never payload,
     * load_address or handoff. */
    uint8_t *cartridge;
    uint32_t cartridge_bytes;
    uint32_t cartridge_capacity;
    uint32_t cartridge_entry_offset;
    uint32_t cartridge_initial_stack;
    jw_state state;
    jw_devices devices;
    jw_risc dsp;
    jw_risc gpu;
    /* Outside jw_devices: the cells persist across reset. */
    uint16_t eeprom_cells[JW_EEPROM_WORDS];
    uint8_t ram[JW_ARENA_BYTES];
    uint8_t payload[JW_MAX_PAYLOAD_BYTES];
};
/* One work step of one RISC instance. Returns 0 after recording a guest fault. */
int jw_risc_run(jw_machine *machine, jw_risc *p);
int jw_risc_step(jw_machine *machine, jw_risc *p);
/* The resolved row of the per-variant 64-row opcode table. The name, handler
 * and rule accessors are the seam the differential test reads; jw_risc_write_flags
 * applies the flags bits named by the instance's variant. */
const char *jw_risc_op_name(uint32_t variant, uint32_t opcode);
uint32_t jw_risc_op_handler(uint32_t variant, uint32_t opcode);
uint32_t jw_risc_op_rule(uint32_t variant, uint32_t opcode, uint32_t column);
void jw_risc_write_flags(jw_risc *p, uint32_t value);
int jw_devices_active(const jw_machine *machine);
int jw_devices_tick(jw_machine *machine, jw_advance_result *out);
void jw_devices_reset(jw_machine *machine);
int jw_devices_read(const jw_machine *machine, const jw_state *candidate, uint32_t address, uint32_t width, uint32_t *value);
int jw_devices_writable(const jw_machine *machine, uint32_t address, uint32_t width, uint32_t value);
void jw_devices_write(jw_machine *machine, jw_state *candidate, uint32_t address, uint32_t width, uint32_t value);
#endif
