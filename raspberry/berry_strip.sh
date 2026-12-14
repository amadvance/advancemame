#!/bin/bash

# Create the BARE image from the BERRY image removing ROMs and CHDs
#
# Copy advanceberry.img into advancebare.img, replace its ROMs, images, snaps
# and samples with the free ones in ../support/free, empty the artwork, zero
# the free space, and pack the image in advancebare-VERSION.zip.
#
# Run as root from the raspberry directory, after berry_backup.sh.

VERSION=6.0
MOUNT=/mnt/memory

# Print commands
set -o xtrace

# Stop at first error
set -e

time cp advanceberry.img advancebare.img

losetup -f --show -P advancebare.img

mount /dev/loop0p2 $MOUNT

# Delete roms/snaps
rm -rf $MOUNT/opt/advance/share/advance/image
rm -rf $MOUNT/opt/advance/share/advance/rom
rm -rf $MOUNT/opt/advance/share/advance/snap
rm -rf $MOUNT/opt/advance/share/advance/sample
rm -rf $MOUNT/opt/advance/share/advance/artwork

cp -r ../support/free/image $MOUNT/opt/advance/share/advance/image
cp -r ../support/free/rom $MOUNT/opt/advance/share/advance/rom
cp -r ../support/free/snap $MOUNT/opt/advance/share/advance/snap
cp -r ../support/free/sample $MOUNT/opt/advance/share/advance/sample
mkdir $MOUNT/opt/advance/share/advance/artwork

umount $MOUNT

e2fsck -y -f /dev/loop0p2

time zerofree -v /dev/loop0p2

losetup -d /dev/loop0

cp README support/README.txt
cp TECH support/TECH.txt

rm -f advancebare-$VERSION.zip

time zip -v -1 -j advancebare-$VERSION.zip advancebare.img support/README.txt support/TECH.txt support/imager_*.exe
