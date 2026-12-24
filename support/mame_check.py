#!/usr/bin/env python3
"""
mame_check.py - Check the AdvanceMAME game list against MAME.

Meant to be run when a new MAME version is released: the report is the list of
things to do to keep AdvanceMAME aligned with MAME.

Data sources:
  - AdvanceMAME: 'advmame -listxml' (or a saved XML with --adv-xml)
  - MAME: 'mame -listxml' (or a saved XML with --mame-xml)
  - support/external/catver.ini: categories of the MAME sets
  - support/category.ini: categories of the AdvanceMAME sets, which replace
    the ones of catver.ini
  - support/curated.json: games that are not in MAME
  - support/platform.json: platform names by driver source file
  - support/exclude.json: catver.ini categories of the non arcade games, not
    to be added to AdvanceMAME. A genre ("Quiz") excludes all its subgenres, a
    "genre / subgenre" ("Arcade / Skill Drop") excludes only that subgenre
  - support databases: cheat.dat, hiscore.dat, history.dat, category.ini,
    genre.ini, description.ini, advance/osd/adjust.h, advance/osd/startup.dat

Alignment rules checked:
  1. A set with the same name in MAME must use only ROMs (CRC and size) of the
     MAME set with that name. MAME may have more ROMs (PLDs, PROMs, MCU dumps).
     A ROM that MAME has only in sets outside the family is accepted, because
     mame/fallback.dat loads it, by CRC and size. A ROM that MAME has
     only in other sets of the same family is an error: the set carries the
     ROM of a sibling.
  2. A disk (CHD) must be a disk (SHA1) of the MAME set with the same name.
     The SHA1 is the one of the CHD v4/v5 header, covering data and metadata.
  3. The parent (cloneof) must be the MAME one, unless the game uses the
     GAMEO() or GAMEOB() macros or has the GAME_STANDALONE flag.
  4. A set that is not in MAME must be in curated.json, and a set that is in
     MAME must not be in curated.json.
  5. A set that is not in MAME but whose ROMs are all in a MAME set with
     another name must be renamed to that name.
  6. Database entries must refer to existing sets.
  7. curated.json records must be sorted by the first shortname, the other
     shortnames must be sorted and clones of a shortname of the record or of
     the parent of the first one, and original_game must be an AdvanceMAME or
     MAME set.

Also reported: ROMs NO_DUMP or BAD_DUMP in AdvanceMAME with a good dump in
MAME, and the emulation flags (palette, graphics, sound, protection) that
differ from MAME.

The sets not working in AdvanceMAME but working in MAME are split in two lists.
The high priority one has the games without any working parent or clone in
AdvanceMAME, as fixing them adds a game that cannot be played at all. The other
one tells which parent or clones are already working.

Missing MAME games exclude devices, BIOS sets, non runnable and mechanical
machines, not working machines (as in AdvanceMENU: driver status "preliminary",
incomplete or without sound hardware) and the categories of
support/exclude.json. Missing parents are listed first. A missing family is
listed only if at least one of its sets has an accepted category, or if none of
them has a category.

The last section is a changelog of the AdvanceMAME advantages over MAME: the
sets working in AdvanceMAME that are not working or not present in MAME,
grouped by platform. The clones listed with their parent are only counted in the
line of the parent.
"""

import argparse
import json
import os
import re
import subprocess
import sys
import textwrap
import xml.etree.ElementTree as ET
from collections import defaultdict

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))

class Machine:
	__slots__ = ("name", "cloneof", "romof", "sourcefile", "description", "year", "manufacturer",
		"roms", "goodroms", "dumps", "features", "disks", "working", "isbios", "isdevice", "ismechanical", "runnable")

	def __init__(self):
		self.roms = {}  # (crc, size) -> rom name
		self.goodroms = {}  # (crc, size) -> rom name, only the ROMs without the baddump status
		self.dumps = []  # (name, crc, size, status) of the nodump and baddump ROMs
		self.features = {}  # palette, graphics, sound, protection -> imperfect or unemulated
		self.disks = {}  # sha1 -> disk name, None for undumped disks
		self.cloneof = None
		self.romof = None


def read_listxml(cmd, path):
	"""Parse a -listxml from a file or from the output of a command."""
	if path:
		src = open(path, "rb")
		proc = None
	else:
		proc = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
		src = proc.stdout
	machines = {}
	for event, elem in ET.iterparse(src, events=("end",)):
		if elem.tag not in ("machine", "game"):
			continue
		m = Machine()
		m.name = elem.get("name")
		m.cloneof = elem.get("cloneof")
		m.romof = elem.get("romof")
		m.sourcefile = elem.get("sourcefile", "")
		m.isbios = elem.get("isbios") == "yes"
		m.isdevice = elem.get("isdevice") == "yes"
		m.ismechanical = elem.get("ismechanical") == "yes"
		m.runnable = elem.get("runnable") != "no"
		m.description = (elem.findtext("description") or "").strip()
		m.year = (elem.findtext("year") or "").strip()
		m.manufacturer = (elem.findtext("manufacturer") or "").strip()
		for rom in elem.findall("rom"):
			crc = rom.get("crc")
			status = rom.get("status", "good")
			size = int(rom.get("size", "0"))
			if crc and status != "nodump":
				m.roms[(crc.lower(), size)] = rom.get("name")
				if status != "baddump":
					m.goodroms[(crc.lower(), size)] = rom.get("name")
			if status in ("nodump", "baddump"):
				m.dumps.append((rom.get("name"), crc.lower() if crc else None, size, status))
		for disk in elem.findall("disk"):
			sha1 = disk.get("sha1")
			m.disks[sha1.lower() if sha1 and disk.get("status") != "nodump" else None] = disk.get("name")
		drv = elem.find("driver")
		read_features(m, elem, drv)
		# same logic of AdvanceMENU and advscan: the overall status "preliminary" (not working, mechanical,
		# unemulated palette, graphics, sound or keyboard, imperfect protection), or the dedicated attributes
		# of the official MAME for incomplete games and missing sound hardware
		m.working = drv is None or (drv.get("status") != "preliminary" and drv.get("incomplete") != "yes" and drv.get("nosoundhardware") != "yes")
		machines[m.name] = m
		elem.clear()
	if proc:
		proc.wait()
		if proc.returncode != 0:
			sys.exit("error: '%s' failed with code %d" % (" ".join(cmd), proc.returncode))
	else:
		src.close()
	if not machines:
		sys.exit("error: no machines read from %s" % (path or " ".join(cmd)))
	return machines


# AdvanceMAME driver attribute -> MAME feature type
ADV_FEATURES = {"color": "palette", "graphic": "graphics", "sound": "sound", "protection": "protection"}
FEATURE_LEVEL = {"good": 0, "imperfect": 1, "unemulated": 2}


def read_features(m, elem, drv):
	"""
	Imperfect and unemulated features, in the MAME terms: the MAME <feature> elements, or the
	<driver> attributes of AdvanceMAME where "preliminary" is the MAME "unemulated"
	(GAME_WRONG_COLORS, GAME_NO_SOUND).
	"""
	for f in elem.findall("feature"):
		if f.get("type") in ADV_FEATURES.values() and f.get("status") in ("imperfect", "unemulated"):
			m.features[f.get("type")] = f.get("status")
	if drv is not None:
		for attr, ftype in ADV_FEATURES.items():
			v = drv.get(attr)
			if v in ("imperfect", "preliminary"):
				m.features[ftype] = "imperfect" if v == "imperfect" else "unemulated"


def read_catver(path):
	cat = {}
	section = None
	with open(path, encoding="utf-8", errors="replace") as f:
		for line in f:
			line = line.strip()
			if line.startswith("["):
				section = line
				continue
			if section == "[Category]" and "=" in line:
				name, value = line.split("=", 1)
				cat[name.strip()] = value.strip()
	return cat


def top_category(category):
	top = category.split("/")[0].replace("* Mature *", "").strip()
	return top


def full_category(category):
	"""Category as "genre / subgenre", without "* Mature *" and with the same spacing of the entries of support/exclude.json."""
	return " / ".join(p.strip() for p in category.replace("* Mature *", "").split("/"))


def is_excluded(category, excluded):
	"""Category whose genre, or whose genre and subgenre, is in support/exclude.json."""
	return top_category(category) in excluded or full_category(category) in excluded


def read_curated(path):
	with open(path, encoding="utf-8") as f:
		data = json.load(f)
	records = data if isinstance(data, list) else next(v for v in data.values() if isinstance(v, list))
	names = {}
	for rec in records:
		for n in rec.get("shortnames", []):
			names[n] = rec.get("title", "")
	return names, records


def read_source_flags(root):
	"""
	Scan the driver sources for the GAME() lines: returns the names with
	GAMEO() and the names with GAME_STANDALONE.
	"""
	override = set()
	standalone = set()
	# a comment may precede the macro, like the game number of Mega-Tech and Mega Play
	game_re = re.compile(r"^\s*(?:/\*.*?\*/\s*)?((?:GAME|CONS|COMP|SYST)\w*)\s*\(\s*[^,]*,\s*(\w+)\s*,")
	for base, dirs, files in os.walk(os.path.join(root, "mame")):
		for fn in files:
			if not fn.endswith((".c", ".cpp", ".h")):
				continue
			try:
				with open(os.path.join(base, fn), encoding="latin-1") as f:
					lines = f.readlines()
			except OSError:
				continue
			for line in lines:
				m = game_re.match(line)
				if m:
					macro, name = m.groups()
					if macro.startswith("GAMEO") or "GAME_OVERRIDE" in line:
						override.add(name)
					if "GAME_STANDALONE" in line:
						standalone.add(name)
	return override, standalone


def read_rom_dirs():
	path = os.path.expanduser("~/.advance/advmame.rc")
	if not os.path.exists(path):
		return []
	dirs = []
	with open(path, encoding="latin-1") as f:
		for line in f:
			# the CHD files are searched also in the image directories
			if line.startswith(("dir_rom ", "dir_image ")):
				dirs.extend(d for d in line.split(None, 1)[1].strip().split(":") if d)
	return dirs


def chd_present(dirs, machines, name, disk):
	"""Check if a CHD is present in the directory of the set or of its parents."""
	seen = set()
	while name and name not in seen:
		seen.add(name)
		for d in dirs:
			if os.path.exists(os.path.join(d, name, disk + ".chd")):
				return True
		m = machines.get(name)
		name = m.romof if m else None
	return False


def read_database_names(root):
	"""Names referenced by each support database."""
	result = {}

	def add(key, name):
		result.setdefault(key, defaultdict(int))[name] += 1

	path = os.path.join(root, "support", "cheat.dat")
	cheat_re = re.compile(r"^:([a-z0-9][a-z0-9_]*):")
	if os.path.exists(path):
		with open(path, encoding="latin-1") as f:
			for line in f:
				# ':name:...' are the cheat lines, '_' names are special entries of the file
				m = cheat_re.match(line)
				if m:
					add("support/cheat.dat", m.group(1))

	path = os.path.join(root, "support", "hiscore.dat")
	if os.path.exists(path):
		name_re = re.compile(r"^([a-z0-9_]+):\s*(;.*)?$")
		with open(path, encoding="latin-1") as f:
			for line in f:
				m = name_re.match(line.rstrip("\r\n"))
				if m:
					add("support/hiscore.dat", m.group(1))

	path = os.path.join(root, "support", "history.dat")
	if os.path.exists(path):
		with open(path, encoding="latin-1") as f:
			for line in f:
				if line.startswith("$info="):
					for n in line[6:].strip().split(","):
						if n.strip():
							add("support/history.dat", n.strip())

	for fn in ("category.ini", "genre.ini", "description.ini"):
		path = os.path.join(root, "support", fn)
		if not os.path.exists(path):
			continue
		with open(path, encoding="latin-1") as f:
			for line in f:
				line = line.strip()
				if line and not line.startswith(("[", ";")) and "=" in line:
					add("support/" + fn, line.split("=", 1)[0].strip())

	entry_re = re.compile(r'^\{\s*"([^"]+)"\s*,')
	for fn in ("advance/osd/adjust.h", "advance/osd/startup.dat"):
		path = os.path.join(root, fn)
		if not os.path.exists(path):
			continue
		with open(path, encoding="latin-1") as f:
			for line in f:
				m = entry_re.match(line)
				if m:
					add(fn, m.group(1))
	return result


def plural(count, word):
	return "%d %s%s" % (count, word, "" if count == 1 else "s")


def family_of(machines, name):
	m = machines[name]
	return m.cloneof if m.cloneof and m.cloneof in machines else name


def main():
	parser = argparse.ArgumentParser(description="Check the AdvanceMAME game list against MAME.")
	parser.add_argument("--advmame", default=os.path.join(ROOT, "obj/mame/linux/blend/advmame"), help="AdvanceMAME executable")
	parser.add_argument("--adv-xml", help="saved 'advmame -listxml' to use instead of running advmame")
	parser.add_argument("--mame", default="mame", help="MAME executable (default: mame in PATH)")
	parser.add_argument("--mame-xml", help="saved 'mame -listxml' to use instead of running mame")
	parser.add_argument("--catver", default=os.path.join(ROOT, "support/external/catver.ini"), help="catver.ini of the MAME version")
	parser.add_argument("--curated", default=os.path.join(ROOT, "support/curated.json"))
	parser.add_argument("--platform", default=os.path.join(ROOT, "support/platform.json"), help="platform names by driver source file")
	parser.add_argument("--exclude", default=os.path.join(ROOT, "support/exclude.json"), help="catver.ini categories of the non arcade games")
	parser.add_argument("--no-chd", action="store_true", help="do not look for the CHD files in the ROM directories")
	parser.add_argument("--section", action="append", help="print only the given section number (repeatable)")
	args = parser.parse_args()

	print("Reading AdvanceMAME...", file=sys.stderr)
	adv = read_listxml([args.advmame, "-listxml"], args.adv_xml)
	print("Reading MAME...", file=sys.stderr)
	mame = read_listxml([args.mame, "-listxml"], args.mame_xml)
	catver = read_catver(args.catver)
	# the AdvanceMAME categories take precedence, they fix the catver.ini ones that would wrongly exclude or include a set
	catver.update(read_catver(os.path.join(ROOT, "support/category.ini")))
	curated, curated_records = read_curated(args.curated)
	with open(args.platform, encoding="utf-8") as f:
		platforms = json.load(f)
	# genres of catver.ini, or "genre / subgenre" to exclude only one subgenre, matched by is_excluded()
	with open(args.exclude, encoding="utf-8") as f:
		excluded = set(full_category(c) for c in json.load(f)["categories"])
	override, standalone = read_source_flags(ROOT)
	rom_dirs = [] if args.no_chd else read_rom_dirs()

	# where each ROM and disk is in MAME
	rom_where = defaultdict(set)
	disk_where = defaultdict(set)
	for m in mame.values():
		for key in m.roms:
			rom_where[key].add(m.name)
		for sha1 in m.disks:
			if sha1:
				disk_where[sha1].add(m.name)

	families = defaultdict(set)
	for name in mame:
		families[family_of(mame, name)].add(name)

	def non_arcade_family(members):
		"""
		Family with categorized sets, all of them in the categories of support/exclude.json: its sets
		without category are very likely of the same kind.
		"""
		cats = [catver[n] for n in members if catver.get(n)]
		return bool(cats) and all(is_excluded(c, excluded) for c in cats)

	def eligible(m):
		"""MAME machine that AdvanceMAME should have."""
		if m.isdevice or m.isbios or m.ismechanical or not m.runnable or not m.working:
			return False
		return not is_excluded(catver.get(m.name, ""), excluded)

	sections = []

	def section(title, description, lines, note=None, count=None):
		if count is None:
			count = sum(1 for l in lines if not l.startswith((" ", "==")))
		sections.append((len(sections) + 1, title, description, lines, note, count))

	common = sorted(n for n in adv if n in mame)
	adv_only = sorted(n for n in adv if n not in mame)

	# --- rule 5: renames, adv sets not in MAME with all the ROMs in a MAME set with another name
	renames = []
	renamed_to = set()
	for n in adv_only:
		a = adv[n]
		if not a.roms:
			continue
		candidates = None
		for key in a.roms:
			where = rom_where.get(key, set())
			candidates = set(where) if candidates is None else candidates & where
			if not candidates:
				break
		candidates = sorted(c for c in (candidates or ()) if c not in adv)
		if not candidates:
			continue
		# prefer the MAME set with the fewest additional ROMs
		candidates.sort(key=lambda c: (len(mame[c].roms) - len(a.roms), c))
		best = candidates[0]
		renamed_to.add(best)
		renames.append("%-12s -> %-12s %s%s%s" % (n, best, mame[best].description,
			" [curated]" if n in curated else "",
			" (also: %s)" % ", ".join(candidates[1:4]) if len(candidates) > 1 else ""))
	section("Sets to rename: not in MAME, but all their ROMs are in a MAME set with another name",
		"AdvanceMAME sets that do not exist in MAME, but whose ROMs (CRC and size) are all in one MAME set with another name. "
		"They are probably the same game with an old name: rename them to the MAME name. Sets also in curated.json are marked [curated].",
		renames)

	# --- rule 3: parents
	lines = []
	intentional = 0
	for n in common:
		a = adv[n]
		m = mame[n]
		ap = a.cloneof
		mp = m.cloneof
		if ap == mp:
			continue
		if n in override or (ap is None and n in standalone):
			intentional += 1
			continue
		lines.append("%-14s parent %-12s MAME parent %s" % (n, ap or "(none)", mp or "(none)"))
	section("Parents different from MAME",
		"Sets present in both AdvanceMAME and MAME whose parent (cloneof) is different. "
		"The intentional differences, with the GAMEO or GAMEOB macros or the GAME_STANDALONE flag, are skipped.",
		lines, "%d intentional differences skipped (GAMEO or GAME_STANDALONE)" % intentional)

	def cat_note(name):
		return " {%s}" % (catver.get(name) or "no category")

	# --- working status: not working in AdvanceMAME, working in MAME
	adv_families = defaultdict(set)
	for name in adv:
		adv_families[family_of(adv, name)].add(name)

	def working_relatives(name):
		"""
		Parent and clones of a set working in AdvanceMAME. Both the AdvanceMAME and the MAME
		families are considered, as the parents may differ and sets may not be in MAME.
		"""
		related = adv_families[family_of(adv, name)] | families[family_of(mame, name)]
		return sorted(r for r in related if r != name and r in adv and adv[r].working)

	broken = defaultdict(list)  # sourcefile -> (family, is clone, name)
	partially_broken = []
	for n in common:
		if adv[n].working or not mame[n].working or is_excluded(catver.get(n, ""), excluded):
			continue
		line = "%-14s %s (%s, %s)%s" % (n, adv[n].description, adv[n].year or mame[n].year, adv[n].manufacturer, cat_note(n))
		working = working_relatives(n)
		if not working:
			fam = family_of(mame, n)
			if fam != n:
				line += " clone of %s" % fam
			broken[mame[n].sourcefile].append((fam, fam != n, line))
			continue
		parent = adv[n].cloneof or mame[n].cloneof
		notes = []
		if parent in working:
			notes.append("working parent: %s" % parent)
		others = [r for r in working if r != parent]
		if others:
			notes.append("working %s: %s%s" % ("clones" if parent is None else "relatives", ", ".join(others[:4]),
				" (+%d)" % (len(others) - 4) if len(others) > 4 else ""))
		partially_broken.append("%s\n    %s" % (line, "; ".join(notes)))

	lines = []
	for src in sorted(broken, key=lambda s: (-len(broken[s]), s)):
		lines.append("== %s (%d sets)" % (src, len(broken[src])))
		lines.extend(line for _, _, line in sorted(broken[src]))
	section("Not working in AdvanceMAME, working in MAME, without any working parent or clone",
		"Sets present in both, not working in AdvanceMAME and working in MAME, whose family (parent and clones, in AdvanceMAME and in MAME) "
		"has no working set in AdvanceMAME. Fixing one of them adds a game that cannot be played at all today. "
		"The sets with a working parent or clone are in #14.",
		lines, "grouped by MAME source file, excluding support/exclude.json")

	# --- missing MAME games, parents first
	adv_names = set(adv)
	missing_parent_of_existing = []
	missing_families = defaultdict(list)  # sourcefile -> lines
	missing_family_count = 0
	missing_clones = defaultdict(list)  # family -> clones
	chd_missing = []

	def chd_note(m):
		if not m.disks:
			return ""
		if not rom_dirs:
			return " [CHD]"
		absent = [d for s, d in m.disks.items() if s and not chd_present(rom_dirs, mame, m.name, d)]
		if absent:
			chd_missing.append(m.name)
			return " [CHD missing: %s]" % ", ".join(absent)
		return " [CHD present]"

	for fam in sorted(families):
		members = families[fam]
		present = [n for n in members if n in adv_names or n in renamed_to]
		wanted = sorted(n for n in members if n not in adv_names and n not in renamed_to and eligible(mame[n]))
		if not wanted:
			continue
		if not present:
			# the whole family is missing
			if non_arcade_family(members):
				continue
			missing_family_count += 1
			p = mame[fam]
			head = fam if fam in wanted else None
			clones = [c for c in wanted if c != fam]
			if head:
				line = "%-14s %s (%s, %s)%s%s" % (fam, p.description, p.year, p.manufacturer, cat_note(fam), chd_note(p))
			else:
				line = "%-14s %s (%s, %s)%s [parent not working, working clones only]" % (fam, p.description, p.year, p.manufacturer, cat_note(fam))
			if clones:
				line += "\n" + "\n".join("    clone %-12s %s%s%s" % (c, mame[c].description, cat_note(c), chd_note(mame[c])) for c in clones)
			missing_families[p.sourcefile].append(line)
		elif fam in wanted:
			# the family is present, but not its MAME parent
			p = mame[fam]
			missing_parent_of_existing.append("%-14s %s (%s, %s)%s%s  present: %s" % (fam, p.description, p.year, p.manufacturer, cat_note(fam), chd_note(p), ", ".join(sorted(present))))
			for c in wanted:
				if c != fam:
					missing_clones[fam].append(c)
		else:
			missing_clones[fam].extend(wanted)

	section("Missing MAME parents of families that AdvanceMAME already has",
		"MAME parent sets missing in AdvanceMAME, for families of which AdvanceMAME already has some set (listed after 'present'). "
		"Devices, BIOS, non runnable, mechanical and not working machines, and the categories of support/exclude.json, are not listed.",
		missing_parent_of_existing)

	lines = []
	for src in sorted(missing_families, key=lambda s: (-len(missing_families[s]), s)):
		lines.append("== %s (%d families)" % (src, len(missing_families[src])))
		lines.extend(missing_families[src])
	section("Missing MAME families (%d), grouped by MAME source file" % missing_family_count,
		"MAME families (parent and clones) with no set at all in AdvanceMAME, with the same exclusions of #4. "
		"A family is listed only if at least one of its sets has an accepted category, or if none of them has a category. "
		"The sets with a CHD disk are marked [CHD].",
		lines)

	# --- rules 1 and 2: ROMs and disks of the sets with the same name
	rom_missing = []
	rom_errors = []
	fallback_count = 0
	fallback_games = defaultdict(list)  # (crc, size) -> [(adv set, rom name)]
	for n in common:
		a = adv[n]
		m = mame[n]
		fam = families[family_of(mame, n)]
		problems = []
		missing = []
		for key, romname in sorted(a.roms.items(), key=lambda kv: kv[1]):
			if key in m.roms:
				continue
			where = rom_where.get(key, set())
			inside = sorted(where & fam)
			if inside:
				problems.append("%s (crc %s, size %d) only in other sets of the family: %s" % (romname, key[0], key[1], ", ".join(inside[:4])))
			elif where:
				fallback_count += 1
				fallback_games[key].append((n, romname))
			else:
				missing.append("%s (crc %s, size %d) not in MAME" % (romname, key[0], key[1]))
		# disks are compared by SHA1, the undumped disks have no SHA1 and are skipped
		for sha1, diskname in sorted(a.disks.items(), key=lambda kv: kv[1]):
			if not sha1 or sha1 in m.disks:
				continue
			where = disk_where.get(sha1, set())
			inside = sorted(where & fam)
			if inside:
				problems.append("disk %s (sha1 %s) only in other sets of the family: %s" % (diskname, sha1, ", ".join(inside[:4])))
			elif where:
				problems.append("disk %s (sha1 %s) only in %s" % (diskname, sha1, ", ".join(sorted(where)[:4])))
			else:
				missing.append("disk %s (sha1 %s) not in MAME" % (diskname, sha1))
		if missing:
			rom_missing.append("%-14s %s" % (n, a.description))
			rom_missing.extend("    " + p for p in missing)
		if problems:
			rom_errors.append("%-14s %s" % (n, a.description))
			rom_errors.extend("    " + p for p in problems)
	section("Sets with ROMs or disks not in any MAME set",
		"Sets present in both whose ROM (CRC and size) or disk (SHA1) does not exist in any MAME set, so it cannot be loaded from a MAME romset. "
		"Usually MAME redumped it or uses another version: update the ROM to the MAME one. "
		"MAME may have more ROMs than AdvanceMAME, this is not reported.",
		rom_missing)
	section("Sets with ROMs or disks not in the MAME set with the same name, but in other MAME sets",
		"Sets present in both whose ROM (CRC and size) or disk (SHA1) is not in the MAME set with the same name, but is in another MAME set of the same family "
		"(parent or clones): the set carries a ROM of a sibling set instead of its own. "
		"A disk found only in a MAME set outside the family is listed here too. "
		"A ROM found only in MAME sets outside the family is accepted, as mame/fallback.dat loads it, and it is listed in #8.",
		rom_errors,
		"%d ROMs found only in MAME sets outside the family are accepted (loaded by mame/fallback.dat)" % fallback_count)

	# --- ROMs loaded by mame/fallback.dat, grouped by ROM, with the MAME sets that have them
	lines = []
	for key, users in sorted(fallback_games.items(), key=lambda kv: (sorted(rom_where[kv[0]])[0], kv[0])):
		where = sorted(rom_where[key])
		owners = ", ".join(where[:4]) + (" (+%d)" % (len(where) - 4) if len(where) > 4 else "")
		names = sorted({romname for _, romname in users})
		lines.append("%s (crc %s, size %d) in MAME %s, used by %d sets" % (", ".join(names), key[0], key[1], owners, len(users)))
		for n, romname in sorted(users):
			lines.append("    %-14s %s" % (n, adv[n].description))
	section("ROMs loaded by mame/fallback.dat, grouped by ROM",
		"ROMs of sets present in both that exist only in MAME sets outside the family, for example shared BIOS, device and MCU ROMs. "
		"They are not errors: mame/fallback.dat makes AdvanceMAME load them from that other set by CRC and size. "
		"For each ROM it lists the MAME sets that have it and the AdvanceMAME sets that use it.",
		lines)

	# --- ROMs undumped or bad in AdvanceMAME, with a good dump in MAME
	bios_roms = set()
	for m in mame.values():
		if m.isbios:
			bios_roms.update(m.goodroms)
	lines = []
	for n in common:
		a = adv[n]
		m = mame[n]
		adv_names = {r[0] for r in a.dumps} | set(a.roms.values())
		mame_byname = {}
		for key, romname in m.goodroms.items():
			mame_byname[romname] = key
		problems = []
		for romname, crc, size, status in a.dumps:
			key = (crc, size)
			if status == "baddump" and key in m.goodroms:
				problems.append("%s (crc %s): BAD_DUMP, good dump in MAME with the same crc, remove the flag" % (romname, crc))
				continue
			if romname in mame_byname and mame_byname[romname] != key:
				candidates = [(romname, mame_byname[romname])]
			else:
				# the name may differ, take the good MAME ROMs of the same size that AdvanceMAME does not have,
				# excluding the ROMs matched by name and the BIOS ROMs
				candidates = sorted((mn, mk) for mk, mn in m.goodroms.items()
					if mk[1] == size and mk not in a.roms and mn not in adv_names and mk not in bios_roms)
			if candidates:
				problems.append("%s (%s, size %d): %s in MAME" % (romname, "NO_DUMP" if status == "nodump" else "BAD_DUMP crc " + crc, size,
					" or ".join("%s (crc %s)" % (mn, mk[0]) for mn, mk in candidates[:3])))
		if problems:
			lines.append("%-14s %s" % (n, a.description))
			lines.extend("    " + p for p in problems)
	section("ROMs NO_DUMP or BAD_DUMP in AdvanceMAME with a good dump in MAME",
		"ROMs marked NO_DUMP or BAD_DUMP in AdvanceMAME, in sets present in both, for which MAME has a good dump: "
		"the same CRC (remove the BAD_DUMP flag), or a good ROM of the same size that AdvanceMAME does not use (add the dump).",
		lines)

	# --- rule 4: curated.json
	lines = []
	for n in adv_only:
		if n not in curated:
			lines.append("%-14s %s" % (n, adv[n].description))
	section("Sets not in MAME and not in curated.json",
		"AdvanceMAME sets that do not exist in MAME and have no record in support/curated.json: add the record, or rename or remove the set.",
		lines)

	lines = []
	for n in sorted(curated):
		if n in mame:
			lines.append("%-14s %s" % (n, curated[n]))
	section("Sets in curated.json that are MAME sets",
		"Sets with a record in support/curated.json that now exist in MAME. The record is needed only for sets that must differ from the generated MAME metadata.",
		lines)

	lines = sorted("%-14s %s" % (n, curated[n]) for n in curated if n not in adv)
	section("Sets in curated.json that do not exist in AdvanceMAME",
		"Sets with a record in support/curated.json that are not in AdvanceMAME anymore: obsolete records to remove or update.",
		lines)

	# --- curated.json records against the drivers
	lines = []
	seen = {}
	prev = None
	for rec in curated_records:
		names = rec.get("shortnames", [])
		if not names:
			lines.append("record '%s' without shortnames" % rec.get("title", ""))
			continue
		primary = names[0]
		problems = []
		if prev is not None and primary < prev:
			problems.append("record not sorted, it follows %s" % prev)
		prev = primary
		if names[1:] != sorted(names[1:]):
			problems.append("shortnames after the first are not sorted")
		for n in names:
			if n in seen:
				problems.append("%s is also in the record %s" % (n, seen[n]))
			seen[n] = primary
		if "parent_shortname" in json.dumps(rec):
			problems.append("parent_shortname must not be specified")
		og = rec.get("original_game")
		if og is not None:
			if og not in adv and og not in mame:
				problems.append("original_game %s exists neither in AdvanceMAME nor in MAME" % og)
			if og in names:
				problems.append("original_game %s is a shortname of the same record" % og)
		elif rec.get("category") in ("hack", "bootleg", "clone", "regional_variant"):
			problems.append("category %s without original_game" % rec.get("category"))
		for v in rec.get("variants", []):
			if v.get("shortname") not in names:
				problems.append("variant %s not in shortnames" % v.get("shortname"))
		# the shortnames after the first must be clones of a shortname of the record (cloneof, or romof
		# for GAME_STANDALONE), or of the same parent of the first one, when it's outside the record
		primary_parent = adv[primary].cloneof if primary in adv else None
		for n in names[1:]:
			if n not in adv:
				continue
			parent = adv[n].cloneof or (adv[n].romof if n in standalone else None)
			if parent not in names and (parent is None or parent != primary_parent):
				problems.append("%s is a clone of %s, not of a shortname of the record" % (n, parent or "nothing"))
		if problems:
			lines.append("%-14s %s" % (primary, rec.get("title", "")))
			lines.extend("    " + p for p in problems)
	section("curated.json records not consistent with the drivers",
		"Records of support/curated.json with problems: not sorted by the first shortname, shortnames not sorted or duplicated, "
		"original_game missing or not existing, variants not in shortnames, or clones not related to the record in the drivers.",
		lines)

	# --- working status
	section("Not working in AdvanceMAME, working in MAME, with a working parent or clone (excluding support/exclude.json)",
		"Sets present in both, not working in AdvanceMAME and working in MAME, whose family has at least one working set in AdvanceMAME, "
		"listed under the set. Lower priority than #3, as the game can already be played with another set.",
		partially_broken)

	lines = []
	for n in common:
		if adv[n].working and not mame[n].working and not is_excluded(catver.get(n, ""), excluded):
			lines.append("%-14s %s (%s)%s" % (n, adv[n].description, adv[n].year or mame[n].year, cat_note(n)))
	section("Working in AdvanceMAME, not working in MAME (excluding support/exclude.json)",
		"Sets present in both, working in AdvanceMAME and not working in MAME: the AdvanceMAME status may be too optimistic.",
		lines)

	# --- emulation flags, only of the sets working in both, the not working ones are in the working status sections
	better = []
	worse = []
	for n in common:
		if not adv[n].working or not mame[n].working:
			continue
		if is_excluded(catver.get(n, ""), excluded):
			continue
		a = adv[n].features
		m = mame[n].features
		diffs_better = []
		diffs_worse = []
		for ftype in ("palette", "graphics", "sound", "protection"):
			al = FEATURE_LEVEL[a.get(ftype, "good")]
			ml = FEATURE_LEVEL[m.get(ftype, "good")]
			d = "%s %s -> %s" % (ftype, a.get(ftype, "good"), m.get(ftype, "good"))
			if ml < al:
				diffs_better.append(d)
			elif ml > al:
				diffs_worse.append(d)
		if diffs_better:
			better.append("%-14s %-60s %s" % (n, adv[n].description[:60], ", ".join(diffs_better)))
		if diffs_worse:
			worse.append("%-14s %-60s %s" % (n, adv[n].description[:60], ", ".join(diffs_worse)))
	section("Working with better flags in MAME (AdvanceMAME -> MAME, excluding support/exclude.json)",
		"Sets working in both where MAME declares a better emulation level (palette, graphics, sound or protection) than AdvanceMAME: "
		"the AdvanceMAME flag may be updated. Each flag is shown as AdvanceMAME -> MAME.",
		better)
	section("Working with worse flags in MAME (AdvanceMAME -> MAME, excluding support/exclude.json)",
		"Sets working in both where MAME declares a worse emulation level (palette, graphics, sound or protection) than AdvanceMAME: "
		"the AdvanceMAME flag may be too optimistic. Each flag is shown as AdvanceMAME -> MAME.",
		worse)

	# --- metadata
	lines = []
	for n in common:
		a = adv[n]
		m = mame[n]
		diffs = []
		if a.description != m.description:
			diffs.append("description: '%s' -> '%s'" % (a.description, m.description))
		# MAME omits the year and manufacturer for devices, so keep any local values.
		# AdvanceMAME omits uncertain years such as '19??' and '198?'.
		if (m.year or not m.isdevice) and a.year != m.year and not (a.year == "" and "?" in m.year):
			diffs.append("year: '%s' -> '%s'" % (a.year, m.year))
		if (m.manufacturer or not m.isdevice) and a.manufacturer != m.manufacturer:
			diffs.append("manufacturer: '%s' -> '%s'" % (a.manufacturer, m.manufacturer))
		if diffs:
			lines.append(n)
			lines.extend("    " + d for d in diffs)
	section("Metadata different from MAME (AdvanceMAME -> MAME)",
		"Sets present in both whose description, year or manufacturer is different from MAME, shown as AdvanceMAME -> MAME. "
		"Uncertain years like 19?? omitted in AdvanceMAME, and devices without year or manufacturer, are not reported.",
		lines)

	# --- rule 6: databases
	lines = []
	mame_only = 0
	for db, names in sorted(read_database_names(ROOT).items()):
		# entries of MAME sets not in AdvanceMAME are normal (the databases come from MAME) and become used when the set is added
		mame_only += sum(1 for n in names if n not in adv and n in mame)
		orphans = sorted(n for n in names if n not in adv and n not in mame)
		if orphans:
			lines.append("%s (%d): %s" % (db, len(orphans), " ".join(orphans)))
	section("Database entries of sets that exist neither in AdvanceMAME nor in MAME (old names to rename or remove)",
		"Entries of the support databases (cheat.dat, hiscore.dat, history.dat, category.ini, genre.ini, description.ini, adjust.h, startup.dat) "
		"for set names that exist neither in AdvanceMAME nor in MAME: old names to rename or remove. "
		"Entries of MAME sets not in AdvanceMAME are normal and accepted.",
		lines,
		"%d entries of MAME sets not in AdvanceMAME are accepted" % mame_only)

	# --- missing clones of the families already present
	lines = []
	for fam in sorted(missing_clones):
		# the wider field aligns the parent description with the ones of the indented clones
		lines.append("%-18s %s%s%s" % (fam, mame[fam].description, cat_note(fam), chd_note(mame[fam])))
		for c in missing_clones[fam]:
			lines.append("    %-14s %s%s%s" % (c, mame[c].description, cat_note(c), chd_note(mame[c])))
	section("Missing MAME clones of families that AdvanceMAME already has (%d)" % sum(len(v) for v in missing_clones.values()),
		"MAME clones missing in AdvanceMAME, for families of which AdvanceMAME already has the parent or some clone, "
		"with the same exclusions of #4. Grouped by family, each headed by its MAME parent.",
		lines)

	# --- games of the non arcade categories, with the category of category.ini or catver.ini
	games = []
	# counters of each support/exclude.json entry, and of the subgenres of the excluded genres
	entry_count = defaultdict(int)
	sub_count = defaultdict(lambda: defaultdict(int))
	for n in sorted(adv):
		cat = catver.get(n, "")
		if not is_excluded(cat, excluded):
			continue
		games.append("%-14s %s (%s)%s" % (n, adv[n].description, adv[n].year or (mame[n].year if n in mame else ""), cat_note(n)))
		top, full = top_category(cat), full_category(cat)
		if top in excluded:
			entry_count[top] += 1
			sub_count[top][full] += 1
		if full != top and full in excluded:
			entry_count[full] += 1
	lines = []
	for entry in sorted(entry_count, key=lambda e: (-entry_count[e], e.lower())):
		lines.append("    %-56s %d" % (entry, entry_count[entry]))
		subs = sub_count.get(entry, {})
		for sub in sorted(subs, key=lambda s: (-subs[s], s.lower())):
			lines.append("        %-52s %d" % (sub, subs[sub]))
	if lines:
		lines.append("")
	lines.extend(games)
	section("AdvanceMAME games in support/exclude.json categories",
		"AdvanceMAME sets whose category (support/category.ini, else catver.ini) is one of the categories of support/exclude.json (slot machines, systems, computers, gambling, handhelds...), "
		"preceded by the number of sets of each category and of each subgenre of the excluded genres. "
		"Informational: these categories are excluded from the missing and working status sections.",
		lines, count=len(games))

	# --- changelog: working in AdvanceMAME, not working or not present in MAME, grouped by platform and status
	def category(n):
		# the sets without category use the one of the parent, or of curated.json
		for c in (n, adv[n].cloneof):
			if c and catver.get(c):
				return catver.get(c)
		return curated_genre.get(n) or ""

	def platform_of(n):
		# same platform of games.json, the BIOS has the precedence for the source files with more than one platform,
		# and the sets of the unlisted source files are generic "Arcade"
		romof = n
		while romof in adv:
			if romof in platforms:
				return platforms[romof]
			romof = adv[romof].romof
		return platforms.get(adv[n].sourcefile, "Arcade")

	curated_genre = {n: rec.get("genre") for rec in curated_records for n in rec.get("shortnames", [])}
	groups = defaultdict(list)
	for n in sorted(adv):
		a = adv[n]
		if not a.working:
			continue
		if n not in mame:
			status = 0
		elif not mame[n].working:
			status = 1
		else:
			continue
		cat = category(n)
		if is_excluded(cat, excluded):
			continue
		genre = top_category(cat) or "no category"
		info = ", ".join(v for v in (a.year or (mame[n].year if n in mame else ""), a.manufacturer) if v)
		groups[(platform_of(n), status)].append((n, info, genre))
	lines = []
	for platform, status in sorted(groups, key=lambda k: (k[0].lower(), k[1])):
		group = groups[(platform, status)]
		names = {n for n, _, _ in group}
		clones = defaultdict(int)
		for n in names:
			if adv[n].cloneof in names:
				clones[adv[n].cloneof] += 1
		games = []
		for n, info, genre in group:
			# the clones are counted in the line of their parent, if it's in the same group
			if adv[n].cloneof in names:
				continue
			description = adv[n].description
			if clones[n] or not (adv[n].cloneof or n in standalone):
				# the line of a parent is for the whole family, without the details of the set. The GAME_STANDALONE
				# sets are clones without cloneof in the XML, and they need the details if they are alone
				description = re.sub(r"(\s*\([^()]*\))+$", "", description)
			if clones[n]:
				description = "%s (%s)" % (description, plural(clones[n] + 1, "set"))
			games.append((description.lower(), "\t\t%s - %s (%s) - %s" % (n, description, info, genre)))
		lines.append("\t%s - %s (%s, %s)" % (platform, ("not in MAME", "not working in MAME")[status], plural(len(games), "game"), plural(len(group), "set")))
		lines.extend(line for _, line in sorted(games))
	section("Changelog: working in AdvanceMAME, not working or not present in MAME, grouped by platform (excluding support/exclude.json)",
		"AdvanceMAME sets working, that MAME marks as not working or that do not exist in MAME, grouped by the platform of support/platform.json "
		"(\"Arcade\" for the source files not listed there) and by status, sorted by description. "
		"A parent is listed without the details of the set in parentheses, and with the number of sets of the family if also its clones are listed. "
		"The clones without the parent, and the GAME_STANDALONE sets without clones, are listed one by one with their full description. "
		"The category is the genre without the subgenre of support/category.ini, or of catver.ini, of the parent, or of curated.json, and the games in the categories of support/exclude.json are excluded.",
		lines, count=sum(len(v) for v in groups.values()))

	# --- output
	print("AdvanceMAME sets: %d (%d in MAME, %d not in MAME)" % (len(adv), len(common), len(adv_only)))
	print("MAME machines: %d" % len(mame))
	print()
	for number, title, description, lines, note, count in sections:
		print("#%-3d %-100s %d" % (number, title, count))
	print()
	only = {int(s) for s in args.section} if args.section else None
	for number, title, description, lines, note, count in sections:
		if only and number not in only:
			continue
		# always print the header, also of the empty sections, to show that they were checked
		print("=" * 100)
		print("#%d %s" % (number, title))
		print(textwrap.fill(description, 100, initial_indent="   ", subsequent_indent="   "))
		if note:
			print("   (%s)" % note)
		print("=" * 100)
		for l in lines:
			print(l)
		if not lines:
			print("none")
		print()


if __name__ == "__main__":
	main()
