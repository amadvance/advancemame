#!/bin/sh

# stop at the first error, a file that fails to parse is left unformatted and must be added to EXCLUDE
set -e

# files not formatted:
# m68k_in.c is the input of the m68kmake generator
# mamedriv.c takes minutes to process
# opc_main.h and opc_cb.h are lists of case statements included in a switch
# tms57kops.h is a generated fragment included multiple times in tms57002.c
EXCLUDE="
mame/cpu/m68000/m68k_in.c
mame/mamedriv.c
mame/cpu/z80gb/opc_main.h
mame/cpu/z80gb/opc_cb.h
mame/cpu/tms57002/tms57kops.h
"

# one uncrustify per file in sequence, so that each message follows the 'Parsing:' line of its file, exit 255 makes xargs stop at the first error
for dir in advance mame mess; do
	find $dir -type f \( -name '*.c' -o -name '*.h' \) | grep -vxF "$EXCLUDE" | xargs -d '\n' -n1 sh -c 'uncrustify -c uncrustify.cfg --replace --no-backup "$1" || exit 255' -
done
