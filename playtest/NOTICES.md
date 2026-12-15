# Playtest payload notices

- `jaggywar_libretro.so` contains the original Jaggywar adapter and native
  machine. Its third-party libretro ABI declarations are from the MIT header
  revision `ae22debd425c33fe355ac2e51d9a140d7e8b3fa6`. See
  `LICENSE-libretro.txt` for the upstream notice.
- `games/Jaggywar Catch.jgd` is the original project-authored catch guest.
  Its assembly and recipe are in `fixtures/development/catch.s` and
  `fixtures/development/catch.cmake` in the source tree. It contains original
  geometric art, glyph masks, literal stereo cues, and a JGD1 header.
- The core info file, ES-DE entry, and Steam Deck guide are project-authored.
  The archive contains no firmware, retail games, imported art, saves, or
  toolchain binaries.
- RetroArch, ES-DE, the operating system and the build toolchain are external.
  The archive is prepared for the owner's local playtest. Jaggywar's own material is
  licensed under Apache-2.0 (see `LICENSE` in the source repository). Any binary
  publication requires the owner's release decision.

[Upstream libretro ABI header](https://github.com/libretro/libretro-common/blob/ae22debd425c33fe355ac2e51d9a140d7e8b3fa6/include/libretro.h)
