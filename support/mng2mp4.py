#!/usr/bin/env python3
"""
Convert the MNG clips and the MP3 sounds of the previews into MP4 files, with
H.264 video and the original MP3 audio.

Every <src>/<dir>/<game>.mng, with its <game>.mp3, is converted to
<dst>/<dir>/<game>.mp4. The source files are never modified.

Behavior:
- Incremental: only the missing clips, and the ones with a MNG or MP3 newer than
  the MP4, are converted. New files and new directories are found at every run.
- Interruptible with Ctrl+C at any time: only the clips in progress are lost, and
  the next run restarts from them.
- A clip moved to another source directory is moved also in the destination.
- A failed clip does not stop the others. It is listed at the end, and tried
  again at the next run.
- The biggest files are converted first.
- The video format of the existing MP4 is not checked. To change the format of the
  clips already done use --force.

Video format:
- Smaller than 640x480, and the games in KEEP_COLOR: 4:4:4, because 4:2:0 halves the
  color resolution, and this is visible in pixel art and in thin colored lines.
- With an odd width or height: 4:4:4, because H.264 doesn't support them in 4:2:0.
- From 640x480: 4:2:0, as it is faster to decode.

The video is optimized to decode quickly the first frame, to show more clips when
changing page quickly in AdvanceMENU.

It requires advmng, ffmpeg8 and ffprobe8.
"""

import argparse
import collections
import fcntl
import hashlib
import json
import math
import os
import shutil
import signal
import struct
import subprocess
import sys
import tempfile
import threading
import time

DEFAULT_SRC = "/extra/advmame/snap/advance_lossless"
DEFAULT_DST = "/extra/advmame/snap/advance"

ADVMNG = "advmng"
FFMPEG = "ffmpeg8"
FFPROBE = "ffprobe8"

# Source directories that are not converted
SKIP_DIRS = {"test"}

# Number of pixels from which a clip is converted to 4:2:0. It's a bit less than
# 640x480 to include sizes like 639x480 and 640x474.
BIG_PIXELS = 300000

# Clips from 640x480 that are converted to 4:4:4 anyway
KEEP_COLOR = set("""
	azumanga cvs2 ggx ggx15 ggxx ggxxac ggxxrl knpuzzle mvsc2 takoron

	armora astdelux asteroid aztarac barrier boxingb bradley bwidow bzone demon
	elim2 esb gravitar llander mhavoc mhavocpe omegrace qb3 solarq spacduel
	spacewar spacfury speedfrk starhawk startrek starwars warrior zektor
""".split())

# Optimized to decode quickly the first frame:
# - "fastdecode" disables CABAC and the deblocking filter, that take most of the time
# - without B-frames the first frame is shown without waiting for the next ones
# The clips are always played from the start, and other keyframes are not needed.
ENCODER = ["-c:v", "libx264", "-preset", "slow", "-tune", "fastdecode", "-crf", "16", "-bf", "0", "-g", "9999", "-threads", "1"]

# The YUV matrix is fixed, and written in the file, to always get the original colors
COLOR_FILTER = (
	"scale=out_color_matrix=bt601:out_range=tv:flags=bicubic+accurate_rnd+full_chroma_inp,"
	"format={pix},"
	"setparams=range=tv:colorspace=smpte170m:color_primaries=bt709:color_trc=iec61966-2-1"
)

TMP_SUFFIX = ".mp4.tmp"

# Tolerance in seconds when comparing times, as some filesystems round them
TIME_SLACK = 2

# Free space to always leave in the temporary directory
TMP_RESERVE = 1 << 30


class ClipError(Exception):
	"""Failure of a single clip."""


class Interrupted(Exception):
	"""The user asked to stop."""


class Clip:
	def __init__(self, rel_dir, name, src, dst):
		self.name = name
		self.label = os.path.join(rel_dir, name)
		self.mng = os.path.join(src, rel_dir, name + ".mng")
		self.mp3 = os.path.join(src, rel_dir, name + ".mp3")
		self.mp4 = os.path.join(dst, rel_dir, name + ".mp4")
		self.tmp = os.path.join(dst, rel_dir, "." + name + TMP_SUFFIX)
		# Only the attributes are read here. The files are not opened until the
		# conversion, because with a remote source it's slow for thousands of them.
		mng = os.stat(self.mng)
		mp3 = os.stat(self.mp3)
		self.size = mng.st_size + mp3.st_size
		self.time = max(mng.st_mtime, mp3.st_mtime)
		# Known only after having read the MNG
		self.width = 0
		self.height = 0

	@property
	def pixels(self):
		return self.width * self.height

	@property
	def is_444(self):
		# H.264 doesn't support 4:2:0 with an odd size
		is_odd = self.width % 2 != 0 or self.height % 2 != 0
		return self.pixels < BIG_PIXELS or self.name in KEEP_COLOR or is_odd


def read_header(path):
	"""
	Return the width, the height, the frequency, the ticks of each frame, and the number of frames of a MNG.

	It follows the logic of adv_mng_read() in advance/lib/mng.c.
	"""
	default_tick = 1
	tick = 1
	ticks = set()
	frames = 0
	width = 0
	height = 0
	frequency = 1
	with open(path, "rb") as f:
		if f.read(8) != b"\x8aMNG\r\n\x1a\n":
			raise ClipError("not a MNG file")
		while True:
			head = f.read(8)
			if len(head) < 8:
				raise ClipError("truncated MNG file")
			size, kind = struct.unpack(">I4s", head)
			if kind in (b"MHDR", b"FRAM"):
				data = f.read(size)
				f.seek(4, os.SEEK_CUR)
			else:
				f.seek(size + 4, os.SEEK_CUR)
			if kind == b"MHDR":
				width, height, frequency = struct.unpack(">III", data[:12])
				frequency = max(1, frequency)
			elif kind == b"FRAM" and size > 1:
				i = data.find(b"\0", 1)
				if i >= 0 and size >= i + 9:
					value = max(1, struct.unpack(">I", data[i + 5:i + 9])[0])
					if data[i + 1] in (1, 2):
						tick = value
					if data[i + 1] == 2:
						default_tick = value
			elif kind in (b"IHDR", b"DHDR"):
				ticks.add(tick)
				tick = default_tick
				frames += 1
			elif kind == b"MEND":
				break
	if not frames or not width or not height:
		raise ClipError("no frames in the MNG file")
	return width, height, frequency, ticks, frames


class Runner:
	"""Run the external commands, allowing to kill all of them at once."""

	def __init__(self, lock_file):
		self.lock_file = lock_file
		self.mutex = threading.Lock()
		self.active = set()
		self.stopped = False

	def run(self, args, cwd=None):
		with self.mutex:
			if self.stopped:
				raise Interrupted()
			# The commands inherit the lock file. If this script is killed without
			# the possibility to stop them, the lock is kept until they end, and
			# a new run cannot write the same files at the same time.
			#
			# They run in a new session to not receive the Ctrl+C of the terminal,
			# as it's this script that stops them.
			process = subprocess.Popen(
				args, cwd=cwd, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
				env=dict(os.environ, SVT_LOG="1"), pass_fds=(self.lock_file.fileno(),), start_new_session=True)
			self.active.add(process)
		try:
			out, err = process.communicate()
		finally:
			with self.mutex:
				self.active.discard(process)
		if self.stopped:
			raise Interrupted()
		err = err.decode(errors="replace").strip()
		if process.returncode != 0:
			raise ClipError("%s failed with code %d: %s" % (args[0], process.returncode, " | ".join(err.splitlines()[-3:])))
		return out.decode(errors="replace"), err

	def stop(self):
		with self.mutex:
			self.stopped = True
			for process in self.active:
				process.kill()


class Space:
	"""Limit the clips extracted at the same time to the free space of the temporary directory."""

	def __init__(self, path, runner):
		self.path = path
		self.runner = runner
		self.changed = threading.Condition()
		self.reserved = 0

	def acquire(self, size):
		with self.changed:
			while True:
				if self.runner.stopped:
					raise Interrupted()
				# The reserved space may be already partially used, so it's counted
				# twice. It's only a bit more prudent than needed.
				if size + self.reserved + TMP_RESERVE <= shutil.disk_usage(self.path).free:
					self.reserved += size
					return
				if not self.reserved:
					raise ClipError("not enough space in %s, %d MB required" % (self.path, (size + TMP_RESERVE) >> 20))
				self.changed.wait(1)

	def release(self, size):
		with self.changed:
			self.reserved -= size
			self.changed.notify_all()


def verify(clip, frames, runner):
	"""Decode the whole MP4 and check the number of frames."""
	out, err = runner.run([
		FFPROBE, "-v", "error", "-threads", "1", "-count_frames",
		"-show_entries", "stream=codec_name,width,height,nb_read_frames", "-of", "json", "-f", "mp4", clip.tmp])
	if err:
		raise ClipError("invalid MP4: %s" % " | ".join(err.splitlines()[-3:]))
	stream = {i.get("codec_name"): i for i in json.loads(out)["streams"]}
	if set(stream) != {"h264", "mp3"}:
		raise ClipError("unexpected streams in the MP4: %s" % ", ".join(map(str, stream)))
	video = stream["h264"]
	if (video["width"], video["height"]) != (clip.width, clip.height):
		raise ClipError("wrong MP4 size %dx%d" % (video["width"], video["height"]))
	if int(video["nb_read_frames"]) != frames:
		raise ClipError("the MP4 has %s frames instead of %d" % (video["nb_read_frames"], frames))
	if int(stream["mp3"]["nb_read_frames"]) == 0:
		raise ClipError("no audio in the MP4")


def convert(clip, work_dir, runner, space, read_mutex):
	"""Convert a clip. Return the size of the MP4."""
	need = clip.size
	space.acquire(need)
	clip_dir = None
	try:
		clip_dir = tempfile.mkdtemp(prefix=clip.name + "-", dir=work_dir)
		mng = os.path.join(clip_dir, clip.name + ".mng")
		mp3 = os.path.join(clip_dir, clip.name + ".mp3")
		frame_dir = os.path.join(clip_dir, "frames")
		os.mkdir(frame_dir)

		# Work on a local copy, to read the source only once. The copies are done
		# one at a time, as a disk is a lot slower when reading many files together.
		with read_mutex:
			if runner.stopped:
				raise Interrupted()
			shutil.copyfile(clip.mng, mng)
			shutil.copyfile(clip.mp3, mp3)

		clip.width, clip.height, frequency, ticks, frames = read_header(mng)
		if len(ticks) != 1:
			raise ClipError("variable frame rate is not supported")
		divisor = math.gcd(frequency, min(ticks))
		rate = "%d/%d" % (frequency // divisor, min(ticks) // divisor)

		# The frames are extracted as not compressed RGBA. Release the space of
		# the copy, that is now really used, before waiting for the new one. A clip
		# must not wait with a reservation, or many of them could block each other.
		space.release(need)
		need = 0
		space.acquire(clip.pixels * 4 * frames)
		need = clip.pixels * 4 * frames
		runner.run([ADVMNG, "-q", "-0", "-x", mng], cwd=frame_dir)
		os.unlink(mng)
		extracted = len(os.listdir(frame_dir))
		if extracted != frames:
			raise ClipError("extracted %d frames instead of %d" % (extracted, frames))

		os.makedirs(os.path.dirname(clip.mp4), exist_ok=True)
		runner.run([
			FFMPEG, "-hide_banner", "-nostdin", "-v", "error", "-y", "-filter_threads", "1",
			"-threads", "1", "-framerate", rate, "-i", os.path.join(frame_dir, clip.name + "-%08d.png"),
			"-i", mp3,
			"-map", "0:v:0", "-map", "1:a:0", "-map_metadata", "-1",
			"-vf", COLOR_FILTER.format(pix="yuv444p" if clip.is_444 else "yuv420p")]
			+ ENCODER
			+ ["-c:a", "copy", "-movflags", "+faststart", "-f", "mp4", clip.tmp])
		verify(clip, frames, runner)

		# The file gets the final name only when it's complete, verified and
		# written to the disk. So an existing MP4 is always a good one, whenever
		# the script or the machine is stopped.
		with open(clip.tmp, "rb+") as f:
			os.fsync(f.fileno())
		size = os.path.getsize(clip.tmp)
		# Use the time of the source, to not depend on the clock of a remote filesystem
		os.utime(clip.tmp, (clip.time, clip.time))
		os.replace(clip.tmp, clip.mp4)
		return size
	finally:
		if os.path.exists(clip.tmp):
			os.unlink(clip.tmp)
		if clip_dir:
			shutil.rmtree(clip_dir, ignore_errors=True)
		space.release(need)


def scan_source(src, dst):
	"""Return the clips, and the MNG files without the MP3."""
	clips = []
	incomplete = []
	for path, dirs, files in os.walk(src):
		dirs[:] = sorted(i for i in dirs if i not in SKIP_DIRS)
		names = set(files)
		rel_dir = os.path.relpath(path, src)
		if rel_dir == ".":
			rel_dir = ""
		for file in sorted(files):
			name, ext = os.path.splitext(file)
			if ext != ".mng" or name.startswith("."):
				continue
			if name + ".mp3" in names:
				clips.append(Clip(rel_dir, name, src, dst))
			else:
				incomplete.append(os.path.join(rel_dir, file))
	return clips, incomplete


def scan_destination(dst):
	"""Return the times of the MP4 files, and the temporary files left by an interrupted run."""
	done = {}
	stale = []
	for path, _, files in os.walk(dst):
		for file in files:
			full = os.path.join(path, file)
			if file.startswith(".") and file.endswith(TMP_SUFFIX):
				stale.append(full)
			elif file.endswith(".mp4"):
				done[full] = os.path.getmtime(full)
	return done, stale


def find_moved(pending, done, orphans):
	"""Find the clips already converted in another directory, as (clip, old path)."""
	by_name = collections.defaultdict(list)
	for path in orphans:
		by_name[os.path.basename(path)].append(path)
	moved = []
	for clip in pending:
		if clip.mp4 in done:
			continue
		for path in by_name[clip.name + ".mp4"]:
			# Here the time must be the same, to be sure that it's the same clip
			if abs(done[path] - clip.time) <= TIME_SLACK:
				moved.append((clip, path))
				by_name[clip.name + ".mp4"].remove(path)
				break
	return moved


def format_time(seconds):
	minutes = int(seconds / 60 + 0.5)
	return "%dh%02dm" % (minutes // 60, minutes % 60) if minutes >= 60 else "%dm" % minutes


def convert_all(clips, jobs, work_dir, runner):
	"""Convert the clips in parallel. Return the failures and if it was interrupted."""
	queue = collections.deque(clips)
	space = Space(work_dir, runner)
	mutex = threading.Lock()
	read_mutex = threading.Lock()
	failures = []
	total = {"count": 0, "src": 0, "mp4": 0}
	start = time.monotonic()

	def worker():
		while True:
			with mutex:
				if not queue or runner.stopped:
					return
				clip = queue.popleft()
			begin = time.monotonic()
			size = 0
			error = None
			try:
				size = convert(clip, work_dir, runner, space, read_mutex)
			except Interrupted:
				return
			except (ClipError, OSError, ValueError, KeyError) as e:
				if runner.stopped:
					return
				error = str(e)
			now = time.monotonic()
			with mutex:
				total["count"] += 1
				left = (now - start) * (len(clips) - total["count"]) / total["count"]
				head = "[%d/%d] %s" % (total["count"], len(clips), clip.label)
				if error:
					failures.append((clip, error))
					print("%s FAILED: %s" % (head, error), flush=True)
				else:
					total["src"] += clip.size
					total["mp4"] += size
					print("%s %dx%d %s, %.2f -> %.2f MB, %ds, left %s" % (
						head, clip.width, clip.height, "4:4:4" if clip.is_444 else "4:2:0",
						clip.size / 1e6, size / 1e6, now - begin, format_time(left)), flush=True)

	threads = [threading.Thread(target=worker) for _ in range(min(jobs, len(clips)))]
	interrupted = False
	try:
		for thread in threads:
			thread.start()
		for thread in threads:
			while thread.is_alive():
				thread.join(0.5)
	except KeyboardInterrupt:
		interrupted = True
		# Ignore other interruptions, to always remove the temporary files
		signal.signal(signal.SIGINT, signal.SIG_IGN)
		signal.signal(signal.SIGTERM, signal.SIG_IGN)
		print("Stopping...", flush=True)
		runner.stop()
		for thread in threads:
			if thread.ident:
				thread.join()

	good = total["count"] - len(failures)
	print("Converted %d clips, %.1f -> %.1f MB, in %s" % (
		good, total["src"] / 1e6, total["mp4"] / 1e6, format_time(time.monotonic() - start)))
	return failures, interrupted


def parse_args():
	parser = argparse.ArgumentParser(description="Convert the MNG and MP3 previews into MP4 files with H.264 video.")
	parser.add_argument("--src", default=DEFAULT_SRC, metavar="DIR", help="source directory (default: %(default)s)")
	parser.add_argument("--dst", default=DEFAULT_DST, metavar="DIR", help="destination directory (default: %(default)s)")
	parser.add_argument("--jobs", type=int, default=os.cpu_count(), metavar="N", help="clips to convert at the same time, each one using one core (default: %(default)s)")
	parser.add_argument("--only", metavar="A,B,C", help="convert only these games")
	parser.add_argument("--dry-run", action="store_true", help="show what would be done, without writing anything")
	parser.add_argument("--force", action="store_true", help="convert also the clips already done, required to change their video format")
	parser.add_argument("--prune", action="store_true", help="delete the MP4 files without a MNG")
	args = parser.parse_args()
	if args.jobs < 1:
		parser.error("--jobs must be at least 1")
	if args.only and args.prune:
		parser.error("--only and --prune cannot be used together")
	return args


def run(args, work_dir, lock_file):
	src = os.path.abspath(args.src)
	dst = os.path.abspath(args.dst)

	clips, incomplete = scan_source(src, dst)
	if not clips:
		# Besides being useless, going on with a source not mounted would make
		# --prune delete everything
		sys.exit("No clips found in %s" % src)
	done, stale = scan_destination(dst)

	expected = {clip.mp4 for clip in clips} | {os.path.join(dst, i[:-4] + ".mp4") for i in incomplete}
	orphans = sorted(set(done) - expected)

	selected = clips
	if args.only:
		only = {i.strip() for i in args.only.split(",") if i.strip()}
		unknown = only - {clip.name for clip in clips}
		if unknown:
			sys.exit("Unknown games: %s" % ", ".join(sorted(unknown)))
		selected = [clip for clip in clips if clip.name in only]

	pending = [clip for clip in selected if args.force or clip.mp4 not in done or done[clip.mp4] + TIME_SLACK < clip.time]
	moved = [] if args.force else find_moved(pending, done, orphans)
	moved_clips = {clip for clip, _ in moved}
	moved_paths = {path for _, path in moved}
	pending = [clip for clip in pending if clip not in moved_clips]
	orphans = [path for path in orphans if path not in moved_paths]

	pending.sort(key=lambda clip: -clip.size)

	for clip, path in moved:
		print("Move %s to %s" % (os.path.relpath(path, dst), os.path.relpath(clip.mp4, dst)))
	for file in incomplete:
		print("Skip %s, the MP3 is missing" % file)
	for path in orphans:
		print("%s %s, the MNG does not exist" % ("Delete" if args.prune else "Orphan", os.path.relpath(path, dst)))
	print("%d clips, %d up to date, %d to move, %d to convert (%.1f MB)" % (
		len(selected), len(selected) - len(pending) - len(moved), len(moved), len(pending), sum(clip.size for clip in pending) / 1e6), flush=True)

	if not args.dry_run:
		# Check now, to not discover it only after having converted the clips
		for path in [dst] + sorted({os.path.dirname(clip.mp4) for clip in pending}):
			if os.path.isdir(path) and not os.access(path, os.W_OK | os.X_OK):
				sys.exit("No permission to write in %s" % path)

	failures = []
	interrupted = False
	if args.dry_run:
		for clip in pending:
			print("Convert %s %.2f MB" % (clip.label, clip.size / 1e6))
	else:
		for path in stale:
			os.unlink(path)
		for clip, path in moved:
			os.makedirs(os.path.dirname(clip.mp4), exist_ok=True)
			os.replace(path, clip.mp4)
		if args.prune:
			for path in orphans:
				os.unlink(path)
		if pending:
			failures, interrupted = convert_all(pending, args.jobs, work_dir, Runner(lock_file))

	if failures:
		print("%d clips failed:" % len(failures))
		for clip, error in failures:
			print("  %s: %s" % (clip.label, error))
	if interrupted:
		return 130
	return 1 if failures else 0


def main():
	args = parse_args()

	for command in (ADVMNG, FFMPEG, FFPROBE):
		if not shutil.which(command):
			sys.exit("Command %s not found" % command)
	if not os.path.isdir(args.src):
		sys.exit("Source directory %s not found" % args.src)
	if not args.dry_run and not os.path.isdir(args.dst):
		# Only the last directory is created, to not write in the wrong place
		# if the destination is in a filesystem not mounted
		try:
			os.mkdir(args.dst)
		except OSError as e:
			sys.exit("Cannot create the destination directory %s: %s" % (args.dst, e.strerror))

	# Convert SIGTERM to the same exception of Ctrl+C
	signal.signal(signal.SIGTERM, signal.default_int_handler)
	os.nice(19)

	# The lock and the frames are always in the local temporary directory, because
	# the destination may be a remote filesystem, slow and without reliable locks
	key = hashlib.sha1(os.path.realpath(args.dst).encode()).hexdigest()[:12]
	work_dir = os.path.join(tempfile.gettempdir(), "mng2mp4-%d-%s" % (os.getuid(), key))
	os.makedirs(work_dir, mode=0o700, exist_ok=True)
	with open(os.path.join(work_dir, "lock"), "w") as lock_file:
		try:
			fcntl.flock(lock_file, fcntl.LOCK_EX | fcntl.LOCK_NB)
		except OSError:
			sys.exit("Another conversion to %s is already running" % args.dst)
		# With the lock taken, any other file is a leftover of a killed run
		for entry in os.scandir(work_dir):
			if entry.is_dir(follow_symlinks=False):
				shutil.rmtree(entry.path, ignore_errors=True)
		try:
			return run(args, work_dir, lock_file)
		except KeyboardInterrupt:
			print("Interrupted")
			return 130


if __name__ == "__main__":
	sys.exit(main())
