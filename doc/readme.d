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

	* Compatibility with the modern MAME ROM set.
	* Optimized emulation for low-end hardware, including Raspberry Pi.
	* Dynamic CPU recompilation and multithreaded 3D rendering.
	* GPU rendering of the Sega NAOMI, Model 3, Hikaru, Namco System 246
	  and 3dfx Voodoo games, requiring at least OpenGL 3.3 or
	  OpenGL ES 3.0, with a software fallback.
	* Advanced CRT support with native arcade video modes.
	* Additional arcade games, homebrew, hacks, and translations.
	* Compatibility with older ROM sets.

	AdvanceMESS extends the same approach to home computers and consoles.

	AdvanceMENU is a frontend for AdvanceMAME, AdvanceMESS, MAME,
	and other emulators.

	The Advance projects build upon the work of MAME and other
	emulation projects.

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
