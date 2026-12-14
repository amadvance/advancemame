#!/bin/bash

# Pack again the BERRY image
#
# Recreate advanceberry-VERSION.zip from the existing advanceberry.img, without
# reading the SD. Use it when only README or TECH changed.
#
# Run from the raspberry directory, after berry_backup.sh.

VERSION=6.0

# Print commands
set -o xtrace

# Stop at first error
set -e

cp README support/README.txt
cp TECH support/TECH.txt

rm -f advanceberry-$VERSION.zip

time zip -v -1 -j advanceberry-$VERSION.zip advanceberry.img support/README.txt support/TECH.txt support/imager_*.exe
