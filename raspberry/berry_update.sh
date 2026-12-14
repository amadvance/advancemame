#!/bin/bash

# Update the ROMs and the other files into the SD memory
#
# The directories become an exact copy of the PC ones. Files present only
# on the SD are deleted before the transfer, so the space is freed before
# the new files are written. Only .zip and .nv files are copied, the other
# files on the SD are never deleted because excluded files are protected
# from --delete-before.
#
# The second partition of the SD_DEVICE device is mounted in MOUNT, and
# unmounted at the end. It's intended for the 64 GB SD of the BERRY image.
#
# Run as root.

SD_DEVICE=/dev/sdo
MOUNT=/mnt/memory
SHARE=$MOUNT/opt/advance/share/advance

# Stop at first error
set -e

# without the SD mounted, rsync would delete and write in the PC disk,
# set -e ensures to stop if the mount fails
mount ${SD_DEVICE}2 $MOUNT
# unmount also if interrupted
trap 'umount $MOUNT' EXIT

echo "Updating artwork..."
rsync -av --delete-before --include='*.zip' --exclude='*' /extra/advmame/artwork/ $SHARE/artwork/
echo "Updating sample..."
rsync -av --delete-before --include='*.zip' --exclude='*' /extra/advmame/sample/ $SHARE/sample/
echo "Updating snap..."
rsync -av --delete-before --include='*.zip' --exclude='*' /extra/advmame/snap/advance/ $SHARE/snap/
echo "Updating rom..."
# rom and rom_cln are merged in a single transfer, otherwise the
# --delete-before of one would delete the files of the other
rsync -av --delete-before --include='*.zip' --exclude='*' /extra/advmame/rom/ /extra/advmame/rom_cln/ $SHARE/rom/
echo "Updating nvram..."
rsync -av --delete-before --include='*.nv' --exclude='*' /home/am/.advance/nvram/ $MOUNT/home/pi/.advance/nvram

echo "Updating advmenu.rc..."
# Remove game/advmame from advmenu.rc
grep -v '^game "advmame' $MOUNT/home/pi/.advance/advmenu.rc > $MOUNT/home/pi/.advance/advmenu.new
# Add game/advmame from the PC advmenu.rc
grep '^game "advmame' /home/am/.advance/advmenu.rc >> $MOUNT/home/pi/.advance/advmenu.new
# The file is created by root, give it back to the pi user
chown 1000:1000 $MOUNT/home/pi/.advance/advmenu.new
# Rename the new advmenu.rc
mv $MOUNT/home/pi/.advance/advmenu.new $MOUNT/home/pi/.advance/advmenu.rc

echo "Done"
