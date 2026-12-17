// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2018 Yuxuan Shui <yshuiv7@gmail.com>

#pragma once
#include <X11/Xlib.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <xcb/render.h>
#include <xcb/sync.h>
#include <xcb/xcb.h>
#include <xcb/xcb_renderutil.h>
#include <xcb/xfixes.h>

#include "atom.h"
#include "compiler.h"
#include "log.h"
#include "region.h"
#include "utils/kernel.h"
#include "utils/list.h"

typedef struct session session_t;
struct atom;

typedef struct winprop {
	union {
		void *ptr;
		int8_t *p8;
		int16_t *p16;
		int32_t *p32;
		uint32_t *c32;
		xcb_atom_t *atom;
	};
	unsigned long nitems;
	xcb_atom_t type;
	int format;

	xcb_get_property_reply_t *r;
} winprop_t;

enum x_error_action {
	PENDING_REPLY_ACTION_IGNORE,
	PENDING_REPLY_ACTION_ABORT,
	PENDING_REPLY_ACTION_DEBUG_ABORT,
};

struct x_extensions {

	int damage_event;

	int damage_error;

	int fixes_error;

	int shm_error;

	int shm_event;

	bool has_glx;

	int glx_error;

	bool has_present;

	bool has_randr;

	int randr_event;

	int render_error;

	bool has_shape;

	int shape_event;

	bool has_sync;

	int sync_event;

	int sync_error;
};

struct x_connection {

	xcb_connection_t *c;

	Display *dpy;

	int screen;

	struct x_extensions e;

	struct list_node pending_x_requests;

	XErrorHandler previous_xerror_handler;

	xcb_screen_t *screen_info;

	uint32_t last_sequence;

	uint32_t latest_completed_request;

	uint32_t event_sync;
};

struct x_monitors {
	int count;
	region_t *regions;
};

#define XCB_AWAIT_VOID(func, conn, ...)                                                   \
	                             \
	({                                                                                \
		bool __success = true;                                                    \
		__auto_type __e =                                                         \
		    xcb_request_check((conn)->c, func##_checked((conn)->c, __VA_ARGS__)); \
		if (__e) {                                                                \
			x_print_error(conn, __e->sequence, __e->major_code,               \
			              __e->minor_code, __e->error_code);                  \
			free(__e);                                                        \
			__success = false;                                                \
		}                                                                         \
		__success;                                                                \
	})

#define XCB_AWAIT(func, conn, ...)                                                       \
	({                                                                               \
		xcb_generic_error_t *__e = NULL;                                         \
		__auto_type __r =                                                        \
		    func##_reply((conn)->c, func((conn)->c, ##__VA_ARGS__), &__e);       \
		if (__e) {                                                               \
			x_print_error(conn, __e->sequence, __e->major_code,              \
			              __e->minor_code, __e->error_code);                 \
			free(__e);                                                       \
		}                                                                        \
		__r;                                                                     \
	})

#define log_debug_x_error(c, e, fmt, ...)                                                \
	LOG(DEBUG, fmt " (%s)", ##__VA_ARGS__, x_strerror(c, e))
#define log_error_x_error(c, e, fmt, ...)                                                \
	LOG(ERROR, fmt " (%s)", ##__VA_ARGS__, x_strerror(c, e))
#define log_fatal_x_error(c, e, fmt, ...)                                                \
	LOG(FATAL, fmt " (%s)", ##__VA_ARGS__, x_strerror(c, e))

#define XFIXED_TO_DOUBLE(value) (((double)(value)) / 65536)
#define DOUBLE_TO_XFIXED(value) ((xcb_render_fixed_t)(((double)(value)) * 65536))

static inline uint32_t x_new_id(struct x_connection *c) {
	auto ret = xcb_generate_id(c->c);
	if (ret == (uint32_t)-1) {
		log_fatal("We seems to have run of XIDs. This is either a bug in the X "
		          "server, or a resource leakage in the compositor. Please open "
		          "an issue about this problem. The compositor will die.");
		abort();
	}
	return ret;
}

void x_set_error_action(struct x_connection *c, uint32_t sequence, enum x_error_action action,
                        const char *func, const char *file, int line);

#define x_set_error_action_ignore(c, cookie)                                             \
	x_set_error_action(c, (cookie).sequence, PENDING_REPLY_ACTION_IGNORE, __func__,  \
	                   __FILE__, __LINE__)

#define x_set_error_action_abort(c, cookie)                                              \
	x_set_error_action(c, (cookie).sequence, PENDING_REPLY_ACTION_ABORT, __func__,   \
	                   __FILE__, __LINE__)

#ifndef NDEBUG
#define x_set_error_action_debug_abort(c, cookie)                                        \
	x_set_error_action(c, (cookie).sequence, PENDING_REPLY_ACTION_DEBUG_ABORT,       \
	                   __func__, __FILE__, __LINE__)
#else
#define x_set_error_action_debug_abort(c, cookie)                                        \
	((void)(c));                                                                     \
	((void)(cookie))
#endif

struct x_async_request_base {
	struct list_node siblings;

	void (*callback)(struct x_connection *, struct x_async_request_base *,
	                 const xcb_raw_generic_event_t *reply_or_error);

	unsigned int sequence;

	bool no_reply;
};

static inline void attr_unused free_x_connection(struct x_connection *c) {
	list_foreach_safe(struct x_async_request_base, i, &c->pending_x_requests, siblings) {
		list_remove(&i->siblings);
		i->callback(c, i, NULL);
	}

	XSetErrorHandler(c->previous_xerror_handler);
}

bool x_extensions_init(struct x_connection *c);

void x_connection_init(struct x_connection *c, Display *dpy);
void x_connection_init_xcb(struct x_connection *c, xcb_connection_t *conn, int screen);

winprop_t x_get_prop_with_offset(const struct x_connection *c, xcb_window_t w, xcb_atom_t atom,
                                 int offset, int length, xcb_atom_t rtype, int rformat);

static inline winprop_t
x_get_prop(const struct x_connection *c, xcb_window_t wid, xcb_atom_t atom, int length,
           xcb_atom_t rtype, int rformat) {
	return x_get_prop_with_offset(c, wid, atom, 0L, length, rtype, rformat);
}

xcb_window_t wid_get_prop_window(struct x_connection *c, xcb_window_t wid,
                                 xcb_atom_t aprop, bool *exists);
bool wid_get_opacity_prop(struct x_connection *c, struct atom *atoms, xcb_window_t wid,
                          opacity_t def, opacity_t *out);

bool wid_get_text_prop(struct x_connection *c, struct atom *atoms, xcb_window_t wid,
                       xcb_atom_t prop, char ***pstrlst, int *pnstr);

static inline bool x_is_type_string(struct atom *atoms, xcb_atom_t type) {
	return type == XCB_ATOM_STRING || type == atoms->aUTF8_STRING ||
	       type == atoms->aC_STRING;
}

const xcb_render_pictforminfo_t *
x_get_pictform_for_visual(struct x_connection *, xcb_visualid_t);

xcb_render_picture_t
x_create_picture_with_pictfmt_and_pixmap(struct x_connection *, xcb_render_pictformat_t pictfmt,
                                         xcb_pixmap_t pixmap, uint32_t valuemask,
                                         const xcb_render_create_picture_value_list_t *attr)
    attr_nonnull(1);

xcb_render_picture_t
x_create_picture_with_visual_and_pixmap(struct x_connection *, xcb_visualid_t visual,
                                        xcb_pixmap_t pixmap, uint32_t valuemask,
                                        const xcb_render_create_picture_value_list_t *attr)
    attr_nonnull(1);

xcb_render_picture_t
x_create_picture_with_standard_and_pixmap(struct x_connection *, xcb_pict_standard_t standard,
                                          xcb_pixmap_t pixmap, uint32_t valuemask,
                                          const xcb_render_create_picture_value_list_t *attr)
    attr_nonnull(1);

xcb_render_picture_t
x_create_picture_with_standard(struct x_connection *c, int w, int h,
                               xcb_pict_standard_t standard, uint32_t valuemask,
                               const xcb_render_create_picture_value_list_t *attr)
    attr_nonnull(1);

xcb_render_picture_t
x_create_picture_with_pictfmt(struct x_connection *, int w, int h,
                              xcb_render_pictformat_t pictfmt, uint8_t depth, uint32_t valuemask,
                              const xcb_render_create_picture_value_list_t *attr)
    attr_nonnull(1);

xcb_render_picture_t
x_create_picture_with_visual(struct x_connection *, int w, int h, xcb_visualid_t visual,
                             uint32_t valuemask,
                             const xcb_render_create_picture_value_list_t *attr)
    attr_nonnull(1);

bool x_fetch_region(struct x_connection *, xcb_xfixes_region_t r, region_t *res);

bool x_set_region(struct x_connection *c, xcb_xfixes_region_t dst, const region_t *src);

uint32_t x_create_region(struct x_connection *c, const region_t *reg);

void x_async_change_window_attributes(struct x_connection *c, xcb_window_t wid,
                                      uint32_t mask, const uint32_t *values,
                                      struct x_async_request_base *req);
void x_async_query_tree(struct x_connection *c, xcb_window_t wid,
                        struct x_async_request_base *req);
void x_async_get_property(struct x_connection *c, xcb_window_t wid, xcb_atom_t atom,
                          xcb_atom_t type, uint32_t long_offset, uint32_t long_length,
                          struct x_async_request_base *req);

void x_destroy_region(struct x_connection *c, uint32_t region);

void x_set_picture_clip_region(struct x_connection *, xcb_render_picture_t,
                               int16_t clip_x_origin, int16_t clip_y_origin, const region_t *);

void x_clear_picture_clip_region(struct x_connection *, xcb_render_picture_t pict);

void x_free_picture(struct x_connection *c, xcb_render_picture_t p);

void x_print_error_impl(struct x_connection *c, unsigned long serial, uint8_t major,
                        uint16_t minor, uint8_t error_code, const char *func);
#define x_print_error(c, serial, major, minor, error_code)                               \
	x_print_error_impl(c, serial, major, minor, error_code, __func__)

const char *x_strerror(struct x_connection *c, const xcb_generic_error_t *e);

xcb_pixmap_t x_create_pixmap(struct x_connection *, uint8_t depth, int width, int height);

static inline void free_winprop(winprop_t *pprop) {

	if (pprop->r) {
		free(pprop->r);
	}
	pprop->ptr = NULL;
	pprop->r = NULL;
	pprop->nitems = 0;
}

xcb_pixmap_t x_get_root_back_pixmap(struct x_connection *c, struct atom *atoms);

bool x_is_root_back_pixmap_atom(struct atom *atoms, xcb_atom_t atom);

struct x_convolution_kernel {
	int size;
	int capacity;
	xcb_render_fixed_t kernel[];
};

void attr_nonnull(1, 3) x_create_convolution_kernel(const conv *kernel, double center,
                                                    struct x_convolution_kernel **ret);

struct xvisual_info x_get_visual_info(struct x_connection *c, xcb_visualid_t visual);

xcb_visualid_t x_get_visual_for_standard(struct x_connection *c, xcb_pict_standard_t std);

xcb_visualid_t x_get_visual_for_depth(xcb_screen_t *screen, uint8_t depth);

xcb_render_pictformat_t
x_get_pictfmt_for_standard(struct x_connection *c, xcb_pict_standard_t std);

void x_update_monitors_async(struct x_connection *, struct x_monitors *);

void x_free_monitor_info(struct x_monitors *);

uint32_t attr_deprecated xcb_generate_id(xcb_connection_t *c);

void x_request_vblank_event(struct x_connection *c, xcb_window_t window, uint64_t msc);

static inline void x_await_request(struct x_connection *c, struct x_async_request_base *req) {
	list_insert_before(&c->pending_x_requests, &req->siblings);
}

bool x_prepare_for_sleep(struct x_connection *c);

xcb_generic_event_t *x_poll_for_event(struct x_connection *c, bool queued);
