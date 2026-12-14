#!/bin/bash

# Restore the SD memory from the BERRY image copying only the differences
#
# Make the root partition of the SD_DEVICE device equal to the one of
# advanceberry.img. Only new and changed files are copied, and the files not
# present in the image are deleted. The boot partition and the partition table
# are not updated, so the SD must be already written with berry_restore.sh.
#
# Run as root from the raspberry directory.
# WARNING: files present only on SD_DEVICE are deleted, check the device before.

SD_DEVICE=/dev/sdo
MOUNT=/mnt/memory
IMAGE_MOUNT=/mnt/tmp

# Print commands
set -o xtrace

# Stop at first error
set -e

mount ${SD_DEVICE}2 $MOUNT
losetup -f --show -P advanceberry.img
mount -o ro /dev/loop0p2 $IMAGE_MOUNT

# sync all files
rsync -aWxP --delete -v --modify-window=1 $IMAGE_MOUNT/ $MOUNT

umount $IMAGE_MOUNT
losetup -d /dev/loop0
umount $MOUNT
