Name{number}
	install - AdvanceMAME Installation

	This document describes the installation and configuration
	process of AdvanceMAME, AdvanceMESS and AdvanceMENU.

System Requirements
	To run the Advance programs you may need to install and
	configure some drivers and libraries on your system.

	The following is a list of all that you need to do.

	More details on the single drivers are present in the
	`advdev.txt` documentation file.

  Linux
	In Linux the Advance programs can run either in the
	X Window graphical environment or from the Linux Console.

	In X Window the SDL library is used for everything: video,
	audio and input controllers.

	From a Linux console, use the DRM/KMS driver (`drm`) for video,
	PipeWire or ALSA for audio, and the Linux Event interface for
	input controllers. The legacy Frame Buffer driver (`fb`) is
	still available for old systems, like the Raspberry Pi legacy
	firmware. See `advdev.txt` for the details of every driver.

  Raspberry Pi
	On the Raspberry Pi 3, 4 and 5 use Raspberry Pi OS with the KMS
	driver, enabled by default with the vc4-kms-v3d overlay in
	/boot/firmware/config.txt. Run the Advance programs directly from
	the Linux console, not from the desktop.

	The simplest way to install them is to download the .deb package
	for your system, 32 or 64 bit, from the release page:

		+https://github.com/amadvance/advancemame/releases

	and to install it with:

		:$ sudo apt install ./advancemame_*.deb

	The packages require Raspberry Pi OS based on Debian 13 (trixie).

	Alternatively, you can build them from the sources, as described
	in `build.txt`. The libdrm-dev package is required to include the
	`drm` video driver.

	For the legacy firmware without KMS, see the `fb` driver
	in `advdev.txt`.

    LCD monitors and TVs
	No configuration is needed. With the default options the drm
	driver keeps the current display timings, and the hardware
	scales the image to the screen.

    CRT with an HDMI converter
	With an HDMI->VGA or HDMI->SCART converter, the Advance programs
	can program custom modelines on the HDMI port. Configure the
	clocks of your monitor as described in the `Video Setup` chapter.

    CRT with a VGA666 adapter
	A VGA666 adapter on the DPI port drives a CRT directly from the
	GPIO pins. Enable it in /boot/firmware/config.txt:

		:dtoverlay=vc4-kms-v3d
		:dtoverlay=vc4-kms-vga666

	The adapter has no EDID, so force its output at boot adding to
	/boot/firmware/cmdline.txt a mode supported by the CRT.
	For a VGA CRT at 31 kHz:

		:video=VGA-1:640x480@60e

	For an Arcade CRT at 15 kHz, use a low resolution generated
	with the CVT formula, selected by the M flag, that gives
	15.00 kHz at 59.5 Hz:

		:video=VGA-1:320x240M@60e

	This mode is used only by the console and by the overlay mode.
	In fullscreen mode the Advance programs set their own modelines,
	configured as described in the `Video Setup` chapter.

	The VGA666 adapter appears as the VGA-1 connector. If an HDMI
	monitor is also connected, the console is shown on both, and you
	must select the CRT before starting the Advance programs:

		:export DRMCONNECTOR=VGA-1

	The programs use the CRT, and the HDMI monitor keeps the console.

	The DPI pixel clock is obtained dividing a faster clock. If the
	division isn't exact, the pixels have slightly different widths,
	and the vertical edges may look irregular. The log reports it,
	and advv shows it when testing a mode. To reduce it, use a higher
	clock with:

		:device_dpi_pclock_low 31250000

	The programs still see the original mode, the hardware repeats
	each pixel horizontally to reach the clock. The division may
	still be inexact, but each original pixel is made of several
	repeated ones, and the differences in width become proportionally
	smaller.

  Windows/macOS
	In Windows and macOS, the Advance programs use the SDL library
	for video, audio, and input controllers.

	In the binary distribution for Windows the SDL library is already
	included.

  DOS
	In DOS, the Advance programs already contain all the required drivers
	for video, audio, and input controllers.

	Generally you don't need to install additional software with
	the exception of a mouse driver if you want to use one.

Installation
	In Linux and other unix, the recommended way to install the Advance
	programs is to start from the sources.

	The build process is detailed in `build.txt` file, but usually
	you need only the usual commands:

		:./configure
		:make -j3
		:sudo make install

	In DOS and Windows it's better to use the binary distribution,
	without compiling the sources.

	On the Raspberry Pi you can use the .deb package or compile the
	sources, see the `Raspberry Pi` section.

Configuration
	All the Advance programs require a configuration file to work.
	They are text files with the same program name, with the ".rc"
	extension, like "advmame.rc".

	Default configuration files are created by the programs when they
	are started for the first time.

	In Linux, macOS and other Unix, the configuration files are
	created in the user home directory in the subdirectory .advance/.
	In Windows and DOS the configuration files are created in the
	current directory.

	When you have finished modifying the configuration files,
	it is recommended to run the programs with the `-remove` option
	to remove all the default options from the configuration files.

  AdvanceMAME
	To run AdvanceMAME you need at least to configure the `dir_rom`
	option to point where your roms reside.

	In Linux, macOS and other Unix the default rom dirs are
	/usr/local/share/advance/rom and $HOME/.advance/rom.
	In Windows and DOS it is the rom/ subdirectory in the current directory.

	If you want to run it with the standard video support, like any
	other application, you don't need to configure any video options.

	Instead, if you want to enable the direct programming of the
	video board you need to carefully follow the `Video Setup` chapter
	in this file.

  AdvanceMENU
	To run AdvanceMENU you need to configure which emulator is
	present in your system.

	At the first run AdvanceMENU searches for all the known emulators
	and configures itself automatically. In Linux, and macOS the
	emulators are searched in the current PATH list, in Windows and DOS
	only in the current directory.

	You will likely also need to adjust the path where the
	game's .png, .mp3 and .mng snapshot files reside with the
	`emulator_altss` option.

	In Linux, macOS and other Unix the default snapshot dirs are
	/usr/local/share/advance/snap and $HOME/.advance/snap.
	In Windows and DOS it is the snap/ subdirectory in the current directory.

Video Hardware
	The Advance programs are able to drive different types
	of video hardware: LCD, Multi Sync monitors, Fixed
	Sync monitors, Arcade monitors and CRT TVs.

	With the exception of PC Monitors that always accept the
	VGA signal, for other monitors you should take into account
	the required video signals and eventually use conversion
	circuits to adapt signals.

	A lot of useful links are available on the AdvanceMAME video
	link page:

		+https://www.advancemame.it/video-link.html

  LCD monitors or LCD TVs
	LCD screens have always a native fixed resolution. To get the
	best image quality it's always recommended to use this resolution.

	For this reason you usually don't need to enter any specific
	configuration options, and let the program use the default
	video mode.

	This mode of operation is the default when you are in
	a graphics environment like X, Windows and macOS.

  Multi Sync monitors (or CRT PC monitors)
	Multi Sync monitors support a wide range of horizontal clocks
	and require a standard VGA connector. They are the normal PC
	monitors.

	With PC monitors you can choose to work without any configuration,
	using only the default video mode, like a LCD screen, or configure
	the clocks supported to allow direct video mode generation
	by the Advance programs.

	You can generally find the range of clocks supported in the
	monitor manual, generic values are:

		:device_video_clock 10 - 150 / 30.5 - 60 / 55 - 130

  Fixed Sync Monitors
	Fixed Sync monitors support only a few fixed horizontal clocks.
	Generally they require separate 3, 4 or 5 BNC connectors, with
	the exception of old VGA monitors which require a standard
	VGA connector.

	You must find the exact clocks supported in the monitor manual.

	The standard clocks for VGA monitors are:

		:device_video_clock 10 - 50 / 31.5 / 55 - 130

	If the monitor uses separate H/V sync signals you can
	directly use the VGA sync signals of your PC. If the monitor
	uses composite sync, or sync-on-green you must use a sync
	converter circuit.

	These monitors are generally compatible with the VGA video
	signal level of 0.7 V p-p.

  Arcade Monitors
	Arcade monitors support only a few fixed horizontal and
	vertical clocks, generally the horizontal are 15.75 and 25 kHz,
	and the vertical 60 Hz.

	You must find the exact clocks supported in the monitor
	manual.

	Please note that the manuals of some Arcade Monitors
	incorrectly state a wide range of horizontal frequency
	like 15 - 31 kHz. Generally these monitors support only
	the three fixed clocks of 15.75, 25, 31.1 kHz. An example
	is the Wells-Gardner D9200.

	The standard clocks for a Standard Resolution 15 kHz (CGA) are:

		:device_video_clock 4 - 50 / 15.75 / 60

	for an Extended Resolution 16 kHz are:

		:device_video_clock 4 - 50 / 16.5 / 53

	for a Medium Resolution 25 kHz (EGA) are:

		:device_video_clock 4 - 50 / 25 / 60

	If your monitor is multistandard, you can use more
	clock specifications separating them with the `;` char.

	For example:

		:device_video_clock 4 - 50 / 15.75 / 60 ; 4 - 50 / 25 / 60

	If the monitor accepts separate H/V sync signals at
	levels 0 - 5 V you can directly use the VGA sync signal of
	your PC. If the monitor uses another sync signal you must
	use a sync conversion circuit.

	If the monitor accepts a composite sync signal, instead of
	using a sync conversion circuit you can also try twisting
	the two H and V VGA signals together. It works if you select
	VGA negative H and V sync in the programs. To be on the safe side
	I DO NOT RECOMMEND THIS HACK to connect sync signals directly
	together. Technically you should never just tie sync
	signal lines together. They are not usually designed for
	this, so this can damage your video card. If you try, use
	with caution.

	You must also ensure that the monitor accepts the VGA video
	signal level of 0.7 V p-p. Generally arcade monitors require a
	video signal between 1 V and 5 V for each line.
	Therefore if you attempt to drive an arcade monitor with a
	VGA video signal you will at most have a very dark picture with
	no contrast. You will need to buy/make an amplifier for each
	line in order for it to work.

  CRT TVs
	CRT TVs generally support only two fixed combinations of
	horizontal and vertical clocks, corresponding to the TV PAL
	and NTSC standards.

	Clock values for PAL TV (European) are:

		:device_video_clock 4 - 50 / 15.62 / 50

	for NTSC TV (USA) are:

		:device_video_clock 4 - 50 / 15.73 / 60

	for PAL TV (European) which also supports NTSC TV (USA) modes
	(common if you use the SCART input):

		:device_video_clock 4 - 50 / 15.62 / 50 ; 4 - 50 / 15.73 / 60

    TVs with SCART
	If your TV has a SCART input, you can use directly the VGA
	analog signal as RGB input.

	A composite sync signal is required. It means that you must
	use a sync converter circuit to convert the VGA H/V sync with
	levels 0 - 5 V to a composite sync of levels 0 - 0.3 V.

	The SCART input also accepts a composite video signal, but
	the RGB video is far superior.

	Remember that to enable the SCART RGB signal you must set
	the SCART pin 16 at level 1 - 3 V (no more than 3 V).
	And to automatically switch the TV to the AV signal you
	must set the SCART pin 8 at level 9.5 - 12 V (for some
	TVs 5 V may be enough).

	If you have a recent VGA board, you can use the 5 V power
	available on the VGA pin 9. Alternatively you can use the
	5 V and 12 V PC internal power.

    TVs with S-Video
	If your TV has an S-Video input, you can use the TV-Out signal
	of your VGA board.

	The quality of the S-Video signal is near to the quality of
	the RGB signal.

	Unfortunately the TV-Out signal is generally not enabled
	by the Advance programs. There are some external utilities
	for Linux and Windows able to enable the TV-Out signal,
	but their use is mainly untested.

Video Setup
	The Advance programs have the ability to directly control your video
	board to get the best possible fullscreen video modes with always the
	correct size and aspect ratio.

	This feature is available in Linux with DRM/KMS and supported
	framebuffer drivers.
	The legacy SVGALIB support for Linux and DOS is still present,
	but likely too old to support your video board.

	To make it possible, the programs need some information on your
	monitor capability in the form of the supported pixel, horizontal
	and vertical clocks.

	With this information the programs are able to always generate
	`perfect` video modes for the emulated game.

  Operation Modes
	The programs support two basic ways to generate video modes:
	the `automatic` and the `manual` operation mode.

	In the `automatic` mode the programs automatically generate
	a video mode from scratch. It's the simplest mode of operation.

	In the `manual` mode the programs pick the video mode from a
	manually defined list of modelines, eventually adjusting them
	to match the game clock or size requirements.
	This mode of operation should be used only if the `automatic`
	mode doesn't work.

    Automatic Operation Mode
	In the automatic operation mode the programs automatically
	create a `perfect` video mode for the game to be emulated
	that fits exactly the whole screen with the correct aspect
	and frame rate.

	To configure and activate this mode you need to run the
	`advcfg` utility for AdvanceMAME and `advcfg -advmenuc` for
	AdvanceMENU, and answer the various questions.
	You don't need to create a list of video modes, any needed
	video mode is created at runtime.

	Before running the `advcfg` utility you should check your
	monitor manual for the vertical and horizontal clocks
	supported by your monitor.

	The `advcfg` utility adds these options in your `advmame.rc`:

		:display_mode auto
		:display_adjust generate_yclock
		:device_video_clock ?
		:device_video_format ?

	All these options are documented in the `advdev.txt`
	and `advmame.txt` files.

    Manual Operation Mode
	In the manual operation mode the programs scan a list of `good`
	video modelines created manually and choose the best available.
	You must in advance create this list of video modelines with the
	`advv` utility.

	This is the description of the few basic steps required to run
	the programs in the manual operation mode. All the options used
	are documented in the `advdev.txt` file.

	) For AdvanceMAME add in the file `advmame.rc` these
		options:

		:display_mode auto
		:display_adjust x

	) Add in the file `advmame.rc` or `advmenu.rc` the
		`device_video_clock` option that specifies which
		pixel, horizontal and vertical clocks are supported
		by your monitor.
		Generally these values are specified in the technical
		page of your monitor manual. You can see the
		"Video Hardware" chapter in this file for some
		examples.

	) Run the `advv` program for AdvanceMAME or `advv -advmenuv` for
		AdvanceMENU.

	) Test the video modelines of your interest pressing ENTER
		on them. If the mode isn't centered try centering it
		with the ARROW keys. When you have finished press ENTER
		to save your modifications or ESC to restore the
		previous setting.
		Returned to the video mode list, if the mode is
		displayed correctly, you can select it to be used by
		the programs pressing SPACE.
		It's very important that in all the selected modes
		the screen area is completely visible. Otherwise,
		when playing, part of the game may be out of screen.
		Video modes displayed in red aren't supported by
		your video hardware.

	) When you have selected the list of `good` video modes press
		F2 to save them in your configuration file.

	) Press ESC to exit from `advv`

	In the `contrib/modeline` dir are present some .rc files with
	some example modelines. The same modelines are contained in
	the `advv` program.

Copyright
	This file is Copyright (C) 2026 Andrea Mazzoleni.
