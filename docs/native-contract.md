# Experimental native contract

Jaggywar provides three experimental software profiles through API version 2: a
diagnostic fixture and two authored direct-load guest profiles, at 160×120 and
320×240. All execute only the declared partial 68000. None boots firmware. Selected OP video and
JERRY serial raw audio are available. The diagnostic profile's NTSC-oriented
name is a development target, not board, clock, raster or retail compatibility
evidence. No stable ABI is selected. The project is licensed under Apache-2.0. The [support page](supported.md)
states what is and is not supported.

Use the installed `jaggywar/jaggywar.h` with the static `jaggywar` library.
`jw_config` must specify `JW_API_VERSION` (2) and profile 1, 2 or 3.
API version 1 and unknown versions return `JW_UNSUPPORTED` and clear the machine
output to NULL. Config is borrowed for creation and never retained. All objects and byte spans must be live, sized
and readable/writable as appropriate; output storage must not alias input spans,
other output objects or machine storage. A dangling/non-object pointer is a caller
violation, not an error the C API can detect.

The caller owns a successful opaque machine and serializes all its operations,
including destruction. Distinct instances have independent state. The core reads
no host clocks, files or controller hardware; the caller supplies logical input,
and host adapters own file access, presentation and durable storage. No adapter
dependency is required.

## Profile and storage

Profile 1 is `jaggywar-diagnostic-ntsc`. Its software arena is 2,097,152 bytes,
payload limit 65,536 bytes, envelope limit 65,568 bytes and request limit 1,000,000
diagnostic scheduler steps. These software bounds do not establish a physical
Jaguar memory map or cycle rate. One committed step handles an eligible interrupt,
one supported instruction, or one stopped idle tick, then advances virtual devices.
The queried `allocation_bytes` is the exact `sizeof` instance: one zeroed allocation
containing the fixed arena, retained payload, metadata and fixed controller, palette,
pixel, sample and frame-period storage. Load will allocate no additional memory.
No content is bundled. Execution is available. Logical pads latch only on committed
work. Selected OP video and serial audio are available.
Persistent media and snapshots remain unavailable.

Profile 2 is `jaggywar-development-direct-load`. It uses the same currently
implemented arena, payload, envelope and work bounds, logical input, selected
video/audio capability and unavailable media/snapshot policy. Profile 2 returns
`JW_STOP_OUTPUT` after the first complete field or stereo pair, after the entire
committed PIT → video → serial tick. Profile 3 follows the same rule. Each result contains at most one field and
one pair; simultaneous events order video before audio. A same-tick fault takes
precedence over output: a video fault prevents serial work that tick, while a
serial fault retains any completed field. Even at the exact budget boundary,
output wins over budget. Yields consume no extra guest ticks. Accumulate
`actual_steps` to identify emission ticks, including silent/restarted intervals.
Copy borrowed descriptors' data before continuing unused requested work with the
same input. Buffers expire on the next committed work, reset or successful load;
zero/refused work produces no output and preserves input and backing storage.
Profile 1 keeps latest-field and accumulated-pair behavior. Profile1 reports
16×2 pixels. Profile 2 reports 160×120 with a bounded unscaled indexed or
RGB16 bitmap followed by a silent STOP4. Profile 3 reports 320×240. Every
instance of every profile holds the same 76800-pixel backing storage; read
`allocation_bytes` from the query and assume no particular number. These are maximum
currently implemented output, not a retail raster or a promise that every guest
produces a field. Profiles 2 and 3 admit only a matching JGD1 envelope; neither
identifies nor special-cases a particular guest. Its original assembly, actual
toolchain rebuild, semantic checkpoint and separate provenance are documented
in the [development guest guide](development-guest.md).

The public state exposes `a[0..6]` for A0–A6, initialized and reset to zero.
Supported profile-2 and profile-3 address-register instructions update these slots. The
existing `sp` field is the sole representation of A7, with no duplicate slot.

## 320×240 profile

Select 320×240 by setting `jw_config.profile_id` to
`JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_320X240` (3) before `jw_machine_create`.
Discover it with `jw_profile_query`, which returns the name
`jaggywar-development-direct-load-320x240` and the 320×240 maxima. Profile 2
still reports 160×120. The profile is fixed for the life of an instance and there
is no mode setter.

The [envelope](direct-load.md) must name profile 3. A profile-2 instance refuses
a profile-3 envelope with `unsupported_profile`, and a profile-3 instance refuses
envelopes for the other profiles the same way. Profile 3 uses the arena, work
bounds, input, audio and output-stop rules of profile 2. Its video is the
[RGB16 layout](av-diagnostic.md#development-profile3-320240-rgb16-bitmap) only.

The field is progressive native `uint32_t` `0x00RRGGBB` with a stride of 320
pixels, and the low bits of each component are zero. The pixel pointer is
borrowed, so copy the field before further work. The machine writes the consumed
bitmap header back with HEIGHT 0, so the guest must disable video or rewrite the
descriptor before the next field.

The native API and `jaggywar-headless` offer 320×240. The SDL host and the
libretro core create profile 2.

```sh
build/verify-debug/jaggywar-headless profile --profile 3
build/verify-debug/jaggywar-headless capture --profile 3 --content build/verify-debug/bitmap320.jgd --steps 1000000 --pad0 0 --pad1 0
```

The capture stops at the first field, 230953 steps into the
[authored guest](development-guest.md#320240-rgb16-guest). Its `pixels` array
holds 76800 decimal values in row order, with `video_width` 320, `video_height`
240 and `video_stride` 320.

## Operation postconditions

| Operation | Success | Refusal/failure |
|---|---|---|
| `jw_profile_query` | Fills profile; name points to library static storage | NULL out is invalid; other errors zero the complete output |
| `jw_machine_create` | Publishes one empty caller-owned machine | NULL config/out invalid; unsupported API/profile refused; allocation failure reported; supplied out becomes NULL |
| `jw_machine_destroy` | Releases the machine; NULL is a no-op | Non-live pointers or double destruction violate caller preconditions |
| `jw_machine_reset` | Zeros arena and progress; retains/restores admitted payload and entry/stack when present | NULL is invalid; no other failure |
| `jw_machine_load` | Copies admitted payload and replaces/reset state | All refusals preserve the complete old state; [exact format and status precedence](direct-load.md) |
| `jw_machine_inspect` | Copies state; returns no borrowed internal storage | NULL pointers invalid; supplied out is zeroed before refusal |
| `jw_machine_read_ram` | Copies at most 256 RAM bytes; no MMIO or internal pointers | Invalid extent/pointers clear copied count, leave destination/state unchanged; NULL destination only with count zero |
| `jw_status_string` | Static status text | Unknown numeric status safely returns `unknown_status` |
| `jw_machine_advance` | Runs bounded supported instructions; loaded zero-work is OK/NO_WORK | Required NULL pointers, budget above 1000000, invalid pad bits, then empty content checked in that order; invalid calls preserve state with zero work. A later guest/device fault may return complete output produced earlier in the call; the fault status remains authoritative and the failed device event publishes no partial output |
| `jw_machine_media_import` | No supported media kind is implemented | Valid cartridge-kind span returns UNSUPPORTED; NULL machine, unknown kind or NULL/nonzero span invalid; no parsing/mutation |
| `jw_machine_media_export` | No output is produced | Valid call returns UNSUPPORTED and zero written count; NULL count/machine, unknown kind or NULL/nonzero capacity invalid; destination unchanged |
| `jw_machine_snapshot_import` | No snapshot format is implemented | Valid span returns UNSUPPORTED; NULL machine or NULL/nonzero span invalid; no parsing/mutation |
| `jw_machine_snapshot_export` | No output is produced | Valid call returns UNSUPPORTED and zero written count; NULL count/machine or NULL/nonzero capacity invalid; destination unchanged |

Reset of an empty machine remains empty. Query/inspection do not mutate it.
Load input must be disjoint from the machine allocation and readable for its
claimed size. Accepted payload bytes are copied, never borrowed after return.
An allocation-failure seam exists only in a separate test library; production has
no mutable global machine state, fault switches or public allocator injection.

Visibility, publication, protected content, paid services and physical
testing retain the project owner's existing decision boundaries.

## Work, input and output

A diagnostic scheduler step is a project-defined unit, not a CPU cycle, Jaguar
clock, frame or wall-time interval. Each step commits an eligible IRQ entry,
otherwise one instruction, or while stopped an idle tick when a configured TOM
timer (`pit0 != 0`) or active video or serial-audio mode can progress, then advances
virtual devices by one tick. Timer progress does not require its interrupt source
to be enabled. STOP returns WAITING only when another step is requested and there
is no eligible interrupt and none of those devices can progress.
Reaching the requested bound reports BUDGET. Loaded zero-work always returns NO_WORK, even at
a counter limit or after a guest fault. Whole-request headroom is conservatively
reserved in every cumulative counter before execution: insufficient headroom is
LIMIT_EXCEEDED with no mutation. Counters never wrap.

D0–D7 start zero, SR is 0x2700, PC/SP come from the direct-load envelope. Supported
forms are NOP, MOVEQ, MOVE.W/L immediate to abs.l, MOVE.W/L abs.l to Dn, MOVE.L Dn
to abs.l, ADDQ.W/L Dn, CMPI.W/L Dn, BRA/BNE byte/word and supervisor STOP. No other
addressing modes or instructions are implied. RTE and the selected TOM timer IRQ are available; see the
[precise register/frame/tick policy](diagnostic.md#tom-timer-interrupt-and-return-variant). Status must remain supervisor, non-trace.
In profiles 2 and 3, STOP and MOVE to SR ignore the unused SR bits and store
them as zero, as the 68000 does; a value that sets T or clears S faults with
`JW_FAULT_STATUS`. The diagnostic profile still faults on unused SR bits in
STOP. RTE refuses a restored value with T, a clear S or an unused bit in every
profile. Architectural semantics follow the linked
[Motorola reference](https://www.nxp.com/docs/en/reference-manual/M68000PRM.pdf).

Profiles 2 and 3 implement a partial 68000. In addition to the forms above they
accept exactly the forms below, and every other encoding faults with
`JW_FAULT_UNSUPPORTED_OPCODE`. The list is generated by
`jw-test-opcode-classes --statement forms` from the tables the decoder is checked
against and compared with this text by a required test. Each line is one
instruction and size (a trailing b, w or l); a branch ending in s takes a byte
displacement and one ending in w a word displacement. `#imm` is an immediate,
`abs` an absolute address, `d16` a signed displacement and `d8(An,Xn)` the
indexed mode. The operand forms after the colon are source,destination pairs.

<!-- jw:cpu-forms:begin -->
- `addal`: An,An; Dn,An
- `addil`: #imm,Dn
- `addiw`: #imm,Dn
- `addl`: (An),Dn; An,Dn; Dn,Dn; d16(An),Dn
- `addql`: #imm,An; #imm,abs.l; #imm,Dn
- `addw`: Dn,Dn
- `andil`: #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `andl`: Dn,Dn; d16(An),Dn; (An),Dn; (An)+,Dn; -(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `asrl`: #imm,Dn; Dn,Dn
- `bccs`
- `bcss`
- `bgts`
- `blss`
- `bnes`
- `bpls`
- `bras`
- `braw`
- `btst`: #imm,Dn; Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L; Dn,d16(PC); Dn,d8(PC,Xn); Dn,#imm; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L; #imm,d16(PC); #imm,d8(PC,Xn)
- `clrl`: -(An)
- `clrw`: Dn
- `cmpal`: An,An
- `cmpil`: #imm,Dn
- `cmpiw`: #imm,Dn
- `cmpl`: An,Dn; d16(An),Dn
- `dbf`: Dn,label
- `divuw`: Dn,Dn
- `jsr`: (An); abs.l
- `lea`: abs.l,An; d16(An),An; d8(An,Xn),An
- `lsll`: #imm,Dn; Dn,Dn
- `lsrl`: #imm,Dn; Dn,Dn
- `moveal`: An,An; Dn,An
- `moveaw`: #imm,An
- `moveb`: d16(An),(An)+; Dn,Dn; (An),Dn; (An)+,Dn; #imm,Dn; Dn,(An); Dn,(An)+
- `movel`: #imm,Dn; #imm,abs.l; (An)+,Dn; (An),Dn; An,(An)+; An,-(An); An,Dn; An,d16(An); Dn,(An); Dn,-(An); Dn,Dn; Dn,abs.l; Dn,d16(An); d16(An),Dn; Dn,(An)+; abs.l,Dn
- `moveml`: (An)+,list; list,-(An)
- `moveq`: #imm,Dn
- `movew`: #imm,SR; Dn,(An)+; Dn,Dn; Dn,abs.l; d16(An),Dn; (An),Dn; (An)+,Dn; #imm,Dn; Dn,(An); #imm,abs.l; abs.l,Dn; Dn,CCR; (An),CCR; (An)+,CCR; -(An),CCR; d16(An),CCR; d8(An,Xn),CCR; abs.W,CCR; abs.L,CCR; d16(PC),CCR; d8(PC,Xn),CCR; #imm,CCR
- `muluw`: Dn,Dn; d16(An),Dn
- `negb`: Dn
- `negl`: Dn
- `nop`
- `notb`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `pea`: abs.w; abs.l
- `rts`
- `stop`: #imm
- `subal`: An,An; Dn,An
- `subl`: An,Dn; Dn,Dn
- `subql`: #imm,An; #imm,Dn
- `swap`: Dn
- `tstb`: Dn
- `tstw`: Dn
- `subqw`: #imm,Dn
- `andiw`: #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `bhis`
- `beqs`
- `bges`
- `blts`
- `bles`
- `bhiw`
- `blsw`
- `bccw`
- `bcsw`
- `beqw`
- `bgew`
- `bltw`
- `bgtw`
- `blew`
- `bnew`
- `addqw`: #imm,Dn
- `bra`
- `bne`
- `rte`
- `extw`: Dn
- `extl`: Dn
- `addxb`: Dn,Dn; -(An),-(An)
- `addxw`: Dn,Dn; -(An),-(An)
- `addxl`: Dn,Dn; -(An),-(An)
- `subxb`: Dn,Dn; -(An),-(An)
- `subxw`: Dn,Dn; -(An),-(An)
- `subxl`: Dn,Dn; -(An),-(An)
- `abcd`: Dn,Dn; -(An),-(An)
- `sbcd`: Dn,Dn; -(An),-(An)
- `exg`: Dn,Dn; An,An; Dn,An
- `movepw`: d16(An),Dn; Dn,d16(An)
- `movepl`: d16(An),Dn; Dn,d16(An)
- `link`: An,#d16
- `unlk`: An
- `bsrs`
- `bsrw`
- `rtr`
- `andib`: #imm,CCR; #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `orib`: #imm,CCR; #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `eorib`: #imm,CCR; #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `orb`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `orw`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `oriw`: #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `orl`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `oril`: #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `eorb`: Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `eorw`: Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `eoriw`: #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `eorl`: Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `eoril`: #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `andb`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `andw`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L
- `notw`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `notl`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `divsw`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn
- `negxb`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `negxw`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `negxl`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `nbcd`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `scc`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `bchg`: Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L; #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `bclr`: Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L; #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `bset`: Dn,Dn; Dn,(An); Dn,(An)+; Dn,-(An); Dn,d16(An); Dn,d8(An,Xn); Dn,abs.W; Dn,abs.L; #imm,Dn; #imm,(An); #imm,(An)+; #imm,-(An); #imm,d16(An); #imm,d8(An,Xn); #imm,abs.W; #imm,abs.L
- `jmp`: (An); d16(An); d8(An,Xn); abs.W; abs.L; d16(PC); d8(PC,Xn)
- `mulsw`: Dn,Dn; (An),Dn; (An)+,Dn; -(An),Dn; d16(An),Dn; d8(An,Xn),Dn; abs.W,Dn; abs.L,Dn; d16(PC),Dn; d8(PC,Xn),Dn; #imm,Dn
- `aslb`: #imm,Dn; Dn,Dn
- `aslw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `asll`: #imm,Dn; Dn,Dn
- `asrb`: #imm,Dn; Dn,Dn
- `asrw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `lslb`: #imm,Dn; Dn,Dn
- `lslw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `lsrb`: #imm,Dn; Dn,Dn
- `lsrw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `rolb`: #imm,Dn; Dn,Dn
- `rolw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `roll`: #imm,Dn; Dn,Dn
- `rorb`: #imm,Dn; Dn,Dn
- `rorw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `rorl`: #imm,Dn; Dn,Dn
- `roxlb`: #imm,Dn; Dn,Dn
- `roxlw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `roxll`: #imm,Dn; Dn,Dn
- `roxrb`: #imm,Dn; Dn,Dn
- `roxrw`: #imm,Dn; Dn,Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `roxrl`: #imm,Dn; Dn,Dn
- `tas`: Dn; (An); (An)+; -(An); d16(An); d8(An,Xn); abs.W; abs.L
- `trapv`
<!-- jw:cpu-forms:end -->

A7 is an ordinary operand wherever An appears in the LEA, MOVEA, MOVEM, JSR,
CLR.L, add, subtract and compare forms above, in `d16(An)` to `(An)+` (MOVE.B),
in `d16(An)` to Dn and Dn to `(An)+` (MOVE.W), and in every MOVE.L form except
Dn to `(An)+`. Its value lives in `sp`, and a byte step on A7 is two. The other
older MOVE forms stay limited to A0 through A6. Byte MMIO remains unsupported.

The signed branches use N, Z and V and preserve the condition codes. The
required CPU check exercises both displacement widths and directions using
the Motorola condition table. It also tests a direct-loaded compare-and-branch
guest, with a reversed comparison as a failure control.

Eight byte-displacement comparisons come from the
[pinned SingleStepTests Bcc corpus](https://github.com/SingleStepTests/m68000/blob/64b253116a3de04aaac4346c43680960dc9b67e5/v1/Bcc.json.bin)
with SHA-256 `1f3df93507e9be800d8cced3d7f9f59d2b562e3f23b46badc23b5bb459383ed9`.
The test retains the branch opcode, incoming CCR, relative next PC and
zero-based record index. The MIT notice is in `tests/SingleStepTests-MIT.txt`.
These are MAME-generated comparisons of instruction semantics. They do not
qualify physical CPU, prefetch or Jaguar bus timing.

Byte RAM may be odd. Data-register results keep the bits outside the operation
size. MOVE, AND, ANDI, NOT, CLR, SWAP, TST, MULU and DIVU preserve X, set N/Z
from the operand or result (the quotient for DIVU) and clear V/C. ADD, ADDI,
ADDQ, SUB, SUBQ and NEG set X from carry or borrow; CMP, CMPA and CMPI preserve
X. Shifts put the last bit shifted out in C and X and clear V. BTST changes only
Z. LEA computes a wrapping 32-bit address without dereferencing it or changing
flags; an inaccessible result faults only on later access. MOVEA, ADDA, SUBA and
ADDQ/SUBQ to An preserve CCR. DBRA preserves all flags and upper Dn, decrements
its low word and branches unless that word becomes FFFF; its signed displacement
is relative to opcode+2.

DIVU.W with a zero divisor faults with `JW_FAULT_DIVIDE_BY_ZERO`. No state
changes, the fault address is the instruction address and no 68000 exception is
taken. A quotient above FFFF leaves the destination unchanged, sets N and V,
clears Z and C and keeps X. Motorola leaves N and Z undefined there; they
follow the corpus described below.

The forms added for profiles 2 and 3 validate complete extensions, operand
accesses and the successor PC before committing the candidate state and a bounded list of up to
16 writes, applied together. Multiple-register transfers, PEA, JSR, RTS, CLR.L
and ADDQ.L to abs.L reach RAM only. Failed instructions also preserve input, EA
increments, device state and work counters; only documented fault metadata
changes.

The CPU check compares single instructions with a committed slice,
`tests/data/m68000-slice.bin` (SHA-256
`ceed8abf62bb5d4cc68058e2145e1250d7f0f4f2efc6687a3154eb7032596d01`), extracted
from the
[SingleStepTests m68000 corpus](https://github.com/SingleStepTests/m68000/tree/64b253116a3de04aaac4346c43680960dc9b67e5/v1)
at commit `64b253116a3de04aaac4346c43680960dc9b67e5`. It holds 39 families and
6658 compared cases: 200 per family, except where fewer are usable: ADD.w 132,
BTST 40, CMP.w 28, DBcc 72, MOVE.b 51, MOVE.w 113, MOVEA.w 34, MOVEtoSR 6 and
PEA 182. Cases are left out when their addressing mode is not listed, when STOP
or MOVE to SR starts in user mode (privilege), when they raise an address error,
when the written status sets T or clears S, or when they divide by zero.

Slices are additive and immutable: a later slice never changes an earlier one.
The first addition is `tests/data/m68000-breadth-1.bin` (SHA-256
`64d4024b373e9c9cadeb1cb6b3d4009d88e908722cf6ef0fe86343cf449a83f7`) from the
same upstream commit. It holds two families, EXT.w and EXT.l, with 200 compared
cases each. The slice is written by the same script with `--set tracer`; the
harness binds each slice to its own pinned table by order.

The second addition is `tests/data/m68000-breadth-2.bin` (SHA-256
`be98d72a41ccc2da89a7f4c114d0773b59c103999831512311b7252bc3f74e22`) from the
same upstream commit, written with `--set stack`. It holds 18 families with 200
compared cases each, 3,600 in all: ADDX and SUBX in byte, word and long size
(register and predecrement pairs), ABCD, SBCD, EXG, MOVEP in word and long
size, LINK, UNLK (file name UNLINK), BSR, RTR and ANDI, ORI and EORI to CCR.
The only case left out is a raised address error: ADDX.w 817, ADDX.l 829,
SUBX.w 854, SUBX.l 827, UNLINK 1,115, BSR 1,271 and RTR 1,215 cases; every
other reason (addressing mode not listed, privilege, written status, divide by
zero) removes none in these families. The cases are MAME-generated and
MIT-licensed (`tests/SingleStepTests-MIT.txt`) like the other slices.

The third addition is `tests/data/m68000-breadth-3.bin` (SHA-256
`cfd51263e8c9a0c6f3c25e1b4bdeb4dc7e8f9a80b5496f7ca142bc14e57a5e2e`) from the
same upstream commit, written with `--set ea`. It holds 13 families with 200
compared cases each, 2,600 in all: OR, EOR and AND in byte, word and long size
and NOT in each size, each with its immediate-to-effective-address form (ORI,
EORI, ANDI), and DIVS. Every pair is one effective-address mode of one form
(11 data modes, 7 memory-alterable modes or 8 data-alterable modes as the manual
allows) and its compared count is pinned. AND.l+ and NOT.b+ read the AND.l and
NOT.b source files again and leave out the pairs the first slice already lists
(AND.L to Dn from Dn and d16(An), ANDI.L to Dn, NOT.B Dn), so no case is counted
twice. Cases left out are raised address errors only: OR.w 1,062, OR.l 1,077,
EOR.w 985, EOR.l 966, AND.w 1,069, AND.l+ 918, NOT.w 991, NOT.l 1,029 and DIVS 982,
plus 401 AND.l and 388 NOT.b cases of pairs that belong to the first slice
(addressing mode not listed); privilege, written status and divide by zero
remove none. The cases are MAME-generated and MIT-licensed
(`tests/SingleStepTests-MIT.txt`) like the other slices.

The fourth addition is `tests/data/m68000-breadth-4.bin` (SHA-256
`e05a932bc605e07dddc2bd48fa6ab0168a43def2dc1505d585fdd434b96fc82c`) from the
same upstream commit, written with `--set unary`. It holds 12 families with 200
compared cases each, 2,400 in all: NEGX in byte, word and long size, NBCD, Scc
(the condition field is free, so each pair covers all sixteen conditions), BCHG,
BCLR and BSET in the dynamic and static forms, the rest of BTST (BTST+: the
dynamic form over every data mode and the static form over every data mode
except the immediate), JMP over the seven control modes, MULS.W over the 11 data
modes and MOVE to CCR over the 11 data modes. Every pair is one
effective-address mode of one form and its compared count is pinned. BTST+ reads
the BTST source file again and leaves out the pair the first slice already
lists (BTST #imm,Dn). Cases left out are raised address errors only: NEGX.w 963,
NEGX.l 957, JMP 1,228, MULS 952 and MOVE to CCR 996, plus 40 BTST cases of the
pair that belongs to the first slice (addressing mode not listed); privilege,
written status and divide by zero remove none. TAS and TRAPV are not in these
slices because the upstream marks both as not verified. The cases are
MAME-generated and MIT-licensed (`tests/SingleStepTests-MIT.txt`) like the other
slices.

The fifth addition is `tests/data/m68000-breadth-5.bin` (SHA-256
`2c46ac6a3d2e877962747845c3e2f8f095724620bdc4ac94978a7b3f5bf3cf56`) from the
same upstream commit, written with `--set shifts`. It holds 24 families with 200
compared cases each, 4,800 in all: ASL, ASR, LSL, LSR, ROL, ROR, ROXL and ROXR in
byte, word and long size, each with an immediate count and a count in a data
register, and in word size the seven memory-alterable forms that shift by one
bit. The long forms of ASR, LSL and LSR read the first slice's source files again
(ASR.l+, LSL.l+ and LSR.l+) and list only the register-count pair, because the
immediate-count pair belongs to the first slice; the 3,734 cases of those source
files that belong to that pair are left out as addressing mode not listed. Every
pair is one form and its compared count is pinned. Cases left out are raised
address errors of the memory forms only: ASL.w 279, ASR.w 283, LSL.w 262, LSR.w
288, ROL.w 291, ROR.w 297, ROXL.w 272 and ROXR.w 276; privilege, written status
and divide by zero remove none. With the exceptions slice described
below the slices together are 2,623,198 bytes (about 2.5 MiB). The cases are MAME-generated and MIT-licensed
(`tests/SingleStepTests-MIT.txt`) like the other slices.

The sixth addition is `tests/data/m68000-exceptions-1.bin` (SHA-256
`166a838cb731782a59e378f8469f2dc2a565439b45b80eaf8b2fa3733d4f2349`) from the
same upstream commit, written with `--set exceptions`. Unlike the earlier slices
it keeps the cases that end in an exception frame, among them the privilege
violation, and it replays on the exceptions profile (profile 4) with the status
register and both stack pointers of the case as recorded, so user-mode cases stay
in user mode. It holds 16 families with 100 compared cases each, 1,600 in all:
TRAP, TRAPV, line-A, line-F, CHK.W over the 11 data modes, ANDI, ORI and EORI to
SR, MOVE to SR over the 11 data modes, MOVE from SR over the 8 data-alterable
modes, MOVE to and from USP, RESET, STOP in two families (the frame cases and the
executed cases, which end at different program counters) and RTE. Of the 1,600
compared cases 1,106 end in an exception frame and 494 execute; 961 start in
user mode. Each frame case compares the registers, both stack pointers, the
status register, the next program counter (the handler address read from the
vector) and every written RAM word, the six frame bytes included. Cases left out,
by reason: 3,733 of the other kind than the family keeps (the supervisor RESET
cases, which profile 4 does not implement, among them, and the STOP cases that
belong to the other family), 3,013 raised address errors and 18,023 whose
initial, final or restored status register has the trace bit or bits outside
0x271f (the machine refuses those); privilege and divide by zero remove none
because privilege frames are the evidence there and the upstream has no zero
divide frames. Only one RTE case that executes survives the status filter,
because the upstream draws random restored status registers; the RTE evidence of
this slice is therefore almost entirely the privilege violation. The slice is
sampling evidence from one emulator and is not independent silicon evidence.
It covers privilege and frame mechanics for the exception kinds named above;
it holds no trace, address-error or bus-error frame (the address-error cases are
left out and the trace bit is refused by the machine), no zero-divide frame (the
upstream has none) and no plain illegal-word frame beyond the line families.
Its TRAPV cases in particular are sampling only, because the upstream says its
TRAPV cases are not verified; the manual-derived vectors stay the primary
evidence for TRAPV.

The shifts and rotates follow the manual's operation diagrams. A register count
is the value of the count register modulo 64, an immediate count field of 0 means
8, and a memory form shifts a word in RAM by one bit. A count of 0 leaves the
operand and the extend flag, clears C and V (ROXL and ROXR set C to X), and the
rotates through X use a period of the operand size plus one bit. ASL sets V when
the sign changes at any time during the shift. Counts above the operand size
follow the manual and are also sampled by the corpus, which is MAME-generated, so
the hand-derived boundary vectors (counts 0, 1, the size, size plus one, 31, 32,
33, 63 and 64 of every operation and size) come from a one-bit-at-a-time model of
the manual and not from the decoder.

The manual lists the N and V flags of ABCD and SBCD as Undefined, and it does not
define the result for invalid decimal digits. The decoder follows the corpus for
those: N is bit 7 of the result, V is set by bit 7 of the result against bit 7 of
the uncorrected binary value, and the decimal correction rules are written in
`src/cpu_operand.h`. The hand-derived vectors state the values of those flags,
but they are not accuracy evidence for them; the manual defines only the result,
C, X and Z for valid digits.

After a DIVS overflow, where the quotient does not fit in 16 signed bits, the
destination is unchanged and V is set; N and Z are undefined in the manual there,
so they follow the corpus (N set, Z clear) and the hand vectors state them but do
not present them as manual evidence. A zero divisor raises the project's
`JW_FAULT_DIVIDE_BY_ZERO` at the instruction address with no state change, not a
68000 exception, until profile 4. Read-modify-write destinations of OR, AND,
EOR, NOT and their immediate forms are RAM only: a device address faults with
`JW_FAULT_ADDRESS` and nothing is read or written.

The unary, bit and jump forms follow the same rule. NEGX, NBCD, Scc, TAS and the
modifying bit operations (BCHG, BCLR, BSET) read and write a memory operand in one
instruction, so a memory operand must be RAM: a device or out-of-RAM address
faults with `JW_FAULT_ADDRESS` at that address and nothing, including an (An)+ or
-(An) register update, is committed. NEGX and NBCD leave Z unchanged unless the
result is nonzero and copy C into X; NBCD defines its result, C, X and Z from the
manual and its N and V follow the corpus. Scc writes `0xff` or `0x00` and changes
no flag. A bit operation takes its bit number modulo 32 on a data register and
modulo 8 on memory, and changes only Z. JMP pushes nothing; an odd or out-of-RAM
target faults with no state change. MOVE to CCR writes only the low five bits.

TAS is not in the first five slices and TRAPV only in the exceptions slice, as sampling evidence, because the upstream marks both as
not verified; their evidence is the hand vectors written from the manual. TAS
performs its read-modify-write as an ordinary RAM read then write; the bus
behavior of a locked cycle on this machine's devices is not claimed.
TRAPV with V set faults as an unsupported opcode, `JW_FAULT_UNSUPPORTED_OPCODE` at
the instruction with nothing changed, until profile 4 takes the exception; with V
clear it only advances the program counter.

The check pins the compared count of each listed instruction pair, checks every
opcode against its recorded pair and rejects a repeated case. Some pairs have
little or no corpus evidence: `BRA.W` has no case in the slice, so only its
hand-derived vector covers it, and `MOVE.L #imm,abs.L` has one case.

The harness takes A7 from SSP or USP by the initial S bit, forces S and clears T
and unused bits in the initial SR. Upstream PC values are four bytes past the
instruction address, except that the final PC of STOP is already the next
instruction address. These rules apply to the slices that replay on profile 2.
The exceptions slice replays on profile 4 and keeps the initial status register,
so S and the stack pointer in use come from the case. The slices that replay on
profile 2 are replayed a second time on profile 4 with the same forced supervisor
mode and the same pinned counts: their cases hold no exception, so profile 4 must
give the result profile 2 gives, and it does for all 20,458 compared cases (the
second pass compares both stack pointers as well). Instruction bytes and RAM are used as recorded. It runs through a flat 24-bit memory that exists only in a test build
and is not in the shipped library. To regenerate the slice, download the listed
files into a new directory outside the repository and run

```sh
python3 -I tools/make_m68000_slice.py CORPUS_DIRECTORY tests/data/m68000-slice.bin
python3 -I tools/make_m68000_slice.py --set tracer CORPUS_DIRECTORY tests/data/m68000-breadth-1.bin
python3 -I tools/make_m68000_slice.py --set stack CORPUS_DIRECTORY tests/data/m68000-breadth-2.bin
python3 -I tools/make_m68000_slice.py --set ea CORPUS_DIRECTORY tests/data/m68000-breadth-3.bin
python3 -I tools/make_m68000_slice.py --set unary CORPUS_DIRECTORY tests/data/m68000-breadth-4.bin
python3 -I tools/make_m68000_slice.py --set shifts CORPUS_DIRECTORY tests/data/m68000-breadth-5.bin
python3 -I tools/make_m68000_slice.py --set exceptions CORPUS_DIRECTORY tests/data/m68000-exceptions-1.bin
```

The script lists the files a set needs with `--list-sources SET`.

The script checks a pinned digest for every source file. The upstream MIT notice
is in `tests/SingleStepTests-MIT.txt`. These are MAME-generated comparisons of
instruction semantics. They are not hardware, prefetch or bus-timing evidence.
Separate hand-derived vectors from the Motorola manual cover each listed
instruction and addressing-mode pair and the refusal cases.

Instruction and word/long accesses are explicit big-endian RAM accesses, even aligned and completely
inside 0..0x1fffff. Addresses above the 24-bit space are rejected, not masked.
Selected TOM timer/interrupt, controller, OP video and serial-audio word-registers
are additionally mapped. Profiles 2 and 3 also accept a 16-bit write of any value
to 0xF00058 (BG) and a 32-bit write of zero to 0xF02114 (G_CTRL) and 0xF1A114
(D_CTRL). The values are discarded. Other widths and values, reads and the
diagnostic profile fault, and no background color, GPU or DSP behavior is
modeled. These are software mappings; no RAM mirroring, physical capacity,
retail reset or cycle accuracy is claimed.
A failed instruction commits no PC/register/RAM write. Its fault record persists
until reset/load. Earlier completed work remains; actual_steps, retired count,
fault PC/opcode/address distinguish partial execution from invalid API calls.

Two separate pad masks declare d-pad, A/B/C, Option, Pause, 0–9, star and hash.
Unknown bits are invalid; opposite directions remain representable. Both ports
latch on each committed step only; the supported guest read sees that step's
candidate masks. Zero/refused/failed-instruction calls do not latch. Selected
standard digital matrix behavior is implemented; electrical timing is unqualified.

Raw video uses native C uint32_t XRGB integers (`0x00RRGGBB`) with dimensions,
stride in pixels, field index, interlace and validity fields. Raw audio
uses native int16_t interleaved samples with frame count, channels, rate and
validity. These are C element layouts, not serialized host-independent byte
formats. Profile1's selected OP path produces complete new16×2 fields as described in the
[A/V contract](av-diagnostic.md#implemented-op-video-subset); serial audio follows the exact software cadence in the same contract.
Profile 2's [160×120 indexed and RGB16 layouts](av-diagnostic.md#development-profile2-authored-guests-and-useful-bitmap)
share the output format, as does profile 3's [320×240 RGB16
layout](av-diagnostic.md#development-profile3-320240-rgb16-bitmap). The source-driven schedule is documented in the
[development guest contract](development-guest.md#useful-timed-source-guest).
Borrowed buffers last until the instance's next committed step (including partial
fault), reset, accepted replacement or destruction. Copy before further work.

### CPU evidence record

The CPU is partial. This record states what the committed corpus slices are, what
was filtered out of them and what they do not establish. Every slice is a file of
`tests/data` extracted by `tools/make_m68000_slice.py` from the pinned upstream
commit `64b253116a3de04aaac4346c43680960dc9b67e5`; each source file is fetched
from `https://raw.githubusercontent.com/SingleStepTests/m68000/64b253116a3de04aaac4346c43680960dc9b67e5/v1/NAME.json.bin`
and its SHA-256 is checked by the script before use. Counts are the totals of the
generator's own report; "filtered" counts are source cases removed before
selection, by reason.

| Slice file | Bytes | SHA-256 | Families | Compared cases | Filtered: mode_not_listed, privilege, address_error, unsupported_status, divide_by_zero |
| --- | --- | --- | --- | --- | --- |
| `m68000-slice.bin` | 771,972 | `ceed8abf62bb5d4cc68058e2145e1250d7f0f4f2efc6687a3154eb7032596d01` | 39 | 6,658 | 67,516, 1,294, 3,275, 937, 0 |
| `m68000-breadth-1.bin` | 44,828 | `64d4024b373e9c9cadeb1cb6b3d4009d88e908722cf6ef0fe86343cf449a83f7` | 2 | 400 | 0, 0, 0, 0, 0 |
| `m68000-breadth-2.bin` | 437,441 | `be98d72a41ccc2da89a7f4c114d0773b59c103999831512311b7252bc3f74e22` | 18 | 3,600 | 0, 0, 6,928, 0, 0 |
| `m68000-breadth-3.bin` | 323,406 | `cfd51263e8c9a0c6f3c25e1b4bdeb4dc7e8f9a80b5496f7ca142bc14e57a5e2e` | 13 | 2,600 | 789, 0, 9,079, 0, 0 |
| `m68000-breadth-4.bin` | 284,946 | `e05a932bc605e07dddc2bd48fa6ab0168a43def2dc1505d585fdd434b96fc82c` | 12 | 2,400 | 40, 0, 5,096, 0, 0 |
| `m68000-breadth-5.bin` | 548,852 | `2c46ac6a3d2e877962747845c3e2f8f095724620bdc4ac94978a7b3f5bf3cf56` | 24 | 4,800 | 3,734, 0, 2,248, 0, 0 |
| `m68000-exceptions-1.bin` | 211,753 | `166a838cb731782a59e378f8469f2dc2a565439b45b80eaf8b2fa3733d4f2349` | 16 | 1,600 | 3,733, 0, 3,013, 18,023, 0 |

The seven slices are 2,623,198 bytes in all. The exceptions slice replays on
profile 4 only. The rights note is the same for every slice: the SingleStepTests
MIT notice shipped as `tests/SingleStepTests-MIT.txt` covers the vendored data.

- The corpus is generated by MAME. It is one emulator's behavior, not a second
  independent implementation, and no second-emulator differential was run.
  Matching it is regression and sampling evidence, not proof of silicon
  behavior.
- TAS is not in the vendored corpus because the upstream marks it as not
  verified. TRAPV is in the exceptions slice as sampling evidence only, for the
  same reason; the evidence of both is the hand-derived vectors from the manual.
- Where the manual leaves a flag undefined, the decoder follows the corpus: N and
  V of ABCD and SBCD, and N and Z of a DIVS overflow. The hand vectors state those
  values but do not present them as manual evidence.
- The exception model is not implemented. TRAP, CHK, address-error frames, the
  zero-divide vector and TRAPV with V set do not take a 68000 exception; those
  cases fault with project fault kinds (`JW_FAULT_UNSUPPORTED_OPCODE`,
  `JW_FAULT_ADDRESS`, `JW_FAULT_DIVIDE_BY_ZERO`) until the exception profile.
- The classification oracle in `tests/opcode_classes.c` is derived by hand from
  the NXP *M68000 Family Programmer's Reference Manual (Includes CPU32
  Instructions)*, document M68000PRM, Motorola Inc., 1992, cited under Opcode
  classification below. The manual is a primary source and is not vendored.

### Opcode classification

The supported set is checked against an independent classification of all 65,536
opcode words of the plain MC68000. The table is `tests/opcode_classes.c`, a test
file that no library target contains and that includes no project header. It was
authored from the *M68000 Family Programmer's Reference Manual (Includes CPU32
Instructions)*, document M68000PRM, Motorola Inc., 1992, as published by NXP at
<https://www.nxp.com/docs/en/reference-manual/M68000PRM.pdf>; the PDF read has
SHA-256 `06e4864b78da0e815054cead9326b7ec9914661f240fd39a455f2061ff47c4e8`. Its
header cites the sections and pages behind each rule group. The PDF and its text
are not part of this project. The rows are written in this project's own words
from bit patterns and effective-address validity, which are facts; no text from
the manual and no table or code from any emulator was copied or consulted.

Every word is legal, privileged, illegal, line-A or line-F. The sixth label,
unimplemented, is not authored: it is the set of legal or privileged words that
profiles 2 and 3 do not accept. Encodings the manual marks for later processors
(MOVE from CCR, MOVEC, MOVES, RTD, BKPT, the long multiply and divide, the
bit-field group, PACK and UNPK and others) are illegal here, and MOVE from SR is
not privileged on the plain MC68000. `jw-test-opcode-classes` steps every word
on profiles 1, 2 and 3. It requires that a refused word changes nothing but the
fault record, that every accepted word is legal or privileged, that every
accepted word is matched by an evidence row and every evidence row matches an
accepted word, and that profile 1 accepts exactly its legacy rows. Every opcode
word of every committed corpus slice must also classify as legal or privileged,
a cross-check from the pinned corpus against the table. No differential
against a second emulator has been run; if one is ever run it stays outside this
tree, offline and development-only. A test compares the generated statements in
this page and in [the support page](supported.md#the-68000-cpu) with the program
output, and requires every document that describes the CPU to call it partial.

## Persistent media versus snapshots

Cartridge media identity will depend on the admitted content/profile and selected
media kind. Snapshots additionally require versioned whole-machine state identity
and compatible restore semantics. Neither identity format, hash, serialization
nor compatibility promise exists while unsupported. Host durable files remain
outside the machine. Import spans are borrowed only for the call. Export storage
is caller-owned and unchanged on refusal; a valid written-count pointer is cleared
even on failure. NULL buffer with zero size/capacity is a valid unsupported query.
Non-NULL buffers of zero extent are permitted. Every instance, empty or loaded,
returns the same unsupported behavior for otherwise valid optional operations.

## Headless probes

The canonical verification command records its registered scope in each build's
`VerificationScope.cmake`. A `native-and-posix-file-route` build requires the
positive file-backed CLI and A/V capture/evidence cases. A
`native-with-host-admission-unavailable` build keeps the native cases and requires
the CLI refusal path, while listing the unavailable positive route cases in that
manifest. The local refusal seam checks that host admission stops before path
access; it does not qualify Windows runtime file I/O or capture.

```sh
build/verify-debug/jaggywar-headless probe --profile 1 --content build/verify-debug/authored.jgd --steps 0
```

The output includes actual native status, admission, actual steps and stop reason.
Exit codes: 0 query/admission/zero-work success, 2 usage, 3 host I/O, 4 native
refusal, 5 reserved execution unavailable, 6 internal/harness failure, 7 guest fault.
`executed` means at least one instruction retired, including before a later fault. Crashes or timeouts
are failed process evidence, never a native status. Numeric options accept only
decimal digits in uint32_t range; no signs, spaces or trailing text. Commands
require exactly their documented ordered arguments, rejecting duplicates. Paths
are argv elements rather than shell fragments and are excluded from JSON output.
The POSIX reader opens nonblocking then checks the actual descriptor is regular.
Windows host content admission is explicitly unavailable: it returns
`host_unavailable` (exit 3) before opening any path. Native core embedding and
profile query are independent of that host route. A test-only executable exercises
the same refusal branch locally; this does not qualify a Windows runtime.


## Generic bounded execution

```sh
build/verify-debug/jaggywar-headless run --profile 1 --content build/verify-debug/timer.jgd --steps 200 --pad0 16 --pad1 512 --observe 6144:8 --expect 12345678c0de0001
```

Both masks are required decimal uint32 values. Optional RAM observation uses
`ADDRESS:COUNT` (decimal, at most 256 bytes); optional `--expect` requires exactly
two hex digits per observed byte and at least one observed byte. Zero-length
observation remains valid without an expectation. Arguments are ordered and duplicates/refusals
are explicit. The runner uses public load/advance/inspect/read_ram only.

JSON distinguishes retired instructions, IRQ entries, stopped idle ticks, work,
virtual ticks, CPU/TOM/input/fault state and observed hex bytes. These are software
observations. No expectation means `expectation_checked=false`; successful native
execution alone supplies no independently checked guest semantics. Terminal
WAITING with no fault and any expectations matched exits 0; zero-work is a no-op
success; guest faults exit 7, exhausted budget exits 8 and a semantic mismatch
exits 6. A matching early marker cannot override fault/budget. Probe remains a
bounded native-call report, so its successful budget-limited call may exit 0.
Native refusal is exit 4; usage 2, host I/O/unavailable host 3, internal/harness 6.

## Guest controller input

Input availability now means the supported guest can word-write JOYSTICK and
word-read JOYSTICK/JOYBUTS, rather than only inspect a software mask. The current
call's masks are visible to a bus read in that successful step; candidate pads
commit only with actual work. Faulting instructions, zero-work and refused calls
do not latch them. Reset/replacement clears private row/output and input latches.
All21 standard controls on both ports use the independently checked active-low
matrix in the [A/V diagnostic contract](av-diagnostic.md#standard-digital-matrix).
Host mapping, physical timing, EEPROM and accessories remain unqualified.


A malformed autonomous OP field returns GUEST_FAULT with fault kind DEVICE after
that step's CPU/IRQ/idle work committed. The failed event publishes no partial
field or RAM header writeback. Earlier completed output may still be returned in
that partial call; check native status and stop reason before treating output as
successful execution. API refusal has zero work and empty result descriptors.
No new field means an empty descriptor, including zero-work with stored pixels.


Raw audio includes complete new stereo pairs, exact uniform rational rate/period
and per-pair active periods. Mixed rates clear the scalar fields and mark varied
cadence. No-new-pair results are empty. The nominal transport rate is software
policy, not a physical Jaguar clock or playback claim. The
[serial contract](av-diagnostic.md#implemented-serial-raw-audio) defines long-write
widths, half-edge/restart/overwrite rules, finite storage and borrowed lifetimes.

## Bounded raw capture

`capture` accepts run's ordered profile/content/steps/pad0/pad1 arguments and
optional bounded RAM observation/expectation. It emits actual video/audio integer
arrays and descriptor metadata before destroying its machine. Native OK/BUDGET
is a successful bounded capture with completed=false; raw absence stays explicit.
No expectation means no independent semantic verdict. Faults/refusals still fail,
even if earlier output exists. `run` retains budget exit8 and terminal semantics.
See the [combined guest trace and capture recipe](av-diagnostic.md#original-combined-guest-and-bounded-capture).
