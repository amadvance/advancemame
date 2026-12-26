#!/usr/bin/env python3

# Measure the speed of every game family with AdvanceMAME
#
# Get the list of the families with "advmame -listxml". For each family run
# the parent if it's working, otherwise the first working clone, with
# "-bench_video 60 -bench_step 10 -display_magnify 1 -display_resize none",
# and append the speed [%] of every interval to berry_bench.csv using the
# parent name, in the format "family,speed". Families without any working game
# are skipped.
#
# The speed field is the speed of every interval of 10 emulated seconds, rounded
# to integer and separated by "/", like "35/80/78". It can end with:
#   timeout   the run took more than T real seconds (see -t), the speeds
#             before it are the intervals completed in time
#   killed    like timeout, but AdvanceMAME ignored SIGTERM and needed SIGKILL
# or, if AdvanceMAME exited with an error, with the reason, after the speeds of
# the intervals completed before it:
#   signal       crash, or terminated by any signal
#   usage        invalid command line
#   config       invalid configuration
#   unsupported  game not available
#   missing      missing ROMs or disk images
#   device       video, sound, input or script device initialization
#   file         error on a log, record or debug file
#   emulation    emulation fatal error
#   memory       out of memory
#   error        any other error
#
# If the Raspberry Pi reduced the CPU frequency during the run, for the high
# temperature or the low voltage, "throttled" follows the speeds, and precedes
# any other reason, like "35/80/62/throttled" or "35/throttled/timeout". The
# state is read every 10 real seconds and at the end of the game.
#
# Working means a driver status of good or imperfect.
#
# The script can be stopped with Ctrl+C or SIGTERM, the game in progress is
# discarded, and when started again it continues from the families not yet in
# the CSV file. Use --retry-error, --retry-timeout, --retry-killed and
# --retry-throttled to measure again the records with error, timeout, killed
# and throttled.
#
# The duration of the run is set with -d, 60 emulated seconds by default, and
# the timeout with -t, by default twice the duration in real seconds.
#
# Run it on the Raspberry Pi, with the AdvanceMAME configuration to measure.
# The options after "--" are passed to AdvanceMAME.

import argparse
import os
import re
import signal
import subprocess
import sys
import time
import xml.etree.ElementTree as ET

# emulated seconds of every reported interval
BENCH_STEP = 10
HEADER = 'family,speed'
WORKING_STATUS = ('good', 'imperfect')
STEP_RE = re.compile(r'^[0-9]+: ([0-9.]+)%$', re.M)

# exit codes of AdvanceMAME, see the "Exit Codes" section of advmame.d
EXIT_REASONS = {
	2: 'usage',
	3: 'config',
	4: 'unsupported',
	5: 'missing',
	6: 'device',
	7: 'file',
	8: 'emulation',
	9: 'memory',
}
# AdvanceMAME exits with 128 + N when it manages the signal N
EXIT_SIGNAL = 128

# real seconds between the checks of the throttling
THROTTLED_STEP = 10
# "vcgencmd get_throttled" bits of the current state: frequency capped,
# throttled, and soft temperature limit. The same bits shifted by 16 are not
# used, because they are never cleared until the next boot.
THROTTLED_MASK = 0xe

# the signal handler stops the game in progress, and the main loop exits
stop_flag = False
current_proc = None


def on_signal(signum, frame):
	global stop_flag
	stop_flag = True
	if current_proc is not None:
		current_proc.terminate()


def load_families(advmame):
	# root name -> [working parent, first working clone], in listxml order
	families = {}
	proc = subprocess.Popen([advmame, '-listxml'], stdout=subprocess.PIPE)
	for event, elem in ET.iterparse(proc.stdout):
		if elem.tag != 'machine':
			continue
		attr = elem.attrib
		name = attr['name']
		root = attr.get('cloneof', name)
		entry = families.setdefault(root, [None, None])
		driver = elem.find('driver')
		if (attr.get('isbios') != 'yes' and attr.get('isdevice') != 'yes'
				and attr.get('runnable') != 'no'
				and driver is not None and driver.get('status') in WORKING_STATUS):
			if root == name:
				entry[0] = name
			elif entry[1] is None:
				entry[1] = name
		# the listing is big, release the memory
		elem.clear()
	if proc.wait() != 0:
		sys.exit('Error: %s -listxml failed' % advmame)
	return [(root, entry[0] or entry[1]) for root, entry in families.items() if entry[0] or entry[1]]


def write_atomic(path, lines):
	# a crash must never leave a truncated file, the records are the only state
	tmp = path + '.tmp'
	with open(tmp, 'w') as f:
		f.write(''.join(line + '\n' for line in lines))
		f.flush()
		os.fsync(f.fileno())
	os.replace(tmp, path)


def exit_reason(returncode):
	# negative if the signal was not managed, like SIGKILL
	if returncode < 0 or returncode > EXIT_SIGNAL:
		return 'signal'
	return EXIT_REASONS.get(returncode, 'error')


def is_throttled():
	# the output is like "throttled=0xe0008"
	out = subprocess.check_output(['vcgencmd', 'get_throttled'], universal_newlines=True)
	return int(out.split('=')[1], 16) & THROTTLED_MASK != 0


def is_retried(value, retry_values):
	for reason in value.split('/'):
		# 'error' stands for all the error reasons
		if reason == 'signal' or reason in EXIT_REASONS.values():
			reason = 'error'
		if reason in retry_values:
			return True
	return False


def load_done(path, retry_values):
	lines = []
	original = []
	incomplete = False
	if os.path.exists(path):
		with open(path) as f:
			data = f.read()
		# the last line is ignored if incomplete, the process was killed while writing it
		incomplete = data != '' and not data.endswith('\n')
		original = data[:data.rfind('\n') + 1].splitlines()
		lines = [line for line in original if line != HEADER]
		lines = [line for line in lines if not is_retried(line.split(',')[1], retry_values)]
	lines.insert(0, HEADER)
	# the incomplete line must be removed, otherwise the next record is appended to it
	if lines != original or incomplete:
		write_atomic(path, lines)
	return set(line.split(',')[0] for line in lines[1:])


def stop_proc(proc):
	# return if SIGKILL was needed, because the process ignored SIGTERM
	proc.terminate()
	try:
		proc.wait(10)
		return False
	except subprocess.TimeoutExpired:
		proc.kill()
		proc.wait()
		return True


def run_game(advmame, game, duration, timeout, options):
	global current_proc
	# flush the pending writes, to not disturb the measure with the disk activity
	os.sync()
	cmd = [advmame, game, '-bench_video', str(duration), '-bench_step', str(BENCH_STEP), '-input_idleexit', '0', '-display_magnify', '1', '-display_resize', 'none'] + options
	with subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True) as proc:
		current_proc = proc
		throttled = False
		end = None
		out = None
		deadline = time.monotonic() + timeout
		while out is None:
			try:
				# no output is lost when communicate() is called again after its timeout
				out, _ = proc.communicate(timeout=max(0, min(THROTTLED_STEP, deadline - time.monotonic())))
			except subprocess.TimeoutExpired:
				if time.monotonic() >= deadline:
					end = 'killed' if stop_proc(proc) else 'timeout'
					# the intervals completed before the stop are still valid
					out, _ = proc.communicate()
			# also at the end, for the games shorter than the step
			throttled = is_throttled() or throttled
		current_proc = None
	speeds = ['%d' % round(float(speed)) for speed in STEP_RE.findall(out)]
	if end is None and proc.returncode != 0:
		end = exit_reason(proc.returncode)
	elif end is None and not speeds:
		end = 'error'
	if throttled:
		speeds.append('throttled')
	if end is not None:
		speeds.append(end)
	return '/'.join(speeds)


def main():
	parser = argparse.ArgumentParser(description='Measure the speed of every game family with AdvanceMAME.')
	parser.add_argument('-b', dest='advmame', default='advmame', help='AdvanceMAME executable (default advmame)')
	parser.add_argument('-o', dest='csv', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), 'berry_bench.csv'),
		help='CSV file (default berry_bench.csv next to the script)')
	parser.add_argument('-d', dest='duration', type=int, default=60, help='duration in emulated seconds (default 60)')
	parser.add_argument('-t', dest='timeout', type=int, help='timeout in real seconds (default twice the duration)')
	parser.add_argument('--retry-error', action='store_true', help='measure again the records ending with any error reason')
	parser.add_argument('--retry-timeout', action='store_true', help='measure again the timeout records')
	parser.add_argument('--retry-killed', action='store_true', help='measure again the killed records')
	parser.add_argument('--retry-throttled', action='store_true', help='measure again the throttled records')
	parser.add_argument('options', nargs='*', help='options for AdvanceMAME, after --')
	args = parser.parse_args()

	if args.timeout is None:
		args.timeout = args.duration * 2

	signal.signal(signal.SIGINT, on_signal)
	signal.signal(signal.SIGTERM, on_signal)

	families = load_families(args.advmame)
	retry_values = set()
	if args.retry_error:
		retry_values.add('error')
	if args.retry_timeout:
		retry_values.add('timeout')
	if args.retry_killed:
		retry_values.add('killed')
	if args.retry_throttled:
		retry_values.add('throttled')
	done = load_done(args.csv, retry_values)

	with open(args.csv, 'a') as f:
		for index, (family, game) in enumerate(families, 1):
			if stop_flag:
				break
			if family in done:
				continue
			value = run_game(args.advmame, game, args.duration, args.timeout, args.options)
			# a game stopped by a signal has no valid result
			if stop_flag:
				break
			f.write('%s,%s\n' % (family, value))
			f.flush()
			# a power loss on the Pi must not lose the records
			os.fsync(f.fileno())
			print('%d/%d %s %s' % (index, len(families), family, value), flush=True)

	if stop_flag:
		print('Interrupted, run again to continue', file=sys.stderr)
		sys.exit(1)


if __name__ == '__main__':
	main()
