// SPDX-License-Identifier: MPL-2.0

#include <stdint.h>
#include <stdlib.h>
#include <test.h>
#include <xcb/present.h>
#include <xcb/randr.h>
#include <xcb/xfixes.h>

#include "output_present.h"
#include "picom.h"

struct output {
	xcb_randr_crtc_t crtc;
	xcb_rectangle_t area;
	xcb_pixmap_t snapshot;
	region_t pending;
	uint32_t serial;
	bool awaiting_idle, awaiting_complete;
	ev_timer timeout;
};

struct output_present {
	session_t *ps;
	xcb_window_t target;
	xcb_pixmap_t scene;
	xcb_gcontext_t gc;
	xcb_present_event_t eid;
	xcb_xfixes_region_t update;
	uint32_t serial;
	uint8_t opcode;
	bool stopping;
	int count;
	struct output *outputs;
};

static void fail(struct output_present *p, const char *reason) {
	if (!p->stopping) {
		log_error("Per-output Present failed (%s), returning to normal XRender.",
		          reason);
		p->stopping = true;
		global_debug_options.per_output_present = 0;
		ev_break(p->ps->loop, EVBREAK_ALL);
	}
}

static void timeout_cb(EV_P attr_unused, ev_timer *watcher, int revents attr_unused) {
	fail(watcher->data, "no completion or idle notification");
}

void output_present_free(struct output_present *p) {
	if (!p) {
		return;
	}
	p->ps->backend_event = NULL;
	auto c = &p->ps->c;
	if (p->eid) {
		xcb_present_select_input(c->c, p->eid, p->target, 0);
	}
	for (int i = 0; i < p->count; i++) {
		struct output *o = &p->outputs[i];
		ev_timer_stop(p->ps->loop, &o->timeout);
		pixman_region32_fini(&o->pending);
		if (o->snapshot) {
			xcb_free_pixmap(c->c, o->snapshot);
		}
	}
	if (p->gc) {
		xcb_free_gc(c->c, p->gc);
	}
	x_destroy_region(c, p->update);
	free(p->outputs);
	free(p);
}

static bool add_output(struct output_present *p, xcb_randr_crtc_t crtc,
                       const xcb_randr_get_crtc_info_reply_t *info) {
	auto ps = p->ps;
	if (!info->width || !info->height || info->x < 0 || info->y < 0 ||
	    info->x + info->width > ps->root_width ||
	    info->y + info->height > ps->root_height) {
		return false;
	}
	for (int i = 0; i < p->count; i++) {
		auto a = p->outputs[i].area;
		if (info->x < a.x + a.width && info->x + info->width > a.x &&
		    info->y < a.y + a.height && info->y + info->height > a.y) {
			return false;
		}
	}

	struct output *o = &p->outputs[p->count++];
	o->crtc = crtc;
	o->area = (xcb_rectangle_t){info->x, info->y, info->width, info->height};
	ev_timer_init(&o->timeout, timeout_cb, 0., 1.0);
	o->timeout.data = p;

	pixman_region32_init_rect(&o->pending, info->x, info->y, info->width, info->height);
	o->snapshot = x_create_pixmap(&ps->c, ps->c.screen_info->root_depth, info->width,
	                              info->height);
	return o->snapshot != XCB_NONE;
}

struct output_present *output_present_new(session_t *ps, xcb_window_t target) {
	auto c = &ps->c;
	auto res = XCB_AWAIT(xcb_randr_get_screen_resources_current, c, c->screen_info->root);
	if (!res || res->num_crtcs < 2 || ps->root_width > INT16_MAX ||
	    ps->root_height > INT16_MAX) {
		free(res);
		return NULL;
	}
	auto p = ccalloc(1, struct output_present);
	p->ps = ps;
	p->target = target;
	p->outputs = ccalloc(res->num_crtcs, struct output);
	auto crtcs = xcb_randr_get_screen_resources_current_crtcs(res);
	for (int i = 0; i < res->num_crtcs; i++) {
		auto info =
		    XCB_AWAIT(xcb_randr_get_crtc_info, c, crtcs[i], res->config_timestamp);
		bool ok = info && info->status == XCB_RANDR_SET_CONFIG_SUCCESS &&
		          (!info->mode || add_output(p, crtcs[i], info));
		free(info);
		if (!ok) {
			goto error;
		}
	}
	if (p->count < 2) {
		goto error;
	}
	auto gc = x_new_id(c);
	if (!XCB_AWAIT_VOID(xcb_create_gc, c, gc, target, XCB_GC_GRAPHICS_EXPOSURES,
	                    (uint32_t[]){0})) {
		goto error;
	}
	p->gc = gc;
	p->update = x_create_region(c, &ps->screen_reg);
	auto eid = x_new_id(c);
	if (!p->update || !XCB_AWAIT_VOID(xcb_present_select_input, c, eid, target,
	                                  XCB_PRESENT_EVENT_MASK_COMPLETE_NOTIFY |
	                                      XCB_PRESENT_EVENT_MASK_IDLE_NOTIFY)) {
		goto error;
	}
	p->eid = eid;
	p->opcode = xcb_get_extension_data(c->c, &xcb_present_id)->major_opcode;
	for (int i = 0; i < p->count; i++) {
		auto a = p->outputs[i].area;
		log_info("Per-output Present CRTC %u, %ux%u at %d,%d", p->outputs[i].crtc,
		         a.width, a.height, a.x, a.y);
	}
	free(res);
	return p;
error:
	log_warn("Per-output Present unavailable for this layout. Using normal XRender.");
	free(res);
	output_present_free(p);
	return NULL;
}

void output_present_set_scene(struct output_present *p, xcb_pixmap_t scene) {
	p->scene = scene;
}

static void submit(struct output_present *p, struct output *o) {
	if (p->stopping || o->awaiting_idle || o->awaiting_complete ||
	    !pixman_region32_not_empty(&o->pending)) {
		return;
	}

	auto c = &p->ps->c;
	auto box = *pixman_region32_extents(&o->pending);
	int16_t x = to_i16_checked(box.x1 - o->area.x);
	int16_t y = to_i16_checked(box.y1 - o->area.y);
	uint16_t w = to_u16_checked(box.x2 - box.x1);
	uint16_t h = to_u16_checked(box.y2 - box.y1);
	xcb_copy_area(c->c, p->scene, o->snapshot, p->gc, to_i16_checked(box.x1),
	              to_i16_checked(box.y1), x, y, w, h);

	xcb_rectangle_t update = {x, y, w, h};
	xcb_xfixes_set_region(c->c, p->update, 1, &update);
	o->serial = ++p->serial;
	frame_trace("output_submit", o->crtc);
	if (!XCB_AWAIT_VOID(xcb_present_pixmap, c, p->target, o->snapshot, o->serial,
	                    XCB_NONE, p->update, o->area.x, o->area.y, o->crtc, XCB_NONE,
	                    XCB_NONE, XCB_PRESENT_OPTION_COPY, 0, 0, 0, 0, NULL)) {
		fail(p, "PresentPixmap rejected");
		return;
	}
	pixman_region32_clear(&o->pending);
	o->awaiting_complete = o->awaiting_idle = true;
	ev_timer_again(p->ps->loop, &o->timeout);
}

void output_present_damage(struct output_present *p, const region_t *damage) {
	for (int i = 0; i < p->count; i++) {
		struct output *o = &p->outputs[i];
		auto a = o->area;
		if (!pixman_region32_union(&o->pending, &o->pending, damage) ||
		    !pixman_region32_intersect_rect(&o->pending, &o->pending, a.x, a.y,
		                                    a.width, a.height)) {
			fail(p, "cannot accumulate damage");
			return;
		}
		submit(p, o);
	}
}

bool output_present_event(struct output_present *p, xcb_generic_event_t *ev) {
	auto randr = p->ps->c.e.randr_event;
	if (ev->response_type == randr + XCB_RANDR_SCREEN_CHANGE_NOTIFY ||
	    (ev->response_type == randr + XCB_RANDR_NOTIFY &&
	     ((xcb_randr_notify_event_t *)ev)->subCode == XCB_RANDR_NOTIFY_CRTC_CHANGE)) {

		p->stopping = true;
		ev_break(p->ps->loop, EVBREAK_ALL);
		return false;
	}
	if (ev->response_type != XCB_GE_GENERIC) {
		return false;
	}
	auto ge = (xcb_present_generic_event_t *)ev;
	if (ge->extension != p->opcode || ge->event != p->eid) {
		return false;
	}
	for (int i = 0; i < p->count; i++) {
		struct output *o = &p->outputs[i];
		if (ge->evtype == XCB_PRESENT_COMPLETE_NOTIFY) {
			auto e = (xcb_present_complete_notify_event_t *)ev;
			if (e->kind != XCB_PRESENT_COMPLETE_KIND_PIXMAP ||
			    e->serial != o->serial || !o->awaiting_complete) {
				continue;
			}
			if (e->mode != XCB_PRESENT_COMPLETE_MODE_COPY) {
				fail(p, "unexpected Present completion mode");
				return true;
			}
			frame_trace("output_complete", o->crtc);
			o->awaiting_complete = false;
		} else if (ge->evtype == XCB_PRESENT_IDLE_NOTIFY) {
			auto e = (xcb_present_idle_notify_event_t *)ev;
			if (e->serial != o->serial || e->pixmap != o->snapshot ||
			    !o->awaiting_idle) {
				continue;
			}
			o->awaiting_idle = false;
		} else {
			break;
		}
		if (!o->awaiting_idle && !o->awaiting_complete) {
			ev_timer_stop(p->ps->loop, &o->timeout);
			submit(p, o);
		}
		break;
	}
	return true;
}

TEST_CASE(output_damage_crossing_boundary) {

	struct output outputs[2] = {
	    {.area = {0, 0, 100, 80}, .awaiting_complete = true},
	    {.area = {100, 0, 100, 80}, .awaiting_idle = true},
	};
	struct output_present p = {.count = 2, .outputs = outputs};
	region_t damage;
	pixman_region32_init_rect(&damage, 90, 10, 20, 10);
	pixman_region32_init(&outputs[0].pending);
	pixman_region32_init(&outputs[1].pending);
	output_present_damage(&p, &damage);
	pixman_region32_clear(&damage);
	pixman_region32_union_rect(&damage, &damage, 12, 3, 8, 5);
	output_present_damage(&p, &damage);
	auto left = pixman_region32_extents(&outputs[0].pending);
	auto right = pixman_region32_extents(&outputs[1].pending);
	TEST_EQUAL(left->x1, 12);
	TEST_EQUAL(left->x2, 100);
	TEST_EQUAL(right->x1, 100);
	TEST_EQUAL(right->x2, 110);
	TEST_EQUAL(right->y1, 10);
	TEST_EQUAL(pixman_region32_n_rects(&outputs[0].pending), 2);
	pixman_region32_fini(&outputs[0].pending);
	pixman_region32_fini(&outputs[1].pending);
	pixman_region32_fini(&damage);
}

TEST_CASE(output_events_match_snapshot) {
	session_t ps = {};
	struct output o = {
	    .serial = 8, .snapshot = 33, .awaiting_idle = true, .awaiting_complete = true};
	struct output_present p = {
	    .ps = &ps, .count = 1, .outputs = &o, .eid = 3, .opcode = 129};
	xcb_present_idle_notify_event_t idle = {.response_type = XCB_GE_GENERIC,
	                                        .extension = 129,
	                                        .event_type = XCB_PRESENT_IDLE_NOTIFY,
	                                        .event = 3,
	                                        .serial = 7,
	                                        .pixmap = 33};
	TEST_TRUE(output_present_event(&p, (void *)&idle));
	TEST_TRUE(o.awaiting_idle);
	idle.serial = 8;
	idle.pixmap = 42;
	TEST_TRUE(output_present_event(&p, (void *)&idle));
	TEST_TRUE(o.awaiting_idle);
	idle.pixmap = 33;
	TEST_TRUE(output_present_event(&p, (void *)&idle));
	TEST_TRUE(!o.awaiting_idle && o.awaiting_complete);
	idle.event = 4;
	TEST_TRUE(!output_present_event(&p, (void *)&idle));
}
