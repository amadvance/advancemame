#
# This file is part of the Advance project.
#
# Copyright (C) 2018 Andrea Mazzoleni
#
# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, write to the Free Software
# Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
#
# In addition, as a special exception, Andrea Mazzoleni
# gives permission to link the code of this program with
# the MAME library (or with modified versions of MAME that use the
# same license as MAME), and distribute linked combinations including
# the two.  You must obey the GNU General Public License in all
# respects for all of the code used other than MAME.  If you modify
# this file, you may extend this exception to your version of the
# file, but you are not obligated to do so.  If you do not wish to
# do so, delete this exception statement from your version.
#

#
# Convert files from libretro udev mapping:
#
# https://github.com/libretro/retroarch-joypad-autoconfig/tree/master/udev
#
# Usage:
#
#   python3 joverride.py ../../resource/retroarch-joypad-autoconfig/udev/*.cfg > joverride.dat
#
# The face buttons are named by position, as in SDL, in the SDL
# gamecontrollerdb.txt and in the Xbox pad layout:
#
#   bottom  "a"  (Xbox A, PlayStation Cross,    Nintendo B)
#   right   "b"  (Xbox B, PlayStation Circle,   Nintendo A)
#   left    "x"  (Xbox X, PlayStation Square,   Nintendo Y)
#   top     "y"  (Xbox Y, PlayStation Triangle, Nintendo X)
#
# The same game action is on the same physical button with any pad,
# and the names match the ones reported by the "sdl" driver and by the
# "event" driver when using the gamecontrollerdb.txt database.
#
# Instead libretro uses the RetroPad, that names the face buttons as
# the SNES pad, with "b" at the bottom, "a" at the right, "y" at the left
# and "x" at the top. For example, for an Xbox pad libretro has
# input_b_btn_label = "A" and input_a_btn_label = "B".
# So the RetroPad names are converted, swapping "a" with "b" and "x" with "y".
#

import sys

# keep the bytes of the files unchanged, also if they are not valid UTF-8
sys.stdout.reconfigure(encoding="utf-8", errors="surrogateescape")

def entry(amap, desc, vendor, product, key, v0, v1):
	if key not in amap:
		return

	value = amap[key]

	# remove dummy +
	if value[0] == '+':
		value = value[1:]

	if not value.isdigit():
		sys.stderr.write("Skip not numeric value " + key + "=" + value + " for " + desc + "\n")
		return

	print("\t\t{ 0x" + format(vendor, '04x') + ", 0x" + format(product, '04x') + ", \"" + desc + "\", " + str(value) + ", \"" + v0 + "\", " + v1 + " },")

def process(file):
	# split only at '\n' and not at a single '\r', as the files are read in Unix
	with open(file, encoding="utf-8", errors="surrogateescape", newline="") as f:
		lines = f.read().split("\n")

	amap = dict()

	for s in lines:
		# cut '#' comments
		t = s.split('#')
		s = t[0].strip()

		# ignore empty lines
		if len(s) == 0:
			continue

		t = s.split("=")
		if len(t) != 2:
			sys.stderr.write("Skip multiple = in " + t[0] + " in " + file + "\n")
			continue

		t0 = t[0].strip()
		t1 = t[1].strip().strip("\"")

		# skip empty assignments
		if len(t1) == 0:
			sys.stderr.write("Skip empty assignment of " + t0 + " in " + file + "\n")
			continue

		amap[t0] = t1

	if "input_vendor_id" not in amap:
		return
	if "input_product_id" not in amap:
		return
	if "input_device" not in amap:
		return

	vendor = amap["input_vendor_id"]
	product = amap["input_product_id"]
	desc = amap["input_device"]

	if vendor.isdigit() and product.isdigit():
		ivendor = int(vendor)
		iproduct = int(product)
	else:
		ivendor = int(vendor, 16)
		iproduct = int(product, 16)

	print("\t\t/* " + desc.strip() + " (" + format(ivendor, '04x') + ":" + format(iproduct, '04x') + ") */")

	# the order of the entries is the order of the buttons reported, and the
	# first one is the default game button 1, so "a" (bottom) is kept first
	# RetroPad "b" (bottom) -> "a"
	entry(amap, desc, ivendor, iproduct, "input_b_btn", "a", "JOYB_A")
	# RetroPad "a" (right) -> "b"
	entry(amap, desc, ivendor, iproduct, "input_a_btn", "b", "JOYB_B")
	entry(amap, desc, ivendor, iproduct, "input_c_btn", "c", "JOYB_C")
	# RetroPad "y" (left) -> "x"
	entry(amap, desc, ivendor, iproduct, "input_y_btn", "x", "JOYB_X")
	# RetroPad "x" (top) -> "y"
	entry(amap, desc, ivendor, iproduct, "input_x_btn", "y", "JOYB_Y")
	entry(amap, desc, ivendor, iproduct, "input_z_btn", "z", "JOYB_Z")
	entry(amap, desc, ivendor, iproduct, "input_l_btn", "tl", "JOYB_TL")
	entry(amap, desc, ivendor, iproduct, "input_r_btn", "tr", "JOYB_TR")
	entry(amap, desc, ivendor, iproduct, "input_l2_btn", "tl2", "JOYB_TL2")
	entry(amap, desc, ivendor, iproduct, "input_r2_btn", "tr2", "JOYB_TR2")
	entry(amap, desc, ivendor, iproduct, "input_select_btn", "select", "JOYB_SELECT")
	entry(amap, desc, ivendor, iproduct, "input_start_btn", "start", "JOYB_START")
	entry(amap, desc, ivendor, iproduct, "input_menu_toggle_btn", "mode", "JOYB_MODE")

for file in sys.argv[1:]:
	process(file)


