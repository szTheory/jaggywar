# Jaggywar direct-load envelope v1

JGD1 is Jaggywar's bounded software direct-load envelope. Development profile 2
(`jaggywar-development-direct-load`, 160×120), profile 3
(`jaggywar-development-direct-load-320x240`, 320×240), profile 4
(`jaggywar-development-direct-load-exceptions`, 160×120, guest-visible
exceptions) and profile 5
(`jaggywar-development-direct-load-tom`, 160×120, TOM time base with
exceptions) each accept only envelopes that name their own ID; an instance
refuses an envelope for another profile with
`unsupported_profile`. The diagnostic fixture uses profile 1. It bypasses retail reset vectors, ROM/security
firmware, cartridge decoding and boot. It is not a historical Jaguar `.jag`,
COFF or ELF format. File extensions never select byte order or behavior. All
numbers below are unsigned **big-endian**.

| Offset | Width | Value |
|---|---|---|
| 0 | 4 | ASCII JGD1 |
| 4 | 2 | Version 1 |
| 6 | 2 | Header size 32 |
| 8 | 4 | Profile 1 diagnostic, 2 development 160×120, 3 development 320×240, 4 development 160×120 with exceptions, or 5 development 160×120 with the TOM time base; must match the machine instance exactly |
| 12 | 4 | Even load address, at least 0x1000 |
| 16 | 4 | Even entry, with a complete two-byte word inside payload |
| 20 | 4 | Even initial supervisor stack, 0x1004 through 0x200000 inclusive |
| 24 | 4 | Payload size, 2 through 65536 inclusive |
| 28 | 4 | Reserved flags, zero |
| 32 | payload size | Original authored bytes |

The span must contain exactly header plus payload. Load and payload must fit the
2 MiB software arena; arithmetic is checked before adding or copying. This is a
software admission limit, not qualified physical mapping. Stack is an initial
register value, without a protected or separately allocated stack promise.

The payload must be 2–65,536 bytes. Load must be even, at least `0x1000`, and
the complete payload must fit inside the arena. Entry must be even and leave a
complete instruction word inside the payload. Initial supervisor stack must be
even and between `0x1004` and `0x200000`, inclusive. The instance profile and
header profile must match before any machine state is changed. Admission copies
the bytes into fixed retained storage; accepted reset restores that payload and
its entry and stack into clean RAM. A rejected replacement leaves state, RAM,
retained payload and output storage unchanged.

## Refusal precedence

Validation stops at the first applicable row, before any mutation:

1. NULL machine/data: `invalid_argument`, including NULL data with zero size.
2. Total size above 65568: `limit_exceeded`, without accessing data.
3. Fewer than 32 bytes: `malformed_content`.
4. Magic or version mismatch: `unsupported_format`.
5. Header length mismatch: `malformed_content`.
6. Profile mismatch: `unsupported_profile`.
7. Reserved flags nonzero: `malformed_content`.
8. Payload length outside limits: `limit_exceeded`.
9. Exact total-length mismatch: `malformed_content`.
10. Load alignment/range/extent; entry alignment/containment; then stack
    alignment/range: `malformed_content`.

API version 1 and unknown API versions at create return `unsupported` and clear
the output machine pointer. An unknown configuration profile returns
`unsupported_profile`. The caller must provide a readable span of the claimed
length; a C library cannot discover arbitrary inaccessible pointers. Content
input must not overlap the instance allocation. Validated admission copies the
payload into fixed retained storage, clears previous RAM/state and resets to the
new entry/stack. No content-dependent allocation occurs. Caller bytes may be
changed or released after the call. A rejected replacement preserves all prior
metadata, progress, RAM and retained payload. Reset restores retained content and
initial registers into clean RAM; successful replacement clears the old tail.

The existing `jw-wrap-guest --wrap` and `--emit-hex` commands can select profile
5 explicitly with `--profile 5`. The default remains profile 2, including
`--emit-recorded`. The recipe's profile allowlist matches the wrapper. Profile 5
has the timing and register contract documented in the
[native API reference](native-contract.md#profile-5-tom-time-base); it currently
returns no rendered video field.

## Runnable authored boundary example

After canonical verification, the test build contains a tiny original envelope
generated from `tests/test_machine.c`:

```sh
build/verify-debug/jaggywar-headless admit --profile 1 --content build/verify-debug/authored.jgd
```

The POSIX CLI requires a regular file and reads at most 65569 bytes, including an excess
detection byte. Usage errors exit 2, host I/O errors 3, native admission refusals
4 and internal failures 6. JSON contains native status and initial state, excludes
raw paths and reports `executed:false`. Admission is not execution or retail boot.
Windows host admission returns `host_unavailable` before opening a path; it is not
a qualified host route. The native byte-span API has no filesystem dependency.

This example is the original C-emitted diagnostic fixture. The separately
assembled profile-2 guest, its tool identities, image digest, independent oracle
and rights notes are recorded in the [development guest guide](development-guest.md).
Both fixtures are covered by the project's Apache-2.0 license.

The guest wrapper keeps profile 2 as its default and can write a matching
profile-5 envelope explicitly in either supported wrapping mode:

```sh
build/verify-debug/jaggywar-wrap-guest --emit-hex fixtures/development/exceptions.hex profile5.jgd --profile 5
```

The ID is stored big-endian at JGD1 offset 8. A profile-5 instance refuses a
profile-4 envelope, and the reverse, without changing the loaded machine. The
TOM register and timing policy is described in the
[native profile-5 contract](native-contract.md#profile-5-tom-time-base).
