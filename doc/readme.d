Name
	advance - AdvanceMAME, AdvanceMESS and AdvanceMENU

	AdvanceMAME is an arcade emulator based on MAME, independently
	developed with a focus on performance, playability, accessibility,
	and advanced video support.

	While MAME focuses on hardware documentation and preservation,
	AdvanceMAME follows a complementary goal: preserving the arcade
	playing experience across a wide range of hardware, from low-end
	systems to modern PCs and original arcade monitors.

	AdvanceMAME deliberately retains its C-based architecture, rejecting
	the unnecessary complexity, hidden behavior, and excessive abstractions
	of modern C++.

	Its main features include:

	* Compatibility with the modern MAME ROM set, and with the older ones.
	* Working Sega Model 2, Model 3, NAOMI, NAOMI 2, Hikaru and System SP,
		Sammy Atomiswave, and Namco System 246 and 256 games, most of which
		MAME doesn't run.
	* Additional homebrew, hacks, and translations.
	* Optimized emulation for low-end hardware, including Raspberry Pi.
	* Dynamic CPU recompilation and multithreaded 3D rendering.
	* GPU rendering of 3D games, up to the native resolution of the
		screen, for PowerVR2, 3dfx Voodoo, Sega Model 2, Model 3 and
		Hikaru, Namco System 22, 246 and 256, and Gaelco 3D graphics.
		It requires at least OpenGL 3.3 or OpenGL ES 3.0, or only
		OpenGL ES 2.0 for Sega Model 3, with a software fallback.
	* High quality scaling effects, like xBR, xBRZ and ScaleX.
	* Advanced CRT support with native arcade video modes.
	* Support for Linux, Windows, macOS and DOS.

	To keep the focus on arcade video games, many MAME machines are
	intentionally not included, like slot machines, gambling, medal,
	redemption, electromechanical and music games. Many quiz, mahjong and
	other tabletop games are supported, but not all of them.

	AdvanceMESS extends the same approach to home computers and consoles.

	AdvanceMENU is a frontend for AdvanceMAME, AdvanceMESS, MAME,
	and other emulators.

	The Advance projects build upon the work of MAME and other
	emulation projects.

	AdvanceMAME and AdvanceMESS are distributed under the GNU General
	Public License, version 2 or later.

	Official website:

		+https://www.advancemame.it/

	This package contains:
		advmame - The AdvanceMAME emulator.
		advmess - The AdvanceMESS emulator.
		advmenu - The AdvanceMENU frontend.
		advcfg - The automatic video configurator.
		advv - The manual video configurator and tester.
		advm - The mouse tester.
		advk - The keyboard tester.
		advs - The sound tester.
		advj - The joystick tester.
