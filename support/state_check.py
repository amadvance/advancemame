#!/usr/bin/env python3
"""
Check that the save states of some games are complete.

For each game a first process saves a state, runs some frames, loads the state
and runs the same frames again. A second process, with a new nvram, loads the
same state and runs the same frames. The final states are compared record by
record, and the video and the audio frame by frame. See -debug_state in
BACKPORT.md.

Usage: state_check.py [options] <game>...
"""

import argparse
import concurrent.futures
import os
import re
import shutil
import subprocess
import tempfile
import zipfile

SCRIPT = ('{ delay(%d); simulate_event(coin1, 100); delay(1000); simulate_event(coin1, 100); '
    'delay(1500); simulate_event(start1, 200); delay(1500); simulate_event(p1_button1, 200); delay(1000); simulate_event(start1, 200); '
    # the script starts again when it ends, never do it during the check
    'wait(0); }')

def run(args, game, directory, extra):
    # the nvram, the configuration and the other files must not come from the other runs
    work = tempfile.mkdtemp(dir=directory)
    command = [os.path.abspath(args.exe), game, '-cfg', args.cfg, '-output', 'window',
        '-device_keyboard', 'none', '-device_joystick', 'none', '-device_mouse', 'none', '-device_sound', 'none', '-nomisc_smp',
        # the script starts only after the startup time, that is different for each game
        '-sync_startuptime', 'none',
        '-dir_sta', directory, '-dir_snap', directory,
        '-debug_state', str(args.start), '-debug_state_length', str(args.length)]
    for name in ('nvram', 'hi', 'diff', 'memcard', 'inp'):
        path = os.path.join(work, name)
        os.mkdir(path)
        command += ['-dir_' + name, path]
    if args.nvram and os.path.exists(os.path.join(args.nvram, game + '.nv')):
        shutil.copy(os.path.join(args.nvram, game + '.nv'), os.path.join(work, 'nvram'))
    # the configuration is written at the exit
    shutil.copy(args.cfg, os.path.join(work, 'cfg.rc'))
    command[3] = os.path.join(work, 'cfg.rc')
    # no display is needed, the check reads the bitmap of the game
    env = dict(os.environ, SDL_VIDEODRIVER='dummy', SDL_RENDER_DRIVER='software')
    try:
        done = subprocess.run(command + extra, env=env, cwd=work, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=args.timeout)
        output = done.stdout.decode(errors='replace').strip().split('\n')[-1]
        return done.returncode, output
    except subprocess.TimeoutExpired:
        return -1, 'timeout'

def frames(path):
    data = {}
    try:
        with open(path) as f:
            for line in f:
                # the last line is truncated if the process was stopped at the timeout
                if not line.endswith('\n'):
                    break
                values = line.split()
                # a stopped process leaves a truncated line, continued by the next one
                if len(values) != 4:
                    continue
                step, frame, video, audio = values
                data.setdefault(int(step), {})[int(frame)] = (video, audio)
    except OSError:
        pass
    return data

# the order of the timers matters only if it changes the frames, and the hiscore
# are read only once even if a state is loaded
IGNORE = re.compile(r'/timer\.order$|/timer\.hiscore_periodic/')

def records(path):
    try:
        with zipfile.ZipFile(path) as z:
            return {i.filename: i.CRC for i in z.infolist() if not IGNORE.search(i.filename)}
    except (OSError, zipfile.BadZipFile):
        return None

def compare(args, name, base, other, base_records, other_records):
    if not other:
        return ['%s: not loaded' % name]
    result = []
    common = sorted(set(base) & set(other))
    if len(common) < args.length - 10:
        result.append('%s: only %d frames' % (name, len(common)))
    video = [i for i in common if base[i][0] != other[i][0]]
    # the samples of the frame in progress are not saved
    audio = [i for i in common[2:] if base[i][1] != other[i][1]]
    if video:
        result.append('%s: video different in %d frames from +%d' % (name, len(video), video[0] - args.start))
    if audio:
        result.append('%s: audio different in %d frames from +%d' % (name, len(audio), audio[0] - args.start))
    if base_records is None or other_records is None:
        result.append('%s: final state not saved' % name)
    else:
        diff = [i.split('/', 1)[1] for i in base_records if base_records[i] != other_records.get(i)]
        if diff:
            result.append('%s: %d records different: %s' % (name, len(diff), ' '.join(diff[:args.records])))
    return result

def check(args, game):
    directory = tempfile.mkdtemp(prefix=game + '-', dir=args.work)
    path = lambda name: os.path.join(directory, game + name)
    try:
        extra = args.option.split()
        if args.script:
            # as in SCRIPT, never start again
            extra += ['-script_play', '{ %s wait(0); }' % args.script]
        elif args.coin:
            extra += ['-script_play', SCRIPT % args.coin]
        code, output = run(args, game, directory, extra)
        log = frames(path('.state'))
        if records(path('-debug0.sta')) is None:
            return game, 0, ['no state saved (exit %d) %s' % (code, output)]
        if 1 not in log:
            return game, 0, ['no frames (exit %d) %s' % (code, output)]
        code, output = run(args, game, directory, args.option.split() + ['-debug_state_load'])
        load = frames(path('.load'))
        base = records(path('-debug1.sta'))
        result = compare(args, 'repeat', log[1], log.get(2), base, records(path('-debug2.sta')))
        result += compare(args, 'restart', log[1], load.get(3), base, records(path('-debug3.sta')))
        return game, len({i[0] for i in log[1].values()}), result
    finally:
        if not args.keep:
            shutil.rmtree(directory)

def main():
    parser = argparse.ArgumentParser(description='Check the save states.')
    parser.add_argument('game', nargs='+')
    parser.add_argument('--exe', default='obj/mame/linux/blend/advmame')
    parser.add_argument('--cfg', required=True, help='configuration file, copied for each run')
    parser.add_argument('--work', default='/tmp/advancemame/state', help='directory of the temporary files')
    parser.add_argument('--nvram', default='', help='directory of the initial nvram, for the games that need an installation')
    parser.add_argument('--start', type=int, default=2700, help='frame of the save, after the last input of the script')
    parser.add_argument('--length', type=int, default=300, help='frames to repeat')
    parser.add_argument('--coin', type=int, default=15000, help='milliseconds before the first coin, 0 to disable')
    parser.add_argument('--script', default='', help='input script to use instead of the default one, like "delay(5000); simulate_event(coin1, 100);"')
    parser.add_argument('--jobs', type=int, default=12)
    parser.add_argument('--timeout', type=int, default=120)
    parser.add_argument('--records', type=int, default=12, help='number of different records to list')
    parser.add_argument('--option', default='', help='other options for the emulator')
    parser.add_argument('--keep', action='store_true', help='keep the files')
    args = parser.parse_args()

    os.makedirs(args.work, exist_ok=True)
    good = 0
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        for game, images, result in pool.map(lambda i: check(args, i), args.game):
            # with few different images the check says little about the game
            print('%-10s %s (%d images)' % (game, 'FAIL' if result else 'ok', images), flush=True)
            for i in result:
                print('    ' + i, flush=True)
            good += not result
    print('%d ok, %d failed' % (good, len(args.game) - good))

if __name__ == '__main__':
    main()
