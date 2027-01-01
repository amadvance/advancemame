# AdvanceMAME Debug Guide

Reference for the `-debug_*` options of AdvanceMAME. How to compare with the official MAME and the known emulation pitfalls are in `BACKPORT.md`. Basic build, run and workflow rules are in `AGENTS.md`.

---

## 1. Options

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

## 2. Checking the save states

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
