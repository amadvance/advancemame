dnl Process this file with autoconf to produce a configure script.
AC_PREREQ([2.69])
dnl Get version number from git
m4_define([git_revision], m4_esyscmd_s([./autover.sh]))
AC_INIT([advancemame],[git_revision],[],[advance],[http://www.advancemame.it])
AC_CONFIG_SRCDIR([advance/advance.mak])
AC_CONFIG_HEADERS([advance/lib/config.h:advance/lib/config.hin])
AC_CANONICAL_HOST

dnl Checks for system.
case "$host" in
	*-*-linux*)
		ac_system=unix
		ac_host=linux
		ac_host_cflags=
		ac_host_ldflags=
		AC_SUBST([ASMFLAGS],["-f elf"])
		AC_SUBST([CFLAGS_FOR_BUILD],["-O0 -DUSE_COMPILER_GNUC -DUSE_OBJ_ELF -DUSE_OS_UNIX"])
		AC_SUBST([EXE],[])
	;;
	*-*-darwin*)
		ac_system=unix
		ac_host=darwin
		ac_host_cflags=-no-cpp-precomp
		ac_host_ldflags=
		AC_SUBST([ASMFLAGS],[""])
		AC_SUBST([CFLAGS_FOR_BUILD],["-O0"])
		AC_SUBST([EXE],[])
	;;
	*-*-mingw32*)
		ac_system=windows
		ac_host=windows
		ac_host_cflags=
		ac_host_ldflags=
		AC_SUBST([ASMFLAGS],["-f coff"])
		AC_SUBST([CFLAGS_FOR_BUILD],["-O0 -DUSE_COMPILER_GNUC -DUSE_OBJ_COFF -DUSE_OS_WINDOWS"])
		AC_SUBST([EXE],[.exe])
	;;
	*-*-msdos*)
		ac_system=dos
		ac_host=dos
		ac_host_cflags=
		ac_host_ldflags=
		AC_SUBST([ASMFLAGS],["-f coff"])
		AC_SUBST([CFLAGS_FOR_BUILD],["-O0 -DUSE_COMPILER_GNUC -DUSE_OBJ_COFF -DUSE_OS_DOS"])
		AC_SUBST([EXE],[.exe])
	;;
	*)
		ac_system=unix
		ac_host=generic
		ac_host_cflags=
		ac_host_ldflags=
		AC_SUBST([ASMFLAGS],[""])
		AC_SUBST([CFLAGS_FOR_BUILD],["-O0"])
		AC_SUBST([EXE],[])
	;;
esac
AC_SUBST([CONF_SYSTEM],[$ac_system])
AC_SUBST([CONF_HOST],[$ac_host])

case "$build" in
	*-*-linux*)
		ac_build=linux
		AC_SUBST([EXE_FOR_BUILD],[])
	;;
	*-*-darwin*)
		ac_build=darwin
		AC_SUBST([EXE_FOR_BUILD],[])
	;;
	*-*-cygwin* | *-*-mingw32*)
		ac_build=windows
		AC_SUBST([EXE_FOR_BUILD],[.exe])
	;;
	*-*-msdos*)
		ac_build=dos
		AC_SUBST([EXE_FOR_BUILD],[.exe])
	;;
	*)
		ac_build=unix
		AC_SUBST([EXE_FOR_BUILD],[])
	;;
esac
AC_SUBST([CONF_BUILD],[$ac_build])

if test -z "${CFLAGS+set}" ; then
	ac_auto_cflags=yes
else
	ac_auto_cflags=no
fi
if test -z "${LDFLAGS+set}" ; then
	ac_auto_ldflags=yes
else
	ac_auto_ldflags=no
fi

dnl Checks for programs.
AC_PROG_CC
AC_PROG_CXX
AC_PROG_INSTALL
AC_PROG_LN_S
AC_PROG_GREP
PKG_PROG_PKG_CONFIG
AC_CHECK_TOOLS(AR, ar)
AC_CHECK_TOOLS(RC, windres)
AC_CHECK_PROGS(RM, rm)
AC_CHECK_PROGS(CP, cp)
AC_CHECK_PROGS(MKDIR, mkdir)
AC_CHECK_PROGS(ECHO, echo)
AC_CHECK_PROGS(TAR, tar)
AC_CHECK_PROGS(GZIP, gzip)
AC_CHECK_PROGS(ZIP, zip)

if test "x$cross_compiling" = "xyes"; then
	dnl if cross compiling autodetect the system compilers
	AC_CHECK_PROGS(CC_FOR_BUILD, gcc cc)
	AC_CHECK_PROGS(CXX_FOR_BUILD, g++ gxx c++ gpp aCC CC cxx cc++ cl FCC KCC RCC xlC_r xlC)
else
	#if not cross compiling use the already detected compilers
	CC_FOR_BUILD=$CC
	CXX_FOR_BUILD=$CXX
	AC_SUBST(CC_FOR_BUILD)
	AC_SUBST(CXX_FOR_BUILD)
fi

dnl Checks for the redirection of the allocations to abort on out of memory.
dnl It requires gcc and a linker with --wrap, and it is implemented only in the Linux and Windows interfaces.
AC_MSG_CHECKING([for gcc with linker --wrap])
ac_wrap_malloc=no
if test $ac_system != dos; then
	ac_save_LDFLAGS=$LDFLAGS
	LDFLAGS="$LDFLAGS -Wl,--wrap=malloc"
	AC_LINK_IFELSE([AC_LANG_SOURCE([[
		#include <stdlib.h>
		#if !defined(__GNUC__) || defined(__clang__)
		#error gcc required
		#endif
		void* __real_malloc(size_t size);
		void* __wrap_malloc(size_t size) { return __real_malloc(size); }
		int main(void) { return malloc(1) == 0; }
	]])],[ac_wrap_malloc=yes])
	LDFLAGS=$ac_save_LDFLAGS
fi
AC_MSG_RESULT([$ac_wrap_malloc])
AC_SUBST([CONF_WRAP_MALLOC],[$ac_wrap_malloc])

dnl Checks for optimizations
AC_ARG_ENABLE(
	[perf],
	AS_HELP_STRING([--enable-perf],[enable the compilation with the release optimizations and debug info, for the perf profiler. Only for developers. (default no)]),
	[ac_enable_perf=$enableval],
	[ac_enable_perf=no]
)
AC_SUBST([CONF_PERF],[$ac_enable_perf])

AC_ARG_ENABLE(
	[debug],
	AS_HELP_STRING([--enable-debug],[enable the test compilation without optimization and with debug info. Only for developers. (default no)]),
	[ac_enable_debug=$enableval],
	[ac_enable_debug=no]
)
AC_SUBST([CONF_DEBUG],[$ac_enable_debug])

AC_ARG_ENABLE(
	[bare],
	AS_HELP_STRING([--enable-bare],[enable compilation without drivers. (default no)]),
	[ac_enable_bare=$enableval],
	[ac_enable_bare=no]
)

AC_ARG_ENABLE(
	[32],
	AS_HELP_STRING([--enable-32],[force compilation for x86 32 bit. (default no)]),
	[ac_enable_32=$enableval],
	[ac_enable_32=no]
)

if test $ac_auto_cflags = yes; then
	if test $ac_enable_debug = yes ; then
		CFLAGS="-O0 -g -Wall -Wno-sign-compare -Wno-unused -Wno-format-truncation"
	else
		CFLAGS=""
		dnl O3 generally gives better performance than O2 in both Intel and ARM
		AC_CHECK_CC_OPT([-O3], [CFLAGS="$CFLAGS -O3"], [])

		if test $ac_enable_32 = yes ; then
			dnl Force build for 32 bit x86
			AC_CHECK_CC_OPT([-m32 -march=i686], [CFLAGS="$CFLAGS -m32 -march=i686"], [])
			AC_CHECK_CC_OPT([-fomit-frame-pointer], [CFLAGS="$CFLAGS -fomit-frame-pointer"], [])
		dnl The Raspberry Pi models are detected from the CPU part of /proc/cpuinfo, the same
		dnl for every board revision and memory size, and with both 32 and 64 bit kernels.
		dnl Check the most recent core first, as big.LITTLE boards list more than one.
		dnl A 32 bit armhf compiler rejects an ARMv8 architecture without an FPU, and a single
		dnl option check would silently drop it, building for the ARMv6 default without NEON.
		dnl So test the ARMv8 options with the NEON FPU first, then alone for a 64 bit compiler,
		dnl which has no -mfpu option.
		elif $GREP "^CPU part.*0xd0b" /proc/cpuinfo >/dev/null 2>&1; then
			dnl Raspberry Pi 5, 500 and CM5 (Cortex-A76, ARMv8.2-A)
			AC_CHECK_CC_OPT([-mcpu=cortex-a76 -mfpu=neon-fp-armv8], [CFLAGS="$CFLAGS -mcpu=cortex-a76 -mfpu=neon-fp-armv8"], [
				AC_CHECK_CC_OPT([-mcpu=cortex-a76], [CFLAGS="$CFLAGS -mcpu=cortex-a76"], [])
			])
			AC_CHECK_CC_OPT([-fomit-frame-pointer], [CFLAGS="$CFLAGS -fomit-frame-pointer"], [])
		elif $GREP "^CPU part.*0xd08" /proc/cpuinfo >/dev/null 2>&1; then
			dnl Raspberry Pi 4, 400 and CM4 (Cortex-A72)
			AC_CHECK_CC_OPT([-march=armv8-a+crc -mfpu=neon-fp-armv8], [CFLAGS="$CFLAGS -march=armv8-a+crc -mfpu=neon-fp-armv8"], [
				AC_CHECK_CC_OPT([-march=armv8-a+crc], [CFLAGS="$CFLAGS -march=armv8-a+crc"], [])
			])
			AC_CHECK_CC_OPT([-mtune=cortex-a72], [CFLAGS="$CFLAGS -mtune=cortex-a72"], [])
			AC_CHECK_CC_OPT([-fomit-frame-pointer], [CFLAGS="$CFLAGS -fomit-frame-pointer"], [])
		elif $GREP "^CPU part.*0xd03" /proc/cpuinfo >/dev/null 2>&1; then
			dnl Raspberry Pi 3 (Cortex-A53, without the crypto extension)
			dnl GCC 4 has problems with -march=native in Raspbian,
			dnl resulting in a "double free or corruption" error
			dnl See: https://www.raspberrypi.org/forums/viewtopic.php?f=28&t=139091
			AC_CHECK_CC_OPT([-march=armv8-a+crc -mfpu=neon-fp-armv8], [CFLAGS="$CFLAGS -march=armv8-a+crc -mfpu=neon-fp-armv8"], [
				AC_CHECK_CC_OPT([-march=armv8-a+crc], [CFLAGS="$CFLAGS -march=armv8-a+crc"], [])
			])
			AC_CHECK_CC_OPT([-mtune=cortex-a53], [CFLAGS="$CFLAGS -mtune=cortex-a53"], [])
		else
			dnl Generic
			AC_CHECK_CC_OPT([-march=native], [CFLAGS="$CFLAGS -march=native"], [])
			AC_CHECK_CC_OPT([-fomit-frame-pointer], [CFLAGS="$CFLAGS -fomit-frame-pointer"], [])
			AC_CHECK_CC_OPT([-fomit-frame-pointer], [CFLAGS="$CFLAGS -g"], [])
		fi

		dnl Code was written when compilers where not aggressively optimizing undefined behaviour about aliasing
		dnl WARNING! At present disabled to maximize performance
		dnl Some CPU cores need it and have it enabled per file in mame/cpu/cpu.mak (dsp56k, mips3, sh3, tms32031)
		dnl AC_CHECK_CC_OPT([-fno-strict-aliasing], [CFLAGS="$CFLAGS -fno-strict-aliasing"], [])
		dnl Code was written when compilers where not aggressively optimizing undefined behaviour about overflow in signed integers
		dnl WARNING! At present disabled to maximize performance
		dnl AC_CHECK_CC_OPT([-fno-strict-overflow], [CFLAGS="$CFLAGS -fno-strict-overflow"], [])
		dnl Code was written on Intel where char is signed
		AC_CHECK_CC_OPT([-fsigned-char], [CFLAGS="$CFLAGS -fsigned-char"], [])
		dnl We are not interested in stack protection
		AC_CHECK_CC_OPT([-fno-stack-protector], [CFLAGS="$CFLAGS -fno-stack-protector"], [])
		dnl Generic better performance
		AC_CHECK_CC_OPT([-funsafe-math-optimizations], [CFLAGS="$CFLAGS -funsafe-math-optimizations"], [])

		dnl Some useful warnings
		AC_CHECK_CC_OPT([-Wall], [CFLAGS="$CFLAGS -Wall"], [])

		dnl Disable some annoying warnings
		AC_CHECK_CC_OPT([-Wno-sign-compare], [CFLAGS="$CFLAGS -Wno-sign-compare"], [])
		AC_CHECK_CC_OPT([-Wno-unused], [CFLAGS="$CFLAGS -Wno-unused"], [])
		AC_CHECK_CC_OPT([-Wno-format-truncation], [CFLAGS="$CFLAGS -Wno-format-truncation"], [])
		AC_CHECK_CC_OPT([-Wno-misleading-indentation], [CFLAGS="$CFLAGS -Wno-misleading-indentation"], [])
	fi
	if test ! -z $ac_host_cflags; then
		CFLAGS="$ac_host_cflags $CFLAGS"
	fi
fi
dnl The profile must measure the release code, also with explicit CFLAGS: -g adds
dnl only the debug info, also needed by perf to unwind the call graph with DWARF
if test $ac_enable_perf = yes ; then
	CFLAGS="$CFLAGS -g"
fi
if test $ac_auto_ldflags = yes ; then
	if test $ac_enable_debug = yes ; then
		if test $ac_system = unix ; then
			LDFLAGS="-rdynamic"
		else
			LDFLAGS="-g"
		fi
	else
		LDFLAGS=""
	fi
	if test ! -z $ac_host_ldflags; then
		LDFLAGS="$ac_host_ldflags $LDFLAGS"
	fi
	if test $ac_enable_32 = yes ; then
		dnl Force build for 32 bit x86
		LDFLAGS="-m32 $LDFLAGS"
	fi
fi

dnl Enable OpenMP support
AC_OPENMP
CFLAGS="$CFLAGS $OPENMP_CFLAGS"
LDFLAGS="$LDFLAGS $OPENMP_CFLAGS"

AC_SUBST([CONF_CFLAGS_OPT],[$CFLAGS])
AC_SUBST([CONF_LDFLAGS],[$LDFLAGS])

dnl Checks for architecture
AC_C_BIGENDIAN(
	[ac_is_bigendian=yes],
	[ac_is_bigendian=no]
)
if test $ac_is_bigendian = yes; then
	CFLAGS_ARCH="$CFLAGS_ARCH -DUSE_MSB"
else
	CFLAGS_ARCH="$CFLAGS_ARCH -DUSE_LSB"
fi

AC_CHECK_SIZEOF(char)
AC_CHECK_SIZEOF(short)
AC_CHECK_SIZEOF(int)
AC_CHECK_SIZEOF(long)
AC_CHECK_SIZEOF(long long)
AC_CHECK_SIZEOF(void*)

dnl Large file supports
AC_SYS_LARGEFILE

AC_SUBST([CONF_CFLAGS_ARCH],[$CFLAGS_ARCH])

AC_ARG_ENABLE(
	[debugger],
	AS_HELP_STRING([--enable-debugger],[enable the emulator debugger (default no)]),
	[ac_enable_debugger=$enableval],
	[ac_enable_debugger=no]
)
AC_SUBST([CONF_DEBUGGER],[$ac_enable_debugger])

dnl Checks for header files.
dnl Checks for typedefs, structures, and compiler characteristics.
dnl Checks for library functions.

if test $ac_system = unix ; then
	AC_HEADER_SYS_WAIT
	AC_HEADER_DIRENT
	AC_HEADER_TIOCGWINSZ
	AC_CHECK_HEADERS([unistd.h sched.h netdb.h termios.h execinfo.h time.h sys/time.h string.h stdlib.h])
	AC_CHECK_HEADERS([sys/utsname.h sys/types.h sys/stat.h sys/socket.h sys/select.h sys/ioctl.h sys/time.h sys/mman.h sys/io.h sys/kd.h sys/vt.h])
	AC_CHECK_HEADERS([netinet/in.h ucontext.h])
	AC_C_CONST
	AC_C_RESTRICT
	AC_C_INLINE
	AC_FUNC_ALLOCA
	AC_FUNC_MMAP
	AC_FUNC_SELECT_ARGTYPES
	AC_FUNC_VPRINTF
	AC_CHECK_FUNCS([strcasecmp strerror utimes])
	AC_CHECK_FUNCS([uname sysconf backtrace backtrace_symbols])
	AC_CHECK_FUNCS([flockfile funlockfile fread_unlocked fwrite_unlocked fgetc_unlocked feof_unlocked fseeko ftello])
	AC_CHECK_FUNCS([fsync renameat openat fdopen])
	AC_CHECK_FUNCS([iopl mprotect sched_getscheduler sched_setscheduler sched_get_priority_max sched_yield])
	AC_MSG_CHECKING([for port in/out])
	AC_LINK_IFELSE([AC_LANG_PROGRAM([[
			#include <sys/io.h>
		]], [[
			outb(0x80, inb(0x80));
		]])],[ac_func_inout=yes],[ac_func_inout=no])
	AC_MSG_RESULT([$ac_func_inout])
	if test $ac_func_inout = yes; then
		AC_DEFINE([HAVE_INOUT],[1],[Define to 1 if you have the inb and outb functions.])
	fi
fi

dnl Checks for libraries.

ac_lib_direct_flag=no
ac_lib_video_flag=no
ac_lib_text_flag=no
ac_lib_sound_flag=no
ac_lib_keyboard_flag=no

if test $ac_system = dos; then
	ac_lib_video="$ac_lib_video svgaline vbeline vgaline vbe"
	ac_lib_sound="$ac_lib_sound seal vsync allegro"
	ac_lib_keyboard="$ac_lib_keyboard allegro"
	ac_lib_joystick="$ac_lib_joystick allegro"
	ac_lib_mouse="$ac_lib_mouse allegro"
	ac_lib_direct_flag=yes
	ac_lib_video_flag=yes
	ac_lib_sound_flag=yes
	ac_lib_keyboard_flag=yes
	ac_lib_text_flag=yes
fi

if test $ac_system = windows; then
	ac_lib_text_flag=yes
fi

dnl Checks for math. In some platforms it's not needed to use -lm, like Haiku.
AC_CHECK_LIB(
	[m],
	[cos],
	[ac_lib_system="$ac_lib_system -lm"],
	[]
)

dnl Checks for network lib. In some platforms it's needed to use -lnetwork, like Haiku.
AC_CHECK_LIB(
	[socket],
	[socket],
	[ac_lib_system="$ac_lib_system -lsocket"],
	[]
)
AC_CHECK_LIB(
	[network],
	[socket],
	[ac_lib_system="$ac_lib_system -lnetwork"],
	[]
)

AC_SUBST([CONF_LIBS],[$ac_lib_system])

dnl Checks for zlib
AC_ARG_ENABLE(
	[zlib],
	AS_HELP_STRING([--enable-zlib],[enable the use of the zlib library. (default auto)]),
	[ac_lib_zlib=$enableval],
	[ac_lib_zlib=auto]
)
if test $ac_lib_zlib = auto; then
	AC_CHECK_LIB(
		[z],
		[adler32],
		[ac_lib_zlib=yes],
		[ac_lib_zlib=no]
	)
fi
if test $ac_lib_zlib = yes; then
	ac_lib_other="$ac_lib_other zlib"
else
	ac_lib_other="$ac_lib_other zlib(internal)"
fi
AC_SUBST([CONF_LIB_ZLIB],[$ac_lib_zlib])

dnl Checks for expat
AC_ARG_ENABLE(
	[expat],
	AS_HELP_STRING([--enable-expat],[enable the use of the expat library. (default auto)]),
	[ac_lib_expat=$enableval],
	[ac_lib_expat=auto]
)
if test $ac_lib_expat = auto; then
	AC_CHECK_LIB(
		[expat],
		[XML_ParserCreate],
		[ac_lib_expat=yes],
		[ac_lib_expat=no]
	)
fi
if test $ac_lib_expat = yes; then
	ac_lib_other="$ac_lib_other expat"
else
	ac_lib_other="$ac_lib_other expat(internal)"
fi
AC_SUBST([CONF_LIB_EXPAT],[$ac_lib_expat])

dnl Checks for svgalib
AC_ARG_ENABLE(
	[svgalib],
	AS_HELP_STRING([--enable-svgalib],[enable the use of the SVGALIB library. (default no)]),
	[ac_lib_svgalib=$enableval],
	[ac_lib_svgalib=no]
)
if test $ac_lib_svgalib = auto; then
	AC_CHECK_LIB(
		[vga],
		[vga_init],
		[ac_lib_svgalib=yes],
		[ac_lib_svgalib=no]
	)
	if test $ac_lib_svgalib = yes; then
		AC_MSG_CHECKING([for svgalib version])
		AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
				#include <vga.h>
			]], [[
				#if !defined(SVGALIB_VER) || (SVGALIB_VER<0x010900)
				choke me
				#endif
			]])],[ac_lib_svgalib=yes],[ac_lib_svgalib=no])
		AC_MSG_RESULT([$ac_lib_svgalib])
	fi
elif test $ac_lib_svgalib = yes; then
	AC_CHECK_LIB(
		[vga],
		[vga_init],
		[],
		[AC_MSG_ERROR([the SVGALIB library is missing])]
	)
	AC_MSG_CHECKING([for svgalib version])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <vga.h>
		]], [[
			#if !defined(SVGALIB_VER) || (SVGALIB_VER<0x010900)
			choke me
			#endif
		]])],[],[AC_MSG_ERROR([the SVGALIB library is too old. Please upgrade to the 1.9 or 2.0 version])])
	AC_MSG_RESULT([yes])
fi
if test $ac_lib_svgalib = yes; then
	ac_lib_video="$ac_lib_video svgalib"
	ac_lib_keyboard="$ac_lib_keyboard svgalib"
	ac_lib_mouse="$ac_lib_mouse svgalib"
	ac_lib_joystick="$ac_lib_joystick svgalib"
	ac_lib_direct_flag=yes
	ac_lib_video_flag=yes
	ac_lib_keyboard_flag=yes
fi
AC_SUBST([CONF_LIB_SVGALIB],[$ac_lib_svgalib])

dnl Checks for fb
AC_ARG_ENABLE(
	[fb],
	AS_HELP_STRING([--enable-fb],[enable the use of the Frame Buffer library. (default auto)]),
	[ac_lib_fb=$enableval],
	[ac_lib_fb=auto]
)
if test $ac_lib_fb = auto; then
	AC_MSG_CHECKING([for FrameBuffer])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <linux/fb.h>
		]], [[
			struct fb_var_screeninfo dummy;
		]])],[ac_lib_fb=yes],[ac_lib_fb=no])
	AC_MSG_RESULT([$ac_lib_fb])
elif test $ac_lib_fb = yes; then
	AC_MSG_CHECKING([for FrameBuffer])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <linux/fb.h>
		]], [[
			struct fb_var_screeninfo dummy;
		]])],[],[AC_MSG_ERROR([the Frame Buffer library is missing])])
	AC_MSG_RESULT([yes])
fi

dnl Checks for Linux atomic DRM/KMS
AC_ARG_ENABLE(
	[drm],
	AS_HELP_STRING([--enable-drm],[enable Linux DRM/KMS video with libdrm (default auto)]),
	[ac_lib_drm=$enableval],
	[ac_lib_drm=auto]
)
if test "$ac_host" = linux && test "$ac_lib_drm" != no; then
	PKG_CHECK_MODULES([DRM], [libdrm >= 2.4.98], [ac_lib_drm=yes], [
		if test "$ac_lib_drm" = yes; then
			AC_MSG_ERROR([libdrm 2.4.98 or later is required for DRM/KMS])
		fi
		ac_lib_drm=no
	])
elif test "$ac_lib_drm" = yes; then
	AC_MSG_ERROR([DRM/KMS video requires Linux])
else
	ac_lib_drm=no
fi
if test "$ac_lib_drm" = yes; then
	ac_lib_video="$ac_lib_video drm"
	ac_lib_direct_flag=yes
	ac_lib_video_flag=yes
fi
AC_SUBST([CONF_LIB_DRM],[$ac_lib_drm])

dnl Checks for the OpenGL ES output of DRM/KMS
ac_lib_drmgl=no
if test "$ac_lib_drm" = yes; then
	PKG_CHECK_MODULES([DRMGL], [gbm egl >= 1.5], [ac_lib_drmgl=yes], [ac_lib_drmgl=no])
fi
AC_SUBST([CONF_LIB_DRMGL],[$ac_lib_drmgl])

if test $ac_lib_fb = yes; then
	ac_lib_video="$ac_lib_video fb"
	ac_lib_direct_flag=yes
	ac_lib_video_flag=yes
fi
AC_SUBST([CONF_LIB_FB],[$ac_lib_fb])

dnl Checks for Raspberry Pi VideoCore
if test -d /opt/vc; then
	ac_lib_vc_prefix_default="/opt/vc"
else
	ac_lib_vc_prefix_default="/usr"
fi
AC_ARG_WITH(
	[vc-prefix],
	AS_HELP_STRING([--with-vc-prefix=DIR],[Prefix where the Raspberry Pi VideoCore is installed (optional)]),
	[ac_lib_vc_prefix="$withval"],
	[ac_lib_vc_prefix="$ac_lib_vc_prefix_default"]
)
AC_ARG_ENABLE(
	[vc],
	AS_HELP_STRING([--enable-vc],[enable the use of the Raspberry Pi VideoCore library. (default auto)]),
	[ac_lib_vc=$enableval],
	[ac_lib_vc=auto]
)
if test $ac_lib_vc = auto; then
	if test ! -d $ac_lib_vc_prefix; then
		ac_lib_vc=no
	else
		ac_save_CFLAGS="$CFLAGS"
		ac_save_LIBS="$LIBS"
		VCCFLAGS="-I$ac_lib_vc_prefix/include"
		VCLIBS="-L$ac_lib_vc_prefix/lib -lbcm_host -lvcos -lvchiq_arm"
		CFLAGS="$VCCFLAGS $CFLAGS"
		LIBS="$VCLIBS $LIBS"
		AC_MSG_CHECKING([for VideoCore])
		AC_LINK_IFELSE([AC_LANG_PROGRAM([[
				#include "interface/vcos/vcos.h"
			]], [[
				vcos_init();
			]])],[ac_lib_vc=yes],[ac_lib_vc=no])
		AC_MSG_RESULT([$ac_lib_vc])
		CFLAGS="$ac_save_CFLAGS"
		LIBS="$ac_save_LIBS"
	fi
elif test $ac_lib_vc = yes; then
	if test ! -d $ac_lib_vc_prefix; then
		AC_MSG_ERROR([the ${$ac_lib_vc_prefix} dir is missing])
	else
		ac_save_CFLAGS="$CFLAGS"
		ac_save_LIBS="$LIBS"
		VCCFLAGS="-I$ac_lib_vc_prefix/include"
		VCLIBS="-L$ac_lib_vc_prefix/lib -lbcm_host -lvcos -lvchiq_arm"
		CFLAGS="$VCCFLAGS $CFLAGS"
		LIBS="$VCLIBS $LIBS"
		AC_MSG_CHECKING([for VideoCore])
		AC_LINK_IFELSE([AC_LANG_PROGRAM([[
				#include "interface/vcos/vcos.h"
			]], [[
				vcos_init();
			]])],[],[AC_MSG_ERROR([the Raspberry Pi VideoCore library is missing])])
		AC_MSG_RESULT([yes])
		CFLAGS="$ac_save_CFLAGS"
		LIBS="$ac_save_LIBS"
	fi
fi
AC_SUBST([VCCFLAGS])
AC_SUBST([VCLIBS])
AC_SUBST([CONF_LIB_VC],[$ac_lib_vc])
if test $ac_lib_vc = yes; then
	ac_lib_other="$ac_lib_other VideoCore"
fi

dnl Checks for pipewire
AC_ARG_ENABLE(
	[pipewire],
	AS_HELP_STRING([--enable-pipewire],[enable the use of the PipeWire library. (default auto)]),
	[ac_lib_pipewire=$enableval],
	[ac_lib_pipewire=auto]
)
if test $ac_lib_pipewire = auto; then
	PKG_CHECK_MODULES([PIPEWIRE], [libpipewire-0.3 >= 0.3.44], [ac_lib_pipewire=yes], [ac_lib_pipewire=no])
	if test $ac_lib_pipewire = yes; then
		ac_save_CFLAGS="$CFLAGS"
		ac_save_LIBS="$LIBS"
		CFLAGS="$PIPEWIRE_CFLAGS $CFLAGS"
		LIBS="$PIPEWIRE_LIBS $LIBS"
		AC_MSG_CHECKING([for linking PipeWire])
		AC_LINK_IFELSE([AC_LANG_PROGRAM([[
				#include <pipewire/pipewire.h>
			]], [[
				pw_init(0, 0);
			]])],[ac_lib_pipewire=yes],[ac_lib_pipewire=no])
		AC_MSG_RESULT([$ac_lib_pipewire])
		CFLAGS="$ac_save_CFLAGS"
		LIBS="$ac_save_LIBS"
	fi
elif test $ac_lib_pipewire = yes; then
	PKG_CHECK_MODULES([PIPEWIRE], [libpipewire-0.3 >= 0.3.44], [], AC_MSG_ERROR([the PipeWire library is missing or too old]))
fi
if test $ac_lib_pipewire = yes; then
	ac_lib_sound="$ac_lib_sound pipewire"
	ac_lib_sound_flag=yes
fi
AC_SUBST([PIPEWIRECFLAGS],[$PIPEWIRE_CFLAGS])
AC_SUBST([PIPEWIRELIBS],[$PIPEWIRE_LIBS])
AC_SUBST([CONF_LIB_PIPEWIRE],[$ac_lib_pipewire])

dnl Checks for alsa
AC_ARG_ENABLE(
	[alsa],
	AS_HELP_STRING([--enable-alsa],[enable the use of the ALSA library. (default auto)]),
	[ac_lib_alsa=$enableval],
	[ac_lib_alsa=auto]
)
if test $ac_lib_alsa = auto; then
	AC_CHECK_LIB(
		[asound],
		[snd_pcm_open],
		[ac_lib_alsa=yes],
		[ac_lib_alsa=no]
	)
	if test $ac_lib_alsa = yes; then
		AC_MSG_CHECKING([for ALSA])
		AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
				#include <alsa/asoundlib.h>
			]], [[
				#if SND_LIB_VERSION < ((0<<16)|(9<<8)|0)
				choke me
				#endif
			]])],[ac_lib_alsa=yes],[ac_lib_alsa=no])
		AC_MSG_RESULT([$ac_lib_alsa])
	fi
elif test $ac_lib_alsa = yes; then
	AC_CHECK_LIB(
		[asound],
		[snd_pcm_open],
		[],
		[AC_MSG_ERROR([the ALSA library is missing])]
	)
	AC_MSG_CHECKING([for ALSA version])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <alsa/asoundlib.h>
		]], [[
			#if SND_LIB_VERSION < ((0<<16)|(9<<8)|0)
			choke me
			#endif
		]])],[],[AC_MSG_ERROR([the ALSA library is too old])])
	AC_MSG_RESULT([yes])
fi
if test $ac_lib_alsa = yes; then
	ac_lib_sound="$ac_lib_sound alsa"
	ac_lib_sound_flag=yes
fi
AC_SUBST([CONF_LIB_ALSA],[$ac_lib_alsa])

dnl Checks for oss
AC_ARG_ENABLE(
	[oss],
	AS_HELP_STRING([--enable-oss],[enable the use of the OSS library. (default auto)]),
	[ac_lib_oss=$enableval],
	[ac_lib_oss=auto]
)
if test $ac_lib_oss = auto; then
	AC_MSG_CHECKING([for OSS])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <sys/soundcard.h>
		]], [[
			int dummy = SNDCTL_DSP_SETFMT;
		]])],[ac_lib_oss=yes],[ac_lib_oss=no])
	AC_MSG_RESULT([$ac_lib_oss])
elif test $ac_lib_oss = yes; then
	AC_MSG_CHECKING([for OSS])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <sys/soundcard.h>
		]], [[
			int dummy = SNDCTL_DSP_SETFMT;
		]])],[],[AC_MSG_ERROR([the OSS library is missing])])
	AC_MSG_RESULT([yes])
fi
if test $ac_lib_oss = yes; then
	ac_lib_sound="$ac_lib_sound oss"
	ac_lib_sound_flag=yes
fi
AC_SUBST([CONF_LIB_OSS],[$ac_lib_oss])

dnl Checks for pthread
AC_ARG_ENABLE(
	[pthread],
	AS_HELP_STRING([--enable-pthread],[enable the use of the pthread library (default auto)]),
	[ac_lib_pthread=$enableval],
	[ac_lib_pthread=auto]
)
if test $ac_lib_pthread = auto; then
	AC_CHECK_LIB(
		[pthread],
		[pthread_create],
		[ac_lib_pthread=yes],
		[ac_lib_pthread=no],
		[]
	)
elif test $ac_lib_pthread = yes; then
	AC_CHECK_LIB(
		[pthread],
		[pthread_create],
		[],
		[AC_MSG_ERROR([the pthread library is missing])],
		[]
	)
fi
if test $ac_lib_pthread = yes; then
	ac_lib_other="$ac_lib_other pthread"
fi
AC_SUBST([CONF_LIB_PTHREAD],[$ac_lib_pthread])

dnl Checks for H.264, decoded with the internal edge264 library
AC_ARG_ENABLE(
	[h264],
	AS_HELP_STRING([--enable-h264],[enable the H.264 clips in AdvanceMENU, using the internal edge264 library (default auto)]),
	[ac_lib_h264=$enableval],
	[ac_lib_h264=auto]
)
if test $ac_lib_h264 != no; then
	ac_have_h264=yes
	if test $ac_system = dos -o $ac_lib_pthread != yes; then
		ac_have_h264=no
	else
		dnl Check the options of the compiler, because the vector instructions are always used
		AC_MSG_CHECKING([for the edge264 vector instructions])
		AC_COMPILE_IFELSE([AC_LANG_SOURCE([[
			#if !defined(__SSE2__) && !(defined(__ARM_NEON) && !defined(__AARCH64EB__) && !defined(__ARMEB__))
			#error no
			#endif
		]])],[],[ac_have_h264=no])
		AC_MSG_RESULT([$ac_have_h264])
	fi
	if test $ac_lib_h264 = yes -a $ac_have_h264 = no; then
		AC_MSG_ERROR([the H.264 decoder requires the pthread library, and a processor with SSE2 or NEON])
	fi
	ac_lib_h264=$ac_have_h264
fi
if test $ac_lib_h264 = yes; then
	ac_lib_other="$ac_lib_other h264"
fi
AC_SUBST([CONF_LIB_H264],[$ac_lib_h264])

dnl Checks for AAC, decoded with the internal libfaad3 library
AC_ARG_ENABLE(
	[aac],
	AS_HELP_STRING([--enable-aac],[enable the AAC sound of the MP4 clips in AdvanceMENU, using the internal libfaad3 library (default auto)]),
	[ac_lib_aac=$enableval],
	[ac_lib_aac=auto]
)
if test $ac_lib_aac = auto; then
	dnl It's used only by the MP4 clips
	if test $ac_lib_h264 = yes; then
		ac_lib_aac=yes
	else
		ac_lib_aac=no
	fi
fi
if test $ac_lib_aac = yes; then
	ac_lib_other="$ac_lib_other aac"
fi
AC_SUBST([CONF_LIB_AAC],[$ac_lib_aac])

dnl Checks for slang
AC_ARG_ENABLE(
	[slang],
	AS_HELP_STRING([--enable-slang],[enable the use of the sLang library (default auto)]),
	[ac_lib_slang=$enableval],
	[ac_lib_slang=auto]
)
if test $ac_lib_slang = auto; then
	PKG_CHECK_MODULES([SLANG], [slang], [ac_lib_slang=yes], [ac_lib_slang=no])
	if test $ac_lib_slang = yes; then
		ac_save_CFLAGS="$CFLAGS"
		ac_save_LIBS="$LIBS"
		CFLAGS="SLANG_CFLAGS $CFLAGS"
		LIBS="$SLANG_LIBS $LIBS"
                AC_MSG_CHECKING([for linking slang])
                AC_LINK_IFELSE([AC_LANG_PROGRAM([[
				#include <slang.h>
			]], [[
				if (SLang_init_tty(-1, 0, 0) < 0) {
					perror("SLang_init_tty");
					return 1;
				}

				SLang_reset_tty();
				return 0;
			]])],[ac_lib_slang=yes],[ac_lib_slang=no])
		AC_MSG_RESULT([$ac_lib_slang])
		CFLAGS="$ac_save_CFLAGS"
		LIBS="$ac_save_LIBS"
        fi
elif test $ac_lib_slang = yes; then
	PKG_CHECK_MODULES([SLANG], [slang], [], AC_MSG_ERROR([the slang library is missing]))
fi
if test $ac_lib_slang = yes; then
	AC_CHECK_HEADERS([slang.h slang/slang.h], [break])
	ac_lib_video="$ac_lib_video slang"
	ac_lib_text_flag=yes
fi
AC_SUBST([SLANGCFLAGS],[$SLANG_CFLAGS])
AC_SUBST([SLANGLIBS],[$SLANG_LIBS])
AC_SUBST([CONF_LIB_SLANG],[$ac_lib_slang])


dnl Checks for ncurses
AC_ARG_ENABLE(
	[ncurses],
	AS_HELP_STRING([--enable-ncurses],[enable the use of the ncurses library (default auto)]),
	[ac_lib_ncurses=$enableval],
	[ac_lib_ncurses=auto]
)
if test $ac_lib_ncurses = auto; then
	PKG_CHECK_MODULES([NCURSES], [ncurses], [ac_lib_ncurses=yes], [ac_lib_ncurses=no])
	if test $ac_lib_ncurses = yes; then
		ac_save_CFLAGS="$CFLAGS"
		ac_save_LIBS="$LIBS"
		CFLAGS="$NCURSES_CFLAGS $CFLAGS"
		LIBS="$NCURSES_LIBS $LIBS"
		AC_MSG_CHECKING([for linking ncurses])
		AC_LINK_IFELSE([AC_LANG_PROGRAM([[
				#include <ncurses.h>
			]], [[
				initscr();
				noecho();
				curs_set(FALSE);
				endwin();
			]])],[ac_lib_ncurses=yes],[ac_lib_ncurses=no])
                AC_MSG_RESULT([$ac_lib_ncurses])
                CFLAGS="$ac_save_CFLAGS"
                LIBS="$ac_save_LIBS"
        fi
elif test $ac_lib_ncurses = yes; then
	PKG_CHECK_MODULES([NCURSES], [ncurses], [], AC_MSG_ERROR([the ncurses library is missing]))
fi
if test $ac_lib_ncurses = yes; then
	ac_lib_video="$ac_lib_video ncurses"
	ac_lib_text_flag=yes
fi
AC_SUBST([NCURSESCFLAGS],[$NCURSES_CFLAGS])
AC_SUBST([NCURSESLIBS],[$NCURSES_LIBS])
AC_SUBST([CONF_LIB_NCURSES],[$ac_lib_ncurses])


dnl Checks for freetype
AC_ARG_ENABLE(
	[freetype],
	AS_HELP_STRING([--enable-freetype],[enable the use of the freetype2 library. (default auto)]),
	[ac_lib_freetype=$enableval],
	[ac_lib_freetype=auto]
)
if test $ac_lib_freetype = auto; then
	PKG_CHECK_MODULES([FREETYPE], [freetype2], [ac_lib_freetype=yes], [ac_lib_freetype=no])
	if test $ac_lib_freetype = yes; then
		ac_save_CFLAGS="$CFLAGS"
		ac_save_LIBS="$LIBS"
		CFLAGS="$FREETYPE_CFLAGS $CFLAGS"
		LIBS="$FREETYPE_LIBS $LIBS"
		AC_MSG_CHECKING([for linking freetype2])
		AC_LINK_IFELSE([AC_LANG_PROGRAM([[
				#include <ft2build.h>
				#include FT_FREETYPE_H
				#include FT_GLYPH_H
			]], [[
				FT_Library library;
				int dummy = FT_RENDER_MODE_NORMAL;
				FT_Init_FreeType(&library);
				FT_Done_FreeType(library);
			]])],[ac_lib_freetype=yes],[ac_lib_freetype=no])
		AC_MSG_RESULT([$ac_lib_freetype])
		CFLAGS="$ac_save_CFLAGS"
		LIBS="$ac_save_LIBS"
	fi
elif test $ac_lib_freetype = yes; then
	PKG_CHECK_MODULES([FREETYPE], [freetype2], [], AC_MSG_ERROR([the freetype2 library is missing]))
fi
if test $ac_lib_freetype = yes; then
	ac_lib_other="$ac_lib_other freetype2"
fi
AC_SUBST([FREETYPECFLAGS],[$FREETYPE_CFLAGS])
AC_SUBST([FREETYPELIBS],[$FREETYPE_LIBS])
AC_SUBST([CONF_LIB_FREETYPE],[$ac_lib_freetype])

dnl Checks for SDL2 and SDL3
AC_ARG_ENABLE(
	[sdl2],
	AS_HELP_STRING([--enable-sdl2],[enable the use of the SDL2 library. (default auto)]),
	[ac_lib_sdl2=$enableval],
	[ac_lib_sdl2=auto]
)
AC_ARG_ENABLE(
	[sdl3],
	AS_HELP_STRING([--enable-sdl3],[enable the use of the SDL3 library. (default auto)]),
	[ac_lib_sdl3=$enableval],
	[ac_lib_sdl3=auto]
)
if test $ac_lib_sdl2 = yes -a $ac_lib_sdl3 = yes; then
	AC_MSG_ERROR([You cannot enable both SDL2 and SDL3])
fi
if test $ac_lib_sdl3 != no -a $ac_lib_sdl2 != yes; then
	ac_requested_sdl3=$ac_lib_sdl3
	PKG_CHECK_MODULES([SDL3], [sdl3], [ac_lib_sdl3=yes], [ac_lib_sdl3=no])
	if test $ac_lib_sdl3 = yes; then
		SDL_CFLAGS="$SDL3_CFLAGS -I`$PKG_CONFIG --variable=includedir sdl3`/SDL3"
		SDL_LIBS="$SDL3_LIBS"
		ac_save_CFLAGS="$CFLAGS"
		ac_save_LIBS="$LIBS"
		CFLAGS="$SDL_CFLAGS $CFLAGS"
		LIBS="$SDL_LIBS $LIBS"
		AC_MSG_CHECKING([for linking SDL3])
		AC_LINK_IFELSE([AC_LANG_PROGRAM([[
				#include "SDL.h"
			]], [[
				SDL_Init(0);
			]])],[ac_lib_sdl3=yes],[ac_lib_sdl3=no])
		AC_MSG_RESULT([$ac_lib_sdl3])
		CFLAGS="$ac_save_CFLAGS"
		LIBS="$ac_save_LIBS"
	fi
	if test $ac_lib_sdl3 = no -a $ac_requested_sdl3 = yes; then
		AC_MSG_ERROR([the SDL3 library is missing or cannot be linked])
	fi
	if test $ac_lib_sdl3 = yes; then
		ac_lib_sdl2=no
	fi
else
	ac_lib_sdl3=no
fi
if test $ac_lib_sdl2 = auto; then
	if test $ac_enable_32 = yes ; then
		SDL_CFLAGS="-I/usr/include/SDL2 -D_REENTRANT"
		SDL_LIBS="-pthread -lSDL2"
		ac_lib_sdl2=yes
	else
		PKG_CHECK_MODULES([SDL2], [sdl2], [ac_lib_sdl2=yes], [ac_lib_sdl2=no])
		SDL_CFLAGS="$SDL2_CFLAGS"
		SDL_LIBS="$SDL2_LIBS"
	fi
	if test $ac_lib_sdl2 = yes; then
		ac_save_CFLAGS="$CFLAGS"
		ac_save_LIBS="$LIBS"
		CFLAGS="$SDL_CFLAGS $CFLAGS"
		LIBS="$SDL_LIBS $LIBS"
		AC_MSG_CHECKING([for linking SDL2])
		AC_LINK_IFELSE([AC_LANG_PROGRAM([[
				#include "SDL.h"
				#undef main
			]], [[
				SDL_Init(0);
			]])],[ac_lib_sdl2=yes],[ac_lib_sdl2=no])
		AC_MSG_RESULT([$ac_lib_sdl2])
		CFLAGS="$ac_save_CFLAGS"
		LIBS="$ac_save_LIBS"
	fi
elif test $ac_lib_sdl2 = yes; then
	PKG_CHECK_MODULES([SDL2], [sdl2], [], AC_MSG_ERROR([the SDL2 library is missing]))
	SDL_CFLAGS="$SDL2_CFLAGS"
	SDL_LIBS="$SDL2_LIBS"
fi
ac_lib_sdl_flag=no
if test $ac_lib_sdl2 = yes -o $ac_lib_sdl3 = yes; then
	ac_lib_video="$ac_lib_video sdl"
	ac_lib_sound="$ac_lib_sound sdl"
	ac_lib_keyboard="$ac_lib_keyboard sdl"
	ac_lib_joystick="$ac_lib_joystick sdl"
	ac_lib_mouse="$ac_lib_mouse sdl"
	ac_lib_sdl_flag=yes
	ac_lib_video_flag=yes
	ac_lib_sound_flag=yes
	ac_lib_keyboard_flag=yes
fi
AC_SUBST([CONF_LIB_SDL],[$ac_lib_sdl_flag])
AC_SUBST([SDLCFLAGS],[$SDL_CFLAGS])
AC_SUBST([SDLLIBS],[$SDL_LIBS])

dnl Checks for mrawinput
AC_ARG_ENABLE(
	[mrawinput],
	AS_HELP_STRING([--enable-mrawinput],[enable the use of the Windows Raw input mouse interface. (default auto)]),
	[ac_lib_mrawinput=$enableval],
	[ac_lib_mrawinput=auto]
)
if test $ac_lib_mrawinput = auto; then
	if test $ac_system = windows; then
		ac_lib_mrawinput=yes
	else
		ac_lib_mrawinput=no
	fi
fi
if test $ac_lib_mrawinput = yes; then
	if test ! $ac_system = windows; then
		AC_MSG_ERROR([the rawinput library is not supported in this host])
	fi
fi
if test $ac_lib_mrawinput = yes; then
	ac_lib_mouse="$ac_lib_mouse rawinput"
fi
AC_SUBST([CONF_LIB_MRAWINPUT],[$ac_lib_mrawinput])

dnl Checks for mcpn
AC_ARG_ENABLE(
	[mcpn],
	AS_HELP_STRING([--enable-mcpn],[enable the use of the Windows CPN mouse interface. (default auto)]),
	[ac_lib_mcpn=$enableval],
	[ac_lib_mcpn=auto]
)
if test $ac_lib_mcpn = auto; then
	if test $ac_system = windows; then
		ac_lib_mcpn=yes
	else
		ac_lib_mcpn=no
	fi
fi
if test $ac_lib_mcpn = yes; then
	if test ! $ac_system = windows; then
		AC_MSG_ERROR([the cpn library is not supported in this host])
	fi
fi
if test $ac_lib_mcpn = yes; then
	ac_lib_mouse="$ac_lib_mouse cpn"
fi
AC_SUBST([CONF_LIB_MCPN],[$ac_lib_mcpn])

dnl Checks for kraw
AC_ARG_ENABLE(
	[kraw],
	AS_HELP_STRING([--enable-kraw],[enable the use of the raw keyboard interface. (default auto)]),
	[ac_lib_kraw=$enableval],
	[ac_lib_kraw=auto]
)
if test $ac_lib_kraw = auto; then
	AC_MSG_CHECKING([for raw keyboard interface])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <sys/kd.h>
			#include <sys/vt.h>
			#include <sys/ioctl.h>
			#include <termios.h>
		]], [[
			int dummy0 = K_MEDIUMRAW;
			int dummy1 = VT_ACTIVATE;
			struct termios dummy2;
		]])],[ac_lib_kraw=yes],[ac_lib_kraw=no])
	AC_MSG_RESULT([$ac_lib_kraw])
elif test $ac_lib_kraw = yes; then
	AC_MSG_CHECKING([for raw keyboard interface])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <sys/kd.h>
			#include <sys/vt.h>
			#include <sys/ioctl.h>
			#include <termios.h>
		]], [[
			int dummy0 = K_MEDIUMRAW;
			int dummy1 = VT_ACTIVATE;
			struct termios dummy2;
		]])],[],[AC_MSG_ERROR([the KRAW keyboard interface is missing])])
	AC_MSG_RESULT([yes])
fi
if test $ac_lib_kraw = yes; then
	ac_lib_keyboard="$ac_lib_keyboard raw"
	ac_lib_keyboard_flag=yes
fi
AC_SUBST([CONF_LIB_KRAW],[$ac_lib_kraw])

dnl Checks for jraw
AC_ARG_ENABLE(
	[jraw],
	AS_HELP_STRING([--enable-jraw],[enable the use of the raw joystick interface. (default auto)]),
	[ac_lib_jraw=$enableval],
	[ac_lib_jraw=auto]
)
if test $ac_lib_jraw = auto; then
	AC_MSG_CHECKING([for raw joystick interface])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <linux/joystick.h>
		]], [[
			#ifndef JS_VERSION
			choke me
			#endif
		]])],[ac_lib_jraw=yes],[ac_lib_jraw=no])
	AC_MSG_RESULT([$ac_lib_jraw])
elif test $ac_lib_jraw = yes; then
	AC_MSG_CHECKING([for raw joystick interface])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <linux/joystick.h>
		]], [[
			#ifndef JS_VERSION
			choke me
			#endif
		]])],[],[AC_MSG_ERROR([the JRAW joystick interface is missing])])
	AC_MSG_RESULT([yes])
fi
if test $ac_lib_jraw = yes; then
	ac_lib_joystick="$ac_lib_joystick raw"
fi
AC_SUBST([CONF_LIB_JRAW],[$ac_lib_jraw])

dnl Checks for mraw
AC_ARG_ENABLE(
	[mraw],
	AS_HELP_STRING([--enable-mraw],[enable the use of the raw mouse interface. (default auto)]),
	[ac_lib_mraw=$enableval],
	[ac_lib_mraw=auto]
)
if test $ac_lib_mraw = auto; then
	AC_MSG_CHECKING([for raw mouse interface])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <termios.h>
		]], [[
			tcsetattr(0, TCSAFLUSH, 0);
		]])],[ac_lib_mraw=yes],[ac_lib_mraw=no])
	AC_MSG_RESULT([$ac_lib_mraw])
elif test $ac_lib_mraw = yes; then
	AC_MSG_CHECKING([for raw mouse interface])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <termios.h>
		]], [[
			tcsetattr(0, TCSAFLUSH, 0);
		]])],[],[AC_MSG_ERROR([the MRAW mouse interface is missing])])
	AC_MSG_RESULT([yes])
fi
if test $ac_lib_mraw = yes; then
	ac_lib_mouse="$ac_lib_mouse raw"
fi
AC_SUBST([CONF_LIB_MRAW],[$ac_lib_mraw])

dnl Checks for mevent
AC_ARG_ENABLE(
	[mevent],
	AS_HELP_STRING([--enable-mevent],[enable the use of the event mouse interface. (default auto)]),
	[ac_lib_mevent=$enableval],
	[ac_lib_mevent=auto]
)
if test $ac_lib_mevent = auto; then
	AC_MSG_CHECKING([for event mouse interface])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <linux/input.h>
		]], [[
			int dummy = EVIOCGVERSION;
		]])],[ac_lib_mevent=yes],[ac_lib_mevent=no])
	AC_MSG_RESULT([$ac_lib_mevent])
elif test $ac_lib_mevent = yes; then
	AC_MSG_CHECKING([for event mouse interface])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <linux/input.h>
		]], [[
			int dummy = EVIOCGVERSION;
		]])],[],[AC_MSG_ERROR([the event mouse interface is missing])])
	AC_MSG_RESULT([yes])
fi
if test $ac_lib_mevent = yes; then
	ac_lib_mouse="$ac_lib_mouse event"
fi
AC_SUBST([CONF_LIB_MEVENT],[$ac_lib_mevent])

dnl Checks for kevent
AC_ARG_ENABLE(
	[kevent],
	AS_HELP_STRING([--enable-kevent],[enable the use of the event keyboard interface. (default auto)]),
	[ac_lib_kevent=$enableval],
	[ac_lib_kevent=auto]
)
if test $ac_lib_kevent = auto; then
	AC_MSG_CHECKING([for event keyboard interface])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <linux/input.h>
		]], [[
			int dummy = EVIOCGVERSION;
		]])],[ac_lib_kevent=yes],[ac_lib_kevent=no])
	AC_MSG_RESULT([$ac_lib_kevent])
elif test $ac_lib_kevent = yes; then
	AC_MSG_CHECKING([for event keyboard interface])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <linux/input.h>
		]], [[
			int dummy = EVIOCGVERSION;
		]])],[],[AC_MSG_ERROR([the event keyboard interface is missing])])
	AC_MSG_RESULT([yes])
fi
if test $ac_lib_kevent = yes; then
	ac_lib_keyboard="$ac_lib_keyboard event"
	ac_lib_keyboard_flag=yes
fi
AC_SUBST([CONF_LIB_KEVENT],[$ac_lib_kevent])

dnl Checks for jevent
AC_ARG_ENABLE(
	[jevent],
	AS_HELP_STRING([--enable-jevent],[enable the use of the event joystick interface. (default auto)]),
	[ac_lib_jevent=$enableval],
	[ac_lib_jevent=auto]
)
if test $ac_lib_jevent = auto; then
	AC_MSG_CHECKING([for event joystick interface])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <linux/input.h>
		]], [[
			int dummy = EVIOCGVERSION;
		]])],[ac_lib_jevent=yes],[ac_lib_jevent=no])
	AC_MSG_RESULT([$ac_lib_jevent])
elif test $ac_lib_jevent = yes; then
	AC_MSG_CHECKING([for event joystick interface])
	AC_COMPILE_IFELSE([AC_LANG_PROGRAM([[
			#include <linux/input.h>
		]], [[
			int dummy = EVIOCGVERSION;
		]])],[],[AC_MSG_ERROR([the event joystick interface is missing])])
	AC_MSG_RESULT([yes])
fi
if test $ac_lib_jevent = yes; then
	ac_lib_joystick="$ac_lib_joystick event"
fi
AC_SUBST([CONF_LIB_JEVENT],[$ac_lib_jevent])

dnl Final
AC_SUBST([CONF_LIB_DIRECT],[$ac_lib_direct_flag])
AC_CONFIG_FILES([Makefile])
AC_OUTPUT

dnl Print user information
echo ""
echo "== Host =="
echo "Environment :" $host
if test $ac_is_bigendian = yes; then
	echo "Endianess : big"
else
	echo "Endianess : little"
fi
echo "Bits :" $((8 * $ac_cv_sizeof_voidp))

echo ""
echo "== Drivers/Libraries =="
if test $ac_lib_direct_flag = no ; then
	echo "Video :" $ac_lib_video
	echo "No video driver is able to program your video board."
	echo "You will be able to use only standard video modes."
else
	echo "Video :" $ac_lib_video
fi
echo "Sound :" $ac_lib_sound
echo "Keyboard :" $ac_lib_keyboard
echo "Joystick :" $ac_lib_joystick
echo "Mouse :" $ac_lib_mouse
echo "Misc :" $ac_lib_other

if test $ac_enable_bare = no ; then
if test $ac_enable_debug = no ; then
if test $ac_enable_perf = no ; then
	if test $ac_lib_video_flag = no; then
		AC_MSG_ERROR([no video library found. Install SDL2 or SDL3 development files and set PKG_CONFIG_PATH for a nonstandard installation.])
	else
		if test $ac_lib_sdl_flag = no; then
			AC_MSG_WARN([the SDL library was not found. You will not able to use this program in a window manager environment! Install SDL2 or SDL3 development files and set PKG_CONFIG_PATH for a nonstandard installation.])
		fi
	fi
	if test $ac_lib_sound_flag = no; then
		AC_MSG_ERROR([no sound library found])
	fi
	if test $ac_lib_text_flag = no; then
		AC_MSG_WARN([no text video mode library found. The advv/advcfg utilities will not work!])
	fi
fi
fi
fi

echo ""
echo "== Compiler =="
echo "CC :" $CC
echo "CXX :" $CXX
echo "CFLAGS :" $CFLAGS $CFLAGS_OPTOPT
echo "LDFLAGS :" $LDFLAGS
if test $ac_wrap_malloc = yes; then
	# keep aligned with the OSLDFLAGS definition in root.mak
	echo "OSLDFLAGS :" "-Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=strdup"
else
	echo "OSLDFLAGS :"
fi
if test $ac_lib_sdl2 = yes -o $ac_lib_sdl3 = yes; then
	echo "SDLCFLAGS :" $SDLCFLAGS
	echo "SDLLIBS :" $SDLLIBS
fi

echo ""
echo "== Configuration =="
echo "Debugger :" $ac_enable_debugger "(Use ./configure.debugger to enable it)"
