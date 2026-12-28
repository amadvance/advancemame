#!/bin/bash

# Update the ROMs and the other files into the Raspberry Pi through the network
#
# Update artwork, samples, snapshots, ROMs, nvram and the advmame games of
# advmenu.rc. The shared directories become an exact copy of the PC ones,
# deleting the extra files before the transfer, to free the space. Only .zip
# files are copied, and the other files on the Pi are never deleted.
#
# The Pi is selected by the argument: 4 (default), 4w, 3, 3w, where "w" is the
# Wi-Fi address.
#
# The Pi is reached through ssh at HOST with password PASS, and it's intended
# to use the 64 GB SD of the BERRY image. Requires sshpass and rsync.
# The SSH user needs write access to artwork, sample, snap and rom.

PASS=advance
SHARE=/opt/advance/share/advance

export SSHPASS="$PASS"

set -e

usage() {
	echo "Usage: $0 [4|4w|3|3w]" >&2
	exit 1
}

if [[ $# -gt 1 ]]; then
	usage
fi

case "${1:-4}" in
4) HOST=pi@192.168.1.38 ;;
4w) HOST=pi@192.168.1.40 ;;
3) HOST=pi@192.168.1.189 ;;
3w) HOST=pi@192.168.1.66 ;;
*) usage ;;
esac

# The SSH user may have write access without owning the directories.
# Leave their permissions, ownership and timestamps under local control.
share() {
	DST="$1"
	shift
	echo "Updating $DST..."
	sshpass -e rsync -rltO --delete-before --stats --info=progress2 \
		--include='*.zip' --exclude='*' \
		"$@" "$HOST:$SHARE/$DST/"
}

share artwork /extra/advmame/artwork/

share sample /extra/advmame/sample/

share snap /extra/advmame/snap/advance/

# rom and rom_cln are merged in a single transfer, otherwise the
# --delete-before of one would delete the files of the other
share rom /extra/advmame/rom/ /extra/advmame/rom_cln/

# nvram becomes an exact copy of the PC one, owned by the pi user
echo "Updating nvram..."
sshpass -e rsync -rltO --delete-before --stats \
	--include='*.nv' --exclude='*' \
	/home/am/.advance/nvram/ "$HOST:.advance/nvram/"

# replace the advmame games of advmenu.rc with the ones of the PC,
# keeping all the other options of the Pi
echo "Updating advmenu.rc..."
grep '^game "advmame' /home/am/.advance/advmenu.rc | sshpass -e ssh "$HOST" \
	'{ grep -v "^game \"advmame" .advance/advmenu.rc; cat; } > .advance/advmenu.new && mv .advance/advmenu.new .advance/advmenu.rc'

echo "Done"
