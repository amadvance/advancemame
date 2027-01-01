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
- `-debug_remote <socket>`: Control the game while it runs, with commands sent to a Unix socket. The game waits stopped for the commands, and runs without throttle, frameskip and real inputs. See "Interactive control". Not available on DOS and Windows.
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

## 2. Interactive control

With `-debug_remote` the game stops before the first frame and waits for the commands, sent with `support/remote.py`. Use it to explore a game, deciding each step after looking at the result of the previous one. Use `-script_play` for a known sequence to repeat, and for the performance measurements.
```bash
mkdir -p /tmp/advancemame/a && cp ~/.advance/advmame.rc /tmp/advancemame/a/cfg.rc
./obj/mame/linux/blend/advmame outrun -cfg /tmp/advancemame/a/cfg.rc -output window -device_sound none \
	-dir_nvram /tmp/advancemame/a -dir_snap /tmp/advancemame/a -dir_diff /tmp/advancemame/a -dir_sta /tmp/advancemame/a \
	-debug_remote /tmp/advancemame/a/sock &
./support/remote.py /tmp/advancemame/a/sock inputs "run 300" "press coin1 5" "run 60" "press start1 5" "run 300" "save start" snap
# Look at the PNG, then try something, and again from the same point
./support/remote.py /tmp/advancemame/a/sock "analog p1_pedalgas 100" "run 200" snap
./support/remote.py /tmp/advancemame/a/sock "load start" "analog p1_paddlex -50" "run 200" snap
./support/remote.py /tmp/advancemame/a/sock quit
```
The client executes its arguments in order, up to the first error, and waits for the socket if the game is still starting. Without commands it reads them from the standard input. Each command ends with a line `ok frame=<n> ...` or `error <reason>`, and the exit code is 1 in case of error.

- `run <frames>`: Run some frames, and stop again.
- `press <input> <frames>`, `hold <input>`: Press an input for some frames, or until released. The names are the ones of `simulate_event`, and it does not wait: use `run` to let the time pass.
- `analog <control> <value> [frames]`: Set an analog control, until released if the frames are not specified. The value is the position in percent, from -100 to 100, or from 0 to 100 for the pedals. For dials, trackballs and mice it is the number of steps for each frame.
- `release [input]`: Release an input, or all of them.
- `inputs`: List the inputs of the game with their names.
- `dip [name[=setting]]`: List the DIP switches and their settings, or change one.
- `snap [file]`: Write a PNG with the last frame of `run`, by default `<driver>_remote_<number:05d>.png` in `dir_snap`.
- `record_start [file]`, `record_stop`: Record the frames run in the meantime in `<file>.mng` and `<file>.wav`, by default `<driver>_remote_<number:05d>` in `dir_snap`. There are no time limits. Without `record_stop` the files are deleted at the exit. See "Recording a gameplay".
- `save <name>`, `load <name>`: Save or load the state `<driver>-<name>`. A load also restores the inputs active at the save, and the frame number. A state saved by another process is loaded with all the inputs released.
- `read <cpu>:<address>:<length>`, `write <cpu>:<address> <byte>...`: Access the program space of a CPU, with the addresses in the format of `-debug_watch` and the bytes in hex.
- `regs [cpu]`: Show the registers of the CPUs, and with the debugger build also the next instruction.
- `startup`: Save the current time as the `sync_startuptime` of the game, like the `startup` key. Use it at the end of the boot, found with `run` and `snap`. Before 2 seconds it removes the saved time, and after 180 it's an error. It's written at the exit in the configuration file in use: if it's a private copy, report the line `<driver>/sync_startuptime` to the one of the user.
- `reset`: Reset the game at the next `run`.
- `play`, `stop`: Run at normal speed with the real inputs until stopped. Use it to let a person reach a difficult point, and then save the state.
- `status`: Show the game and the frame.
- `quit`: Exit, and wait for the end of the process.

To choose a command from the result of the previous one, import the client, as a new process for each command is slow:
```bash
cd support && python3 - <<EOF
from remote import Remote
r = Remote("/tmp/advancemame/a/sock")
# run until a memory location changes, for at most 1000 frames
old = r.read(0, 0x4e00, 1)
for i in range(1000):
	r.command("run 1")
	if r.read(0, 0x4e00, 1) != old:
		break
print("\n".join(r.command("snap")))
EOF
```

- The inputs are sampled at the end of each frame, so the first frame of a `run` normally does not show the effect of a change.
- After a `load` there is no image until the next `run`.
- A `read` goes through the memory handlers: on a hardware register it can have side effects, like clearing an interrupt.
- A `save` can advance the game a little, if it has to wait for the end of the temporary timers.
- The same commands give the same result, and the same PNG, if the initial nvram is the same and the save states of the game are complete.
- The DIP switches changed are saved in the configuration file at the exit, as from the menu.
- Only the last frame of each `run` is displayed in the window, except with OpenGL.
- It can be used with the other debug options, but not with `-debug_state`.
- More games can run together, each one with its socket. Use private directories as in the example, otherwise also the save states are shared. On the Raspberry Pi run only one game at a time.

### 2.1 Recording a gameplay

Do not record while exploring, because the recording continues over a `load` and keeps also the failed attempts. Play in short segments, save after each one, go back with `load` when one fails, and keep the list of the good commands. Then load the first state, and repeat them while recording: the result is the same, also without the intermediate saves.
```bash
cd support && python3 - <<EOF
import random
from remote import Remote
r = Remote("/tmp/advancemame/a/sock") # 1942
def run(commands):
	for c in commands:
		r.command(c)
def lives():
	return r.read(0, 0xe101, 1)
run(["run 600", "press coin1 5", "run 60", "press start1 5", "run 420", "save s0"])
start = lives()
good = []
while len(good) < 45:
	segment = ["release", "hold " + random.choice(["p1_left", "p1_right", "p1_up", "p1_down"])] + ["press p1_button1 4", "run 8"] * 5
	r.command("load s%d" % len(good))
	run(segment + ["save s%d" % (len(good) + 1)])
	# the lives decrease only after the explosion
	run(["release", "run 130"])
	if lives() == start:
		good.append(segment)
	elif random.random() < 0.1:
		good = good[:-3]
run(["load s0", "record_start /tmp/advancemame/a/play"])
for segment in good:
	run(segment)
print("\n".join(r.command("record_stop")))
EOF
```
- The video has one frame every two, use `-record_video_interleave 1` to have all of them. `-norecord_video` and `-norecord_sound` disable one of the two files.
- To record a person, use `record_start` and then `play`. At the end use `stop` and `record_stop`.

## 3. Checking the save states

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
