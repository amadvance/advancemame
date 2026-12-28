############################################################################
# system

# Dependencies on VERSION
$(MENUOBJ)/menu/mm.o: Makefile

MENUCFLAGS += -DADV_VERSION=\"$(VERSION)\" -DADV_MENU

MENUCFLAGS += \
	-I$(srcdir)/advance/lib \
	-I$(srcdir)/advance/blit \
	-I$(srcdir)/alien/minimp3 \
	-I$(srcdir)/alien/xml
MENUOBJDIRS += \
	$(MENUOBJ)/menu \
	$(MENUOBJ)/lib \
	$(MENUOBJ)/blit \
	$(MENUOBJ)/alien/minimp3
MENUOBJS += \
	$(MENUOBJ)/menu/category.o \
	$(MENUOBJ)/menu/choice.o \
	$(MENUOBJ)/menu/clip.o \
	$(MENUOBJ)/menu/common.o \
	$(MENUOBJ)/menu/crc.o \
	$(MENUOBJ)/menu/emulator.o \
	$(MENUOBJ)/menu/emuxml.o \
	$(MENUOBJ)/menu/game.o \
	$(MENUOBJ)/menu/mconfig.o \
	$(MENUOBJ)/menu/menu.o \
	$(MENUOBJ)/menu/submenu.o \
	$(MENUOBJ)/menu/mm.o \
	$(MENUOBJ)/menu/play.o \
	$(MENUOBJ)/menu/playdef.o \
	$(MENUOBJ)/menu/resize.o \
	$(MENUOBJ)/menu/resource.o \
	$(MENUOBJ)/menu/text.o \
	$(MENUOBJ)/menu/event.o \
	$(MENUOBJ)/menu/color.o \
	$(MENUOBJ)/lib/portable.o \
	$(MENUOBJ)/lib/snstring.o \
	$(MENUOBJ)/lib/log.o \
	$(MENUOBJ)/lib/mng.o \
	$(MENUOBJ)/lib/bitmap.o \
	$(MENUOBJ)/lib/fz.o \
	$(MENUOBJ)/lib/unzip.o \
	$(MENUOBJ)/lib/mixer.o \
	$(MENUOBJ)/lib/wave.o \
	$(MENUOBJ)/lib/png.o \
	$(MENUOBJ)/lib/pngdef.o \
	$(MENUOBJ)/lib/pcx.o \
	$(MENUOBJ)/lib/icon.o \
	$(MENUOBJ)/lib/fontdef.o \
	$(MENUOBJ)/lib/font.o \
	$(MENUOBJ)/lib/video.o \
	$(MENUOBJ)/lib/measure.o \
	$(MENUOBJ)/lib/rgb.o \
	$(MENUOBJ)/lib/conf.o \
	$(MENUOBJ)/lib/key.o \
	$(MENUOBJ)/lib/joy.o \
	$(MENUOBJ)/lib/mouse.o \
	$(MENUOBJ)/lib/incstr.o \
	$(MENUOBJ)/lib/videoio.o \
	$(MENUOBJ)/lib/update.o \
	$(MENUOBJ)/lib/generate.o \
	$(MENUOBJ)/lib/crtc.o \
	$(MENUOBJ)/lib/crtcbag.o \
	$(MENUOBJ)/lib/monitor.o \
	$(MENUOBJ)/lib/device.o \
	$(MENUOBJ)/lib/sounddrv.o \
	$(MENUOBJ)/lib/snone.o \
	$(MENUOBJ)/lib/keydrv.o \
	$(MENUOBJ)/lib/keyall.o \
	$(MENUOBJ)/lib/knone.o \
	$(MENUOBJ)/lib/mousedrv.o \
	$(MENUOBJ)/lib/mouseall.o \
	$(MENUOBJ)/lib/mnone.o \
	$(MENUOBJ)/lib/joydrv.o \
	$(MENUOBJ)/lib/joyall.o \
	$(MENUOBJ)/lib/jnone.o \
	$(MENUOBJ)/lib/readinfo.o \
	$(MENUOBJ)/lib/soundall.o \
	$(MENUOBJ)/lib/videoall.o \
	$(MENUOBJ)/lib/vnone.o \
	$(MENUOBJ)/lib/error.o \
	$(MENUOBJ)/lib/filter.o \
	$(MENUOBJ)/lib/complex.o \
	$(MENUOBJ)/blit/xbr2x.o \
	$(MENUOBJ)/blit/xbr2x_sse.o \
	$(MENUOBJ)/blit/xbr2x_neon.o \
	$(MENUOBJ)/blit/xbr3x.o \
	$(MENUOBJ)/blit/xbr3x_sse.o \
	$(MENUOBJ)/blit/xbr3x_neon.o \
	$(MENUOBJ)/blit/xbr4x.o \
	$(MENUOBJ)/blit/xbr4x_sse.o \
	$(MENUOBJ)/blit/xbr4x_neon.o \
	$(MENUOBJ)/blit/xbrz2x.o \
	$(MENUOBJ)/blit/xbrz2x_sse.o \
	$(MENUOBJ)/blit/xbrz2x_neon.o \
	$(MENUOBJ)/blit/xbrz3x.o \
	$(MENUOBJ)/blit/xbrz3x_sse.o \
	$(MENUOBJ)/blit/xbrz3x_neon.o \
	$(MENUOBJ)/blit/xbrz4x.o \
	$(MENUOBJ)/blit/xbrz4x_sse.o \
	$(MENUOBJ)/blit/xbrz4x_neon.o \
	$(MENUOBJ)/blit/scale2x.o \
	$(MENUOBJ)/blit/scale2x_sse.o \
	$(MENUOBJ)/blit/scale2x_neon.o \
	$(MENUOBJ)/blit/scale3x.o \
	$(MENUOBJ)/blit/scale2k.o \
	$(MENUOBJ)/blit/scale2k_sse.o \
	$(MENUOBJ)/blit/scale2k_neon.o \
	$(MENUOBJ)/blit/scale3k.o \
	$(MENUOBJ)/blit/scale3k_sse.o \
	$(MENUOBJ)/blit/scale3k_neon.o \
	$(MENUOBJ)/blit/scale4k.o \
	$(MENUOBJ)/blit/scale4k_sse.o \
	$(MENUOBJ)/blit/scale4k_neon.o \
	$(MENUOBJ)/blit/interp.o \
	$(MENUOBJ)/blit/clear.o \
	$(MENUOBJ)/blit/blit.o \
	$(MENUOBJ)/blit/slice.o \
	$(MENUOBJ)/alien/minimp3/minimp3.o

ifeq ($(CONF_SYSTEM),unix)

# Dependencies on DATADIR/SYSCONFDIR
$(MENUOBJ)/linux/file.o: Makefile

# Allow external customization for special targets
ifndef DATADIR
DATADIR=$(datadir)/advance
endif
ifndef SYSCONDIR
SYSCONDIR=$(sysconfdir)
endif

MENUOBJDIRS += \
	$(MENUOBJ)/linux
MENUCFLAGS +=  \
	-DADV_DATADIR=\"$(DATADIR)\" \
	-DADV_SYSCONFDIR=\"$(SYSCONFDIR)\" \
	-I$(srcdir)/advance/linux
MENUCFLAGS += \
	-DUSE_VIDEO_NONE -DUSE_VIDEO_RESTORE \
	-DUSE_SOUND_NONE \
	-DUSE_KEYBOARD_NONE \
	-DUSE_MOUSE_NONE \
	-DUSE_JOYSTICK_NONE
MENUOBJS += \
	$(MENUOBJ)/linux/file.o \
	$(MENUOBJ)/linux/target.o \
	$(MENUOBJ)/linux/os.o
ifeq ($(CONF_LIB_SVGALIB),yes)
MENUCFLAGS += \
	-DUSE_VIDEO_SVGALIB \
	-DUSE_KEYBOARD_SVGALIB \
	-DUSE_MOUSE_SVGALIB \
	-DUSE_JOYSTICK_SVGALIB
MENULIBS += -lvga
MENUOBJS += \
	$(MENUOBJ)/linux/vsvgab.o \
	$(MENUOBJ)/linux/ksvgab.o \
	$(MENUOBJ)/linux/msvgab.o \
	$(MENUOBJ)/linux/jsvgab.o
endif
ifeq ($(CONF_LIB_FB),yes)
MENUCFLAGS += \
	-DUSE_VIDEO_FB
MENUOBJS += \
	$(MENUOBJ)/linux/vfb.o
endif
$(MENUOBJ)/lib/videoall.o $(MENUOBJ)/linux/os.o $(MENUOBJ)/sdl/vsdl.o: Makefile
ifeq ($(CONF_LIB_DRM),yes)
MENUCFLAGS += \
	$(DRMCFLAGS) \
	-DUSE_VIDEO_DRM
MENUOBJS += \
	$(MENUOBJ)/linux/vdrm.o
MENULIBS += $(DRMLIBS)
endif
ifeq ($(CONF_LIB_VC),yes)
MENUCFLAGS += \
	$(VCCFLAGS) \
	-DUSE_VC
MENULIBS += $(VCLIBS)
endif
ifeq ($(CONF_LIB_PIPEWIRE),yes)
MENUCFLAGS += \
	$(PIPEWIRECFLAGS) \
	-DUSE_SOUND_PIPEWIRE
MENUOBJS += \
	$(MENUOBJ)/linux/spipewire.o
MENULIBS += $(PIPEWIRELIBS)
endif
ifeq ($(CONF_LIB_ALSA),yes)
MENUCFLAGS += \
	-DUSE_SOUND_ALSA
MENUOBJS += \
	$(MENUOBJ)/linux/salsa.o
MENULIBS += -lasound
endif
ifeq ($(CONF_LIB_OSS),yes)
MENUCFLAGS += \
	-DUSE_SOUND_OSS
MENUOBJS += \
	$(MENUOBJ)/linux/soss.o
endif
ifeq ($(CONF_LIB_KRAW),yes)
MENUCFLAGS += \
	-DUSE_KEYBOARD_RAW
MENUOBJS += \
	$(MENUOBJ)/linux/kraw.o
endif
ifeq ($(CONF_LIB_JRAW),yes)
MENUCFLAGS += \
	-DUSE_JOYSTICK_RAW
MENUOBJS += \
	$(MENUOBJ)/linux/jraw.o
endif
ifeq ($(CONF_LIB_MRAW),yes)
MENUCFLAGS += \
	-DUSE_MOUSE_RAW
MENUOBJS += \
	$(MENUOBJ)/linux/mraw.o
endif
ifeq ($(CONF_LIB_KEVENT),yes)
MENUCFLAGS += \
	-DUSE_KEYBOARD_EVENT
MENUOBJS += \
	$(MENUOBJ)/linux/kevent.o
endif
ifeq ($(CONF_LIB_MEVENT),yes)
MENUCFLAGS += \
	-DUSE_MOUSE_EVENT
MENUOBJS += \
	$(MENUOBJ)/linux/mevent.o
endif
ifeq ($(CONF_LIB_JEVENT),yes)
MENUCFLAGS += \
	-DUSE_JOYSTICK_EVENT
MENUOBJS += \
	$(MENUOBJ)/linux/jevent.o
endif
ifneq (,$(findstring _EVENT,$(MENUCFLAGS)))
MENUOBJS += \
	$(MENUOBJ)/linux/event.o
endif
ifeq ($(CONF_LIB_SDL),yes)
MENUCFLAGS += \
	$(SDLCFLAGS) \
	-I$(srcdir)/advance/sdl \
	-DUSE_VIDEO_SDL \
	-DUSE_SOUND_SDL \
	-DUSE_KEYBOARD_SDL \
	-DUSE_MOUSE_SDL \
	-DUSE_JOYSTICK_SDL
MENULIBS += $(SDLLIBS)
MENUOBJDIRS += \
	$(MENUOBJ)/sdl
MENUOBJS += \
	$(MENUOBJ)/sdl/vsdl.o \
	$(MENUOBJ)/sdl/ssdl.o \
	$(MENUOBJ)/sdl/ksdl.o \
	$(MENUOBJ)/sdl/msdl.o \
	$(MENUOBJ)/sdl/jsdl.o
endif
ifeq ($(CONF_LIB_FREETYPE),yes)
MENUCFLAGS += \
	$(FREETYPECFLAGS) \
	-DUSE_FREETYPE
MENULIBS += $(FREETYPELIBS)
endif
endif

ifeq ($(CONF_SYSTEM),dos)
MENUCFLAGS += \
	-DUSE_ADV_SVGALIB_DOS \
	-I$(srcdir)/advance/dos \
	-I$(srcdir)/advance/card \
	-I$(srcdir)/alien/svgalib \
	-I$(srcdir)/alien/svgalib/clockchi \
	-I$(srcdir)/alien/svgalib/ramdac \
	-I$(srcdir)/alien/svgalib/drivers \
	-I$(srcdir)/alien/svgalib/svgados \
	-DUSE_VIDEO_SVGALINE -DUSE_VIDEO_VBELINE -DUSE_VIDEO_VGALINE -DUSE_VIDEO_VBE -DUSE_VIDEO_NONE \
	-DUSE_SOUND_SEAL -DUSE_SOUND_ALLEGRO -DUSE_SOUND_VSYNC -DUSE_SOUND_NONE -DUSE_SOUND_INT \
	-DUSE_KEYBOARD_ALLEGRO -DUSE_KEYBOARD_NONE \
	-DUSE_MOUSE_ALLEGRO -DUSE_MOUSE_NONE \
	-DUSE_JOYSTICK_ALLEGRO -DUSE_JOYSTICK_NONE \
	-DUSE_CHDIR_BEFORE_RUN
MENULDFLAGS += -Xlinker --wrap -Xlinker _mixer_init
MENUCFLAGS += -DUSE_CONFIG_ALLEGRO_WRAPPER
MENULDFLAGS += \
	-Xlinker --wrap -Xlinker get_config_string \
	-Xlinker --wrap -Xlinker get_config_int \
	-Xlinker --wrap -Xlinker set_config_string \
	-Xlinker --wrap -Xlinker set_config_int \
	-Xlinker --wrap -Xlinker get_config_id \
	-Xlinker --wrap -Xlinker set_config_id
MENULIBS += -lalleg -laudio
MENUOBJDIRS += \
	$(MENUOBJ)/dos
MENUOBJS += \
	$(MENUOBJ)/dos/file.o \
	$(MENUOBJ)/dos/target.o \
	$(MENUOBJ)/dos/os.o \
	$(MENUOBJ)/dos/vvgal.o \
	$(MENUOBJ)/dos/vvbe.o \
	$(MENUOBJ)/dos/vvbel.o \
	$(MENUOBJ)/dos/vsvgal.o \
	$(MENUOBJ)/dos/scrvbe.o \
	$(MENUOBJ)/dos/scrvga.o \
	$(MENUOBJ)/dos/salleg.o \
	$(MENUOBJ)/dos/sseal.o \
	$(MENUOBJ)/dos/svsync.o \
	$(MENUOBJ)/dos/malleg.o \
	$(MENUOBJ)/dos/kalleg.o \
	$(MENUOBJ)/dos/jalleg.o \
	$(MENUOBJ)/card/card.o \
	$(MENUOBJ)/dos/pci.o \
	$(MENUOBJ)/dos/pcimap.o \
	$(MENUOBJ)/dos/map.o \
	$(MENUOBJ)/card/board.o \
	$(MENUOBJ)/svgalib/svgalib.o \
	$(MENUOBJ)/svgalib/svgados/svgados.o \
	$(MENUOBJ)/svgalib/accel.o \
	$(MENUOBJ)/svgalib/vgaio.o \
	$(MENUOBJ)/svgalib/vgammvga.o \
	$(MENUOBJ)/svgalib/vgaregs.o \
	$(MENUOBJ)/svgalib/vgarelvg.o \
	$(MENUOBJ)/svgalib/drivers/apm.o \
	$(MENUOBJ)/svgalib/drivers/ark.o \
	$(MENUOBJ)/svgalib/drivers/banshee.o \
	$(MENUOBJ)/svgalib/drivers/et6000.o \
	$(MENUOBJ)/svgalib/drivers/g400.o \
	$(MENUOBJ)/svgalib/drivers/pm2.o \
	$(MENUOBJ)/svgalib/drivers/laguna.o \
	$(MENUOBJ)/svgalib/drivers/millenni.o \
	$(MENUOBJ)/svgalib/drivers/mx.o \
	$(MENUOBJ)/svgalib/drivers/nv3.o \
	$(MENUOBJ)/svgalib/drivers/nv319.o \
	$(MENUOBJ)/svgalib/drivers/r128.o \
	$(MENUOBJ)/svgalib/drivers/rage.o \
	$(MENUOBJ)/svgalib/drivers/s3.o \
	$(MENUOBJ)/svgalib/drivers/savage.o \
	$(MENUOBJ)/svgalib/drivers/savage18.o \
	$(MENUOBJ)/svgalib/drivers/sis.o \
	$(MENUOBJ)/svgalib/drivers/trident.o \
	$(MENUOBJ)/svgalib/drivers/renditio.o \
	$(MENUOBJ)/svgalib/drivers/unichrom.o \
	$(MENUOBJ)/svgalib/ramdac/ibmrgb52.o \
	$(MENUOBJ)/svgalib/ramdac/attdacs.o \
	$(MENUOBJ)/svgalib/ramdac/icw.o \
	$(MENUOBJ)/svgalib/ramdac/normal.o \
	$(MENUOBJ)/svgalib/ramdac/ramdac.o \
	$(MENUOBJ)/svgalib/ramdac/s3dacs.o \
	$(MENUOBJ)/svgalib/ramdac/sierra.o \
	$(MENUOBJ)/svgalib/ramdac/btdacs.o \
	$(MENUOBJ)/svgalib/ramdac/ics_gend.o \
	$(MENUOBJ)/svgalib/clockchi/icd2061a.o
MENUOBJDIRS += \
	$(MENUOBJ)/card \
	$(MENUOBJ)/svgalib \
	$(MENUOBJ)/svgalib/ramdac \
	$(MENUOBJ)/svgalib/clockchi \
	$(MENUOBJ)/svgalib/drivers \
	$(MENUOBJ)/svgalib/svgados
ifeq ($(CONF_LIB_FREETYPE),yes)
MENUCFLAGS += \
	$(FREETYPECFLAGS) \
	-DUSE_FREETYPE
MENULIBS += $(FREETYPELIBS)
endif
endif

ifeq ($(CONF_SYSTEM),windows)
MENUCFLAGS += \
	-I$(srcdir)/advance/windows \
	-DUSE_VIDEO_NONE -DUSE_VIDEO_RESTORE \
	-DUSE_SOUND_NONE \
	-DUSE_KEYBOARD_NONE \
	-DUSE_MOUSE_NONE \
	-DUSE_JOYSTICK_NONE \
	-DUSE_CHDIR_BEFORE_RUN \
	-DM_PI=3.1415927
MENUOBJDIRS += \
	$(MENUOBJ)/windows \
	$(MENUOBJ)/dos
MENUOBJS += \
	$(MENUOBJ)/dos/file.o \
	$(MENUOBJ)/windows/target.o \
	$(MENUOBJ)/lib/resource.o \
	$(MENUOBJ)/windows/os.o
ifeq ($(CONF_LIB_MCPN),yes)
MENUCFLAGS += \
	-DUSE_MOUSE_CPN
MENUOBJS += \
	$(MENUOBJ)/windows/mcpn.o
MENULIBS += -lsetupapi
endif
ifeq ($(CONF_LIB_MRAWINPUT),yes)
MENUCFLAGS += \
	-DUSE_MOUSE_RAWINPUT
MENUOBJS += \
	$(MENUOBJ)/windows/mraw.o
endif
ifeq ($(CONF_LIB_JLGRAWINPUT),yes)
MENUCFLAGS += \
	-DUSE_JOYSTICK_LGRAWINPUT
MENUOBJS += \
	$(MENUOBJ)/windows/jlgraw.o
endif
ifeq ($(CONF_LIB_SDL),yes)
MENUOBJDIRS += \
	$(MENUOBJ)/sdl
MENUCFLAGS += \
	$(SDLCFLAGS) \
	-I$(srcdir)/advance/sdl \
	-DUSE_VIDEO_SDL \
	-DUSE_SOUND_SDL \
	-DUSE_KEYBOARD_SDL \
	-DUSE_MOUSE_SDL \
	-DUSE_JOYSTICK_SDL
MENULIBS += $(SDLLIBS)
MENUOBJS += \
	$(MENUOBJ)/sdl/vsdl.o \
	$(MENUOBJ)/sdl/ssdl.o \
	$(MENUOBJ)/sdl/ksdl.o \
	$(MENUOBJ)/sdl/msdl.o \
	$(MENUOBJ)/sdl/jsdl.o
endif
ifeq ($(CONF_LIB_FREETYPE),yes)
MENUCFLAGS += \
	$(FREETYPECFLAGS) \
	-DUSE_FREETYPE
MENULIBS += $(FREETYPELIBS)
endif
endif

############################################################################
# expat

$(MENUOBJ)/libexpat.a: $(MENUOBJ)/alien/expat/xmlparse.o $(MENUOBJ)/alien/expat/xmlrole.o $(MENUOBJ)/alien/expat/xmltok.o
	$(ECHO) $@
	$(AR) crs $@ $^

ifeq ($(CONF_LIB_EXPAT),yes)
MENULIBS += -lexpat
else
CFLAGS += \
	-I$(srcdir)/alien/expat
MENUOBJDIRS += \
	$(MENUOBJ)/alien/expat
MENUOBJS += \
	$(MENUOBJ)/libexpat.a
endif

############################################################################
# zlib

$(MENUOBJ)/libz.a: $(MENUOBJ)/alien/zlib/adler32.o $(MENUOBJ)/alien/zlib/crc32.o $(MENUOBJ)/alien/zlib/deflate.o \
	$(MENUOBJ)/alien/zlib/inffast.o $(MENUOBJ)/alien/zlib/inflate.o \
	$(MENUOBJ)/alien/zlib/infback.o $(MENUOBJ)/alien/zlib/inftrees.o $(MENUOBJ)/alien/zlib/trees.o \
	$(MENUOBJ)/alien/zlib/zutil.o $(MENUOBJ)/alien/zlib/uncompr.o $(MENUOBJ)/alien/zlib/compress.o
	$(ECHO) $@
	$(AR) crs $@ $^

ifeq ($(CONF_LIB_ZLIB),yes)
MENULIBS += -lz
else
CFLAGS += \
	-I$(srcdir)/alien/zlib
MENUOBJDIRS += \
	$(MENUOBJ)/alien/zlib
MENUOBJS += \
	$(MENUOBJ)/libz.a
endif

############################################################################
# Threads for the clips

ifeq ($(CONF_LIB_PTHREAD),yes)
MENUCFLAGS += -DUSE_CLIP_THREAD
MENULIBS += -lpthread
endif

############################################################################
# MP4, with the H.264 video decoded by edge264

ifeq ($(CONF_LIB_H264),yes)
MENUCFLAGS += \
	-DUSE_MP4 \
	-I$(srcdir)/alien/edge264
MENUOBJDIRS += \
	$(MENUOBJ)/alien/edge264/src
MENUOBJS += \
	$(MENUOBJ)/lib/mp4.o \
	$(MENUOBJ)/lib/h264.o \
	$(MENUOBJ)/alien/edge264/src/edge264.o

# It's a single file including all the others.
# The unknown-warning-option is for clang, that doesn't have maybe-uninitialized.
EDGE264CFLAGS = \
	-I$(srcdir)/alien/edge264 \
	-std=gnu11 \
	-flax-vector-conversions \
	-Wno-unknown-warning-option \
	-Wno-override-init \
	-Wno-maybe-uninitialized \
	-Wno-parentheses \
	-Wno-missing-braces

# This rule must be before the generic one of the menu for the alien directory
$(MENUOBJ)/alien/edge264/%.o: $(srcdir)/alien/edge264/%.c
	$(ECHO) $@ $(MSG)
	$(CC) $(CFLAGS) $(EDGE264CFLAGS) -c $< -o $@
endif

############################################################################
# faad

ifeq ($(CONF_LIB_AAC),yes)
MENUCFLAGS += \
	-DUSE_AAC \
	-I$(srcdir)/alien/faad/include
MENUOBJDIRS += \
	$(MENUOBJ)/alien/faad/libfaad \
	$(MENUOBJ)/alien/faad/common
MENUOBJS += \
	$(MENUOBJ)/lib/aac.o \
	$(MENUOBJ)/alien/faad/libfaad/asc.o \
	$(MENUOBJ)/alien/faad/libfaad/bits.o \
	$(MENUOBJ)/alien/faad/libfaad/coupling.o \
	$(MENUOBJ)/alien/faad/libfaad/decoder.o \
	$(MENUOBJ)/alien/faad/libfaad/dequant.o \
	$(MENUOBJ)/alien/faad/libfaad/huffman.o \
	$(MENUOBJ)/alien/faad/libfaad/imdct.o \
	$(MENUOBJ)/alien/faad/libfaad/ps.o \
	$(MENUOBJ)/alien/faad/libfaad/sbr.o \
	$(MENUOBJ)/alien/faad/libfaad/sbr_dec_tables.o \
	$(MENUOBJ)/alien/faad/libfaad/stereo.o \
	$(MENUOBJ)/alien/faad/libfaad/syntax.o \
	$(MENUOBJ)/alien/faad/libfaad/tns.o \
	$(MENUOBJ)/alien/faad/common/fft.o \
	$(MENUOBJ)/alien/faad/common/sbr_tables.o \
	$(MENUOBJ)/alien/faad/common/sfb_tables.o

FAADCFLAGS = \
	-I$(srcdir)/alien/faad \
	-I$(srcdir)/alien/faad/include \
	-I$(srcdir)/alien/faad/common \
	-DCOMMON_PREFIX=faad_ \
	-std=gnu11 \
	-fno-math-errno

# This rule must be before the generic one of the menu for the alien directory
$(MENUOBJ)/alien/faad/%.o: $(srcdir)/alien/faad/%.c
	$(ECHO) $@ $(MSG)
	$(CC) $(CFLAGS) $(FAADCFLAGS) -c $< -o $@
endif

############################################################################
# menu

ifeq ($(CONF_MAP),yes)
MENULDFLAGS += -Xlinker -Map -Xlinker $(MENUOBJ)/advmenu.map
endif

$(MENUOBJ)/%.o: $(srcdir)/advance/%.cc
	$(ECHO) $@ $(MSG)
	$(CXX) $(CFLAGS) $(MENUCFLAGS) -c $< -o $@

$(MENUOBJ)/%.o: $(srcdir)/advance/%.c
	$(ECHO) $@ $(MSG)
	$(CC) $(CFLAGS) $(MENUCFLAGS) -c $< -o $@

$(MENUOBJ)/alien/%.o: $(srcdir)/alien/%.c
	$(ECHO) $@ $(MSG)
	$(CC) $(CFLAGS) $(MENUCFLAGS) -c $< -o $@

$(MENUOBJ)/%.o: $(srcdir)/advance/%.rc
	$(ECHO) $@ $(MSG)
	$(RC) $(RCFLAGS) -DADV_MENU $< -o $@

$(MENUOBJ):
	$(ECHO) $@
	$(MD) $@

$(sort $(MENUOBJDIRS)):
	$(ECHO) $@
	$(MD) $@

$(MENUOBJ)/advmenu$(EXE) : $(sort $(MENUOBJDIRS)) $(MENUOBJS)
	$(ECHO) $@ $(MSG)
	$(LDXX) $(MENUOBJS) $(MENULDFLAGS) $(OSLDFLAGS) $(LDFLAGS) $(MENULIBS) $(LIBS) -o $@
ifeq ($(CONF_PERF),yes)
	$(RM) advmenup$(EXE)
	$(LN_S) $@ advmenup$(EXE)
else ifeq ($(CONF_DEBUG),yes)
	$(RM) advmenud$(EXE)
	$(LN_S) $@ advmenud$(EXE)
else
	$(RM) advmenu$(EXE)
	$(LN_S) $@ advmenu$(EXE)
endif

############################################################################
# MENU dist

MENU_ROOT_SRC = \
	$(srcdir)/COPYING \
	$(CONF_SRC)

MENU_ADVANCE_SRC = \
	$(srcdir)/advance/advance.mak \
	$(srcdir)/advance/menu.mak \
	$(srcdir)/advance/v.mak \
	$(srcdir)/advance/cfg.mak \
	$(srcdir)/advance/d2.mak

MENU_CONTRIB_SRC = \
	$(wildcard $(srcdir)/contrib/*)

MENU_DOC_SRC = \
	$(srcdir)/doc/advdev.d \
	$(srcdir)/doc/advmenu.d \
	$(srcdir)/doc/build.d \
	$(srcdir)/doc/authors.d \
	$(srcdir)/doc/faq.d \
	$(srcdir)/doc/advv.d \
	$(srcdir)/doc/advcfg.d \
	$(srcdir)/doc/install.d \
	$(srcdir)/doc/carddos.d \
	$(srcdir)/doc/cardlinx.d \
	$(srcdir)/doc/advdev.txt \
	$(srcdir)/doc/advmenu.txt \
	$(srcdir)/doc/build.txt \
	$(srcdir)/doc/authors.txt \
	$(srcdir)/doc/faq.txt \
	$(srcdir)/doc/advv.txt \
	$(srcdir)/doc/advcfg.txt \
	$(srcdir)/doc/install.txt \
	$(srcdir)/doc/carddos.txt \
	$(srcdir)/doc/cardlinx.txt \
	$(srcdir)/doc/advdev.html \
	$(srcdir)/doc/advmenu.html \
	$(srcdir)/doc/build.html \
	$(srcdir)/doc/authors.html \
	$(srcdir)/doc/faq.html \
	$(srcdir)/doc/advv.html \
	$(srcdir)/doc/advcfg.html \
	$(srcdir)/doc/install.html \
	$(srcdir)/doc/carddos.html \
	$(srcdir)/doc/cardlinx.html \
	$(srcdir)/doc/advdev.1 \
	$(srcdir)/doc/advmenu.1 \
	$(srcdir)/doc/advv.1 \
	$(srcdir)/doc/advcfg.1 \

MENU_SUPPORT_SRC = \
	$(srcdir)/support/advmenuv.bat \
	$(srcdir)/support/advmenuc.bat \
	$(srcdir)/support/gamecontrollerdb.txt

MENU_DOC_BIN = \
	$(DOCOBJ)/advdev.txt \
	$(DOCOBJ)/advmenu.txt \
	$(DOCOBJ)/build.txt \
	$(DOCOBJ)/authors.txt \
	$(DOCOBJ)/faq.txt \
	$(DOCOBJ)/advv.txt \
	$(DOCOBJ)/advcfg.txt \
	$(DOCOBJ)/install.txt \
	$(DOCOBJ)/advdev.html \
	$(DOCOBJ)/advmenu.html \
	$(DOCOBJ)/build.html \
	$(DOCOBJ)/authors.html \
	$(DOCOBJ)/faq.html \
	$(DOCOBJ)/advv.html \
	$(DOCOBJ)/advcfg.html \
	$(DOCOBJ)/install.html
ifeq ($(CONF_SYSTEM),unix)
MENU_DOC_BIN += \
	$(DOCOBJ)/cardlinx.txt \
	$(DOCOBJ)/cardlinx.html
endif
ifeq ($(CONF_SYSTEM),dos)
MENU_DOC_BIN += \
	$(DOCOBJ)/carddos.txt \
	$(DOCOBJ)/carddos.html
endif

MENU_ROOT_BIN = \
	$(MENUOBJ)/advmenu$(EXE) \
	$(VOBJ)/advv$(EXE) \
	$(CFGOBJ)/advcfg$(EXE)
ifeq ($(CONF_SYSTEM),unix)
MENU_ROOT_BIN += \
	$(DOCOBJ)/advmenu.1 \
	$(DOCOBJ)/advdev.1 \
	$(DOCOBJ)/advv.1 \
	$(DOCOBJ)/advcfg.1 \
	$(srcdir)/support/gamecontrollerdb.txt
endif
ifeq ($(CONF_SYSTEM),dos)
MENU_ROOT_BIN += \
	$(srcdir)/support/cwsdpmi.exe \
	$(srcdir)/support/advmenuv.bat \
	$(srcdir)/support/advmenuc.bat
endif
ifeq ($(CONF_SYSTEM),windows)
MENU_ROOT_BIN += \
	$(srcdir)/support/advmenuv.bat \
	$(srcdir)/support/advmenuc.bat \
	$(srcdir)/support/gamecontrollerdb.txt
endif

MENU_DIST_FILE_SRC = advancemenu-$(VERSION)
MENU_DIST_FILE_BIN = advancemenu-$(VERSION)-$(BINARYTAG)
MENU_DIST_DIR_SRC = $(MENU_DIST_FILE_SRC)
MENU_DIST_DIR_BIN = $(MENU_DIST_FILE_BIN)

distmenu:
	mkdir $(MENU_DIST_DIR_SRC)
	cp $(MENU_ROOT_SRC) $(MENU_DIST_DIR_SRC)
	mkdir $(MENU_DIST_DIR_SRC)/doc
	cp $(MENU_DOC_SRC) $(MENU_DIST_DIR_SRC)/doc
	mkdir $(MENU_DIST_DIR_SRC)/support
	cp $(MENU_SUPPORT_SRC) $(MENU_DIST_DIR_SRC)/support
	mkdir $(MENU_DIST_DIR_SRC)/advance
	cp $(MENU_ADVANCE_SRC) $(MENU_DIST_DIR_SRC)/advance
	mkdir $(MENU_DIST_DIR_SRC)/advance/linux
	cp $(LINUX_SRC) $(MENU_DIST_DIR_SRC)/advance/linux
	mkdir $(MENU_DIST_DIR_SRC)/advance/dos
	cp $(DOS_SRC) $(MENU_DIST_DIR_SRC)/advance/dos
	mkdir $(MENU_DIST_DIR_SRC)/advance/windows
	cp $(WINDOWS_SRC) $(MENU_DIST_DIR_SRC)/advance/windows
	mkdir $(MENU_DIST_DIR_SRC)/advance/sdl
	cp $(SDL_SRC) $(MENU_DIST_DIR_SRC)/advance/sdl
	mkdir $(MENU_DIST_DIR_SRC)/advance/menu
	cp $(MENU_SRC) $(MENU_DIST_DIR_SRC)/advance/menu
	mkdir $(MENU_DIST_DIR_SRC)/advance/lib
	cp $(LIB_SRC) $(MENU_DIST_DIR_SRC)/advance/lib
	mkdir $(MENU_DIST_DIR_SRC)/advance/blit
	cp $(BLIT_SRC) $(MENU_DIST_DIR_SRC)/advance/blit
	mkdir $(MENU_DIST_DIR_SRC)/advance/card
	cp $(CARD_SRC) $(MENU_DIST_DIR_SRC)/advance/card
	mkdir $(MENU_DIST_DIR_SRC)/alien
	mkdir $(MENU_DIST_DIR_SRC)/alien/svgalib
	cp $(SVGALIB_SRC) $(MENU_DIST_DIR_SRC)/alien/svgalib
	mkdir $(MENU_DIST_DIR_SRC)/alien/svgalib/clockchi
	cp $(SVGALIBCLOCKCHI_SRC) $(MENU_DIST_DIR_SRC)/alien/svgalib/clockchi
	mkdir $(MENU_DIST_DIR_SRC)/alien/svgalib/ramdac
	cp $(SVGALIBRAMDAC_SRC) $(MENU_DIST_DIR_SRC)/alien/svgalib/ramdac
	mkdir $(MENU_DIST_DIR_SRC)/alien/svgalib/drivers
	cp $(SVGALIBDRIVERS_SRC) $(MENU_DIST_DIR_SRC)/alien/svgalib/drivers
	mkdir $(MENU_DIST_DIR_SRC)/alien/svgalib/svgados
	cp $(SVGALIBSVGADOS_SRC) $(MENU_DIST_DIR_SRC)/alien/svgalib/svgados
	mkdir $(MENU_DIST_DIR_SRC)/alien/minimp3
	cp $(MINIMP3_SRC) $(MENU_DIST_DIR_SRC)/alien/minimp3
	mkdir $(MENU_DIST_DIR_SRC)/advance/v
	cp $(V_SRC) $(MENU_DIST_DIR_SRC)/advance/v
	mkdir $(MENU_DIST_DIR_SRC)/advance/cfg
	cp $(CFG_SRC) $(MENU_DIST_DIR_SRC)/advance/cfg
	mkdir $(MENU_DIST_DIR_SRC)/advance/d2
	cp $(D2_SRC) $(MENU_DIST_DIR_SRC)/advance/d2
	mkdir $(MENU_DIST_DIR_SRC)/alien/expat
	cp $(EXPAT_SRC) $(MENU_DIST_DIR_SRC)/alien/expat
	mkdir $(MENU_DIST_DIR_SRC)/alien/xml
	cp $(srcdir)/alien/xml/xml.h $(MENU_DIST_DIR_SRC)/alien/xml
	cp -R $(srcdir)/alien/edge264 $(MENU_DIST_DIR_SRC)/alien
	cp -R $(srcdir)/alien/faad $(MENU_DIST_DIR_SRC)/alien
	mkdir $(MENU_DIST_DIR_SRC)/alien/zlib
	cp $(ZLIB_SRC) $(MENU_DIST_DIR_SRC)/alien/zlib
	mkdir $(MENU_DIST_DIR_SRC)/contrib
	cp -R $(MENU_CONTRIB_SRC) $(MENU_DIST_DIR_SRC)/contrib
	rm -f $(MENU_DIST_FILE_SRC).tar.gz
	tar cfzo $(MENU_DIST_FILE_SRC).tar.gz $(MENU_DIST_DIR_SRC)
	rm -r $(MENU_DIST_DIR_SRC)

distmenubin: $(MENU_ROOT_BIN) $(MENU_DOC_BIN)
	mkdir $(MENU_DIST_DIR_BIN)
ifeq ($(CONF_SYSTEM),unix)
	cp $(srcdir)/COPYING $(MENU_DIST_DIR_BIN)/COPYING
else
	cp $(srcdir)/COPYING $(MENU_DIST_DIR_BIN)/copying.txt
endif
	cp $(MENU_ROOT_BIN) $(MENU_DIST_DIR_BIN)
	mkdir $(MENU_DIST_DIR_BIN)/doc
	cp $(MENU_DOC_BIN) $(MENU_DIST_DIR_BIN)/doc
	mkdir $(MENU_DIST_DIR_BIN)/contrib
	cp -R $(MENU_CONTRIB_SRC) $(MENU_DIST_DIR_BIN)/contrib
ifeq ($(CONF_SYSTEM),unix)
	rm -f $(MENU_DIST_FILE_BIN).tar.gz
	tar cfzo $(MENU_DIST_FILE_BIN).tar.gz $(MENU_DIST_DIR_BIN)
else
	rm -f $(MENU_DIST_FILE_BIN).zip
	find $(MENU_DIST_DIR_BIN) \( -name "*.txt" \) -type f -exec unix2dos {} \;
	cd $(MENU_DIST_DIR_BIN) && zip -r ../$(MENU_DIST_FILE_BIN).zip *
endif
	rm -r $(MENU_DIST_DIR_BIN)

