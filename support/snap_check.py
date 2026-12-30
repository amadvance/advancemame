#!/usr/bin/env python3
"""
Check the clips of the advancesnap packs against the current AdvanceMAME sets.

Run it in the directory containing the advancesnap-6.0-pack* subdirectories. The clips
are the files <set>.<ext> in them.

The relations of the sets are read from "advmame -listbare", and the clips that are
not of a parent are listed in these categories:

  unknown         no set with this name, because it was renamed or removed
  clone           clone with the same cloneof and romof, the parent has its clip
  clone-uncovered like clone, but the parent has no clip. AdvanceMENU shows the clip
                  of a clone when the parent has none, so moving these ones leaves
                  the parent without a clip
  clone-other     clone with a missing or different romof, usually a version for
                  another hardware

The sets without cloneof are parents, whatever their romof is.

Without options nothing is changed. With --move the clips of the specified categories
are moved from the packs to the current directory. The parents are never moved.
"""

import argparse
import os
from pathlib import Path
import subprocess
import sys
import xml.etree.ElementTree as ET

PACK_GLOB = "advancesnap-6.0-pack*"
CLIP_EXTS = {".clp", ".mng", ".mp3", ".mp4", ".png", ".wav"}

CATEGORIES = {
	"unknown": "Unknown sets",
	"clone": "Clones with cloneof and romof, parent with clip",
	"clone-uncovered": "Clones with cloneof and romof, parent WITHOUT clip",
	"clone-other": "Clones with a missing or different romof",
}


def load_sets(advmame):
	"""Return the runnable sets as name -> (cloneof, romof), without the bios and devices."""
	try:
		res = subprocess.run([advmame, "-listbare"], stdout=subprocess.PIPE, check=True)
		root = ET.fromstring(res.stdout)
	except (OSError, subprocess.CalledProcessError, ET.ParseError) as e:
		sys.exit(f"Error reading the sets with '{advmame} -listbare': {e}")

	sets = {}
	for m in root.iter("machine"):
		if m.get("isbios") != "yes" and m.get("isdevice") != "yes" and m.get("runnable") != "no":
			sets[m.get("name")] = (m.get("cloneof"), m.get("romof"))
	if not sets:
		sys.exit(f"No sets listed by '{advmame} -listbare'")
	return sets


def load_clips(packs):
	"""Return the files of each clip as name -> list of paths."""
	clips = {}
	for pack in packs:
		for path in sorted(pack.iterdir()):
			if path.is_file() and path.suffix in CLIP_EXTS:
				clips.setdefault(path.stem, []).append(path)
			else:
				print(f"warning: ignored '{path}'", file=sys.stderr)
	return clips


def classify(name, sets, clips):
	"""Return the category of a clip, or None for a parent."""
	if name not in sets:
		return "unknown"
	cloneof, romof = sets[name]
	if not cloneof:
		return None
	if cloneof != romof:
		return "clone-other"
	return "clone" if cloneof in clips else "clone-uncovered"


def describe(name, category, sets, clips):
	if category == "unknown":
		return name
	cloneof, romof = sets[name]
	if category == "clone-other":
		covered = "" if cloneof in clips else ", parent WITHOUT clip"
		return f"{name}: cloneof {cloneof}, romof {romof or '-'}{covered}"
	return f"{name}: cloneof {cloneof}"


def move_clips(paths):
	"""Move the files from the pack directories to the current directory."""
	moves = [(path, Path(path.name)) for path in paths]

	# Check everything before the first move, because a partial move separates the
	# files of the same clip, like .mng and .mp3. The conflicts must be checked here
	# also because rename() silently overwrites the destination.
	errors = []
	for d in sorted({d for src, dst in moves for d in (src.parent, dst.parent)}):
		if not os.access(d, os.W_OK | os.X_OK):
			errors.append(f"'{d}' is not writable")
	targets = set()
	for src, dst in moves:
		if dst in targets or os.path.lexists(dst):
			errors.append(f"'{dst}' already exists, or is in more than one pack")
		targets.add(dst)
	if errors:
		sys.exit("Nothing moved:\n" + "\n".join("  " + e for e in errors))

	for src, dst in moves:
		os.rename(src, dst)
		print(f"{src} -> {dst}")
	print(f"\nMoved {len(moves)} files")


def main():
	parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
	parser.add_argument("--move", action="append", choices=list(CATEGORIES), default=[], metavar="CATEGORY",
		help="move the clips of this category out of the packs, can be repeated: " + ", ".join(CATEGORIES))
	parser.add_argument("--advmame", default="advmame", help="advmame executable (default: %(default)s, searched in the PATH)")
	args = parser.parse_args()

	packs = sorted(p for p in Path().glob(PACK_GLOB) if p.is_dir())
	if not packs:
		sys.exit(f"No {PACK_GLOB} subdirectory found, run the script in the directory containing them")

	sets = load_sets(args.advmame)
	clips = load_clips(packs)

	groups = {category: [] for category in CATEGORIES}
	for name in sorted(clips):
		category = classify(name, sets, clips)
		if category:
			groups[category].append(name)

	if args.move:
		names = [name for category in dict.fromkeys(args.move) for name in groups[category]]
		move_clips([path for name in names for path in clips[name]])
		return

	for category, names in groups.items():
		print(f"[{category}] {CATEGORIES[category]}: {len(names)}")
		for name in names:
			print("  " + describe(name, category, sets, clips))
		print()
	print(f"Total clips: {len(clips)}, of parents: {len(clips) - sum(map(len, groups.values()))}")


if __name__ == "__main__":
	main()
