// SPDX-License-Identifier: MIT
// Copyright (c) 2011-2013, Christopher Jeffrey
// Copyright (c) 2018, Yuxuan Shui <yshuiv7@gmail.com>

#pragma once

#define MAX_ALPHA (255)

#include <stdbool.h>
#include <sys/time.h>
#include <time.h>

#include <X11/Xlib.h>
#include <ev.h>
#include <pixman.h>
#include <uthash.h>
#include <xcb/render.h>
#include <xcb/sync.h>
#include <xcb/xproto.h>

#include <picom/backend.h>
#include <picom/types.h>

#include "backend/driver.h"
#include "config.h"
#include "region.h"
#include "utils/statistics.h"
#include "wm/defs.h"
#include "x.h"

#define NS_PER_SEC 1000000000L
#define US_PER_SEC 1000000L
#define MS_PER_SEC 1000

#define CGLX_MAX_BUFFER_AGE 5

struct atom;
struct conv;

struct shader_source {
	const char *path;
	const char *source;
	UT_hash_handle hh;
};

struct shader_info {
	const struct shader_specification *spec;
	const char *source;
	shader_handle backend_shader;
	uint64_t attributes;
	UT_hash_handle hh;
};

typedef struct session {

	ev_io xiow;

	ev_timer unredir_timer;

	ev_timer draw_timer;

	ev_prepare event_check;

	ev_signal usr1_signal;

	ev_signal int_signal;

	backend_t *backend_data;

	bool (*backend_event)(session_t *, xcb_generic_event_t *);

	void *backend_blur_context;

	enum driver drivers;

	void *file_watch_handle;

	struct ev_loop *loop;
	struct shader_info *root_pixmap_shader;

	struct shader_source *shader_sources;

	struct shader_info *shaders;

	struct x_connection c;

	int root_width;

	int root_height;

	xcb_window_t overlay;

	xcb_window_t debug_window;

	image_handle root_image;

	rect_t root_image_extent;

	uint64_t root_image_generation;

	region_t screen_reg;

	xcb_window_t reg_win;

	xcb_sync_fence_t sync_fence;

	bool first_frame;

	uint64_t last_msc_instant;

	uint64_t last_msc;

	uint64_t last_schedule_delay;

	uint64_t next_render;

	bool frame_pacing;

	struct vblank_scheduler *vblank_scheduler;

	struct render_statistics render_stats;

	bool pending_focus_check;

	options_t o;

	struct c2_state *c2_state;

	bool tmout_unredir_hit;

	bool backend_busy;

	bool render_queued;

	xcb_xfixes_region_t x_region;

	struct layout_manager *layout_manager;

	struct command_builder *command_builder;
	struct renderer *renderer;

	bool redirected;

	long long fade_time;

	bool quit : 1;

	bool pending_updates : 1;

	struct wm *wm;

	struct window_options window_options_default;

	struct x_monitors monitors;

	struct atom *atoms;

#ifdef CONFIG_DBUS

	struct cdbus_data *dbus_data;
#endif
} session_t;

struct wintype_info {
	const char *name;
	const char *atom;
};
extern const struct wintype_info WINTYPES[NUM_WINTYPES];
extern session_t *ps_g;

static inline struct timespec get_time_timespec(void) {
	struct timespec tm = {0, 0};

	clock_gettime(CLOCK_MONOTONIC, &tm);

	return tm;
}

static inline bool wid_has_prop(xcb_connection_t *c, xcb_window_t w, xcb_atom_t atom) {
	auto r = xcb_get_property_reply(
	    c, xcb_get_property(c, 0, w, atom, XCB_GET_PROPERTY_TYPE_ANY, 0, 0), NULL);
	if (!r) {
		return false;
	}

	auto rtype = r->type;
	free(r);

	if (rtype != XCB_NONE) {
		return true;
	}
	return false;
}

void force_repaint(session_t *ps);
