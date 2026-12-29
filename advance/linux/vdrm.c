/*
 * This file is part of the Advance project.
 *
 * Copyright (C) 2026 Andrea Mazzoleni
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
 *
 * In addition, as a special exception, Andrea Mazzoleni
 * gives permission to link the code of this program with
 * the MAME library (or with modified versions of MAME that use the
 * same license as MAME), and distribute linked combinations including
 * the two.  You must obey the GNU General Public License in all
 * respects for all of the code used other than MAME.  If you modify
 * this file, you may extend this exception to your version of the
 * file, but you are not obligated to do so.  If you do not wish to
 * do so, delete this exception statement from your version.
 */

/**
 * Atomic DRM/KMS video on an active Linux console display.
 */

#include "portable.h"

#include "vdrm.h"
#include "error.h"
#include "log.h"
#include "oslinux.h"
#include "snstring.h"
#include "target.h"
#include "video.h"

#include <sys/mman.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <drm_fourcc.h>
#ifdef USE_VIDEO_DRM_GL
#include <poll.h>
#include <gbm.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#endif

/** Fraction enable bit of the clock control register of the Raspberry Pi. */
#define CM_FRAC (1U << 9)

static adv_device DEVICE[] = {
	{ "auto", -1, "Linux DRM/KMS video" },
	{ 0, 0, 0 }
};

static struct {
	int hdmi_pclock_low;
	int dpi_pclock_low;
	adv_bool nearest;
} drm_option = { 0, 0, 0 };

static const struct {
	unsigned index;
	unsigned flag;
	uint32_t fourcc;
} formats[] = {
	{ MODE_FLAGS_INDEX_BGR15, VIDEO_DRIVER_FLAGS_MODE_BGR15, DRM_FORMAT_XRGB1555 },
	{ MODE_FLAGS_INDEX_BGR16, VIDEO_DRIVER_FLAGS_MODE_BGR16, DRM_FORMAT_RGB565 },
	{ MODE_FLAGS_INDEX_BGR24, VIDEO_DRIVER_FLAGS_MODE_BGR24, DRM_FORMAT_RGB888 },
	{ MODE_FLAGS_INDEX_BGR32, VIDEO_DRIVER_FLAGS_MODE_BGR32, DRM_FORMAT_XRGB8888 }
};

enum {
	PLANE_FB, PLANE_CRTC,
	SRC_X, SRC_Y, SRC_W, SRC_H,
	DEST_X, DEST_Y, DEST_W, DEST_H,
	FILTER_ID, PROP_COUNT
};

static const char* const plane_names[PROP_COUNT] = {
	"FB_ID", "CRTC_ID",
	"SRC_X", "SRC_Y", "SRC_W", "SRC_H",
	"CRTC_X", "CRTC_Y", "CRTC_W", "CRTC_H",
	"SCALING_FILTER"
};

struct drm_plane {
	uint32_t id;
	uint32_t prop[PROP_COUNT];
	uint64_t saved[PROP_COUNT];
	unsigned formats;
	int filter;
};

/**
 * Restore request in the raw form of DRM_IOCTL_MODE_ATOMIC.
 * It holds the MODE_ID and ACTIVE of the CRTC, the CRTC_ID of the connector
 * and up to three planes, and it's committed without libdrm to be usable
 * also from a signal handler.
 */
struct drm_restore {
	uint32_t objs[5];
	uint32_t count_props[5];
	uint32_t props[3 + 3 * PROP_COUNT];
	uint64_t values[3 + 3 * PROP_COUNT];
	unsigned count_objs;
	unsigned count;
	uint32_t blob; /**< Original mode. */
};

struct drm_buffer {
	uint32_t handle;
	uint32_t fb;
	uint32_t pitch;
	size_t size;
	unsigned char* map;
};

static struct {
	int fd;
	unsigned flags;
	unsigned pipe;
	uint32_t crtc;
	uint32_t mode_id;
	uint32_t active_id;
	uint32_t connector; /**< Selected connector. */
	uint32_t connector_crtc_id; /**< CRTC_ID property of the connector. */
	drmModeModeInfo native;
	unsigned mm_width; /**< Physical size of the display, 0 if unknown. */
	unsigned mm_height;
	unsigned pclock_low;
	adv_bool dpi; /**< The display is on a DPI encoder. */
	adv_bool dpi_valid; /**< The DPI clock of the current mode was read. */
	unsigned dpi_requested; /**< DPI pixel clock requested. */
	unsigned dpi_rate; /**< DPI pixel clock set by the kernel. */
	double dpi_divider; /**< Divider of the DPI clock source. */
	adv_bool dpi_fractional; /**< The DPI clock divider is fractional. */
	unsigned overlay_size;
	adv_bool released;
	adv_bool async_flip;
	drmModeAtomicReq* flip;

	struct drm_plane* planes;
	unsigned count;
	struct drm_plane* current;
	struct drm_restore restore;

	struct drm_buffer page[2];
	unsigned front;
	unsigned width;
	unsigned height;
	unsigned index;
} drm_state = { .fd = -1 };

#ifdef USE_VIDEO_DRM_GL
/** OpenGL output requested for the next modes. */
static adv_bool drm_gl_requested;

/** If OpenGL ES 2.0 can be used, when OpenGL ES 3.0 is not available. */
static adv_bool drm_gl_es2;

/** Check if an OpenGL renderer can be used. */
static adv_bool (*drm_gl_accept)(const char* renderer);

/** OpenGL output of the current mode, all 0 if not active. */
static struct {
	struct gbm_device* gbm;
	struct gbm_surface* gbm_surface;
	struct gbm_bo* front; /**< Displayed buffer, 0 before the first flip. */
	struct gbm_bo* pending; /**< Buffer of the flip in progress, 0 if completed. */
	EGLDisplay display;
	EGLContext context;
	EGLSurface surface;
	adv_bool fresh; /**< No frame drawn yet with the context. */
	adv_bool frame; /**< The context is current in the thread that draws. */
} drm_gl;
#endif

static const char* drm_filter_name(void)
{
	return drm_option.nearest ? "nearest" : "default";
}

static void drm_reg(adv_conf* context)
{
}

static adv_error drm_load(adv_conf* context)
{
	drm_option.hdmi_pclock_low = conf_int_get_default(context, "device_hdmi_pclock_low");
	drm_option.dpi_pclock_low = conf_int_get_default(context, "device_dpi_pclock_low");
	/* the kernel has only the nearest filter, and the default one of the hardware, usually smooth */
	drm_option.nearest = conf_int_get_default(context, "device_video_filter") != adv_video_filter_linear;
	return 0;
}

/**
 * Name of a connector like the kernel reports it, for example HDMI-A-1.
 */
static void drm_connector_name(const drmModeConnector* conn, char* buffer, size_t size)
{
	/* older libdrm versions lack drmModeGetConnectorTypeName() */
	static const char* const names[] = {
		"Unknown", "VGA", "DVI-I", "DVI-D", "DVI-A", "Composite", "SVIDEO",
		"LVDS", "Component", "DIN", "DP", "HDMI-A", "HDMI-B", "TV", "eDP",
		"Virtual", "DSI", "DPI", "Writeback", "SPI", "USB"
	};
	unsigned type = conn->connector_type;

	snprintf(buffer, size, "%s-%u", type < sizeof(names) / sizeof(names[0]) ? names[type] : "Unknown", conn->connector_type_id);
}

static void drm_log_connector(const drmModeConnector* conn)
{
	char name[32];

	drm_connector_name(conn, name, sizeof(name));
	log_std(("video:drm: connector %u %s %s encoder %u modes %d size %ux%u mm\n",
		conn->connector_id, name,
		conn->connection == DRM_MODE_CONNECTED ? "connected" : conn->connection == DRM_MODE_DISCONNECTED ? "disconnected" : "unknown",
		conn->encoder_id, conn->count_modes, conn->mmWidth, conn->mmHeight));
}

static void drm_log_mode(const char* label, const drmModeModeInfo* m)
{
	double hclock = m->clock * 1000.0 / m->htotal;
	double vclock = hclock / m->vtotal;

	if (m->flags & DRM_MODE_FLAG_INTERLACE)
		vclock *= 2;
	if (m->flags & DRM_MODE_FLAG_DBLSCAN)
		vclock /= 2;
	if (m->vscan > 1)
		vclock /= m->vscan;
	log_std_modeline_c((label, m->clock * 1000,
		m->hdisplay, m->hsync_start, m->hsync_end, m->htotal,
		m->vdisplay, m->vsync_start, m->vsync_end, m->vtotal,
		m->flags & DRM_MODE_FLAG_NHSYNC, m->flags & DRM_MODE_FLAG_NVSYNC,
		m->flags & DRM_MODE_FLAG_DBLSCAN, m->flags & DRM_MODE_FLAG_INTERLACE));
	log_std(("video:drm: nominal hclock %.3f kHz vclock %.3f Hz\n", hclock / 1000, vclock));
}

static void drm_log_plane(const struct drm_plane* p)
{
	char list[64] = { 0 };
	unsigned i;

	for (i = 0; i < sizeof(formats) / sizeof(formats[0]); ++i)
		if (p->formats & formats[i].flag)
			sncatf(list, sizeof(list), " %s", index_name(formats[i].index));
	log_std(("video:drm: %s plane %u fb %" PRIu64 " filter %s formats%s\n",
		p == drm_state.planes ? "primary" : "overlay", p->id, p->saved[PLANE_FB],
		p->filter < 0 ? "unchanged" : drm_filter_name(), *list ? list : " none"));
}

/**
 * Read the plane's atomic properties once. Keep the active primary first
 * and try idle overlays when the primary cannot scale or be positioned.
 */
static int drm_plane_read(struct drm_plane* p, drmModePlane* plane)
{
	drmModeObjectProperties* props;
	unsigned i, j;
	int type = -1;

	props = drmModeObjectGetProperties(drm_state.fd, plane->plane_id, DRM_MODE_OBJECT_PLANE);
	if (!props) {
		log_std(("WARNING:video:drm: cannot read properties of plane %u: %s\n", plane->plane_id, strerror(errno)));
		return -1;
	}

	p->id = plane->plane_id;
	p->filter = -1;
	for (i = 0; i < props->count_props; ++i) {
		drmModePropertyRes* prop = drmModeGetProperty(drm_state.fd, props->props[i]);
		if (!prop) {
			log_std(("WARNING:video:drm: cannot read property %u of plane %u: %s\n", props->props[i], p->id, strerror(errno)));
			continue;
		}

		if (strcmp(prop->name, "type") == 0)
			type = props->prop_values[i];

		for (j = 0; j < PROP_COUNT; ++j) {
			if (strcmp(prop->name, plane_names[j]) == 0) {
				p->prop[j] = prop->prop_id;
				p->saved[j] = props->prop_values[i];
				if (j == FILTER_ID) {
					const char* name = drm_option.nearest ? "Nearest Neighbor" : "Default";
					int k;
					for (k = 0; k < prop->count_enums; ++k)
						if (strcmp(prop->enums[k].name, name) == 0)
							p->filter = prop->enums[k].value;
				}
				break;
			}
		}
		drmModeFreeProperty(prop);
	}
	drmModeFreeObjectProperties(props);

	if (type < 0) {
		log_std(("video:drm: skip plane %u, missing property type\n", p->id));
		return -1;
	}
	for (i = 0; i < FILTER_ID; ++i)
		if (!p->prop[i]) {
			log_std(("video:drm: skip plane %u, missing property %s\n", p->id, plane_names[i]));
			return -1;
		}

	for (i = 0; i < plane->count_formats; ++i)
		for (j = 0; j < sizeof(formats) / sizeof(formats[0]); ++j)
			if (plane->formats[i] == formats[j].fourcc)
				p->formats |= formats[j].flag;

	return type;
}

static int drm_planes_get(const char** reason)
{
	drmModePlaneRes* res = drmModeGetPlaneResources(drm_state.fd);
	unsigned i;

	if (!res) {
		log_std(("ERROR:video:drm: cannot enumerate planes for crtc %u: %s\n", drm_state.crtc, strerror(errno)));
		*reason = "Cannot read the display planes.";
		return -1;
	}

	drm_state.planes = calloc(res->count_planes + 1, sizeof(struct drm_plane));
	if (!drm_state.planes) {
		log_std(("ERROR:video:drm: cannot allocate storage for %u planes\n", res->count_planes + 1));
		*reason = "Not enough memory to list the display planes.";
		drmModeFreePlaneResources(res);
		return -1;
	}

	drm_state.count = 1;
	for (i = 0; i < res->count_planes; ++i) {
		drmModePlane* plane = drmModeGetPlane(drm_state.fd, res->planes[i]);
		if (!plane) {
			log_std(("WARNING:video:drm: cannot read plane %u: %s\n", res->planes[i], strerror(errno)));
			continue;
		}
		if ((plane->possible_crtcs & (1U << drm_state.pipe)) && (!plane->crtc_id || plane->crtc_id == drm_state.crtc)) {
			struct drm_plane p = { 0 };
			int type = drm_plane_read(&p, plane);
			if (type == DRM_PLANE_TYPE_PRIMARY && plane->crtc_id == drm_state.crtc)
				drm_state.planes[0] = p;
			else if (type == DRM_PLANE_TYPE_OVERLAY && !plane->crtc_id && p.formats)
				drm_state.planes[drm_state.count++] = p;
		}
		drmModeFreePlane(plane);
	}
	drmModeFreePlaneResources(res);

	if (!drm_state.planes[0].saved[PLANE_FB]) {
		log_std(("video:drm: skip crtc %u, no active primary framebuffer\n", drm_state.crtc));
		*reason = "No usable primary plane with an active framebuffer.";
		return -1;
	}
	for (i = 0; i < drm_state.count; ++i) {
		drm_state.flags |= drm_state.planes[i].formats;
		drm_log_plane(&drm_state.planes[i]);
	}

	if (!drm_state.flags) {
		log_std(("video:drm: skip crtc %u, no compatible RGB formats\n", drm_state.crtc));
		*reason = "No available display plane supports a compatible RGB format.";
		return -1;
	}
	return 0;
}

static uint32_t drm_object_property(uint32_t object, uint32_t type, const char* name)
{
	drmModeObjectProperties* props;
	unsigned i;
	uint32_t id = 0;

	props = drmModeObjectGetProperties(drm_state.fd, object, type);
	if (!props) {
		log_std(("WARNING:video:drm: cannot read properties of object %u: %s\n", object, strerror(errno)));
		return 0;
	}
	for (i = 0; i < props->count_props && !id; ++i) {
		drmModePropertyRes* prop = drmModeGetProperty(drm_state.fd, props->props[i]);
		if (prop) {
			if (strcmp(prop->name, name) == 0)
				id = prop->prop_id;
			drmModeFreeProperty(prop);
		} else {
			log_std(("WARNING:video:drm: cannot read property %u of object %u: %s\n", props->props[i], object, strerror(errno)));
		}
	}
	drmModeFreeObjectProperties(props);
	if (!id)
		log_std(("video:drm: skip object %u, missing property %s\n", object, name));
	return id;
}

static int drm_connector_get(drmModeRes* res, drmModeConnector* conn, const char** reason)
{
	drmModeEncoder* enc;
	drmModeCrtc* crtc;
	adv_bool dpi;
	int i;

	drm_log_connector(conn);
	/*
	 * Outputs without DDC, such as the dumb VGA bridge of a VGA666 DPI adapter,
	 * report an unknown state also when the console drives them.
	 */
	if (conn->connection == DRM_MODE_DISCONNECTED)
		return -1;
	/*
	 * An inactive connected output must not hide a failure on an active output.
	 * An inactive unknown output is ignored, as it may have nothing attached.
	 */
	if (conn->connection == DRM_MODE_CONNECTED && !*reason)
		*reason = "No active display. Enable the connected display before starting Advance.";
	if (!conn->encoder_id) {
		log_std(("video:drm: skip connector %u, no active encoder\n", conn->connector_id));
		return -1;
	}
	enc = drmModeGetEncoder(drm_state.fd, conn->encoder_id);
	if (!enc) {
		log_std(("WARNING:video:drm: cannot read encoder %u: %s\n", conn->encoder_id, strerror(errno)));
		*reason = "Cannot read the display encoder.";
		return -1;
	}
	drm_state.crtc = enc->crtc_id;
	/*
	 * A VGA DAC on the DPI interface, such as the VGA666 adapter, is a bridge
	 * that reports a VGA connector, but the clock limit is the one of the DPI
	 * encoder that drives it.
	 */
	dpi = enc->encoder_type == DRM_MODE_ENCODER_DPI || conn->connector_type == DRM_MODE_CONNECTOR_DPI;
	drm_state.dpi = dpi;
	drmModeFreeEncoder(enc);

	for (i = 0; i < res->count_crtcs; ++i)
		if (res->crtcs[i] == drm_state.crtc)
			break;
	if (i == res->count_crtcs) {
		log_std(("video:drm: skip encoder %u, crtc %u unavailable\n", conn->encoder_id, drm_state.crtc));
		return -1;
	}
	drm_state.pipe = i;
	crtc = drmModeGetCrtc(drm_state.fd, drm_state.crtc);
	if (!crtc) {
		log_std(("WARNING:video:drm: cannot read crtc %u: %s\n", drm_state.crtc, strerror(errno)));
		*reason = "Cannot read the display controller.";
		return -1;
	}
	if (!crtc->mode_valid) {
		log_std(("video:drm: skip crtc %u, no active mode\n", drm_state.crtc));
		drmModeFreeCrtc(crtc);
		return -1;
	}
	drm_state.native = crtc->mode;
	drmModeFreeCrtc(crtc);
	drm_state.mm_width = conn->mmWidth;
	drm_state.mm_height = conn->mmHeight;

	drm_state.mode_id = drm_object_property(drm_state.crtc, DRM_MODE_OBJECT_CRTC, "MODE_ID");
	drm_state.active_id = drm_object_property(drm_state.crtc, DRM_MODE_OBJECT_CRTC, "ACTIVE");
	drm_state.connector = conn->connector_id;
	drm_state.connector_crtc_id = drm_object_property(conn->connector_id, DRM_MODE_OBJECT_CONNECTOR, "CRTC_ID");
	if (!drm_state.mode_id || !drm_state.active_id || !drm_state.connector_crtc_id) {
		*reason = "Cannot read the MODE_ID, ACTIVE and CRTC_ID properties of the active display.";
		return -1;
	}
	if (drm_planes_get(reason) != 0) {
		free(drm_state.planes);
		drm_state.planes = 0;
		return -1;
	}

	if (dpi && drm_option.dpi_pclock_low > 0)
		drm_state.pclock_low = drm_option.dpi_pclock_low;
	if ((conn->connector_type == DRM_MODE_CONNECTOR_HDMIA || conn->connector_type == DRM_MODE_CONNECTOR_HDMIB)
		&& drm_option.hdmi_pclock_low > 0)
		drm_state.pclock_low = drm_option.hdmi_pclock_low;
	log_std(("video:drm: connector %u crtc %u pipe %u primary %u native %ux%u minimum clock %u Hz\n",
		conn->connector_id, drm_state.crtc, drm_state.pipe, drm_state.planes[0].id,
		drm_state.native.hdisplay, drm_state.native.vdisplay, drm_state.pclock_low));
	drm_log_mode("video:drm: native modeline", &drm_state.native);
	return 0;
}

static void drm_card_close(void)
{
	if (close(drm_state.fd) != 0)
		log_std(("ERROR:video:drm: cannot close card fd %d: %s\n", drm_state.fd, strerror(errno)));
	drm_state.fd = -1;
}

/**
 * Return 1 only for cards that cannot drive a display with this driver
 * or that have no display attached.
 * A busy or inactive display must report its error instead of silently
 * switching to another card.
 */
static int drm_card_get(const char* path, const char* connector, char* skipped, size_t size)
{
	uint64_t dumb;
	drmVersionPtr version;
	drmModeRes* res;
	const char* reason = 0;
	char missing[128];
	adv_bool found = 0;
	int i;
	int ret = -1;

	log_std(("video:drm: probing %s\n", path));
	drm_state.fd = open(path, O_RDWR | O_CLOEXEC);
	if (drm_state.fd < 0) {
		error_set("Cannot open %s for reading and writing: %s.\n", path, strerror(errno));
		return -1;
	}

	version = drmGetVersion(drm_state.fd);
	if (version) {
		log_std(("video:drm: driver %s %d.%d.%d\n", version->name, version->version_major, version->version_minor, version->version_patchlevel));
		drmFreeVersion(version);
	} else {
		log_std(("WARNING:video:drm: cannot read driver version for %s: %s\n", path, strerror(errno)));
	}

	/* render-only devices such as V3D can also expose a primary node */
	if (drmGetCap(drm_state.fd, DRM_CAP_DUMB_BUFFER, &dumb) != 0) {
		if (errno != EINVAL && errno != EOPNOTSUPP && errno != ENOTTY) {
			error_set("Cannot query dumb buffer support on %s: %s.\n", path, strerror(errno));
			goto err;
		}
		reason = "No KMS dumb buffer support. Select a display device with DRMDEVICE.";
		goto skip;
	}
	if (!dumb) {
		reason = "The driver does not support DRM dumb buffers.";
		goto skip;
	}
	if (drmSetClientCap(drm_state.fd, DRM_CLIENT_CAP_ATOMIC, 1) != 0) {
		if (errno != EINVAL && errno != EOPNOTSUPP && errno != ENOTTY) {
			error_set("Cannot enable atomic KMS on %s: %s.\n", path, strerror(errno));
			goto err;
		}
		reason = "The driver does not support atomic KMS.";
		goto skip;
	}

	res = drmModeGetResources(drm_state.fd);
	if (!res) {
		error_set("Cannot read display resources on %s: %s.\n", path, strerror(errno));
		goto err;
	}
	log_std(("video:drm: %d connectors, %d encoders, %d crtcs, framebuffer limits %ux%u to %ux%u\n",
		res->count_connectors, res->count_encoders, res->count_crtcs,
		res->min_width, res->min_height, res->max_width, res->max_height));
	if (!res->count_crtcs || !res->count_connectors) {
		drmModeFreeResources(res);
		reason = "No display controllers or connectors available.";
		goto skip;
	}
	for (i = 0; i < res->count_connectors; ++i) {
		drmModeConnector* conn = drmModeGetConnectorCurrent(drm_state.fd, res->connectors[i]);
		if (conn && connector) {
			char name[32];
			drm_connector_name(conn, name, sizeof(name));
			if (strcmp(name, connector) != 0) {
				log_std(("video:drm: skip connector %u %s, DRMCONNECTOR is %s\n", conn->connector_id, name, connector));
				drmModeFreeConnector(conn);
				continue;
			}
			found = 1;
		}
		if (conn) {
			ret = drm_connector_get(res, conn, &reason);
			drmModeFreeConnector(conn);
			if (ret == 0)
				break;
		} else {
			log_std(("WARNING:video:drm: cannot read connector %u: %s\n", res->connectors[i], strerror(errno)));
			if (!reason)
				reason = "Cannot read the display connector state.";
		}
	}
	drmModeFreeResources(res);
	if (ret == 0) {
		/*
		 * Reading the display state doesn't need DRM master, so a busy card
		 * is checked only after it, and a card without the connector
		 * selected by DRMCONNECTOR is skipped like a free one.
		 */
		if (!drmIsMaster(drm_state.fd)) {
			free(drm_state.planes);
			drm_state.planes = 0;
			error_set("Cannot acquire DRM master on %s. Close the desktop or other program controlling the display.\n", path);
			ret = -1;
			goto err;
		}
		log_std(("video:drm: using %s\n", path));
		return 0;
	}
	/* a card without the selected connector must not stop the search before the card that has it */
	if (connector && !found) {
		snprintf(missing, sizeof(missing), "No connector %s. Check the names in the log.", connector);
		reason = missing;
		goto skip;
	}
	/* a card without displays must not stop the search before the card driving the monitor */
	if (!reason) {
		reason = "No connected display. Check the monitor and cable.";
		goto skip;
	}
	error_set("%s: %s\n", path, reason);
	goto err;

skip:
	log_std(("video:drm: skipping %s: %s\n", path, reason));
	sncatf(skipped, size, "%s: %s\n", path, reason);
	ret = 1;
err:
	drm_card_close();
	return ret;
}

static adv_error drm_init(int id, adv_output output, unsigned overlay_size, adv_cursor cursor)
{
	const char* path = getenv("DRMDEVICE");
	const char* connector = getenv("DRMCONNECTOR");
	char skipped[1024] = { 0 };
	int ret = 1;

	if (connector && !*connector)
		connector = 0;
	log_std(("video:drm: drm_init() DRMDEVICE %s DRMCONNECTOR %s\n", path && *path ? path : "auto", connector ? connector : "auto"));
	log_std(("video:drm: device_hdmi_pclock_low %d device_dpi_pclock_low %d\n", drm_option.hdmi_pclock_low, drm_option.dpi_pclock_low));
	log_std(("video:drm: filter %s device_video_overlaysize %u\n", drm_filter_name(), overlay_size));
	if (target_wm() || getenv("WAYLAND_DISPLAY")) {
		error_set("DRM/KMS requires a Linux console. Exit the desktop before starting Advance.\n");
		return -1;
	}
	if (output == adv_output_window) {
		error_set("DRM/KMS does not support windowed output. Set device_video_output to overlay or fullscreen.\n");
		return -1;
	}

	memset(&drm_state, 0, sizeof(drm_state));
	drm_state.fd = -1;
	if (path && *path) {
		ret = drm_card_get(path, connector, skipped, sizeof(skipped));
	} else {
		drmDevicePtr devices[DRM_MAX_MINOR];
		int count, i;

		count = drmGetDevices2(0, devices, DRM_MAX_MINOR);
		if (count < 0) {
			error_set("Cannot enumerate DRM devices in /dev/dri: %s.\n", strerror(-count));
			return -1;
		}
		/* libdrm counts also the devices that do not fit in the array */
		if (count > DRM_MAX_MINOR)
			count = DRM_MAX_MINOR;
		for (i = 0; i < count; ++i) {
			if (!(devices[i]->available_nodes & (1 << DRM_NODE_PRIMARY)))
				continue;
			ret = drm_card_get(devices[i]->nodes[DRM_NODE_PRIMARY], connector, skipped, sizeof(skipped));
			if (ret <= 0)
				break;
		}
		drmFreeDevices(devices, count);
	}
	/* report skipped cards only when none supports the required features */
	if (ret > 0)
		error_set("%s", *skipped ? skipped : "No DRM card found in /dev/dri. Check that the KMS driver is loaded.\n");
	if (ret != 0)
		return -1;

#ifdef DRM_CAP_ATOMIC_ASYNC_PAGE_FLIP
	{
		uint64_t async;
		if (drmGetCap(drm_state.fd, DRM_CAP_ATOMIC_ASYNC_PAGE_FLIP, &async) == 0)
			drm_state.async_flip = async != 0;
		else
			log_std(("video:drm: cannot query atomic async flip support: %s, using synchronized flips\n", strerror(errno)));
	}
#endif
	drm_state.overlay_size = overlay_size;
	target_size_set(drm_state.native.hdisplay, drm_state.native.vdisplay);
	/*
	 * The pixels of the console mode may not be square, like 720x480 on a 4/3 TV.
	 * The physical size comes from the EDID, a CRT without it reports 0.
	 */
	if (drm_state.mm_width && drm_state.mm_height)
		target_aspect_set(drm_state.mm_width, drm_state.mm_height);
	if (output == adv_output_auto || output == adv_output_overlay)
		drm_state.flags |= VIDEO_DRIVER_FLAGS_OUTPUT_OVERLAY;
	if (output == adv_output_auto || output == adv_output_fullscreen)
		drm_state.flags |= VIDEO_DRIVER_FLAGS_OUTPUT_FULLSCREEN | VIDEO_DRIVER_FLAGS_PROGRAMMABLE_ALL;
	log_std(("video:drm: output%s%s, atomic async flip %s\n",
		drm_state.flags & VIDEO_DRIVER_FLAGS_OUTPUT_OVERLAY ? " overlay" : "",
		drm_state.flags & VIDEO_DRIVER_FLAGS_OUTPUT_FULLSCREEN ? " fullscreen" : "",
		drm_state.async_flip ? "available" : "unavailable"));
	return 0;
}

int os_internal_drm_is_video_active(void)
{
	return drm_state.fd >= 0;
}

static unsigned drm_flags(void)
{
	return drm_state.flags;
}

static void drm_buffer_free(struct drm_buffer* b)
{
	if (b->map && munmap(b->map, b->size) != 0)
		log_std(("ERROR:video:drm: munmap fb %u failed: %s\n", b->fb, strerror(errno)));
	if (b->fb && drmModeRmFB(drm_state.fd, b->fb) != 0)
		log_std(("ERROR:video:drm: removing fb %u failed: %s\n", b->fb, strerror(errno)));
	if (b->handle) {
		struct drm_mode_destroy_dumb destroy = { 0 };
		destroy.handle = b->handle;
		if (drmIoctl(drm_state.fd, DRM_IOCTL_MODE_DESTROY_DUMB, &destroy) != 0)
			log_std(("ERROR:video:drm: destroying buffer %u failed: %s\n", b->handle, strerror(errno)));
	}
	memset(b, 0, sizeof(*b));
}

static int drm_buffer_new(struct drm_buffer* b, const drm_video_mode* mode, uint32_t fourcc, adv_bool map)
{
	struct drm_mode_create_dumb create = { 0 };
	struct drm_mode_map_dumb mapping = { 0 };
	uint32_t handles[4] = { 0 }, pitches[4] = { 0 }, offsets[4] = { 0 };
	const char* operation = "CREATE_DUMB";
	void* ptr;

	create.width = mode->crtc.hde;
	create.height = mode->crtc.vde;
	create.bpp = index_bytes_per_pixel(mode->index) * 8;
	if (drmIoctl(drm_state.fd, DRM_IOCTL_MODE_CREATE_DUMB, &create) != 0)
		goto err;
	b->handle = handles[0] = create.handle;
	b->pitch = pitches[0] = create.pitch;
	/* update.c uses unsigned byte offsets across both pages */
	if (create.size > UINT_MAX / 2) {
		errno = EOVERFLOW;
		goto err;
	}
	b->size = create.size;

	operation = "ADDFB2";
	if (drmModeAddFB2(drm_state.fd, create.width, create.height, fourcc, handles, pitches, offsets, &b->fb, 0) != 0)
		goto err;

	/* candidate modes need a real framebuffer for TEST_ONLY but no CPU mapping */
	if (map) {
		operation = "MAP_DUMB";
		mapping.handle = b->handle;
		if (drmIoctl(drm_state.fd, DRM_IOCTL_MODE_MAP_DUMB, &mapping) != 0)
			goto err;
		operation = "mmap";
		ptr = mmap(0, b->size, PROT_READ | PROT_WRITE, MAP_SHARED, drm_state.fd, mapping.offset);
		if (ptr == MAP_FAILED)
			goto err;
		b->map = ptr;
		log_std(("video:drm: mapped fb %u handle %u %ux%u %u bpp fourcc %c%c%c%c pitch %u size %zu bytes\n",
			b->fb, b->handle, create.width, create.height, create.bpp,
			fourcc & 255, (fourcc >> 8) & 255, (fourcc >> 16) & 255, fourcc >> 24, b->pitch, b->size));
	}
	return 0;

err:
	/* the second page is optional, so its failure must not set a mode error */
	if (b == &drm_state.page[1])
		log_std(("WARNING:video:drm: %s failed for second page: %s, using one page\n", operation, strerror(errno)));
	else
		error_set("Cannot allocate DRM framebuffer %ux%u %s (%s): %s.\n",
			create.width, create.height, index_name(mode->index), operation, strerror(errno));
	drm_buffer_free(b);
	return -1;
}

/**
 * Change the wire timings only. Keeping every horizontal interval and
 * the pixel clock in the same ratio preserves both scan frequencies.
 */
static void drm_timings(drmModeModeInfo* m, const adv_crtc* c, unsigned factor)
{
	uint64_t clock = c->pixelclock;

	memset(m, 0, sizeof(*m));
	m->clock = (clock * factor + 500) / 1000;
	m->hdisplay = c->hde * factor;
	m->hsync_start = c->hrs * factor;
	m->hsync_end = c->hre * factor;
	m->htotal = c->ht * factor;
	m->vdisplay = c->vde;
	m->vsync_start = c->vrs;
	m->vsync_end = c->vre;
	m->vtotal = c->vt;
	m->flags = crtc_is_nhsync(c) ? DRM_MODE_FLAG_NHSYNC : DRM_MODE_FLAG_PHSYNC;
	m->flags |= crtc_is_nvsync(c) ? DRM_MODE_FLAG_NVSYNC : DRM_MODE_FLAG_PVSYNC;
	if (crtc_is_interlace(c))
		m->flags |= DRM_MODE_FLAG_INTERLACE;
	if (crtc_is_doublescan(c))
		m->flags |= DRM_MODE_FLAG_DBLSCAN;
	m->type = DRM_MODE_TYPE_USERDEF;
	snprintf(m->name, sizeof(m->name), "%ux%u", m->hdisplay, m->vdisplay);
}

static int drm_property_add(drmModeAtomicReq* req, uint32_t object, uint32_t property, const char* name, uint64_t value)
{
	int ret = drmModeAtomicAddProperty(req, object, property, value);
	if (ret < 0)
		log_std(("ERROR:video:drm: drmModeAtomicAddProperty failed for object %u property %s (%u) value %" PRIu64 " (error %d)\n",
			object, name, property, value, ret));
	return ret;
}

static int drm_plane_set(drmModeAtomicReq* req, const struct drm_plane* p, const uint64_t* values)
{
	unsigned i;
	for (i = 0; i < PROP_COUNT; ++i) {
		if (i == FILTER_ID && p->filter < 0)
			continue;
		if (drm_property_add(req, p->id, p->prop[i], plane_names[i], values[i]) < 0)
			return -1;
	}
	return 0;
}

static int drm_plane_disable(drmModeAtomicReq* req, const struct drm_plane* p)
{
	if (drm_property_add(req, p->id, p->prop[PLANE_FB], plane_names[PLANE_FB], 0) < 0
		|| drm_property_add(req, p->id, p->prop[PLANE_CRTC], plane_names[PLANE_CRTC], 0) < 0)
		return -1;
	return 0;
}

/**
 * Only touch the selected connector, CRTC and planes.
 * The mode, ACTIVE and the connector routing are always set, because a
 * client run by AdvanceMENU may have left other timings, or no mode at all
 * if it terminated without restoring. Removing its framebuffer, the kernel
 * may disable the CRTC and, on some drivers, also unlink its connectors.
 * The kernel skips the modeset if nothing changes.
 */
static int drm_request(drmModeAtomicReq* req, struct drm_plane* p, uint32_t fb, uint32_t blob,
	const drmModeModeInfo* m, const adv_crtc* c)
{
	unsigned w = m->hdisplay, h = m->vdisplay;
	uint64_t values[PROP_COUNT] = { 0 };

	if (drm_property_add(req, drm_state.crtc, drm_state.mode_id, "MODE_ID", blob) < 0
		|| drm_property_add(req, drm_state.crtc, drm_state.active_id, "ACTIVE", 1) < 0
		|| drm_property_add(req, drm_state.connector, drm_state.connector_crtc_id, "CRTC_ID", drm_state.crtc) < 0)
		return -1;
	if (crtc_is_fake(c) && drm_state.overlay_size && w > drm_state.overlay_size) {
		/* preserve the display aspect because the application already corrects the image */
		w = drm_state.overlay_size;
		h = w * m->vdisplay / m->hdisplay;
		values[DEST_X] = (m->hdisplay - w) / 2;
		values[DEST_Y] = (m->vdisplay - h) / 2;
		log_std(("video:drm: centered overlay %ux%u at %" PRIu64 ",%" PRIu64 " on %ux%u\n",
			w, h, values[DEST_X], values[DEST_Y], m->hdisplay, m->vdisplay));
	}

	values[PLANE_FB] = fb;
	values[PLANE_CRTC] = drm_state.crtc;
	values[SRC_W] = c->hde << 16;
	values[SRC_H] = c->vde << 16;
	values[DEST_W] = w;
	values[DEST_H] = h;
	values[FILTER_ID] = p->filter;

	if (p != drm_state.planes && drm_plane_disable(req, drm_state.planes) != 0)
		return -1;
	if (drm_state.current && drm_state.current != drm_state.planes && drm_state.current != p
		&& drm_plane_disable(req, drm_state.current) != 0)
		return -1;
	return drm_plane_set(req, p, values);
}

static void drm_blob_free(uint32_t blob)
{
	if (blob && drmModeDestroyPropertyBlob(drm_state.fd, blob) != 0)
		log_std(("ERROR:video:drm: cannot destroy mode blob %u: %s\n", blob, strerror(errno)));
}

static void drm_restore_free(void)
{
	drm_blob_free(drm_state.restore.blob);
	memset(&drm_state.restore, 0, sizeof(drm_state.restore));
}

/**
 * Add a property, keeping the properties of the same object together
 * as DRM_IOCTL_MODE_ATOMIC requires.
 */
static void drm_restore_add(struct drm_restore* r, uint32_t object, uint32_t property, uint64_t value)
{
	if (!r->count_objs || r->objs[r->count_objs - 1] != object) {
		r->objs[r->count_objs] = object;
		r->count_props[r->count_objs] = 0;
		++r->count_objs;
	}
	++r->count_props[r->count_objs - 1];
	r->props[r->count] = property;
	r->values[r->count] = value;
	++r->count;
}

static void drm_restore_plane(struct drm_restore* r, const struct drm_plane* p)
{
	unsigned i;
	for (i = 0; i < PROP_COUNT; ++i) {
		if (i == FILTER_ID && p->filter < 0)
			continue;
		drm_restore_add(r, p->id, p->prop[i], p->saved[i]);
	}
}

/**
 * Commit a restore request.
 * It uses the raw ioctl because drmModeAtomicCommit() allocates memory,
 * and it's also called from a signal handler.
 */
static int drm_restore_commit(const struct drm_restore* r, uint32_t flags)
{
	struct drm_mode_atomic atomic = { 0 };

	atomic.flags = flags;
	atomic.count_objs = r->count_objs;
	atomic.objs_ptr = (uintptr_t)r->objs;
	atomic.count_props_ptr = (uintptr_t)r->count_props;
	atomic.props_ptr = (uintptr_t)r->props;
	atomic.prop_values_ptr = (uintptr_t)r->values;
	return drmIoctl(drm_state.fd, DRM_IOCTL_MODE_ATOMIC, &atomic);
}

/**
 * Build the request that returns the CRTC to the console state read at init.
 * During a mode change the previous request stays valid until the new one
 * passes its test, so a failed change can still restore the console.
 */
static int drm_save(struct drm_plane* p)
{
	struct drm_restore r = { 0 };
	struct drm_plane* primary = drm_state.planes;
	struct drm_plane* current = drm_state.current;

	/* the kernel may release the original MODE_ID on the first modeset */
	if (drmModeCreatePropertyBlob(drm_state.fd, &drm_state.native, sizeof(drm_state.native), &r.blob) != 0) {
		log_std(("ERROR:video:drm: cannot save original mode for crtc %u: %s\n", drm_state.crtc, strerror(errno)));
		return -1;
	}
	drm_restore_add(&r, drm_state.crtc, drm_state.mode_id, r.blob);
	drm_restore_add(&r, drm_state.crtc, drm_state.active_id, 1);
	drm_restore_add(&r, drm_state.connector, drm_state.connector_crtc_id, drm_state.crtc);
	drm_restore_plane(&r, primary);
	if (p != primary)
		drm_restore_plane(&r, p);
	/* the plane of the previous mode stays on screen if the new commit fails */
	if (current && current != primary && current != p)
		drm_restore_plane(&r, current);
	/*
	 * A client run by AdvanceMENU may have replaced the saved console FB.
	 * Reject a stale restore request before taking over the screen.
	 */
	if (drm_restore_commit(&r, DRM_MODE_ATOMIC_TEST_ONLY | DRM_MODE_ATOMIC_ALLOW_MODESET) != 0) {
		log_std(("ERROR:video:drm: invalid restore state: %s\n", strerror(errno)));
		drm_blob_free(r.blob);
		return -1;
	}
	log_std(("video:drm: validated restore of crtc %u primary plane %u fb %" PRIu64 "\n",
		drm_state.crtc, primary->id, primary->saved[PLANE_FB]));
	drm_restore_free();
	drm_state.restore = r;
	return 0;
}

/**
 * Read a file of the DPI clock in debugfs.
 * It exists only with the Raspberry Pi clock driver, and debugfs is
 * readable only by root or by the sudo group, so a failure is normal.
 */
static int drm_dpi_clock_read(const char* name, char* buffer, size_t size)
{
	char path[64];
	ssize_t len;
	int f;

	snprintf(path, sizeof(path), "/sys/kernel/debug/clk/dpi/%s", name);
	f = open(path, O_RDONLY | O_CLOEXEC);
	if (f < 0)
		return -1;
	len = read(f, buffer, size - 1);
	close(f);
	if (len <= 0)
		return -1;
	buffer[len] = 0;
	return 0;
}

static unsigned drm_dpi_clock_reg(const char* regdump, const char* name)
{
	const char* p = strstr(regdump, name);
	return p ? strtoul(p + strlen(name), 0, 16) : 0;
}

/**
 * Read and log the real DPI pixel clock of the mode just set.
 * The kernel sets the closest clock it can generate without reporting it.
 * The DPI clock divider has no MASH noise shaping, so with a fractional
 * divider the pixels alternate between two widths.
 */
static void drm_dpi_clock_update(unsigned requested)
{
	char buffer[256];
	unsigned ctl, div;

	drm_state.dpi_valid = 0;
	drm_state.dpi_requested = requested;
	log_std(("video:drm: requested DPI pixel clock %u Hz\n", requested));

	if (drm_dpi_clock_read("clk_rate", buffer, sizeof(buffer)) != 0) {
		log_std(("video:drm: real DPI pixel clock not available, debugfs needs root or the sudo group\n"));
		return;
	}
	drm_state.dpi_rate = strtoul(buffer, 0, 10);
	if (drm_dpi_clock_read("regdump", buffer, sizeof(buffer)) != 0) {
		log_std(("video:drm: real DPI pixel clock %u Hz, divider not available\n", drm_state.dpi_rate));
		return;
	}
	/* the divider is a 12.12 fixed point number, the CM_FRAC bit enables the fraction */
	ctl = drm_dpi_clock_reg(buffer, "ctl = ");
	div = drm_dpi_clock_reg(buffer, "div = ");
	drm_state.dpi_divider = (div & 0xffffff) / 4096.0;
	drm_state.dpi_fractional = (ctl & CM_FRAC) && (div & 0xfff);
	drm_state.dpi_valid = 1;

	if (drm_state.dpi_fractional) {
		log_std(("WARNING:video:drm: real DPI pixel clock %u Hz with fractional divider %.4f, the pixels have uneven widths. "
			"Set device_dpi_pclock_low 31250000 to reduce the effect.\n", drm_state.dpi_rate, drm_state.dpi_divider));
	} else {
		log_std(("video:drm: real DPI pixel clock %u Hz with integer divider %.0f\n", drm_state.dpi_rate, drm_state.dpi_divider));
	}
}

adv_error drm_dpi_clock_get(unsigned* requested, unsigned* rate, double* divider, adv_bool* fractional)
{
	if (!drm_state.current || !drm_state.dpi_valid)
		return -1;
	*requested = drm_state.dpi_requested;
	*rate = drm_state.dpi_rate;
	*divider = drm_state.dpi_divider;
	*fractional = drm_state.dpi_fractional;
	return 0;
}

static int drm_configure(const drm_video_mode* mode, const adv_crtc* timing, unsigned format, uint32_t fb, adv_bool apply)
{
	const adv_crtc* c = &mode->crtc;
	adv_bool programmable = !crtc_is_fake(c);
	uint32_t flags = DRM_MODE_ATOMIC_ALLOW_MODESET;
	drmModeModeInfo m = drm_state.native;
	uint32_t blob = 0;
	unsigned factor, i;
	int ret = -1;
	drmModeAtomicReq* req = drmModeAtomicAlloc();

	if (!req) {
		log_std(("ERROR:video:drm: cannot allocate atomic request to configure crtc %u\n", drm_state.crtc));
		return -1;
	}

	/*
	 * Try the exact modeline first, then integer pixel repetition for
	 * low clocks rejected by the encoder or below the configured limit.
	 */
	for (factor = 1; factor <= 8; ++factor) {
		if (programmable) {
			if (c->ht * factor > UINT16_MAX) {
				log_std(("video:drm: horizontal total %u exceeds KMS limit at factor %u\n", c->ht * factor, factor));
				break;
			}
			drm_timings(&m, timing, factor);
			if (m.clock < (drm_state.pclock_low + 999) / 1000) {
				log_std(("video:drm: skip factor %u, clock %u kHz below minimum %u Hz\n", factor, m.clock, drm_state.pclock_low));
				continue;
			}
			drm_log_mode("video:drm: KMS modeline", &m);
		}
		/* an overlay sets the original mode, see drm_request() */
		if (drmModeCreatePropertyBlob(drm_state.fd, &m, sizeof(m), &blob) != 0) {
			log_std(("ERROR:video:drm: cannot create mode blob: %s\n", strerror(errno)));
			goto out;
		}

		for (i = 0; i < drm_state.count; ++i) {
			struct drm_plane* p = &drm_state.planes[i];
			if (!(p->formats & format))
				continue;

			drmModeAtomicSetCursor(req, 0);
			if (drm_request(req, p, fb, blob, &m, c) != 0)
				goto out;
			if (drmModeAtomicCommit(drm_state.fd, req, flags | DRM_MODE_ATOMIC_TEST_ONLY, 0) != 0) {
				log_std(("video:drm: TEST_ONLY rejected plane %u factor %u: %s\n", p->id, factor, strerror(errno)));
				continue;
			}

			log_std(("video:drm: TEST_ONLY passed for plane %u factor %u %ux%u clock %u kHz flags %x\n",
				p->id, factor, m.hdisplay, m.vdisplay, m.clock, m.flags));
			if (apply) {
				if (drm_save(p) != 0)
					goto out;
				if (drmModeAtomicCommit(drm_state.fd, req, flags, 0) != 0) {
					/* keep the restore request, a failed mode change still shows the previous mode */
					log_std(("ERROR:video:drm: commit failed: %s\n", strerror(errno)));
					goto out;
				}
				drm_state.current = p;
				log_std(("video:drm: committed fb %u on plane %u crtc %u filter %s\n",
					fb, p->id, drm_state.crtc, p->filter < 0 ? "unchanged" : drm_filter_name()));
				if (drm_state.dpi)
					drm_dpi_clock_update(m.clock * 1000);
			}
			ret = 0;
			goto out;
		}

		if (!programmable)
			break;
		drm_blob_free(blob);
		blob = 0;
	}
out:
	drm_blob_free(blob);
	drmModeAtomicFree(req);
	return ret;
}

#ifdef USE_VIDEO_DRM_GL
/**
 * Framebuffer of a GBM buffer.
 * GBM recycles few buffers, so each one keeps its framebuffer until it is
 * destroyed.
 */
struct drm_gl_fb {
	uint32_t fb;
};

static void drm_gl_fb_destroy(struct gbm_bo* bo, void* data)
{
	struct drm_gl_fb* f = data;

	if (drmModeRmFB(drm_state.fd, f->fb) != 0)
		log_std(("ERROR:video:drm: removing fb %u failed: %s\n", f->fb, strerror(errno)));
	free(f);
}

static uint32_t drm_gl_fb_get(struct gbm_bo* bo)
{
	struct drm_gl_fb* f = gbm_bo_get_user_data(bo);
	uint32_t handles[4] = { 0 }, pitches[4] = { 0 }, offsets[4] = { 0 };

	if (f)
		return f->fb;
	f = malloc(sizeof(*f));
	if (!f)
		return 0;
	/* without modifiers GBM allocates a layout that the display can always scan */
	handles[0] = gbm_bo_get_handle(bo).u32;
	pitches[0] = gbm_bo_get_stride(bo);
	if (drmModeAddFB2(drm_state.fd, gbm_bo_get_width(bo), gbm_bo_get_height(bo), DRM_FORMAT_XRGB8888,
		handles, pitches, offsets, &f->fb, 0) != 0) {
		log_std(("ERROR:video:drm: cannot add the framebuffer of an OpenGL buffer: %s\n", strerror(errno)));
		free(f);
		return 0;
	}
	gbm_bo_set_user_data(bo, f, drm_gl_fb_destroy);
	return f->fb;
}

static adv_error drm_gl_current(adv_bool current)
{
	EGLSurface surface = current ? drm_gl.surface : EGL_NO_SURFACE;

	if (!eglMakeCurrent(drm_gl.display, surface, surface, current ? drm_gl.context : EGL_NO_CONTEXT)) {
		log_std(("ERROR:video:drm: eglMakeCurrent failed with error %x\n", eglGetError()));
		return -1;
	}
	return 0;
}

static void drm_gl_flip_done(int fd, unsigned sequence, unsigned sec, unsigned usec, void* data)
{
	/* only now the previous buffer is not scanned anymore, and it can be drawn again */
	if (drm_gl.front)
		gbm_surface_release_buffer(drm_gl.gbm_surface, drm_gl.front);
	drm_gl.front = drm_gl.pending;
	drm_gl.pending = 0;
}

/**
 * Check if the flip in progress completed.
 * \param wait Wait for the completion.
 */
static void drm_gl_flip_poll(adv_bool wait)
{
	drmEventContext event = { .version = 2, .page_flip_handler = drm_gl_flip_done };
	struct pollfd p = { .fd = drm_state.fd, .events = POLLIN };

	while (drm_gl.pending) {
		/* the limit is only to not hang if the display is disconnected */
		int ret = poll(&p, 1, wait ? 200 : 0);
		if (ret < 0 && errno == EINTR)
			continue;
		if (ret <= 0) {
			if (wait)
				log_std(("WARNING:video:drm: page flip not completed\n"));
			break;
		}
		if (drmHandleEvent(drm_state.fd, &event) != 0)
			break;
	}
}

/**
 * Release the OpenGL output.
 * The display must already show another framebuffer.
 */
static void drm_gl_done(void)
{
	drm_gl_flip_poll(1);
	if (drm_gl.display != EGL_NO_DISPLAY) {
		eglMakeCurrent(drm_gl.display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
		if (drm_gl.context != EGL_NO_CONTEXT)
			eglDestroyContext(drm_gl.display, drm_gl.context);
		if (drm_gl.surface != EGL_NO_SURFACE)
			eglDestroySurface(drm_gl.display, drm_gl.surface);
	}
	if (drm_gl.front)
		gbm_surface_release_buffer(drm_gl.gbm_surface, drm_gl.front);
	if (drm_gl.pending)
		gbm_surface_release_buffer(drm_gl.gbm_surface, drm_gl.pending);
	if (drm_gl.gbm_surface)
		gbm_surface_destroy(drm_gl.gbm_surface);
	if (drm_gl.display != EGL_NO_DISPLAY)
		eglTerminate(drm_gl.display);
	if (drm_gl.gbm)
		gbm_device_destroy(drm_gl.gbm);
	memset(&drm_gl, 0, sizeof(drm_gl));
}

/**
 * Create a context of a version of OpenGL ES.
 * \param operation Where to store the operation failed.
 */
static adv_error drm_gl_context_set(EGLint version, EGLConfig* config, const char** operation)
{
	const EGLint config_attribs[] = {
		EGL_SURFACE_TYPE, EGL_WINDOW_BIT,
		EGL_RENDERABLE_TYPE, version == 3 ? EGL_OPENGL_ES3_BIT : EGL_OPENGL_ES2_BIT,
		EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
		EGL_NONE
	};
	const EGLint context_attribs[] = {
		EGL_CONTEXT_MAJOR_VERSION, version, EGL_CONTEXT_MINOR_VERSION, 0,
		EGL_NONE
	};
	EGLConfig configs[64];
	EGLint count, i, visual;

	*operation = "eglChooseConfig";
	if (!eglChooseConfig(drm_gl.display, config_attribs, configs, sizeof(configs) / sizeof(configs[0]), &count))
		return -1;
	/* the surface accepts only the configurations with its same pixel format */
	for (i = 0; i < count; ++i)
		if (eglGetConfigAttrib(drm_gl.display, configs[i], EGL_NATIVE_VISUAL_ID, &visual) && visual == GBM_FORMAT_XRGB8888)
			break;
	if (i == count)
		return -1;
	*operation = "eglCreateContext";
	drm_gl.context = eglCreateContext(drm_gl.display, configs[i], EGL_NO_CONTEXT, context_attribs);
	if (drm_gl.context == EGL_NO_CONTEXT)
		return -1;
	*config = configs[i];
	return 0;
}

/**
 * Create the OpenGL ES output for the current mode.
 * It is released before returning, the thread that draws takes it.
 */
static adv_error drm_gl_set(const drm_video_mode* mode)
{
	EGLConfig config;
	const char* operation;
	const unsigned char* (*get_string)(unsigned name);
	const unsigned char* renderer;

	if (!(drm_state.current->formats & VIDEO_DRIVER_FLAGS_MODE_BGR32)) {
		log_std(("video:drm: no OpenGL output, plane %u does not support bgr32\n", drm_state.current->id));
		return -1;
	}

	operation = "gbm_create_device";
	drm_gl.gbm = gbm_create_device(drm_state.fd);
	if (!drm_gl.gbm)
		goto err;
	operation = "gbm_surface_create";
	drm_gl.gbm_surface = gbm_surface_create(drm_gl.gbm, mode->crtc.hde, mode->crtc.vde,
			GBM_FORMAT_XRGB8888, GBM_BO_USE_SCANOUT | GBM_BO_USE_RENDERING);
	if (!drm_gl.gbm_surface)
		goto err;
	operation = "eglInitialize";
	drm_gl.display = eglGetPlatformDisplay(EGL_PLATFORM_GBM_KHR, drm_gl.gbm, 0);
	if (drm_gl.display == EGL_NO_DISPLAY || !eglInitialize(drm_gl.display, 0, 0))
		goto err;
	operation = "eglBindAPI";
	if (!eglBindAPI(EGL_OPENGL_ES_API))
		goto err;
	/* the VideoCore IV of the Raspberry Pi 3 has no configuration for OpenGL ES 3.0 */
	if (drm_gl_context_set(3, &config, &operation) != 0
		&& (!drm_gl_es2 || drm_gl_context_set(2, &config, &operation) != 0))
		goto err;
	operation = "eglCreatePlatformWindowSurface";
	drm_gl.surface = eglCreatePlatformWindowSurface(drm_gl.display, config, drm_gl.gbm_surface, 0);
	if (drm_gl.surface == EGL_NO_SURFACE)
		goto err;
	operation = "glGetString";
	if (drm_gl_current(1) != 0)
		goto err;
	get_string = (void*)eglGetProcAddress("glGetString");
	renderer = get_string ? get_string(0x1F01 /* GL_RENDERER */) : 0;
	if (!renderer)
		goto err;
	if (!drm_gl_accept((const char*)renderer)) {
		drm_gl_done();
		return -1;
	}
	if (drm_gl_current(0) != 0)
		goto err;
	drm_gl.fresh = 1;
	log_std(("video:drm: OpenGL ES output %ux%u, EGL %s, %s\n", mode->crtc.hde, mode->crtc.vde,
		eglQueryString(drm_gl.display, EGL_VERSION), renderer));
	return 0;

err:
	log_std(("WARNING:video:drm: no OpenGL output, %s failed with error %x\n", operation, eglGetError()));
	drm_gl_done();
	return -1;
}

static void drm_gl_enable(adv_bool enable, adv_bool es2, adv_bool (*accept)(const char* renderer))
{
	drm_gl_requested = enable;
	drm_gl_es2 = es2;
	drm_gl_accept = accept;
}

static adv_bool drm_gl_is_active(void)
{
	return drm_gl.surface != EGL_NO_SURFACE;
}

static adv_bool drm_gl_is_es(void)
{
	return 1;
}

static void* drm_gl_proc_get(const char* name)
{
	return (void*)eglGetProcAddress(name);
}

static int drm_gl_begin(unsigned* framebuffer, unsigned* size_x, unsigned* size_y)
{
	int fresh = drm_gl.fresh;

	if (!drm_gl.frame) {
		if (drm_gl_current(1) != 0)
			return -1;
		drm_gl.frame = 1;
	}
	drm_gl.fresh = 0;
	*framebuffer = 0;
	/* the plane scales the image */
	*size_x = drm_state.width;
	*size_y = drm_state.height;
	return fresh;
}

static const adv_video_gl drm_gl_output = {
	.enable = drm_gl_enable,
	.is_active = drm_gl_is_active,
	.is_es = drm_gl_is_es,
	.proc_get = drm_gl_proc_get,
	.begin = drm_gl_begin
};
#endif

static void drm_mode_done(adv_bool restore)
{
	log_std(("video:drm: drm_mode_done() restoring %ux%u on crtc %u\n",
		drm_state.native.hdisplay, drm_state.native.vdisplay, drm_state.crtc));
	/*
	 * Removing a live FB disables its CRTC. Hand the console back first,
	 * even when the caller would normally leave the last frame visible.
	 */
	if (drm_restore_commit(&drm_state.restore, DRM_MODE_ATOMIC_ALLOW_MODESET) != 0)
		log_std(("ERROR:video:drm: cannot restore display: %s\n", strerror(errno)));
	else
		log_std(("video:drm: restored display\n"));
	drm_restore_free();
	drmModeAtomicFree(drm_state.flip);
	drm_state.flip = 0;
	drm_state.current = 0;
#ifdef USE_VIDEO_DRM_GL
	drm_gl_done();
#endif
	drm_buffer_free(&drm_state.page[1]);
	drm_buffer_free(&drm_state.page[0]);

	/* let the child emulator acquire DRM master while AdvanceMENU keeps the driver open */
	if (drmDropMaster(drm_state.fd) == 0) {
		drm_state.released = 1;
		log_std(("video:drm: released DRM master\n"));
	} else {
		log_std(("ERROR:video:drm: cannot release DRM master: %s\n", strerror(errno)));
	}
}

/**
 * Restore the console from a signal handler.
 * Only the prepared restore request, the kernel releases the framebuffers
 * and the DRM master at exit.
 */
static void drm_abort(void)
{
	/* errors are ignored, the process is terminating */
	drm_restore_commit(&drm_state.restore, DRM_MODE_ATOMIC_ALLOW_MODESET);
}

static void drm_done(void)
{
	log_std(("video:drm: drm_done()\n"));
	free(drm_state.planes);
	drm_card_close();
}

static adv_error drm_prepare(const drm_video_mode* mode, adv_bool apply)
{
	const adv_crtc* c = &mode->crtc;
	struct drm_buffer probe = { 0 };
	struct drm_buffer* b = apply ? drm_state.page : &probe;
	unsigned i;
	int ret;

	log_std(("video:drm: %s %ux%u %s %s\n", apply ? "drm_mode_set()" : "test mode",
		c->hde, c->vde, index_name(mode->index), crtc_is_fake(c) ? "overlay" : "fullscreen"));
	if (!crtc_is_fake(c))
		log_std_modeline_c(("video:drm: requested modeline", c->pixelclock, c->hde, c->hrs, c->hre, c->ht,
			c->vde, c->vrs, c->vre, c->vt, crtc_is_nhsync(c), crtc_is_nvsync(c), crtc_is_doublescan(c), crtc_is_interlace(c)));

	for (i = 0; i < sizeof(formats) / sizeof(formats[0]); ++i)
		if (formats[i].index == mode->index)
			break;
	if (i == sizeof(formats) / sizeof(formats[0]) || !(drm_state.flags & formats[i].flag)) {
		log_std(("video:drm: unsupported pixel format %s\n", index_name(mode->index)));
		error_nolog_set("Unsupported DRM pixel format.\n");
		return -1;
	}

	if (drm_state.released) {
		if (drmSetMaster(drm_state.fd) != 0) {
			error_set("Cannot reacquire DRM master: %s.\n", strerror(errno));
			return -1;
		}
		drm_state.released = 0;
		log_std(("video:drm: reacquired DRM master\n"));
	}

	if (drm_buffer_new(b, mode, formats[i].fourcc, apply) != 0)
		return -1;
	/* update_init selects single buffering if only one page fits in memory */
	if (apply)
		drm_buffer_new(&drm_state.page[1], mode, formats[i].fourcc, 1);

	ret = drm_configure(mode, &mode->crtc, formats[i].flag, b->fb, apply);
	if (ret != 0 && crtc_is_doublescan(&mode->crtc) && mode->crtc.vt <= UINT16_MAX / 2) {
		/*
		 * If the encoder rejects DBLSCAN, double the vertical timings
		 * and let the plane repeat the lines at the same refresh rate.
		 */
		adv_crtc timing = mode->crtc;
		log_std(("video:drm: retry doublescan with doubled vertical timings and plane scaling\n"));
		crtc_singlescan_set(&timing);
		timing.vde *= 2;
		timing.vrs *= 2;
		timing.vre *= 2;
		timing.vt *= 2;
		ret = drm_configure(mode, &timing, formats[i].flag, b->fb, apply);
	}
	if (ret != 0) {
		log_std(("video:drm: rejected %ux%u %s clock %u Hz flags %x minimum %u Hz\n",
			mode->crtc.hde, mode->crtc.vde, index_name(mode->index), mode->crtc.pixelclock, mode->crtc.flags, drm_state.pclock_low));
		error_nolog_set("DRM/KMS rejected the mode or plane configuration for %ux%u %s.\n",
			mode->crtc.hde, mode->crtc.vde, index_name(mode->index));
		if (apply)
			drm_buffer_free(&drm_state.page[1]);
	}
	if (!apply || ret != 0)
		drm_buffer_free(b);
	return ret;
}

static void drm_mode_apply(const drm_video_mode* mode)
{
	drm_state.width = mode->crtc.hde;
	drm_state.height = mode->crtc.vde;
	drm_state.index = mode->index;
	drm_state.front = 0;
#ifdef USE_VIDEO_DRM_GL
	/*
	 * The mode is set with a normal framebuffer, and only the next flips
	 * use the OpenGL ones. The second page is not used.
	 */
	drm_gl_done();
	if (drm_gl_requested && drm_gl_set(mode) == 0)
		drm_buffer_free(&drm_state.page[1]);
#endif
	log_std(("video:drm: framebuffer pages %u, %u bytes per scanline\n",
		drm_state.page[1].fb ? 2 : 1, drm_state.page[0].pitch));
}

static adv_error drm_mode_set(const void* data)
{
	drm_video_mode mode;

	/* driver_mode is byte storage and may lack pointer alignment */
	memcpy(&mode, data, sizeof(mode));
	drm_state.flip = drmModeAtomicAlloc();
	if (!drm_state.flip) {
		log_std(("ERROR:video:drm: cannot allocate atomic request for page flips on crtc %u\n", drm_state.crtc));
		return -1;
	}
	if (drm_prepare(&mode, 1) != 0) {
		/* nothing reached the screen, the console is still displayed */
		drm_restore_free();
		drmModeAtomicFree(drm_state.flip);
		drm_state.flip = 0;
		return -1;
	}
	drm_mode_apply(&mode);
	return 0;
}

/**
 * Switch directly to the new mode with one atomic commit, without showing
 * the console and without a second monitor resync in between.
 */
static adv_error drm_mode_change(const void* data)
{
	drm_video_mode mode;
	struct drm_buffer old;

	memcpy(&mode, data, sizeof(mode));
	log_std(("video:drm: drm_mode_change()\n"));

	/*
	 * Only the displayed page must survive until the new mode is committed.
	 * Freeing the other one first limits the peak of contiguous memory.
	 */
	drm_buffer_free(&drm_state.page[!drm_state.front]);
	old = drm_state.page[drm_state.front];
	memset(drm_state.page, 0, sizeof(drm_state.page));
	if (drm_prepare(&mode, 1) != 0) {
		/* the previous mode is still displayed, return to the console like a failed mode_set */
		drm_state.page[0] = old;
		drm_mode_done(1);
		return -1;
	}

	/* the blocking commit has completed, so the previous page is no longer scanned out */
	drm_buffer_free(&old);
	drm_mode_apply(&mode);
	return 0;
}

static unsigned drm_virtual_x(void)
{
	return drm_state.width;
}

static unsigned drm_virtual_y(void)
{
	return drm_state.page[1].fb ? 2 * drm_state.height : drm_state.height;
}

static unsigned drm_bytes_per_scanline(void)
{
	return drm_state.page[0].pitch;
}

static unsigned drm_adjust_bytes_per_page(unsigned bytes)
{
	return bytes;
}

static adv_color_def drm_color_def(void)
{
	return color_def_make_from_index(drm_state.index);
}

static unsigned char* drm_line(unsigned y)
{
	struct drm_buffer* b = drm_state.page;

	if (y >= drm_state.height) {
		y -= drm_state.height;
		++b;
	}
	return b->map + y * b->pitch;
}

static unsigned char* (*drm_write_line)(unsigned y) = drm_line;

static void drm_wait_vsync(void)
{
	drmVBlank wait = { 0 };

	/* vblank selects the CRTC by resource index, not object ID */
	wait.request.type = DRM_VBLANK_RELATIVE | (drm_state.pipe << DRM_VBLANK_HIGH_CRTC_SHIFT);
	wait.request.sequence = 1;
	if (drmWaitVBlank(drm_state.fd, &wait) != 0)
		log_std(("ERROR:video:drm: vblank failed: %s\n", strerror(errno)));
}

#ifdef USE_VIDEO_DRM_GL
static adv_error drm_gl_scroll(adv_bool waitvsync)
{
	struct drm_plane* p = drm_state.current;
	struct gbm_bo* bo;
	uint32_t fb;

	/* the vsync measure presents without drawing */
	if (!drm_gl.frame && drm_gl_current(1) != 0)
		return -1;

	if (!eglSwapBuffers(drm_gl.display, drm_gl.surface)) {
		error_set("DRM OpenGL swap failed with error %x.\n", eglGetError());
		return -1;
	}
	bo = gbm_surface_lock_front_buffer(drm_gl.gbm_surface);
	if (!bo) {
		error_set("DRM OpenGL buffer not available.\n");
		return -1;
	}
	fb = drm_gl_fb_get(bo);
	if (!fb) {
		gbm_surface_release_buffer(drm_gl.gbm_surface, bo);
		return -1;
	}

	/*
	 * A flip always completes at the vertical retrace. Without a synchronization
	 * request don't wait, and if the previous flip is still in progress
	 * drop this frame, as it would not be visible anyway.
	 */
	drm_gl_flip_poll(waitvsync);
	if (drm_gl.pending) {
		gbm_surface_release_buffer(drm_gl.gbm_surface, bo);
	} else {
		drmModeAtomicSetCursor(drm_state.flip, 0);
		/* the kernel waits the end of the drawing before showing the buffer */
		if (drm_property_add(drm_state.flip, p->id, p->prop[PLANE_FB], plane_names[PLANE_FB], fb) < 0
			|| drmModeAtomicCommit(drm_state.fd, drm_state.flip, DRM_MODE_ATOMIC_NONBLOCK | DRM_MODE_PAGE_FLIP_EVENT, 0) != 0) {
			error_set("DRM OpenGL page flip failed: %s.\n", strerror(errno));
			gbm_surface_release_buffer(drm_gl.gbm_surface, bo);
			return -1;
		}
		drm_gl.pending = bo;
		if (waitvsync)
			drm_gl_flip_poll(1);
	}

	if (!drm_gl.frame)
		return drm_gl_current(0);
	return 0;
}
#endif

static adv_error drm_scroll(unsigned offset, adv_bool waitvsync)
{
	unsigned page;
	struct drm_plane* p = drm_state.current;
	drmModeAtomicReq* req = drm_state.flip;
	int ret;

#ifdef USE_VIDEO_DRM_GL
	if (drm_gl_is_active())
		return drm_gl_scroll(waitvsync);
#endif

	if (offset == 0)
		page = 0;
	else if (drm_state.page[1].fb && offset == drm_state.height * drm_bytes_per_scanline())
		page = 1;
	else {
		error_set("Invalid DRM page offset.\n");
		return -1;
	}

	if (page == drm_state.front) {
		if (waitvsync)
			drm_wait_vsync();
		return 0;
	}

	/*
	 * A blocking atomic flip releases the previous page before update.c
	 * can draw into it again. NONBLOCK alone would race with scanout.
	 */
	drmModeAtomicSetCursor(req, 0);
	if (drm_property_add(req, p->id, p->prop[PLANE_FB], plane_names[PLANE_FB], drm_state.page[page].fb) < 0)
		return -1;
	if (!waitvsync && drm_state.async_flip) {
		ret = drmModeAtomicCommit(drm_state.fd, req, DRM_MODE_PAGE_FLIP_ASYNC, 0);
		if (ret != 0) {
			/* some planes only support async flips without scaling */
			log_std(("WARNING:video:drm: async flip failed on plane %u: %s, retrying with synchronized flips\n", p->id, strerror(errno)));
			drm_state.async_flip = 0;
			ret = drmModeAtomicCommit(drm_state.fd, req, 0, 0);
		}
	} else {
		ret = drmModeAtomicCommit(drm_state.fd, req, 0, 0);
	}
	if (ret != 0) {
		error_set("DRM page flip failed: %s.\n", strerror(errno));
		return -1;
	}
	drm_state.front = page;
	return 0;
}

static unsigned drm_mode_size(void)
{
	return sizeof(drm_video_mode);
}

static adv_error drm_mode_generate(void* data, const adv_crtc* c, unsigned flags)
{
	drm_video_mode mode;

	if (!c->hde || !c->vde || c->hde > UINT16_MAX || c->vde > UINT16_MAX) {
		log_std(("video:drm: invalid framebuffer dimensions %ux%u\n", c->hde, c->vde));
		error_nolog_set("Invalid DRM framebuffer dimensions.\n");
		return -1;
	}
	if (crtc_is_fake(c)) {
		if (!(drm_state.flags & VIDEO_DRIVER_FLAGS_OUTPUT_OVERLAY)) {
			log_std(("video:drm: rejected %ux%u, overlay output disabled\n", c->hde, c->vde));
			error_nolog_set("DRM overlay disabled.\n");
			return -1;
		}
	} else {
		if (!(drm_state.flags & VIDEO_DRIVER_FLAGS_OUTPUT_FULLSCREEN)) {
			log_std(("video:drm: rejected %ux%u, fullscreen output disabled\n", c->hde, c->vde));
			error_nolog_set("DRM fullscreen disabled.\n");
			return -1;
		}
		if (!crtc_is_valid(c) || (crtc_is_doublescan(c) && crtc_is_interlace(c))) {
			log_std_modeline_c(("video:drm: invalid modeline", c->pixelclock, c->hde, c->hrs, c->hre, c->ht,
				c->vde, c->vrs, c->vre, c->vt, crtc_is_nhsync(c), crtc_is_nvsync(c), crtc_is_doublescan(c), crtc_is_interlace(c)));
			error_nolog_set("Invalid programmable DRM mode.\n");
			return -1;
		}
		if (video_mode_generate_check("drm", drm_state.flags, 1, 65536, c, flags) != 0) {
			log_std(("video:drm: mode check failed for %ux%u %s totals %ux%u flags %x\n",
				c->hde, c->vde, index_name(flags & MODE_FLAGS_INDEX_MASK), c->ht, c->vt, c->flags));
			return -1;
		}
	}

	mode.crtc = *c;
	mode.index = flags & MODE_FLAGS_INDEX_MASK;
	if (drm_prepare(&mode, 0) != 0)
		return -1;
	memcpy(data, &mode, sizeof(mode));
	return 0;
}

static adv_error drm_mode_import(adv_mode* mode, const void* data)
{
	drm_video_mode m;
	memcpy(&m, data, sizeof(m));

	sncpy(mode->name, MODE_NAME_MAX, m.crtc.name);
	memcpy(mode->driver_mode, &m, sizeof(m));
	mode->driver = &video_drm_driver;
	/* wait inside scroll so that a page flip never waits twice */
	mode->flags = MODE_FLAGS_RETRACE_SCROLL_SYNC | (mode->flags & MODE_FLAGS_USER_MASK) | m.index;
	mode->size_x = m.crtc.hde;
	mode->size_y = m.crtc.vde;
	mode->vclock = crtc_vclock_get(&m.crtc);
	mode->hclock = crtc_hclock_get(&m.crtc);
	mode->scan = crtc_scan_get(&m.crtc);
	return 0;
}

static int drm_mode_compare(const void* a, const void* b)
{
	drm_video_mode ma, mb;
	memcpy(&ma, a, sizeof(ma));
	memcpy(&mb, b, sizeof(mb));
	COMPARE_RETURN(ma.index, mb.index);
	COMPARE_RETURN(ma.crtc.pixelclock, mb.crtc.pixelclock);
	COMPARE_RETURN(ma.crtc.flags, mb.crtc.flags);
	return crtc_compare(&ma.crtc, &mb.crtc);
}

static void drm_crtc_container_insert_default(adv_crtc_container* cc)
{
	/* no preset modes are needed because Advance generates timings and overlay sizes */
}

adv_video_driver video_drm_driver = {
	.name = "drm",
	.device_map = DEVICE,
	.load = drm_load,
	.reg = drm_reg,
	.init = drm_init,
	.done = drm_done,
	.flags = drm_flags,
	.mode_set = drm_mode_set,
	.mode_change = drm_mode_change,
	.mode_done = drm_mode_done,
	.virtual_x = drm_virtual_x,
	.virtual_y = drm_virtual_y,
	.bytes_per_scanline = drm_bytes_per_scanline,
	.adjust_bytes_per_page = drm_adjust_bytes_per_page,
	.color_def = drm_color_def,
	.write_line = &drm_write_line,
	.wait_vsync = drm_wait_vsync,
	.scroll = drm_scroll,
	.mode_size = drm_mode_size,
	.mode_generate = drm_mode_generate,
	.mode_import = drm_mode_import,
	.mode_compare = drm_mode_compare,
	.crtc_container_insert_default = drm_crtc_container_insert_default,
	.abort = drm_abort,
#ifdef USE_VIDEO_DRM_GL
	.gl = &drm_gl_output
#endif
};

