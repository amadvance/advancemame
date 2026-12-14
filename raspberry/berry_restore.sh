#!/bin/bash

# Write the BERRY image into the SD memory
#
# Write advanceberry.img into the SD_DEVICE device, to restore an SD of 64 GB or more.
#
# Run as root from the raspberry directory.
# WARNING: all the content of SD_DEVICE is overwritten, check the device before.

SD_DEVICE=/dev/sdo

time dd bs=4M if=advanceberry.img of=$SD_DEVICE conv=fsync status=progress
