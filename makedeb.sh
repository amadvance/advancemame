#!/bin/sh
#
# Build the .deb package for the system where it runs, like arm64 and armhf in
# the Raspberry Pi OS at 64 and 32 bit. The extra arguments are for ./configure.
#
# It replaces the configuration of the source directory, like the one made by
# ./configure.berry. Use a separate copy of the sources to keep it. The objects
# are instead always in their own directory.

set -e

cd "$(dirname "$0")"

# Require the libraries, otherwise ./configure silently omits the missing ones.
# SDL is for the desktop, from the console the drm driver is used before it.
OPTIONS="--enable-drm --enable-sdl3 --enable-pipewire --enable-alsa --enable-freetype --enable-ncurses"
if ! ${PKG_CONFIG:-pkg-config} --exists gbm "egl >= 1.5"; then
	echo "Missing the gbm and egl libraries, required by OpenGL" >&2
	exit 1
fi

# Reconfigure (with force) to get the latest revision from git
autoreconf -f -i

# The compiler flags are the ones that ./configure selects for this board. Build
# the package in a Raspberry Pi 3 or 4 to run it also in the others: the flags
# of the Raspberry Pi 5 don't work in the previous ones.
./configure --prefix=/usr/local $OPTIONS "$@"

make -j"$(nproc)" CONF_ARCH=deb deb
