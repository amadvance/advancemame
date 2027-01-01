# AdvanceMAME Agent Guide

**AdvanceMAME** is an arcade emulator by Andrea Mazzoleni built on the MAME 0.106 core (C-based drivers, before MAME moved to C++ devices and modern memory systems). It focuses on advanced video output (CRT modelines, scale effects like xBR/ScaleHQ), audio synchronization and portability (Linux x86_64/ARM/Raspberry Pi, DOS, Windows), built with GCC.

> [!IMPORTANT]
> Before backporting code from modern MAME or debugging a driver (comparison with official MAME, known emulation pitfalls), read [BACKPORT.md](BACKPORT.md). Before using the `-debug_*` options (interactive control, CPU traces, memory watches, snapshots, check of the save states), read [DEBUG.md](DEBUG.md).

---

## 1. Source Code Organization

- `mame/drivers/`: Game drivers (e.g. `raiden2.c`, `cps1.c`).
- `mame/vidhrdw/`, `mame/sndhrdw/`: Video and sound hardware.
- `mame/machine/`: Cryptography, co-processors and peripheral MCUs.
- `mame/includes/`: Driver headers and shared structures.
- `mame/mamedriv.c`: Master list of enabled drivers. Every added, renamed or restored set MUST be registered with `DRIVER( <name> )` matching its `GAME()` identifier, otherwise the ROM set is not recognized.
- `resource/mame/`, `resource/hbmame/`: Git repositories with the full MAME and HBMAME history (see BACKPORT.md for how to search them).

---

## 2. Build & Run

```bash
make -j$(nproc)                     # executable: obj/mame/linux/blend/advmame
make -j$(nproc) CONF_DEBUGGER=yes   # executable: obj/mame/linux/blend-debugger/advmame
```
`make` rebuilds the objects when one of their headers changes, except for the ones included almost everywhere, such as `driver.h`, `mame.h`, `cpuintrf.h` and `inptport.h` (see `GLOBALHEADERS_*` in `root.mak`). `make all` follows also these. Additions to them need only `make`, such as a new function, a new `#define` or a new value at the end of an enum, because the sources that use them are changed and rebuilt anyway. Run `make all`, also on the remote machines, only after changing something that the existing objects already use, otherwise they do not match the new ones and the program may crash: the fields of an existing structure, the value of an existing macro or enum constant (also when a new enum value is inserted before others, including a final counter such as `REGION_MAX`), or the parameters of an existing function when not all its callers are changed. If only a few files use what changed, removing their `.o` is enough. Never run `make clean` for this, and do not run `make all` in the other cases: a full build is slow, especially on the Raspberry Pi.

The debugger build defines `MAME_DEBUG`, uses a separate output directory and is required by `-debug_cpu`, `-debug_watch` and `-debug_break`.

**Always use `-output window`** when running AdvanceMAME, except on the Raspberry Pi (see 2.1). ROM paths are configured in `~/.advance/advmame.rc` (e.g. `/extra/advmame/rom`, `/extra/advmame/rom_cln`).

```bash
# Verify driver recognition and ROMs: exits at frame 1, or lists missing/mismatched ROMs with hashes
./obj/mame/linux/blend/advmame <driver_name> -output window -debug_exit 1
# Save a PNG every 10 frames to ~/.advance/snap/<driver_name>_<frame:05d>.png and exit at frame 200
./obj/mame/linux/blend/advmame <driver_name> -output window -debug_snap_step 10 -debug_exit 200
# Insert coin after 5s, press start 1s later, capture every 20 frames, exit at frame 600
./obj/mame/linux/blend/advmame <driver_name> -output window -script_play '{ delay(5000); simulate_event(coin1, 100); delay(1000); simulate_event(start1, 100); }' -debug_snap_step 20 -debug_exit 600
```
To explore a game deciding each step after looking at the previous one, prefer `-debug_remote` to a script written in advance: the game waits stopped for commands to run frames, press inputs, take snapshots, save and load states, and read the memory (see "Interactive control" in DEBUG.md):
```bash
./obj/mame/linux/blend/advmame <driver_name> -output window -debug_remote /tmp/advancemame/sock &
./support/remote.py /tmp/advancemame/sock "run 300" "press coin1 5" "run 60" snap
./support/remote.py /tmp/advancemame/sock quit
```
Common `simulate_event` identifiers: `coin1`, `coin2`, `start1`, `start2`, `p1_button1`, `p1_up`, `p1_down`, `p1_left`, `p1_right`.

`-debug_exit` disables throttling and prints the average FPS, so it is also used for performance measurements (see DEBUG.md).

### 2.1 Remote Test Machines

These machines are reachable with ssh from the local network, all with the user `pi` and a separate copy of the sources in `~/advancemame`:

- `raspberry/pc_ssh.sh`: fast x86_64 PC with 16 threads. Use it for slow builds, and to run many tests in parallel. ROMs and CHDs are in `/extra/advmame`, as in the local machine.
- `raspberry/berry_ssh.sh`: Raspberry Pi (aarch64, 4 cores, DRM/KMS video), selected by the argument: `4` for the Raspberry Pi 4 (default), `3` for the Raspberry Pi 3. Use it to verify the ARM build, the `drm` video driver and the performance on the Raspberry Pi. ROMs are in `/opt/advance/share/advance/rom`.

The scripts only open an interactive shell. To run a command, read the script to get the ssh command and the address of the machine (`berry_ssh.sh` has one for each argument), and use them directly:
```bash
SSH="sshpass -p <password> ssh pi@<address>"    # with the values in the script
# Update the remote sources with the local ones, then build only what changed
git ls-files -z | rsync -rlpc -i --from0 --files-from=- -e "${SSH% *}" ./ "${SSH##* }:advancemame/"
$SSH 'cd ~/advancemame && make -j$(nproc)' </dev/null
```

- **Sources**: Edit the local sources and send them with `rsync`, never the opposite. The remote sources are only for tests, so overwrite them without checking for remote changes. The `-c` option compares the content, and without `-t` the changed files get the remote time, so `make` rebuilds them.
- **Builds**: Always build in `~/advancemame`, on the PC and on the Raspberry Pi, and update it with `rsync` before every build, so only the last changes are compiled. Never build in a temporary copy: an old tree, or a copy deleted after the test, compiles everything again each time.
- **Temporary Files**: Use `/tmp/advancemame/` also on the remote machines, and remove your files at the end.
- **Running on the PC**: Use a private X server for each instance, such as `Xvfb :81 -screen 0 1024x768x24`, with `DISPLAY=:81` and `-output window`, and private `-cfg` and absolute `-dir_nvram`, `-dir_snap`, `-dir_diff` for each instance.
- **Running on the Raspberry Pi**: There is no X server, the video goes to the HDMI console, so do not use `-output window`. Pass `-device_keyboard none -device_joystick none -device_mouse none`, because the console input is not available from ssh, and `-input_idleexit 0` for the runs longer than two minutes. Run one instance at a time, and `sync` after a build before measuring the performance.

---

## 3. Development & Agent Workflow Rules

- **Efficiency First**: Prioritize maximum efficiency, even when this reduces emulation accuracy, provided the game remains functional.
- **Simplest Fix First**: When a problem shows up in a single game, find out why that game does it (log the PC, return address and stack of the triggering access, disassemble the routine, check which data really changes) before designing a fix. Prefer a targeted fix limited to that game, such as a flag set by its driver init that skips or ignores the costly operation, over a generic mechanism in a shared CPU, video or sound core. Build a generic mechanism only when several games need it or the targeted fix is unsafe, and present both options with their cost and risk before implementing either.
- **Coding Style**: Preserve the coding style and indentation of the file being modified. Use tabs for indentation in new files, except for backported files, which must preserve the indentation of the original source file. Avoid reformatting unrelated code.
- **Game Database**: When adding, removing, renaming, or modifying an AdvanceMAME game or its metadata, read GAMES.md. For standard games supported by MAME, metadata is generated automatically. Modify `support/curated.json` only when necessary (e.g. hacks/bootlegs that must be standalone root records rather than clones, curated descriptions, or specific links/modifications). Do not regenerate `games.json`.
- **Commit Messages**: For every change, provide a single line commit description. Do not use subsystem prefixes such as "psx spu: ..."; start directly with an imperative verb (e.g. "Fix ...", "Add ...", "Deactivate ...").
- **Git Commits**: Do not commit changes to Git unless explicitly requested to commit a specific change.
- **License and Copyright Headers**: All source files under `mame/` (C, C++ and headers) must start with these two lines, also when creating, backporting or updating them:
  ```c
  // license:<license-id>
  // copyright-holders:<Author 1>, <Author 2>, ...
  ```
- **Differences from MAME**: Whenever a file under `mame/` or `mess/` is changed so that it differs from MAME (backports, fixes, optimizations, removed or added features), add or update its `Differences from MAME:` section, a separate comment immediately after the top comment (e.g. `mame/cpu/sharc/sharc.c`). Describe the actual differences and why they exist, not the history of the changes. The reference is the current MAME (`resource/mame/`), not the old version the file derives from: do not document a change that the current MAME also has, or that affects code the current MAME no longer has, such as a fix already made there.
- **File Search Scope**: Search for files only in `/extra/advmame`, `/extra/mame` and the current directory. Never search the whole filesystem (e.g. `find /`). In the current directory, always prefer `git grep` over `grep`.
- **Temporary Files**: Create temporary files and directories under `/tmp/advancemame/`.

### 3.1 Development for the advance/, mame/ and mess/ directories

- **Language**: C99 (not C11/C++).
- **Format**: Enforce via `uncrustify -c uncrustify.cfg --no-backup <files>` on the modified files.
- **Indentation**: Tabs, no alignment.
- **Comments**: Use `/**\n * ...\n */` for multiline top comments preceding declarations and `/*\n * ...\n */` for multiline comments within code; multiline comments are written as sentences, starting with an uppercase letter and ending with a period. Use `/* first letter lowercase */` for single-line inline notes, without a final period.
- **No `//` Comments**: Use `//` only for the license and copyright-holders header lines.
- **No Separator Comments**: Do not add separator or banner comments such as `/***********/` or `/*-----------*/`.
- **Critical Comments**: Always add a comment at non-obvious critical points, especially around data-integrity invariants, crash recovery, fallback behavior, concurrency, and fatal versus best-effort error handling. Explain why the logic is required, not merely what the code does.
- **Safety Checks**: Avoid adding safety checks for conditions that never happen.
- **Type Casts**: Avoid type casts unless strictly necessary for compilation with -Werror and unavoidable by other means.
- **Naming**: snake_case for functions, UPPER_CASE for macros/constants.
- **Preferences**: Use 0 instead of NULL and '\0'. Use prefix ++variable and --variable instead of postfix where equivalent.
