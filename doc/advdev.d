Name{number}
	device drivers - AdvanceMAME Device Drivers

	This file describes the video, sound, joystick, mouse
	and keyboard drivers used by the Advance programs.

SubSubIndex

Video Drivers
  Types of Drivers
	The video drivers can be divided in two different categories:

	* Generate drivers able to program directly the video board.
	* System drivers able to use only the available video modes.

    Generate drivers
	This set of drivers is able to program directly the video board
	to always generate a perfect video mode with the correct size
	and frequency.

	They always work in `fullscreen` output mode and generally
	support only a subset of video boards.

	To function correctly these drivers require a correct
	configuration of the `device_video_*` options.

	The `Generate` drivers are always the preferred choice.

    System drivers
	This set of drivers is able to use only the video modes
	available on the operating system.

	They can work in `fullscreen` mode, `window` mode and `zoom`
	output mode using the video board hardware acceleration to
	stretch the image. The default output mode is `window` if you
	run the program in a window manager, otherwise the output
	mode `fullscreen` is chosen.

	Please note that these drivers generally need to stretch the
	image losing a lot in image quality and speed.

	These drivers don't require any `device_video_*` options
	because they cannot control how the video modes are generated.

  Available Generate Drivers
	The following is the list of all the video drivers supported.

    drm - Atomic DRM/KMS video (Linux)
	This console driver uses libdrm directly. By default it selects the
	first card reported by libdrm that supports atomic modesetting,
	dumb buffers and display outputs. It skips render-only devices.
	The selected card must have a connected display with an active
	primary plane. The driver keeps the existing connector routing.
	Only one program can own DRM master on a card at a time.

	To select a specific card, set the DRMDEVICE environment variable
	to its device path. For example:

		:export DRMDEVICE=/dev/dri/card1

	When DRMDEVICE is set to a nonempty path, the driver tries only
	that device. Unset it to restore automatic selection.

	By default the driver uses the first active display of the card.
	To use another one, set the DRMCONNECTOR environment variable to
	the name of its connector, as reported by the kernel and listed in
	the log, like HDMI-A-1, DPI-1 or VGA-1.

	The connector must already be active, showing the console. The
	driver doesn't turn on a disabled output. To enable one at boot,
	use the kernel video= option.

	For a complete example with an HDMI monitor and a VGA666 adapter
	connected to a CRT, see the Raspberry Pi section in `install.txt`.

	In overlay mode the display retains its current timings. The driver
	maps the requested RGB framebuffer directly into the emulator and
	uses a hardware plane to scale it to fill the screen. AdvanceMAME
	and AdvanceMENU handle aspect correction before scaling. Use
	display_expand 1.0 in AdvanceMAME to preserve the original game
	proportions. A smaller device_video_overlaysize limits the output
	width and centers the result while preserving the display aspect.

	The aspect of the display is read from the physical size reported
	by its EDID. A display without EDID, like a CRT connected to a
	VGA adapter on the DPI interface, is assumed to have square pixels
	in the current mode. In this case, and especially if the current mode
	is a super resolution like 1920x240, set the real aspect with the
	display_aspect option of AdvanceMAME, like display_aspect 4/3.

	In fullscreen mode the driver uses device_video_modeline or the
	Advance modeline generator. It submits the pixel clock, horizontal
	and vertical timings, sync polarities and scan flags to KMS.
	The driver tries the primary plane first, then available overlay
	planes. Each candidate must pass an atomic test with a real RGB
	framebuffer. On exit it restores the original plane and timings.

	With display_buffer yes the driver uses two mapped pages. A page
	flip waits until the previous page can be reused. With VSync off,
	immediate flips require kernel support for atomic asynchronous
	flips. Otherwise double buffering still limits presentation to
	the refresh rate. Use display_buffer no for single-buffer output.

	A 15 kHz CRT needs a suitable output, adapter and monitor clock
	ranges. An atomic test checks driver constraints, not whether the
	monitor can display a signal. Only use timings your monitor accepts.
	The KMS clock unit is 1 kHz. The actual clock may differ due to
	hardware dividers. For low clocks the driver can multiply all
	horizontal timings and the clock together by an integer up to eight,
	using plane scaling to keep the original framebuffer dimensions.

	On Raspberry Pi, a DPI panel or bridge can expose only fixed timings.
	KMS may reject custom modes or adjust them to the panel mode. The
	legacy firmware mode 87 and hdmi_timings settings do not override
	these constraints. Interlaced modes require support throughout the
	display pipeline, including the scaler. If native doublescan fails,
	the driver tries doubled vertical timings with hardware line scaling.

    fb - Generate Frame Buffer video (Linux)
	This driver works in Linux and is able to create video modes
	using the Linux Kernel Frame Buffer interface.

	All clocks, all RGB bit depths are available.

	This driver is able to use the Linux fb API to synchronize
	with the vertical sync of the video mode, but generally
	it isn't possible because the low-end drivers don't support
	this feature. Anyway, if you run the program as root it can
	use the standard VGA registers to detect the vsync.
	This is the major limitation compared with the svgalib driver.

	To allow any user to run the program as root, you can
	use the following commands to change the executable
	permissions:

		:chown root:root /usr/local/bin/advmame
		:chmod u+s /usr/local/bin/advmame

	To use this driver you must activate the Console Frame Buffer
	support in your Linux kernel.

	This driver is not available in X (when the environment DISPLAY
	variable is defined).

	The Frame Buffer device opened is `/dev/fb0` and `/dev/fb/0`, you
	can change it setting the FRAMEBUFFER environment variable.

	The generic Frame Buffer `vesafb` driver cannot be used because
	it doesn't allow the creation of new video modes. If it's your
	only option you can use it through the SDL library.

	On the Raspberry Pi with the legacy firmware, without KMS, this
	driver programs the HDMI and DPI ports through the VideoCore
	interface, and uses the hardware scaling. It's available only if
	the vc4-kms-v3d and vc4-fkms-v3d overlays are disabled in
	/boot/config.txt. With KMS use the `drm` driver.

	To use programmable modelines with the HDMI port, you need an
	HDMI->VGA or HDMI->SCART converter to connect a CRT. There's no
	need for any special option in /boot/config.txt. Regardless of
	the hdmi_mode you select, the Advance programs use the mode 87,
	group 2, and restore your initial mode when finished.

	To use programmable modelines with the DPI port, you need a GPIO
	add-on board such as Gert's VGA 666. With the DPI port the legacy
	firmware allows low pixel clocks only at 4.8, 6.4, 9.6 and 19.2 MHz,
	or above 31.25 MHz. The driver transparently increases the horizontal
	size of the modeline until it reaches 31.25 MHz, so a modeline that
	works in AdvanceMAME might not work set in other ways. The limit is
	fixed, and the device_dpi_pclock_low option is ignored.

	Start the Raspberry with the custom mode 87 group 2 on the DPI port
	in /boot/config.txt. For example, with an Arcade Monitor:

		:dpi_group=2
		:dpi_mode=87
		:hdmi_timings=320 1 20 29 35 224 1 10 14 16 0 0 0 60 0 6400000 1

	Or with a standard SVGA Monitor:

		:dpi_group=2
		:dpi_mode=87
		:hdmi_cvt=1024 768 60

	You may also need additional options, such as with a Raspberry Pi 3
	and Gert's VGA 666:

		:device_tree=bcm2710-rpi-3-b.dtb
		:dtparam=i2c_arm=off
		:dtparam=spi=off
		:dtparam=uart0=off
		:dtparam=uart1=off
		:dtoverlay=pi3-disable-bt-overlay
		:dtoverlay=vga666
		:enable_dpi_lcd=1
		:display_default_lcd=1
		:force_pwm_open=0
		:dtparam=audio=on
		:gpu_mem=128

    svgalib - Generate SVGA video (Linux) [OBSOLETE]
	This driver works in Linux and is able to use video modes obtained
	tweaking the hardware registers of the recognized SVGA boards using
	the SVGALIB library.

	All clocks, all RGB bit depths are available.
	This driver is generally able to synchronize with the vertical sync
	of the video mode.

	To use these modes your video board must be supported
	by a `svgalib` driver listed in the `cardlinx.txt` file.
	To use this driver you need to install the SVGALIB library
	version 1.9.x.

	To use this driver you need to correctly configure the
	SVGALIB HorizSync and VertRefresh options in the
	file /etc/vga/libvga.config file.
	You must use a range equal or a bit larger than the range
	specified with the AdvanceMAME `device_video_clock` option.

	This driver is not available in X (when the environment DISPLAY
	variable is defined).

	In the `contrib/svgalib` directory there are various
	SVGALIB patches to fix some problems with some video
	boards, and to work with systems with kernel 2.6 and udev.

    svgaline - Generate SVGA video (DOS) [OBSOLETE]
	This driver works in DOS and is able to use video modes obtained
	tweaking the hardware registers of the recognized SVGA boards.

	All clocks, all RGB bit depths are available.

	To use these modes your video board must be supported
	by a `svgaline` driver listed in the `carddos.txt` file.

	This driver is completely independent of the VGA/VBE BIOS
	of your board.

    vbeline - Generate VBE video (DOS) [OBSOLETE]
	This driver works in DOS and is able to use video modes obtained
	tweaking the standard VBE (VESA) BIOS mode changing the hardware
	registers of the SVGA.

	All clocks, all RGB bit depths are available.

	To use these modes your video board must be supported
	by a `vbeline` driver listed in the `carddos.txt` file.

	These drivers work setting a video mode using the
	default VBE2 services and tweak some hardware SVGA
	registers to modify the obtained video mode.
	The driver `vbe3` is an exception. It requires the
	presence of a VBE3 BIOS to change the frequency of the
	desired video mode. Unfortunately the standard
	VBE3 services don't support a resolution size change.

	The resolution is changed modifying only the standard
	VGA registers. This hack may or may not work.
	Also the interlaced modes are only rarely supported
	by the various VBE3 BIOS because they are very rarely
	used in the standard PC monitors.

	If your video board isn't supported by any drivers and
	you don't have a VBE3 BIOS you can try installing a
	software VESA BIOS like the SciTech Display Doctor.

    vgaline - Generate VGA video (DOS) [OBSOLETE]
	This driver works in DOS and is able to use video modes obtained
	tweaking the hardware registers of the standard VGA.

	Only the standard VGA pixel clocks 6.29, 7.08, 12.59,
	14.16 MHz are available. Only 8 bit color modes. Only
	64 kBytes of video memory.

	This driver supports also text modes with pixel clocks
	12.59, 14.16, 25.17, 28.32 MHz.

	This driver is completely independent of the VGA BIOS
	of your board.

  Available System Drivers
	The following is the list of all the System video drivers supported.

    sdl - System SDL video (Linux, Windows and macOS)
	This driver works in Linux, Windows and macOS and is able to
	use video modes reported by the SDL graphics library.

	It supports all RGB bit depths available and the YUV mode.

	The output in the YUV mode is generally accelerated, and can
	be used to scale the video output to an arbitrary size.
	You can enable this feature with the `-device_video_output overlay`
	option.

	You can change some options of this driver using the SDL hints,
	that can be set as environment variables. They are described at:

		+https://wiki.libsdl.org/SDL3/CategoryHints

    slang - System sLang text video (Linux)
	This driver works in Linux and is able to use current terminal text
	mode from the Linux sLang library.

    curses - System curses text video (Linux)
	This driver works in Linux and is able to use current terminal text
	mode from the Linux ncurses library.

    vbe - System VBE video (DOS) [OBSOLETE]
	This driver works in DOS and is able to use video modes reported
	by the VBE BIOS.

Sound Drivers
  Available Drivers
	The following is the list of all the sound drivers supported.

    pipewire - PipeWire sound (Linux)
	This driver works in Linux and it uses the PipeWire sound
	server, connecting directly to it.

	It measures also the delay of the PipeWire graph up to the
	sound card, allowing a precise control of the sound latency,
	and with `sound_samplerate auto` it uses the rate of the
	PipeWire graph, avoiding any resampling.

	It isn't able to use the hardware volume control of the sound card.
	The volume changes are simulated reducing the sample values.

	If PipeWire is not running, the automatic detection
	selects the next available driver.

    alsa - ALSA sound (Linux)
	This driver works in Linux and it uses the ALSA sound library.

    oss - OSS sound (Linux)
	This driver works in Linux and it uses the OSS sound library.

    sdl - SDL sound (Linux, Windows and macOS)
	This driver works in Linux, Windows and macOS and it uses
	the SDL library.

	It isn't able to use the hardware volume control of the sound card.
	The volume changes are simulated reducing the sample values.

	It isn't able to precisely control the amount of bufferized samples.
	This means that it may add a small latency on the sound output.

	The size of the SDL audio fragment is automatically reduced to
	at most half of the `sound_latency` value, because a bigger
	fragment would result in a choppy audio.

	You can change some options of this driver using the SDL hints,
	that can be set as environment variables. They are described at:

		+https://wiki.libsdl.org/SDL3/CategoryHints

    seal - SEAL sound (DOS) [OBSOLETE]
	This driver works in DOS and it uses the SEAL sound library with
	some specific changes for MAME.

    allegro - Allegro sound (DOS) [OBSOLETE]
	This driver works in DOS and it uses the Allegro library.

    vsync - VSYNC sound (DOS) [OBSOLETE]
	This driver works in DOS and it uses the VSync sound drivers
	from the VSyncMAME emulator.

Input Drivers
  Available Keyboard Drivers
	The following is the list of all the keyboard drivers supported.

    event - Kernel Input-Event interface (Linux)
	This driver works in Linux and it uses the new style input-event
	interface of the Linux kernel.

	It supports more than one keyboard at the same time.

	You can change console with ALT+Fx. No other hotkeys are
	available. The hotkeys can be optionally disabled.

	For an emergency keyboard restore you can use the emergency
	Linux SysRq key. Check:

		+https://www.kernel.org/doc/html/latest/admin-guide/sysrq.html

	Leds control is supported.

    raw - Kernel keyboard (Linux)
	This driver works in Linux and it uses directly the Linux kernel
	keyboard interface.

	It supports only one keyboard.

	You can change console with ALT+Fx and break the program
	with CTRL+C. No other hotkeys are available. The hotkeys can
	be optionally disabled.

	For an emergency keyboard restore you can use the emergency
	Linux SysRq key. Check:

		+https://www.kernel.org/doc/html/latest/admin-guide/sysrq.html

	Leds control is supported.

    sdl - SDL keyboard (Linux, Windows and macOS)
	This driver works in Linux, Windows and macOS and it uses
	the SDL library.

	It supports only one keyboard.

	You can change some options of this driver using the SDL hints,
	that can be set as environment variables. They are described at:

		+https://wiki.libsdl.org/SDL3/CategoryHints

	In a Window Manager environment you can switch to fullscreen
	pressing ALT+ENTER.

	Leds control is not supported.

    svgalib - SVGALIB keyboard (Linux) [OBSOLETE]
	This driver works in Linux and it uses the SVGALIB library.

	It supports only one keyboard.

	You can change console with ALT+Fx and break the program
	with CTRL+C. No other hotkeys are available. The CTRL+C hotkey
	can be optionally disabled. The ALT+Fx hotkeys are always
	enabled.

	For an emergency keyboard restore you can use the emergency
	Linux SysRq key. Check:

		+https://www.kernel.org/doc/html/latest/admin-guide/sysrq.html

	Leds control is not supported.

    allegro - Allegro keyboard (DOS) [OBSOLETE]
	This driver works in DOS and it uses the Allegro library.

	It supports only one keyboard.

	You can break the program pressing CTRL+C, CTRL+BREAK or ALT+CTRL+END.

	Leds control is supported.

  Available Joystick Drivers
	The following is the list of all the joystick drivers supported.

    event - Kernel Input-Event interface (Linux)
	This driver works in Linux and it uses the new style input-event
	interface of the Linux kernel.

	It supports more than one joystick or light-gun at the same time.

	For USB devices this driver doesn't require any configuration.
	It's able to autodetect all the present hardware.

	This driver is also able to correctly report the type of devices
	found. You should for example expect to have the gas pedal mapped
	on the gas control of the game.

	It can also be used with some custom devices connected at the
	Parallel Port. Details on how to build these custom interfaces are
	in the file /usr/src/linux/Documentation/input/joystick-parport.txt.

	It has a special support for the ACT Labs Lightgun to fix the wrong
	behavior of the light-gun when shooting out of screen.

	The joysticks are searched on the /dev/input/eventX devices.

	If you have a gameport joystick, the Linux Kernel Joystick driver
	may prevent a correct video vsync if the joystick polling is too slow.
	Generally it results in a missing frame every 5-10 seconds.

    raw - Kernel joystick (Linux)
	This driver works in Linux and it uses directly the Linux kernel
	joystick interface.

	It supports up to 4 joysticks at the same time.

	The joysticks are searched on the /dev/jsX and /dev/input/jsX devices.

	If you have a gameport joystick, the Linux Kernel Joystick driver
	may prevent a correct video vsync if the joystick polling is too slow.
	Generally it results in a missing frame every 5-10 seconds.

    sdl - SDL joystick (Linux, Windows and macOS)
	This driver works in Linux, Windows and macOS and it uses
	the SDL joystick interface.

	It supports more than one joystick at the same time.

	You can change some options of this driver using the SDL hints,
	that can be set as environment variables. They are described at:

		+https://wiki.libsdl.org/SDL3/CategoryHints

    svgalib - SVGALIB joystick (Linux) [OBSOLETE]
	This driver works in Linux and it uses the SVGALIB library.

	It supports up to 4 joysticks at the same time.

	The joysticks are searched on the /dev/jsX devices.

	If you have a gameport joystick, the Linux Kernel Joystick driver
	may prevent a correct video vsync if the joystick polling is too slow.
	Generally it results in a missing frame every 5-10 seconds.

    allegro - Allegro joystick (DOS) [OBSOLETE]
	This driver works in DOS and it uses the Allegro library.

	It supports only one joystick.

	Details on how to build the Parallel Port hardware interfaces for
	SNES, PSX, N64 and other pads are in the Allegro sources.

    lgrawinput - Light Gun (Windows)
	This driver works in Windows XP and later, and it supports lightguns
	using the Windows mouse interface.

	It supports more than one lightgun at the same time
	of the following types:

	* SMOG Lightgun
	* Act Labs Lightgun (https://act-labs.com/)

	The lightgun is automatically calibrated before
	every use. You must move the lightgun over the whole
	screen every time the program starts or changes video
	mode.

  Available Mouse Drivers
	The following is the list of all the mouse drivers supported.

    event - Kernel Input-Event interface (Linux)
	This driver works in Linux and it uses the new style input-event
	interface of the Linux kernel.

	It supports more than one mouse at the same time.

	For USB devices this driver doesn't require any configuration.
	It's able to autodetect all the present hardware.

	For serial mouse you must use the `inputattach` system
	utility to attach the serial line at the event interface.
	Generally this utility is available in the joystick
	calibration package of your distribution. In this case it's
	probably simpler to use the `raw` mouse driver.

	The mice are searched on the /dev/input/eventX devices.

    raw - Serial mouse (Linux)
	This driver works in Linux and communicates directly with
	the configured serial mice. It also supports USB mice
	using the Linux mousedev module which maps mice to the
	/dev/input/mouseX devices.

	It supports more than one mouse at the same time.

	To use this driver you need to configure correctly the
	device_raw_* options to specify the mouse types and the mouse
	devices.

    sdl - SDL mouse (Linux, Windows and macOS)
	This driver works in Linux, Windows and macOS and it uses
	the SDL mouse interface.

	It supports only one mouse and only two axes.

	You can change some options of this driver using the SDL hints,
	that can be set as environment variables. They are described at:

		+https://wiki.libsdl.org/SDL3/CategoryHints

    svgalib - SVGALIB mouse (Linux) [OBSOLETE]
	This driver works in Linux and it uses the SVGALIB library.

	It supports only one mouse.

	To use this driver you need to configure correctly the
	SVGALIB mouse support in the file /etc/vga/libvga.config file.

    allegro - Allegro mouse (DOS) [OBSOLETE]
	This driver works in DOS and it uses the Allegro library.

	It supports up to 2 mice at the same time using the
	special `optimous` driver present in the `contrib/` directory.

    rawinput - Raw input interface (Windows)
	This driver works in Windows XP and later, using the raw input
	interface.

	It supports more than one mouse at the same time.

	For any mouse up to two axes, one wheel and five buttons
	are supported.

	This driver is the preferred choice for Windows.

	Please note that this driver is not intended to be used in a window
	environment. The application takes the control of the mouse and
	doesn't allow to switch to other applications. It's mainly intended
	for a fullscreen environment.

    cpn - CPN custom driver interface (Windows)
	This driver works in Windows 2000/XP using the custom CPN
	mouse driver.

	It supports more than one mouse at the same time.

	For any mouse up to two axes, and three buttons are supported.

	The CPN mouse driver is available at:

		+http://cpnmouse.sourceforge.net/

	and in the `contrib/cpn` directory. Check the `install`
	and `unknown` files for install instructions.

	Please note that this driver is not intended to be used in a window 
	environment. The application takes the control of the mouse and 
	doesn't allow to switch to other applications. It's mainly intended 
	for a fullscreen environment.

Video Drivers Configuration
	The following are the video configuration options available for
	all the programs.

  Common Configuration Options
    device_video
	Selects the video driver to use.

	:device_video auto | (DEVICE[/MODEL])+

	Options:
		auto - Automatic detection of all the available drivers
			(default).

	The order of detection:
		DOS - svgaline, vbeline, vgaline, vbe.
		Linux - svgalib, drm, fb, sdl, slang, curses.
		macOS - sdl.
		Windows - sdl.

	Options for Linux:
		svgalib - SVGA generated graphics modes with the
			SVGALIB 1.9.x library.
		drm - Atomic DRM/KMS graphics on an active Linux console display.
		fb - Linux console graphics via the legacy framebuffer interface
			(fbdev), with custom video modes on supported hardware.
		slang - Text video modes with the sLang library.
		curses - Text video modes with the ncurses library.
		sdl - SDL graphics and fake text modes.

	Options for macOS:
		sdl - SDL graphics and fake text modes.

	Options for DOS:
		svgaline - SVGA generated graphics modes.
		svgaline/nv3_leg - SVGA legacy driver for nVidia boards.
			If the new driver doesn't work try this one.
		svgaline/savage_leg - SVGA legacy driver for S3 boards.
			If the new driver doesn't work try this one.
		vbeline - VBE generated graphics modes.
		vgaline - VGA generated text and graphics modes.
		vbe - VBE graphics modes.

	Options for Windows:
		sdl - SDL graphics and fake text modes.

	Please note that to use the utilities `advv` and `advcfg` you
	must at least select a graphics and a text video driver. The
	available text video drivers are `vgaline` for DOS, `slang`,
	`curses` for Linux and `sdl` for Windows.

	You can force the detection of a specific model of video board
	adding the name of the model driver after the driver name using
	the `/` separator. For example to force the `vbe3` model
	detection of the `vbeline` driver you must specify
	`vbeline/vbe3`.

	To get the list of all the available models try using the
	`help` model name. A short help will be printed.

	Please note that forcing a specific video driver is discouraged.
	Generally you don't need it.

	For a more complete description of the drivers check the
	previous `VIDEO DRIVER` section.

	Example to enable the `vbeline` and the `vgaline` drivers
	with auto-detection for DOS:
		:device_video vbeline vgaline

	Example to force the `vbeline/vbe3` driver and the `vgaline`
	driver for DOS:
		:device_video vbeline/vbe3 vgaline

	Example to enable the `fb` and `slang` driver for Linux:
		:device_video fb slang

    device_video_output
	Select the output mode.

	:device_video_output auto | window | fullscreen | overlay

	Options:
		auto - Automatically chosen (default).
		window - Use a window display.
		fullscreen - Use a fullscreen display.
		overlay - Scale a framebuffer to the screen. The drm driver
			uses an RGB plane at the current display timings.
			Other drivers may use a YUY2 overlay.

    device_video_overlaysize
	Select the favorite horizontal size to use with the `overlay`
	output mode. The program selects the nearest available video mode.

	:device_video_overlaysize auto | SIZE

	Options:
		auto - Use the size of the current video mode (default).
			If not available tries 1280x1024.
		SIZE - The user favorite horizontal size.

	This option has effect only with the `overlay` output mode.

    device_video_cursor
	Select the mouse cursor mode.

	:device_video_cursor auto | off | on

	Options:
		auto - Automatically choose (default). The cursor
			is enabled in window modes, and disabled
			in fullscreen modes.
		off - Always off.
		on - Always on, only if the video mode support it.

    device_video_filter
	Select the filter used to stretch the image to the screen.

	:device_video_filter auto | nearest | linear

	Options:
		auto - Automatically choose (default). At present it's
			the same as `nearest`.
		nearest - Repeat the pixels. The image is sharp, but if
			the scale factor isn't integer the pixels have
			slightly different sizes.
		linear - Interpolate the pixels, for a smoother image.
			The drm driver uses the hardware default filter,
			usually smooth.

	This option has effect only with the `sdl' and `drm' video
	drivers. If the hardware used by drm doesn't support the
	selection, its existing filter is kept.

  Generate Configuration Options
	The following are the common video configuration options
	available for all `generate` video drivers, i.e. all the
	video drivers with the exception of `sdl` and `vbe`.
	The `sdl` and `vbe` video drivers simply ignore these
	options.

    device_video_clock
	Specify the monitor frequency range in term of horizontal and
	vertical clocks. This option is MANDATORY.
	Generally these values are specified in the technical page of 
	your monitor manual. 

	:device_video_clock PIXEL_CLOCK / HORZ_CLOCK / VERT_CLOCK [; ...]

	Options:
		PIXEL_CLOCK - Pixel clock range in MHz.
			The lower value is the lower clock generable
			by your video board. The higher value is the
			video bandwidth of your monitor. If you
			don't know these values you can start
			with `5 - 100` which essentially enable any
			video mode.
		HORZ_CLOCK - Horizontal clock range in kHz.
		VERT_CLOCK - Vertical clock range in Hz.

	For any range you can specify a single value like `60` or a
	range of values like `50 - 60`. For multistandard TVs and monitors
	you can use more clock specifications separating them with `;`.

	For example:
		:device_video_clock 5 - 50 / 15.62 / 50 ; 5 - 50 / 15.73 / 60

	Check the `install.txt` file for examples and other information.

    device_video_modeline
	Define a video modeline. The modeline format is compatible with
	the format used by the Linux SVGALIB library and by the
	XFree86/X.org system.

	:device_video_modeline Name CLOCK HDE HRS HRE HT VDE VRS VRE VT
	:	[-hsync] [-vsync] [+hsync] [+vsync] [doublescan] [interlace]

	Options:
		Name - Name of the video mode. You can use the quotes
			`"` for the names with spaces.
		CLOCK - Pixel clock in MHz
		HDE HRS HRE HT - Horizontal `Display End`,
			`Retrace Start`, `Retrace End`, `Total`
		VDE VRS VRE VT - Vertical `Display End`,
			`Retrace Start`, `Retrace End`, `Total`
		-hsync -vsync +hsync +vsync - Polarization mode.
		doublescan - Doublescan mode.
		interlace - Interlaced mode.

	Examples:
		:device_video_modeline tweak320x240 12.59 320 336 356 400 240 \
		:	249 254 262 doublescan -hsync -vsync

    device_video_format
	Select the format of the video modes to create.
	You can insert more than one of these option.
	
	:device_video_format HCLOCK HDE HRS HRE HT VDE VRS VRE VT

	Options:
		HCLOCK - Horizontal clock in Hz
		HDE HRS HRE HT VDE VRS VRE VT - Like the modeline option

	When a new modeline is created, AdvanceMAME uses a linear
	interpolation of the two formats with the nearest horizontal
	clock.

	The default value of this option is for an Arcade 15 kHz monitor:

		:15720 0.737 0.075 0.074 0.113 0.916 0.012 0.012 0.060

	and for an Arcade 25 kHz monitor:

		:25000 0.800 0.020 0.100 0.080 0.922 0.006 0.012 0.060

	and for a VGA 31.5 kHz monitor:

		:31500 0.800 0.020 0.120 0.060 0.914 0.019 0.004 0.063

	Which one of these defaults is used depends on the setting of the 
	`device_video_clock` option.

    device_video_singlescan/doublescan/interlace
	Limit the use of certain features.

	:device_video_singlescan yes | no
	:device_video_doublescan yes | no
	:device_video_interlace yes | no

	Options:
		yes - Permits the use of the feature if the
			low-end driver allows it (default).
		no - Disable completely the feature.

    device_color_palette8/bgr8/bgr15/bgr16/bgr24/bgr32/yuy2
	Limit the use of some bit depths. If you know that
	the program doesn't work well with a specific bit depth you
	can disable it.

	:device_color_palette8 yes | no
	:device_color_bgr8 yes | no
	:device_color_bgr15 yes | no
	:device_color_bgr16 yes | no
	:device_color_bgr24 yes | no
	:device_color_bgr32 yes | no
	:device_color_yuy2 yes | no

	Modes:
		palette8 - Palettized 8 bits mode.
		bgr8 - RGB 8 bits mode.
		bgr15 - RGB 15 bits mode.
		bgr16 - RGB 16 bits mode.
		bgr24 - RGB 24 bits mode.
		bgr32 - RGB 32 bits mode.
		yuy2 - YUV mode in the YUY2 format.

	Options:
		yes - Permits the use of the bit depth if the
			low-end driver allows it (default).
		no - Disable completely the bit depth.

    device_video_fastchange
	Enable or disable the fast video mode change. If enabled the
	current video mode is not reset before setting another video
	mode. The reset isn't generally required, but some
	limited DOS video BIOS need it. So, the fast change is disabled 
	for default.

	:device_video_fastchange yes | no

	Options:
		yes - Enable the fast video mode change.
		no - Disable the fast video mode change (default).

  fb and drm Configuration Options
    device_hdmi/dpi_pclock_low
	Set the minimum pclock frequency used to drive the display. If a lower
	value is selected, transparently increases the video mode horizontal size
	until it reaches the allowed pixel clock.

	With drm the limits apply to programmable HDMI and DPI modes,
	including the VGA adapters on the DPI interface, like VGA666.
	The horizontal size is multiplied by an integer factor, and the
	hardware plane repeats the pixels, so the program still sees the
	original mode. Don't use device_video_filter linear, or the repeated
	pixels are interpolated.

	With zero the original clock is used. The Raspberry Pi generates
	the DPI clock dividing a faster one. If the division isn't exact,
	the pixels have slightly different widths, and on a CRT the
	vertical edges and the fine details may look irregular. In this
	case a minimum like 31250000 reduces the problem. The division
	may still be inexact, but each original pixel is made of several
	repeated ones, and the differences in width become proportionally
	smaller.

	With fb the HDMI limit applies only to the legacy Raspberry Pi
	firmware. The DPI limit is fixed to 31.25 MHz, as required by the
	legacy firmware, and the option is ignored.

	:device_hdmi_pclock_low PCLOCK
	:device_dpi_pclock_low PCLOCK

	Options:
		PCLOCK - Pixel clock in Hz (default 0).

  fb Configuration Options
    device_fb_fastset
	Don't set the video mode if it's expected to be identical to the
	current one. This can be used to avoid a screen refresh
	when not required.

	:device_fb_fastset yes | no

	Options:
		yes - Don't set identical video mode.
		no - Always set the video mode (default).

  vbeline Configuration Options
	The following are the common video configuration options
	available only for the `vbeline` DOS video driver.

    device_vbeline_mode
	Select which `vbe` mode to use when generating `vbeline` modes.

	The use of this option is discouraged, it's present only for testing.

	:device_vbeline_mode smaller | bigger | ...

	Options:
		smaller - Use the biggest `vbe` mode contained in
			the `vbeline` mode (default).
		bigger - Use the smallest `vbe` mode which contains
			the `vbeline` mode.
		smaller_upto640 - Like `smaller` but not
			bigger than 640x480.
		bigger_upto640 - Like `bigger` but not
			bigger than 640x480.
		320 - Use always the 320x240 mode.
		400 - Use always the 400x300 mode.
		512 - Use always the 512x384 mode.
		640 - Use always the 640x480 mode.
		800 - Use always the 800x600 mode.

  svgaline Configuration Options
	The following are the common video configuration options
	available only for the `svgaline` DOS video driver.

    device_svgaline_skipboard
	Selects how many board skip in the video card detection. If you have
	more than a video card on your system and the wrong one is
	used you can force to skip an arbitrary number of video boards.

	:device_svgaline_skipboard 0 | 1 | 2 | 3

	Options:
		0 - Don't skip any board (default).
		1 - Skip 1 boards.
		2 - Skip 2 boards.
		3 - Skip 3 boards.

	Examples:
		:device_svgaline_skipboard 1

    device_svgaline_divideclock
	Divide the pixelclock using the VGA sequencer. It should help to support 
	lower pixel clocks on some boards.

	The use of this option is discouraged, it's present only for testing.

	:device_svgaline_divideclock yes | no

	Options:
		yes - Divide the clock by 2.
		no - Don't divide the clock (default).
 
Sound Drivers Configuration
    device_sound
	Specify the sound-card.

	:device_sound auto | none | DEVICE

	Options:
		none - No sound.
		auto - Automatic detection (default).

	Options for Linux:
		pipewire - PipeWire sound interface.
		alsa - ALSA sound interface.
		oss - OSS sound interface.
		sdl - SDL sound interface.

	Options for macOS:
		sdl - SDL sound interface.

	Options for DOS:
		seal - SEAL automatic detection.
		seal/sb - Sound Blaster.
		seal/pas - Pro Audio Spectrum.
		seal/gusmax - Gravis Ultrasound Max.
		seal/gus - Gravis Ultrasound.
		seal/wss - Windows Sound System.
		seal/ess - Ensoniq Soundscape.
		allegro - Allegro automatic detection.
		allegro/sb10 - Sound Blaster 1.0.
		allegro/sb15 - Sound Blaster 1.5.
		allegro/sb20 - Sound Blaster 2.0.
		allegro/sbpro - Sound Blaster Pro.
		allegro/sb16 - Sound Blaster 16.
		allegro/audio - Ensoniq AudioDrive.
		allegro/wss - Windows Sound System.
		allegro/ess - Ensoniq Soundscape.
		vsync/sb -  Sound Blaster.
		vsync/sbwin - Sound Blaster (Windows).
		vsync/ac97 - AC97.
		vsync/ac97win - AC97 (Windows).
		vsync/gusmax - Gravis Ultrasound Max.
		vsync/gus - Gravis Ultrasound.
		vsync/audio - Ensoniq AudioDrive.
		vsync/wss - Windows Sound System.
		vsync/ess - Ensoniq Soundscape.

	Options for Windows:
		sdl - SDL sound interface.

  alsa Configuration Options
    device_alsa_device
	Select the alsa output device.

	:device_alsa_device DEVICE

	Options:
		DEVICE - Output device (default `default`).

	Other possible choices generally are `hw:0,0` for using the
	frequency and format chosen directly by the hardware, or `dmix`
	for allow concurrent access to other applications at the
	audio card.

	Example:
		:device_alsa_device dmix

    device_alsa_mixer
	Select the alsa mixer device.

	:device_alsa_mixer DEVICE

	Options:
		DEVICE - Mixer device. The special `channel` value is
			used to adjust the volume changing the samples
			instead of using the card mixer. Other values
			like `default` are used to select the ALSA mixer.
			(default `channel`).

  sdl Configuration Options
    device_sdl_samples
	Select the size of the audio fragment of the SDL library.

	The use of this option is discouraged, it's present only for testing.

	:device_sdl_samples auto | 128 | 256 | 512 | 1024 | 1536 | 2048
	:	| 2560 | 3072 | 3584 | 4096 | 6144 | 8192 | 12288 | 16384

	Options:
		auto - Use 2048 in Windows, 512 otherwise (default).
		SAMPLES - Number of samples of an audio fragment.

	Lower values can be used to reduce the sound latency.
	Increase the value if your hear a choppy audio.

	The fragment is anyway reduced to at most half of the
	`sound_latency` value.

Input Drivers Configuration
    device_keyboard
	Selects the keyboard drivers.

	:device_keyboard auto | none

	Options:
		none - No keyboard.
		auto - Automatic detection (default).

	Options for Linux:
		event - Linux input-event interface.
		svgalib - SVGALIB keyboard interface.
		raw - Linux kernel keyboard interface.
		sdl - SDL keyboard interface. This driver is available
			only if the SDL video output is used.

	If you are using the SDL video driver you must also use the SDL
	keyboard driver.

	Options for macOS:
		sdl - SDL keyboard interface.

	Options for DOS:
		allegro - Allegro keyboard interface.

	Options for Windows:
		sdl - SDL keyboard interface.

    device_joystick
	Selects the joystick driver.

	:device_joystick auto | none | DEVICE

	Options:
		none - No joystick (default).
		auto - Automatic detection.

	Options for Linux:
		event - Linux input-event interface.
		svgalib - SVGALIB joystick interface.
		raw - Linux kernel joystick interface.
		sdl - SDL joystick interface.

	Options for macOS:
		sdl - SDL joystick interface.

	Options for DOS:
		allegro - Allegro automatic detection.
		allegro/standard - Standard joystick.
		allegro/dual - Dual joysticks.
		allegro/4button - 4-button joystick.
		allegro/6button - 6-button joystick.
		allegro/8button - 8-button joystick.
		allegro/fspro - CH Flightstick Pro.
		allegro/wingex - Logitech Wingman Extreme.
		allegro/sidewinder - Sidewinder.
		allegro/sidewinderag - Sidewinder Aggressive.
		allegro/gamepadpro - GamePad Pro.
		allegro/grip - GrIP.
		allegro/grip4 - GrIP 4-way.
		allegro/sneslpt1 - SNESpad LPT1.
		allegro/sneslpt2 - SNESpad LPT2.
		allegro/sneslpt3 - SNESpad LPT3.
		allegro/psxlpt1 - PSXpad LPT1.
		allegro/psxlpt2 - PSXpad LPT2.
		allegro/psxlpt3 - PSXpad LPT3.
		allegro/n64lpt1 - N64pad LPT1.
		allegro/n64lpt2 - N64pad LPT2.
		allegro/n64lpt3 - N64pad LPT3.
		allegro/db9lpt1 - DB9 LPT1.
		allegro/db9lpt2 - DB9 LPT2.
		allegro/db9lpt3 - DB9 LPT3.
		allegro/tgxlpt1 - TGX LPT1.
		allegro/tgxlpt2 - TGX LPT2.
		allegro/tgxlpt3 - TGX LPT3.
		allegro/segaisa - IF-SEGA/ISA.
		allegro/segapci - IF-SEGA2/PCI.
		allegro/segapcifast - IF-SEGA2/PCI.
		allegro/wingwarrior - Wingman Warrior.

	Options for Windows:
		lgrawinput - Lightguns with the raw input interface.
		sdl - SDL joystick interface.

	For the `allegro/psxlpt*`, `allegro/db9lpt*`, `allegro/tgxlpt*`
	drivers you can see the source file `advance/dos/jalleg.c`
	for instructions on how to build the lpt interface. See also
	the Allegro library source distribution.

    device_joystick_mapping
	Selects the gamepad mapping database used by the Linux `event`
	and by the `sdl` joystick drivers to recognize the gamepads.
	The database is in the SDL `gamecontrollerdb.txt` format, the
	same of the SDL_GameControllerDB project, and the mappings are
	selected with the GUID of the device as SDL does.

	A gamepad present in the database is reported with the same
	controls by both drivers: the `stick` control with the `x`, `y`,
	`rx`, `ry` axes of the sticks and the `z`, `rz` axes of the analog
	triggers, the `hat` control with the `x`, `y` axes of the dpad,
	and the buttons `a`, `b`, `x`, `y`, `tl`, `tr`, `select`, `start`,
	`mode`, `thumbl`, `thumbr`, `tl2` and `tr2`. The `a`, `b`, `x`, `y`
	buttons are positional, `a` is the bottom one and `b` the right one.
	The buttons not used by the mapping are reported as `button1`,
	`button2`, ... numbered as SDL does.

	The file is searched first in the home directory and then in the data
	directory, where the database distributed is installed. A
	file in the home directory with the same name replaces the
	distributed one, and can be used to fix or add a gamepad. The
	GUID and the mapping used for each device are printed in the log.

	The database is used together with the internal database of each
	driver, the SDL one for the `sdl` driver, and the one derived from
	the libretro joypad autoconfig for the `event` driver. The mappings
	of the database have the precedence, and the internal database is
	used only for the devices not present in it.

	:device_joystick_mapping none | FILE

	Options:
		none - Don't use a mapping database.
		FILE - Mapping database to load (default gamecontrollerdb.txt).

    device_mouse
	Selects the mouse driver.

	:device_mouse auto | none

	Options:
		none - No mouse (default).
		auto - Automatic detection.

	Options for Linux:
		event - Linux input-event interface.
		svgalib - SVGALIB mouse interface.
		raw - Direct serial communication.
		sdl - SDL mouse interface.

	Options for macOS:
		sdl - SDL mouse interface.

	Options for DOS:
		allegro - Allegro mouse interface.

	Options for Windows:
		rawinput - Raw input interface.
		cpn - CPN custom mouse driver.
		sdl - SDL mouse interface.

  raw Configuration Options
    device_raw_mousetype[0,1,2,3]
	Select the type of the mouse.

	:device_raw_mousetype[0,1,2,3] auto | DEVICE

	Devices:
		auto - Auto detection. It works only sometimes, generally
			it's better to manually select the type.
		pnp - Plug And Play serial (3 buttons).
		ms - Microsoft Mouse serial (3 buttons).
		ms3 - Microsoft Intellimouse serial (3 buttons).
		ps2 - PS/2 (3 buttons).
		imps2 - Microsoft Intellimouse PS/2 (3 buttons).
		exps2 - Microsoft Intellimouse Explorer PS/2 (5 buttons).
		msc - Mouse System.
		mscgpm - Mouse System compatible with GPM.
		mman - Logitech MouseMan.
		mm - Logitech MM series
		logi - Logitech old protocol.
		bm - Bus Mouse.
		spaceball - Spacetec SpaceBall (6 buttons).
		wacomgraphire - Wacom Graphire tablet/mouse.
		drmousee4ds - Digital Research double-wheeled mouse.

	The Linux mice under /dev/input/* are always of type ps2,
	imps2 or exps2.

	Examples:
		:device_raw_mousetype[0] ps2
		:device_raw_mousetype[1] ms

    device_raw_mousedev[0,1,2,3]
	Select the mouse device to use.

	:device_raw_mousedev[0,1,2,3] auto | DEVICE

	Options:
		auto - Automatically map to /dev/mouse or /dev/input/mouseX.
		DEVICE - Complete path of the mouse device.

	Examples:
		:device_raw_mousedev[0] /dev/input/mouse0
		:device_raw_mousedev[1] /dev/ttyS2

  lgrawinput Configuration Options
    device_lgrawinput_calibration
	Select the type of calibration of the lightgun.

	:device_lgrawinput_calibration auto | none

	Options:
		auto - Automatically calibrates the lightgun before
			every use. You must move the lightgun over the
			whole screen every time the program starts or
			changes video mode (default).
		none - Never calibrates the lightguns, but it assumes
			that the returned values are already scaled in
			the range 0 - 65536.

Copyright
	This file is Copyright (C) 2003, 2004, 2005 Andrea Mazzoleni.
