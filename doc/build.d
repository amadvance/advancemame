Name{number}
	build - AdvanceMAME Build Notes

	This file contains the instructions to build the Advance
	programs from the source archives.

Build
	To build the Advance programs you need to have installed the
	development tools.

	What to install depends on your system, but in general you need the
	GCC compiler and the SDL2 or SDL3 library.
	SDL3 is selected when available, with SDL2 as a fallback.
	Use --enable-sdl2 or --enable-sdl3 to select one explicitly;
	the two libraries cannot be enabled together.

	For Ubuntu and Raspberry Pi OS (Raspbian) run:
		:$ sudo apt-get update
		:$ sudo apt-get install build-essential git autoconf automake pkg-config libsdl3-dev libdrm-dev libgbm-dev libegl-dev libpipewire-0.3-dev libasound2-dev libfreetype-dev zlib1g-dev libexpat1-dev libslang2-dev libncurses-dev

	On older releases without SDL3, like Ubuntu 24.04 and Raspberry Pi OS
	bookworm, replace libsdl3-dev with libsdl2-dev.

	The H.264 decoder of the MP4 clips of AdvanceMENU is included in the
	sources. It requires a processor with SSE2, or an ARM with NEON, at 64
	or 32 bits. On the 32 bits x86 the compiler must be allowed to use SSE2,
	for example with CFLAGS="-O2 -msse2". Use --disable-h264 to omit it, and
	the support of the MP4 clips.
	Use --disable-aac to omit the decoder of the AAC sound.

	On Linux, configure automatically enables the native DRM/KMS driver
	when pkg-config finds libdrm 2.4.98 or later. Use --enable-drm to
	require it or --disable-drm to omit it. The legacy --enable-fb and
	--disable-fb options work independently.

	At this point you can get the source code from the https://www.advancemame.it
	site and untar it with:

		:$ tar xf advancemame-*.tar.gz
		:$ cd advancemame-*

	or alternatively you can get it directly with git:

		:$ git clone https://github.com/amadvance/advancemame.git
		:$ cd advancemame
		:$ sh autogen.sh

	Now you can build and install using the typical sequence of commands:

		$ ./configure
		$ make -j3
		$ sudo make install

	The -j3 option uses three parallel processes, speeding up the build.

	The build process may be long, up to 45 minutes on a Raspberry Pi 3,
	or 25 minutes on a Raspberry Pi 4.

	No option is generally required. You can get the complete configure
	option list with the `./configure --help` command.

	The default installation prefix is /usr/local. You can change it
	with the `--prefix=` option.

	The default host configuration directory is /usr/local/etc. You can
	change it with the `--sysconfdir=` option. Please note that instead
	of /usr/etc it is always used /etc.

	The configure script automatically detects all the available
	libraries and the optimization flags. Set PKG_CONFIG_PATH
	to search for SDL2 or SDL3 in a specific location.

	The `make install` command installs the binaries and the documentation.

	The binaries are installed in $prefix/bin, the program data
	files in $prefix/share/advance, the documentation in
	$prefix/share/doc/advance, and the man pages in $prefix/man/man1.

	Ensure that the directory $prefix/bin is in the search PATH.

	In Debian, Ubuntu and Raspberry Pi OS you can instead create a .deb
	package for your system, 32 or 64 bit, with the `makedeb.sh` script.
	It requires SDL3, and also the dpkg-dev package.

	After the installation, you can check if AdvanceMAME starts with:

		:$ advmame robby

	and AdvanceMESS with:

		:$ advmess ti99_4a

Copyright
	This file is Copyright (C) 2026 Andrea Mazzoleni.
