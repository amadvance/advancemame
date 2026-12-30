# AdvanceMAME Backporting & Debugging Guide

Reference for porting fixes from modern MAME and debugging game drivers. Basic build, run and workflow rules are in `AGENTS.md`.

---

## 1. Researching MAME History

`resource/mame/` and `resource/hbmame/` are Git repositories with the full MAME and HBMAME history. Drivers were repeatedly moved (e.g. from `src/mame/drivers/` into vendor directories like `src/mame/nintendo/`, `src/mame/capcom/`), so:

- Always put `--` before the path and add `--follow` (e.g. `git -C resource/mame log --follow -- src/mame/drivers/raiden2.c`). Without `--`, Git fails if the path does not exist in HEAD; without `--follow`, older commits are missed.
- To find where a symbol changed or where a game was promoted from `NOT_WORKING`, search code changes with `git -C resource/mame log -S "<symbol_or_driver>"`.

---

## 2. Porting from Modern MAME

For files adapted from MAME, retain the license and copyright headers and the relevant part of the original top comment. When there are implementation or behavior differences, add a separate `/* ... */` comment headed `Differences from MAME:` immediately after the top comment, following examples as existing code. Describe the actual differences (APIs, rendering, synchronization, memory layout, timing or limitations). Omit this block when there are no differences to document.

In driver files, group the `GAME()` lines at the end of the file into these sections, in this order, each comment surrounded by blank lines (see `mame/drivers/cps2.c`):

```c
/* In MAME 0.XXX. */

/* In HBMAME 0.YYY, not in MAME 0.XXX. */

/* Only in AdvanceMAME, not in MAME 0.XXX and HBMAME 0.YYY. */
```

`0.XXX` and `0.YYY` are the versions of the installed `mame` and `hbmame` binaries. Omit a section without sets, and omit also the `/* In MAME 0.XXX. */` comment when the file has only MAME sets. When adding a set, put its `GAME()` line in the matching section, creating the section comment if the file does not have it yet.

Do not add games whose `support/external/catver.ini` category is listed in `support/exclude.json` (e.g. *Gambling*, *Tabletop*, *Quiz*, *Multiplay*, *Music Game*, *Slot Machine*). The category is the part before ` / `, without ` * Mature *` (`Tabletop / Mahjong` is *Tabletop*). When a backported driver also contains such sets, leave them out and port only the others. `support/mame_check.py` reads the same file to exclude these games from its missing-game lists.

1. **C vs C++ Device Hierarchy**: Modern MAME (0.155+) uses C++ classes derived from `driver_device` and `device_t`, `MCFG_*` macros and member handlers. AdvanceMAME uses C functions (`READ8_HANDLER`, `WRITE8_HANDLER`, `DRIVER_INIT`, `MACHINE_RESET`, `VIDEO_START`, `VIDEO_UPDATE`).

2. **Word vs. Byte Offsets**: Modern MAME 16-bit spaces (`AS_PROGRAM, 16`) pass word offsets (`offset 1` = byte 2), while AdvanceMAME memory maps use byte addresses (`ADDRESS_SPACE_PROGRAM, 8`, `AM_RANGE` in bytes). When porting address bit swaps or multiplexed registers, shift the masks: a modern `offset & 0x08` corresponds to `offset & 0x10` (e.g. a CRTC register word offset bit 3/4 swap is a byte offset bit 4/5 swap). Wrong masks compile without warnings but silently scramble tilemaps, palettes or sprite attributes.

3. **Hardware Registers & Reset Hooks**: Set hardware state variables (e.g. `r2_is_raidendx`) consistently in **both** `DRIVER_INIT` and `MACHINE_RESET`. Watch out for `DRIVER_INIT(child)` calling `DRIVER_INIT(parent)` when the parent initializes or resets variant flags.

4. **MCS-48 Oscillator Clocks vs. Machine Cycles (`/ 15`)**:
   - The legacy `mame/cpu/i8039/` core used by `I8039` and `I8048` expects machine-cycle frequencies in `MDRV_CPU_ADD`. Its `CPUINFO_INT_CLOCK_DIVIDER` value is descriptive; the scheduler does not divide the configured clock. Modern MAME's MCS-48 core divides internally and expects the oscillator frequency.
   - Configure `oscillator_hz / I8039_CLOCK_DIVIDER` (the divider is 15: internal divisions by 3 and 5). For Cube Quest, the PR-8210 controller uses `4410000 / I8039_CLOCK_DIVIDER` (294,000 machine cycles/s) and the Simutrek controller uses `6000000 / I8039_CLOCK_DIVIDER` (400,000 machine cycles/s).
   - Copying a modern oscillator clock directly runs the MCU 15 times too fast: serial pulses become too short, handshakes fail, and the main CPU may wait indefinitely for the peripheral.
   - If replacing the core with one that divides internally, pass the oscillator clock and remove the driver-side division exactly once; audit existing drivers to avoid dividing twice. Do not apply this divisor to unrelated CPU families.

5. **Lightgun Crosshairs Are Drawn by the Driver**: Modern MAME draws a crosshair for every `IPT_LIGHTGUN_X/Y` port declared with `PORT_CROSSHAIR`, while MAME 0.106 has no `PORT_CROSSHAIR` and draws nothing unless the driver calls `draw_crosshair(bitmap, x, y, cliprect, player)` at the end of its `VIDEO_UPDATE` (see `mame/drivers/3do.c` and `mame/drivers/konamim2.c`). When backporting a gun game, always add it:
   - Map the port value to screen coordinates over `Machine->visible_area`, with the same scaling the driver uses to convert the port into the position read by the game, so the crosshair is where the game sees the shot. If the visible area is cropped (e.g. to remove black borders), scale the gun position read by the game from the cropped area back to the full screen, otherwise the aim is offset.
   - Call `draw_crosshair()` for all the players, with the number of the player from 0. The crosshair of the player 1 is always visible, while the ones of the other players must be visible only when they are used: `draw_crosshair()` hides them until the player moves the gun, and again after 10 seconds without a movement. Never write this logic in the driver. It works only if the gun ports of the other players have the matching `PORT_PLAYER()`.
   - Verify with a snapshot after changing the port default values temporarily (e.g. `0x100`): `simulate_event(p1_left)` in `-script_play` acts on digital inputs only and does not move a lightgun, and on the desktop the real mouse moves the player 1 gun.
   - With no NVRAM file the game must be playable without any gun calibration: the shot must land under the crosshair as soon as the game starts. Verify it after deleting the NVRAM, firing at several positions (corners and center). If MAME relies on a calibration in the service mode, change the conversion of the gun position until the shots hit the crosshair with the factory settings of the game, and document the difference in `Differences from MAME`.
   - If the game reloads by shooting off screen, aiming at the border of the visible area (port value at its minimum or maximum) must count as off screen: a mouse or a lightgun stops at the border of the window and cannot leave the screen, and a cropped visible area can hide the positions that the original code treats as off screen. Verify that reloading works.

6. **Input Ports Have Names**: Give a `PORT_NAME()` to every button, pedal, steering wheel and other game specific control, because the TAB menu and the F1 help screen show it instead of a generic "P1 Button 1":
   - Use the name of MAME if it exists (without any `mainpcb:` prefix). Check it against the control it belongs to: MAME has mistakes, such as the brake of `overrev` named "Gas Pedal". Otherwise take it from a comment of the driver, the service mode, the manual or the control panel of the game. If the function is not known, leave the control without a name: never invent it, and do not trust comments copied from another game or marked as doubtful.
   - Write the name in `PORT_NAME()` and not in a comment (`PORT_NAME("P1 Punch")` and not `/* punch */`). Keep a comment only if it says something more.
   - Start the name with the player ("P1 Punch", "P2 Punch") when more players have the same control, because the TAB menu shows the name alone. The prefix is not needed in the single player games ("Gas Pedal", "Steering Wheel", "Shift Up").
   - When several games share an `INPUT_PORTS_START` definition, the names must be right for all of them. Otherwise add a definition with `PORT_INCLUDE` and `PORT_MODIFY` for the games with other functions (see `doa` and `vf2` in `mame/drivers/model2.c`).
   - In the games with pedals, number the buttons from `IPT_BUTTON1` without skipping the numbers of the pedals, even if MAME does it.

7. **NVRAM Files Are ZIP Archives**: `nvram/<driver>.nv` contains a `nv1/<tag>` file for each device (see `mame/nvram.c`):
   - Use the tag of the device in MAME, with `:` replaced by `_`: it's the name of the file that MAME writes in `nvram/<driver>/`. The generic handlers use `nvram`, `eeprom` for `nvram_handler_93C46`: set another tag of the generic ones with `MDRV_NVRAM_TAG()` after `MDRV_NVRAM_HANDLER()`. Never change the tag of an existing device, even if MAME does it, because the users lose its data.
   - In a `NVRAM_HANDLER()` use `EEPROM_load()`, `EEPROM_save()`, `nvram_read()` and `nvram_write()` with a different tag for each device. Never test `file`: the load functions return `FALSE` if the device is missing, and the default must be set for that device only.
   - Use the same contents of MAME when a simple conversion is enough, like `nvram_read16()` and `nvram_write16()` for the 16-bit memories, little-endian in the files, or `nvram_read16be()` and `nvram_write16be()` for the 16-bit flash memories, big-endian.
   - Do not save again the ROMs: for a big flash memory already filled by the ROMs save only the changed pages with `nvram_write_pages()`, that creates a `<tag>/<offset>` file for each changed range (see `mame/drivers/atvtrack.c`), or skip the chips identical to their ROM (see `mame/drivers/ksys573.c`).
   - The handler is called twice when saving, the first time only to compare the data, so it must not change the state of the machine.

---

## 3. AdvanceMAME Debug Options

Options marked *(debugger)* require the debugger build (`make -j$(nproc) CONF_DEBUGGER=yes`, which defines `MAME_DEBUG`), run as `./obj/mame/linux/blend-debugger/advmame`. Output files go to `dir_snap` (`~/.advance/snap/`) and are overwritten on each run.

- `-debug_snap_step <X>`: Save a PNG every `X` frames as `<driver>_<frame:05d>.png` (0 = disabled).
- `-debug_sound`: Record audio to `<driver>.wav` until exit, independent of manual recording keys and time limits and forces `sync_resample internal`, so the emulation is not locked to real time.
- `-debug_start <X>`: Enable CPU traces, memory watches, PC breakpoints, PNG snapshots and debug WAV capture from frame `X` (frames are numbered from 1; default 0 = immediately). Snapshot intervals and `-debug_exit` stay absolute (start 100 with step 10 first captures frame 100). Manual recording and scripted inputs are not delayed.
- `-debug_exit <X>`: Exit cleanly at frame `X`, or earlier at the end of an input `-playback`. Disables throttling, VSync and frameskip, and prints elapsed emulation time, frame count and average FPS, so it is also suitable for performance measurements. Timing starts at the initial emulation reset (excluding executable/ROM loading and shutdown) and continues across later resets; runs that end before timing starts (like a one-frame ROM check) print no timing. Disable snapshots, audio recording and tracing when measuring raw performance.
- `-debug_state <X>`: Check the save states. Save the state `<driver>-debug0` at frame `X`, run `-debug_state_length` frames (default 300), save `<driver>-debug1`, load the first state, repeat the same frames, save `<driver>-debug2` and exit. The checksums of the video and audio of each frame are written in `<driver>.state`. With `-debug_state_load` a new process loads `<driver>-debug0`, runs the same frames, and writes `<driver>-debug3` and `<driver>.load`. If the state is complete, the last three states and the checksums are equal. The calendar read by the games follows the emulated time, as with `-record` and `-playback`. See "Checking the save states".
- `-debug_cpu <N>` *(debugger)*: Trace instructions and registers to `<driver>.cpu` (`<N>` = CPU index, `-1` = all CPUs; default `-2` = disabled).
- `-debug_watch <cpu>:<address>:<length>` *(debugger)*: Log reads and writes overlapping one byte range of the CPU program space to `<driver>.watch`. Addresses are hex (optional `0x`), lengths decimal or `0x` hex, CPU indices decimal. Each line has frame, CPU, instruction PC, direction, access width, byte address and data. Covers banked RAM and handler accesses through the core memory accessors; direct pointer accesses and opcode fetches are not recorded.
- `-debug_break <cpu>:<address>` *(debugger)*: On the first matching PC, save the CPU instruction/register state to `<driver>.break`, then `<driver>.break.png` at the next video update (with CPUs suspended, even before the first frame), and exit. Registers are captured at the instruction hook, and the core may finish that instruction before suspension; the PNG is not an instruction-level rendering. The old PNG is removed first, so a missed breakpoint leaves no stale screenshot; use `-debug_exit` as a fallback.

`-debug_watch` and `-debug_break` are independent of `-debug_cpu` and gated by `-debug_start`. Only one watched range and one breakpoint per run; watch addresses/lengths are in bytes, breakpoint addresses in the CPU's native PC units.

Pitfalls:
- The snapshot taken on the same frame as `-debug_exit` can come out blank. Use an exit frame one past the last wanted snapshot (e.g. `-debug_snap_step 500 -debug_exit 4001`), otherwise a working screen looks like a black-screen bug.
- Some CPU cores do not dump registers in `-debug_cpu` traces (e.g. TMS32051 only shows the disassembly). To find which address a polling loop reads, add a temporary `fprintf(stderr, ...)` in the opcode handler, rate-limited because it runs millions of times.
- `-log` writes `advmame.log` in the current directory, overwriting any existing file with that name.

Examples:
```bash
# Trace CPU 0 and capture PNG/WAV from frame 100 to 120
./obj/mame/linux/blend-debugger/advmame <driver_name> -output window -debug_cpu 0 -debug_start 100 -debug_snap_step 10 -debug_sound -debug_exit 120
# Watch main CPU RAM and exit on a PC match (illustrative addresses)
./obj/mame/linux/blend-debugger/advmame loverboy -output window -debug_watch 0:8000:0x100 -debug_break 0:1234 -debug_start 100 -debug_exit 600
```

### Checking the save states

`support/state_check.py` runs `-debug_state` and `-debug_state_load` on many games in parallel, inserting a coin and starting the game, and reports the first different frame and the different records. Add `GAME_SUPPORTS_SAVE` only to the games that pass it:
```bash
# The configuration is copied for each run, and the nvram is always new
./support/state_check.py --cfg ~/.advance/advmame.rc --jobs 8 timeplt psurge
```
- Disable the script with `--coin 0` when the difference can come from the inputs, or for a `--start` before the end of the script.
- Few different images mean that the game is still in the boot or in a static screen: use `--start` and `--script` to reach the game.
- The inputs of the script must end before `--start`. An input inside the checked frames is played only once, and shows up as a false difference. The default script ends 5.2 seconds after `--coin`, so for the games with a long boot increase both `--coin` and `--start`.
- A game that reads the real time clock keeps the time in its memory, and that record is then always different, like the `ps2_ram` of `tekken51`.
- A game that resets itself, or that is reset by the watchdog, restarts the frame counter: the step runs again from the frame 0, and its records are not comparable.
- The frame counter starts again at each reset of the game: if the game resets itself before `--start`, the state is never saved and the check ends with a timeout.
- Repeat the check with another `--start` and `--length`: some values change only in a part of the game, and a value left over from the end of the first pass is noticed only if it is different from the one at the save.
- For the games that install themselves at the first boot, like the CPS3 and Seibu SPI ones, run the installation once with a private `-dir_nvram`, and pass that directory with `--nvram`.
- If `repeat` fails and `restart` gives the same result of the second pass, some state is not saved. If only `restart` fails, something is initialized only once, or is computed from data that is not in the state.
- The usual missing data are the static variables inside the handlers, the latches and the counters of the sound drivers, the callbacks of the temporary timers, the pointers to other data to set again in a postload callback, and the cached data to invalidate, like the dirty tiles and the JIT code.
- The timers allocated with `timer_alloc()` are already saved: do not adjust them in a postload callback, or their order and start time change.
- A state is saved only when no temporary timer is active: register the callbacks used with `timer_set()` with `timer_register_callback()`, or `timer_register_callback_ptr()`, near the variables of the driver, and their timers are saved too.
- The banks set with `memory_set_bankptr()` are already saved if the pointer is inside a memory region or a registered memory, and the RAM mapped inside a memory region is saved as the other one.
- A memory region written by the driver, like the RAM reached through a ROM bank or the memory of a cartridge loader, is not saved: register the written part with `state_save_register_memory()`. To copy a bank to a fixed position of a region use `memory_region_copy()`, that does the copy again after loading a state.
- The handlers installed at run time with `memory_install_*` are not saved: save the selection, and install them again in a postload callback (see `mame/vidhrdw/simpsons.c`). The restart loads the state in the first frame of a new process, to notice them.
- Save the pointers changed at run time, like a `videoram` selecting a page, with `state_save_register_global_ptr()`. The pointed memory must be registered, or be a memory region. For the constant tables use `state_save_register_constant()`.
- Use `state_save_register_func_preload()` for what must be done before the memory changes, like waiting for the other threads.
- Tables created at the first use, like the ones of `reset_adpcm()`, are missing in a new process: create them at the start.
- A postload callback has no active CPU, and must not write the ports or run the handlers.
- Register the variables with the same scope they have in the code: `state_save_register_global()` of a name hidden by a local variable saves the local one.

### Disassembling ROMs (unidasm)

`resource/unidasm` is MAME's standalone disassembler, for static analysis of ROM regions and binary dumps without running the emulator. Run it without arguments to print the usage, the options and the list of supported architectures:
```bash
./resource/unidasm
# Disassemble 64 bytes of a 68000 program, starting at offset 0x400 (-skip is decimal, -basepc is hex)
./resource/unidasm <file> -arch m68000 -skip 1024 -basepc 400 -count 64
```
The input is a raw binary: join interleaved ROMs (e.g. even/odd pairs) first. Use `-xchbytes` to swap the bytes of each pair. The source is `resource/mame/src/tools/unidasm.cpp`, built with `TOOLS=1`.

---

## 4. Comparing with Official MAME

Official MAME is `/usr/local/bin/mame`. On Linux, multiple `-rompath` entries are separated by semicolons inside quotes, not colons.

For sets flagged as imperfect or with ROMs needing a redump, MAME stops on a warning screen until a key is pressed, even with `-skip_gameinfo`, so scripted runs never start. Skip it with a `ui.ini` containing `skip_warnings 1` in a temporary directory passed with `-inipath`:
```bash
mkdir -p /tmp/advancemame/mameini && printf 'skip_warnings 1\n' > /tmp/advancemame/mameini/ui.ini
/usr/local/bin/mame <driver_name> -inipath /tmp/advancemame/mameini -rompath "/extra/advmame/rom;/extra/mame/rom;/extra/mame/image" -skip_gameinfo -window -nomaximize ...
```
`-inipath` also stops MAME from reading its usual `mame.ini`, so always pass `-rompath` explicitly, including the CHD directories (e.g. `/extra/mame/image`).

`skip_warnings 1` alone is not enough: MAME skips the screen only when `<cfg_directory>/<driver_name>.cfg` records the same warnings shown within the last 7 days (an `ui_warnings` element), so with a new or temporary cfg directory the screen still appears. Runs with `-seconds_to_run` below 300 never show it, which hides the problem in short tests and makes only long runs hang. For long runs write the record before starting, with one `feature` per imperfect or unemulated feature that `mame -listxml <driver_name>` lists (the driver itself and each device by its short name, e.g. `ymf271`):
```bash
mkdir -p /tmp/advancemame/mamecfg && now=$(date +%s) && cat > /tmp/advancemame/mamecfg/<driver_name>.cfg <<EOF
<?xml version="1.0"?>
<mameconfig version="10">
    <system name="<driver_name>">
        <ui_warnings launched="$now" warned="$now">
            <feature device="<driver_name>" type="graphics" status="imperfect" />
            <feature device="ymf271" type="sound" status="imperfect" />
        </ui_warnings>
    </system>
</mameconfig>
EOF
/usr/local/bin/mame <driver_name> -inipath /tmp/advancemame/mameini -cfg_directory /tmp/advancemame/mamecfg ...
```
A blocked MAME ignores SIGTERM: stop it with `kill -9` on its PID.

### Execution Traces (-debugscript)
Comparing instruction traces between AdvanceMAME and official MAME quickly pinpoints the branch, unmapped read or protection check where emulation diverges (boot freezes, protection traps). Create a debugger script (e.g. `/tmp/advancemame/trace.cmd`):
```text
trace /tmp/advancemame/mame_cpu.tr,maincpu,,{tracelog "%06X: A=%04X X=%04X Y=%04X S=%04X D=%04X P=%02X",pc,a,x,y,s,d,p}
go
```
```bash
/usr/local/bin/mame <driver_name> -rompath "/extra/advmame/rom;/extra/mame/rom" -debug -debugscript /tmp/advancemame/trace.cmd -seconds_to_run 3 -window -nomaximize
```
Then compare with an AdvanceMAME `-debug_cpu` trace (or debug logging in the CPU core or memory handlers) using `diff`.

### Inputs & Snapshots (-autoboot_script)
Create a Lua script (e.g. `/tmp/advancemame/test_mame.lua`) to simulate inputs and capture reference snapshots:
```lua
local frame = 0
emu.register_frame_done(function()
    frame = frame + 1
    -- Insert coin at frame 300, release at frame 310
    if frame == 300 then
        manager.machine.ioport.ports[":SYSTEM"]:field(0x10):set_value(1)
    end
    if frame == 310 then
        manager.machine.ioport.ports[":SYSTEM"]:field(0x10):set_value(0)
    end
    -- Take screenshot at frame 340
    if frame == 340 then
        manager.machine.video:snapshot()
    end
end)
```
```bash
/usr/local/bin/mame <driver_name> -rompath "/extra/advmame/rom;/extra/mame/rom" -autoboot_script /tmp/advancemame/test_mame.lua -seconds_to_run 6 -window -nomaximize -snapname /tmp/advancemame/mame_test
```
Find the port tag (e.g. `":SYSTEM"`, `":IN0"`, `":DSW"`) and field bitmask (e.g. `0x10` for `IPT_COIN1`) in the driver's `INPUT_PORTS_START` in `resource/mame/`.

### Memory Write Logs (Lua write taps)
To compare with an AdvanceMAME `-debug_watch` log, log the writes of official MAME to the same range with frame number and PC, without the interactive debugger:
```lua
local sp = manager.machine.devices[":maincpu"].spaces["program"]
local scr = manager.machine.screens[":screen"]
local cpu = manager.machine.devices[":maincpu"]
local f = io.open("/tmp/advancemame/mame_watch.log", "w")
tap = sp:install_write_tap(0x40f8000, 0x40fbfff, "watch", function(offset, data, mask)
    f:write(string.format("%d %08X %08X %08X\n", scr:frame_number(), cpu.state["PC"].value, offset, data))
end)
```
Keep the tap in a global variable, otherwise it is garbage collected and stops logging. Frame numbers drift between the two emulators, so align the logs on the sequence of events (e.g. commands written to a shared RAM register), not on absolute frames.

---

## 5. Emulation & Debugging Pitfalls

1. **Stale NVRAM/CFG**: Runs with memory bugs or incomplete protection persist corrupt state to `nvram/<driver>.nv` and `cfg/<driver>.cfg`. After the fix, the game keeps failing self-tests, freezing at boot or showing factory reset errors because it reloads that state. Always delete both files when testing fixes for boot freezes, EEPROM checksums or protection routines.

2. **Unmapped Memory Reads: 0x00 vs. Open Bus**: In MAME 0.106, unmapped space or unpopulated RAM (e.g. missing battery SRAM on bootlegs) often reads `0x00` instead of open bus or `0xFF`. Anti-piracy routines that expect bus noise or non-zero values then trap silently (infinite `BRA $` loops, display disabled, continuous resets). Check read handlers for unmapped regions, or bypass the check in `DRIVER_INIT` (e.g. patch an immediate `RTS`: `0x60` on 65816, `0x4E75` on 68000, `0xC9` on Z80).

3. **Audio Handshake Delays**: Main and sound CPUs (Z80, 68000, SPC700) exchange data through latches with ACK/Ready flags. While the sound CPU initializes or transfers samples, the main CPU can spin in a `while (!ACK)` loop for 50,000–300,000 instructions (50–100 frames), which looks like a freeze. Before assuming a boot freeze, check whether the PC is cycling on an audio latch, run longer (e.g. `-debug_exit 600`), and verify that the sound CPU reset lines and clocks are running.

4. **Interrupt Lines (`ASSERT_LINE` vs. `HOLD_LINE`)**: `ASSERT_LINE` keeps the interrupt active until software clears it (`CLEAR_LINE`) through a specific port. Without that write handler, the CPU re-enters the ISR forever and game logic halts. Prefer `HOLD_LINE` for standard raster/VBLANK interrupts unless the hardware latching and clearing behavior is verified and implemented.

5. **Sprite, Palette & DMA Buffering**: Many video chips render from a private buffer filled at VBLANK or by DMA, not from CPU-writable RAM. If the CPU writes correct data but the screen stays blank or sprites lag one frame, invoke buffering at VBLANK (e.g. `buffer_spriteram_w` or `video_eof_*`), and make sure DMA trigger handlers (e.g. COP tilemap or palette DMA) actually copy the memory instead of assuming CPU writes mutate video RAM directly.

6. **Signed Positions vs. Unsigned Limits**: Virtual laserdisc lead-in positions can be negative. Comparing a signed position with an unsigned count converts it to a large value: `track >= total_hunks / 2` can be true for a negative `track` when `total_hunks` is unsigned. In the Cube Quest Simutrek player, this clamped the head to the end of the disc on the first slider movement and left the firmware in its initialization or search loop. Keep positions and bounds in a consistent signed domain: derive a signed maximum after establishing that the count fits its type, then compare against it. Do not cast the position to unsigned or clamp valid lead-in positions to zero merely to silence a warning.

7. **68000 Interrupt Levels Are Not Combined**: In the 0.106 68000 interface (`mame/cpu/m68000/m68kmame.c`), `ASSERT_LINE` on line N sets the CPU level to N and `CLEAR_LINE` on *any* line sets it to 0. A `HOLD_LINE` vblank acknowledged while another level is pending (or asserted later than it) silently discards that pending interrupt, while modern MAME keeps each line separately. Typical symptom: a sub-CPU/DSP posts a request, raises an IRQ and polls forever for the acknowledge, and the main CPU idles in its frame loop without ever entering that handler (Taito JC Side by Side 2 froze after the boot tests with no 3D). Fix it in the driver: keep a pending-level mask, always assert the highest pending level, and install `cpunum_set_irq_callback()` to clear the auto-acknowledged levels and return the vector (see `jc_update_irq()` in `mame/drivers/taitojc.c`).

8. **Analog Ports Need `PORT_MINMAX`**: In MAME 0.106 an absolute analog port (`IPT_PEDAL*`, `IPT_PADDLE*`, `IPT_AD_STICK_*`, `IPT_LIGHTGUN_*`) without `PORT_MINMAX` keeps `analog.min = analog.max = 0`, while modern MAME defaults them to `0..mask`. The scale factors are computed from `default - min` and `max - default`, so a pedal with default `0x00` gets a zero range and never moves, whatever keys are pressed: the game then waits forever on screens like "STEP ON THE PEDAL TO START" (Final Lap R). Always add `PORT_MINMAX(0x00,0xff)` (or the matching mask, e.g. `0x3ff`) when backporting an analog port. Ports with a mid-scale default (e.g. `0x80`) may still work through the signed fallback, but their direction can be inverted. To find the missing ones, check each `PORT_BIT` of these types, including the modifiers on the following lines.
