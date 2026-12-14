#!/bin/bash

# Create the BERRY image from the SD memory
#
# Copy the SD in the SD_DEVICE device into advanceberry.img, delete private data, logs
# and bluetooth pairings, resize partition and filesystem to the image size
# (fitting any 64 GB SD, also if the source SD is smaller or bigger), zero
# the free space, and pack the image in advanceberry-VERSION.zip.
#
# Run as root from the raspberry directory. The SD itself is only read.

VERSION=6.0
SD_DEVICE=/dev/sdo
MOUNT=/mnt/memory

# Print commands
set -o xtrace

# Stop at first error
set -e

# Stretch
#PART_SECTOR_START=94208
#PART_SECTOR_SIZE=50331648
# Buster
PART_SECTOR_START=532480
# 56 GiB, to fit in any SD sold as 64 GB
PART_SECTOR_SIZE=117440512
#
PART_SECTOR_END=$(($PART_SECTOR_START + $PART_SECTOR_SIZE))
PART_SECTOR_COUNT4K=$((PART_SECTOR_SIZE / 8))
DISK_SIZE=$((PART_SECTOR_END * 512))

rm -f advanceberry.img

time dd bs=4M if=$SD_DEVICE of=advanceberry.img status=progress

# Grow the image if the SD is smaller than the target, never shrink it here
truncate -s ">$DISK_SIZE" advanceberry.img

losetup -f --show -P advanceberry.img

# Use all the image, to allow resize2fs to both grow and shrink the filesystem
parted /dev/loop0 resizepart 2 100%

mount /dev/loop0p2 $MOUNT

# Delete private data
rm -f $MOUNT/home/root/.bash_history
rm -rf $MOUNT/home/root/.cache
rm -rf $MOUNT/home/root/.nano
rm -rf $MOUNT/home/root/.ssh
rm -f $MOUNT/home/pi/.bash_history
rm -rf $MOUNT/home/pi/.cache
rm -rf $MOUNT/home/pi/.nano
rm -rf $MOUNT/home/pi/.ssh
# Delete unnecessary things
rm -f $MOUNT/home/pi/.xsession-errors
rm -f $MOUNT/home/pi/.xsession-errors.old
rm -rf $MOUNT/home/pi/advancemame
rm -rf $MOUNT/home/pi/.wajig
# Clean bluetooth cache
rm -rf $MOUNT/var/lib/bluetooth
mkdir -m 700 $MOUNT/var/lib/bluetooth
# Clean logs
rm -rf $MOUNT/var/log
mkdir -m 755 $MOUNT/var/log
# Avoid to write further logs
echo tmpfs		/var/log	tmpfs	size=1M,noatime		0	0 >> $MOUNT/etc/fstab

umount $MOUNT

e2fsck -f /dev/loop0p2
resize2fs /dev/loop0p2 $PART_SECTOR_COUNT4K
# Reduce the blocks reserved for root, to leave more space for ROMs
tune2fs -m 1 /dev/loop0p2
echo Yes | parted ---pretend-input-tty /dev/loop0 resizepart 2 $((PART_SECTOR_END - 1))s
time zerofree -v /dev/loop0p2

losetup -d /dev/loop0

truncate -s $DISK_SIZE advanceberry.img

cp README support/README.txt
cp TECH support/TECH.txt

rm -f advanceberry-$VERSION.zip

time zip -v -1 -j advanceberry-$VERSION.zip advanceberry.img support/README.txt support/TECH.txt support/imager_*.exe
