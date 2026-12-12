# Play Jaggywar Catch on Steam Deck

Start in SteamOS Desktop Mode. Use the
[RetroArch 1.22.2 Linux x86-64 archive](https://buildbot.libretro.com/stable/1.22.2/linux/x86_64/RetroArch.7z)
and the [ES-DE 3.5.0 Steam Deck AppImage](https://packages.es-de.org/release/3.5.0/ES-DE_x64_SteamDeck.AppImage).
Extract RetroArch into `~/Applications`, keeping its AppImage and its companion
`.AppImage.home` directory together under their original names. Save ES-DE in
`~/Applications`. In Dolphin, mark both AppImages executable under their file
properties if needed.

Extract the Jaggywar archive to `~/Applications/Jaggywar Playtest`. The
extraction puts the core in `libretro/cores`, its info file in `libretro/info`,
and the game in `games`. Keep those directories together.

## Try RetroArch directly

In Konsole, run the commands below. If you chose different install locations,
adjust the first two variables. The configuration file belongs to this playtest
folder. Use this setup for a fresh extraction.

```sh
play="$HOME/Applications/Jaggywar Playtest"
ra="$HOME/Applications/RetroArch-Linux-x86_64/RetroArch-Linux-x86_64.AppImage"
cat > "$play/retroarch.cfg" <<EOF_CONFIG
libretro_directory = "$play/libretro/cores"
libretro_info_path = "$play/libretro/info"
config_save_on_exit = "false"
video_smooth = "false"
input_player1_a = "x"
input_player1_left = "left"
input_player1_right = "right"
input_exit_emulator = "escape"
input_quit_gamepad_combo = "4"
EOF_CONFIG
"$ra" --config "$play/retroarch.cfg" \
  -L "$play/libretro/cores/jaggywar_libretro.so" \
  "$play/games/Jaggywar Catch.jgd"
```

Press **RetroPad A** or keyboard **X** to start. Use the D-pad or arrow keys
to move the paddle under the falling block. A catch increments the score and
plays a short cue. A miss plays a different cue. After three misses, press A
again to restart. Expect a 4:3 playfield. Use RetroArch's Quit option,
**Start + Select**, or **Esc** to leave.

## Add the ES-DE entry

1. Start ES-DE once to create `~/ES-DE`, then exit.
2. Open the extracted `es_systems-jaggywar.xml`. Replace `@GAMES@`,
   `@RETROARCH@`, `@CONFIG@` and `@CORE@` with the full paths used above.
   Keep the command's double quotes and leave `%ROM%` as written. Use
   `&amp;` for an ampersand in an XML value.
3. Open `~/ES-DE/custom_systems/es_systems.xml`. If the file exists, back it
   up and paste the new `<system>` entry before its closing `</systemList>`.
   Keep any other entries. If the file is absent, create it with the new
   entry between `<systemList>` and `</systemList>`.
4. Restart ES-DE, open **Jaggywar Catch**, and launch **Jaggywar Catch** from
   its game list. Quitting RetroArch should return to that list.

If the system is missing, check the edited XML, the `games` directory and
the `.jgd` extension, then restart ES-DE. If RetroArch fails to open, retry
the direct command to see the error and verify its AppImage is executable.
For audio, check RetroArch's audio setting and SteamOS's output device.
You can remove the Jaggywar system entry or restore your XML backup to undo
the setup.

## Steam Deck observations

The software check uses the x86-64 frontend payloads on Ubuntu with a virtual
display and software graphics. On Deck, check Desktop Mode first, then add
the ES-DE AppImage as a non-Steam game if you want the Gaming Mode route.
Confirm handheld mappings, picture, audible cues, and return to ES-DE in each
mode you use.
