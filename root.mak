#############################################################################
# Root Makefile

#############################################################################
# Make options

# Disable the predefined rules of make, never used here. For each source and
# header make tries all of them in all the VPATH directories, spending seconds
# even when there is nothing to build.
MAKEFLAGS += -r

#############################################################################
# Derived options

# Implementation system
ifndef CONF_SYSTEM
ifeq ($(CONF_HOST),dos)
CONF_SYSTEM=$(CONF_HOST)
else
ifeq ($(CONF_HOST),windows)
CONF_SYSTEM=$(CONF_HOST)
else
CONF_SYSTEM=unix
endif
endif
endif

# Binaries names
ifeq ($(CONF_DEBUGGER),yes)
BINARYTAG = $(CONF_HOST)-$(CONF_ARCH)-debugger
BINARYDIR = $(CONF_HOST)/$(CONF_ARCH)-debugger
else
BINARYTAG = $(CONF_HOST)-$(CONF_ARCH)
BINARYDIR = $(CONF_HOST)/$(CONF_ARCH)
endif
BINARYBUILDDIR = $(CONF_BUILD)

#############################################################################
# CFLAGS/LDFLAGS

# Override any environment CFLAGS/LDFLAGS declaration
# - CONF_DEFS are the defines from autoconf like HAVE_LIBZ_H...
# - CONF_CFLAGS_ARCH are the architecture flags
# - CONF_CFLAGS_OPT are the optimization flags
CFLAGS = $(CONF_DEFS) $(CONF_CFLAGS_ARCH) $(CONF_CFLAGS_OPT)
LDFLAGS = $(CONF_LDFLAGS)
LIBS = $(CONF_LIBS)

# Write near each object a .d file with the headers it uses, see the include
# at the end of this file. The -MP option avoids errors for removed headers.
CFLAGS += -MMD -MP

# Redirect the allocations to the wrappers in the os.c interface.
# OSLDFLAGS must be used only by the programs linking os.o.
ifeq ($(CONF_WRAP_MALLOC),yes)
CFLAGS += -DUSE_WRAP_MALLOC
OSLDFLAGS = -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc,--wrap=strdup
endif

# Compiling message
ifeq ($(CONF_PERF),yes)
MSG = "(perf)"
CFLAGS += -DNDEBUG
else ifeq ($(CONF_DEBUG),yes)
MSG = "(debug)"
else
MSG =
CFLAGS += -DNDEBUG
endif

#############################################################################
# Advance

# Get the version if not using ./configure
ifeq ($(VERSION),)
VERSION=$(shell sh autover.sh)
endif

include $(srcdir)/advance/advance.mak

ifneq ($(wildcard $(srcdir)/advance/emu.mak),)
include $(srcdir)/advance/emu.mak
endif
ifneq ($(wildcard $(srcdir)/advance/lib.mak),)
include $(srcdir)/advance/lib.mak
endif
ifneq ($(wildcard $(srcdir)/advance/menu.mak),)
include $(srcdir)/advance/menu.mak
endif
ifneq ($(wildcard $(srcdir)/advance/cab.mak),)
include $(srcdir)/advance/cab.mak
endif
ifneq ($(wildcard $(srcdir)/advance/v.mak),)
include $(srcdir)/advance/v.mak
endif
ifneq ($(wildcard $(srcdir)/advance/cfg.mak),)
include $(srcdir)/advance/cfg.mak
endif
ifneq ($(wildcard $(srcdir)/advance/s.mak),)
include $(srcdir)/advance/s.mak
endif
ifneq ($(wildcard $(srcdir)/advance/k.mak),)
include $(srcdir)/advance/k.mak
endif
ifneq ($(wildcard $(srcdir)/advance/i.mak),)
include $(srcdir)/advance/i.mak
endif
ifneq ($(wildcard $(srcdir)/advance/j.mak),)
include $(srcdir)/advance/j.mak
endif
ifneq ($(wildcard $(srcdir)/advance/m.mak),)
include $(srcdir)/advance/m.mak
endif
ifneq ($(wildcard $(srcdir)/advance/blue.mak),)
include $(srcdir)/advance/blue.mak
endif
ifneq ($(wildcard $(srcdir)/advance/line.mak),)
include $(srcdir)/advance/line.mak
endif
ifneq ($(wildcard $(srcdir)/advance/d2.mak),)
include $(srcdir)/advance/d2.mak
endif
ifneq ($(wildcard $(srcdir)/advance/bare.mak),)
include $(srcdir)/advance/bare.mak
endif

#############################################################################
# Header dependencies

# Rebuild the objects when one of their headers changes. An object without the
# .d file, like the ones built before, is rebuilt only if its source changes.
DEPDIRS = $(sort $(OBJ) $(MESSOBJ) $(MENUOBJ) $(CFGOBJ) $(VOBJ) $(SOBJ) \
	$(KOBJ) $(IOBJ) $(JOBJ) $(MOBJ) $(BLUEOBJ) $(BAREOBJ) \
	$(OBJDIRS) $(MESSOBJDIRS) $(MENUOBJDIRS) $(CFGOBJDIRS) $(VOBJDIRS) \
	$(SOBJDIRS) $(KOBJDIRS) $(IOBJDIRS) $(JOBJDIRS) $(MOBJDIRS) \
	$(BLUEOBJDIRS) $(BAREOBJDIRS))
-include $(wildcard $(addsuffix /*.d,$(DEPDIRS)))

#############################################################################
# Fast build

# Headers included by almost all the sources, directly or by driver.h.
GLOBALHEADERS_MAME = \
	cpuexec cpuint cpuintrf drawgfx driver fileio input inptport mame \
	mamecore memory nvram palette romload sndintrf sound state \
	tilemap timer usrintrf video \
	machine/generic sndhrdw/generic vidhrdw/generic
GLOBALHEADERS_MESS = \
	device image mess messdrv opresolv osd_mess utils
GLOBALHEADERS_OSD = osd_cpu osdutils

# The OSD code includes the ones of MAME also with a relative path, that for make
# is a different file.
GLOBALHEADERS = $(addsuffix .h, \
	$(addprefix mame/,$(GLOBALHEADERS_MAME)) \
	$(addprefix advance/osd/../../mame/,$(GLOBALHEADERS_MAME)) \
	$(addprefix mess/,$(GLOBALHEADERS_MESS)) \
	$(addprefix advance/osd/,$(GLOBALHEADERS_OSD)))

# Default target, like "all" but ignoring the changes of the global headers, that
# would rebuild everything.
# Run "make all" after changing something that the existing objects already use,
# like the layout of a structure or the value of an existing macro or enum
# constant, otherwise they do not match the new ones. It is not needed for
# additions, like a new function, a new macro or a new value at the end of an
# enum, because the sources using them are changed and rebuilt anyway.
.DEFAULT_GOAL := fast
.PHONY: fast
fast:
	@$(MAKE) --no-print-directory $(addprefix -o ,$(GLOBALHEADERS)) $(if $(ADV_ALL),all_override,all)

#############################################################################
# Standard GNU targets

uncrustify:
	uncrustify -c uncrustify.cfg --no-backup \
		$(srcdir)/advance/lib/*.c $(srcdir)/advance/lib/*.h \
		$(srcdir)/advance/blit/*.c $(srcdir)/advance/blit/*.h \
		$(srcdir)/advance/blue/*.c \
		$(srcdir)/advance/cfg/*.c \
		$(srcdir)/advance/d2/*.cc \
		$(srcdir)/advance/dos/*.c $(srcdir)/advance/dos/*.h \
		$(srcdir)/advance/i/*.c \
		$(srcdir)/advance/j/*.c \
		$(srcdir)/advance/k/*.c \
		$(srcdir)/advance/line/*.cc \
		$(srcdir)/advance/linux/*.c $(srcdir)/advance/linux/*.h \
		$(srcdir)/advance/m/*.c \
		$(srcdir)/advance/menu/*.cc $(srcdir)/advance/menu/*.h \
		$(srcdir)/advance/osd/*.c $(srcdir)/advance/osd/*.h \
		$(srcdir)/advance/s/*.c \
		$(srcdir)/advance/sdl/*.c $(srcdir)/advance/sdl/*.h \
		$(srcdir)/advance/v/*.c $(srcdir)/advance/v/*.h \
		$(srcdir)/advance/windows/*.c $(srcdir)/advance/windows/*.h

info:

dvi:

install-strip: install

check:

installcheck: install check

mostlyclean: distclean

maintainer-clear: distclean

clean:
	$(RM) -f -r obj

distclean: clean
	$(RM) -f config.status config.log

