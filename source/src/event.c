// SPDX-License-Identifier: MPL-2.0
// Copyright (c) 2019, Yuxuan Shui <yshuiv7@gmail.com>

#include <stdint.h>
#include <stdio.h>

#include <X11/Xlibint.h>
#include <xcb/damage.h>
#include <xcb/randr.h>
#include <xcb/xcb_event.h>
#include <xcb/xproto.h>

#include <picom/types.h>

#include "atom.h"
#include "c2.h"
#include "common.h"
#include "compiler.h"
#include "config.h"
#include "event.h"
#include "log.h"
#include "picom.h"
#include "region.h"
#include "wm/defs.h"
#include "wm/wm.h"
#include "x.h"

static inline const char *ev_window_name(session_t *ps, xcb_window_t wid) {
	char *name = "";
	if (wid) {
		name = "(Failed to get title)";
		if (ps->c.screen_info->root == wid) {
			name = "(Root window)";
		} else if (ps->overlay == wid) {
			name = "(Overlay)";
		} else {
			auto cursor = wm_find(ps->wm, wid);
			if (!cursor || !wm_ref_deref(cursor)) {
				cursor = wm_find_by_client(ps->wm, wid);
			}

			auto w = cursor ? wm_ref_deref(cursor) : NULL;
			if (w && w->name) {
				name = w->name;
			}
		}
	}
	return name;
}

static inline xcb_window_t attr_pure ev_window(session_t *ps, xcb_generic_event_t *ev) {
	switch (ev->response_type) {
	case XCB_FOCUS_IN:
	case XCB_FOCUS_OUT: return ((xcb_focus_in_event_t *)ev)->event;
	case XCB_CREATE_NOTIFY: return ((xcb_create_notify_event_t *)ev)->window;
	case XCB_CONFIGURE_NOTIFY: return ((xcb_configure_notify_event_t *)ev)->window;
	case XCB_DESTROY_NOTIFY: return ((xcb_destroy_notify_event_t *)ev)->window;
	case XCB_MAP_NOTIFY: return ((xcb_map_notify_event_t *)ev)->window;
	case XCB_UNMAP_NOTIFY: return ((xcb_unmap_notify_event_t *)ev)->window;
	case XCB_REPARENT_NOTIFY: return ((xcb_reparent_notify_event_t *)ev)->window;
	case XCB_CIRCULATE_NOTIFY: return ((xcb_circulate_notify_event_t *)ev)->window;
	case XCB_EXPOSE: return ((xcb_expose_event_t *)ev)->window;
	case XCB_PROPERTY_NOTIFY: return ((xcb_property_notify_event_t *)ev)->window;
	case XCB_CLIENT_MESSAGE: return ((xcb_client_message_event_t *)ev)->window;
	default:
		if (ps->c.e.damage_event + XCB_DAMAGE_NOTIFY == ev->response_type) {
			return ((xcb_damage_notify_event_t *)ev)->drawable;
		}

		if (ps->c.e.has_shape && ev->response_type == ps->c.e.shape_event) {
			return ((xcb_shape_notify_event_t *)ev)->affected_window;
		}

		return 0;
	}
}

#define CASESTRRET(s)                                                                    \
	case XCB_##s: return #s;

static inline const char *ev_name(session_t *ps, xcb_generic_event_t *ev) {
	static char buf[128];
	switch (XCB_EVENT_RESPONSE_TYPE(ev)) {
		CASESTRRET(FOCUS_IN);
		CASESTRRET(FOCUS_OUT);
		CASESTRRET(CREATE_NOTIFY);
		CASESTRRET(CONFIGURE_NOTIFY);
		CASESTRRET(DESTROY_NOTIFY);
		CASESTRRET(MAP_NOTIFY);
		CASESTRRET(UNMAP_NOTIFY);
		CASESTRRET(REPARENT_NOTIFY);
		CASESTRRET(CIRCULATE_NOTIFY);
		CASESTRRET(EXPOSE);
		CASESTRRET(PROPERTY_NOTIFY);
		CASESTRRET(CLIENT_MESSAGE);
	}

	if (ps->c.e.damage_event + XCB_DAMAGE_NOTIFY == ev->response_type) {
		return "DAMAGE_NOTIFY";
	}

	if (ps->c.e.has_shape && ev->response_type == ps->c.e.shape_event) {
		return "SHAPE_NOTIFY";
	}

	if (ps->c.e.has_sync) {
		int o = ev->response_type - ps->c.e.sync_event;
		switch (o) {
			CASESTRRET(SYNC_COUNTER_NOTIFY);
			CASESTRRET(SYNC_ALARM_NOTIFY);
		}
	}

	sprintf(buf, "Event %d", ev->response_type);

	return buf;
}

static inline const char *attr_pure ev_focus_mode_name(xcb_focus_in_event_t *ev) {
#undef CASESTRRET
#define CASESTRRET(s)                                                                    \
	case XCB_NOTIFY_MODE_##s: return #s

	switch (ev->mode) {
		CASESTRRET(NORMAL);
		CASESTRRET(WHILE_GRABBED);
		CASESTRRET(GRAB);
		CASESTRRET(UNGRAB);
	}

	return "Unknown";
}

static inline const char *attr_pure ev_focus_detail_name(xcb_focus_in_event_t *ev) {
#undef CASESTRRET
#define CASESTRRET(s)                                                                    \
	case XCB_NOTIFY_DETAIL_##s: return #s
	switch (ev->detail) {
		CASESTRRET(ANCESTOR);
		CASESTRRET(VIRTUAL);
		CASESTRRET(INFERIOR);
		CASESTRRET(NONLINEAR);
		CASESTRRET(NONLINEAR_VIRTUAL);
		CASESTRRET(POINTER);
		CASESTRRET(POINTER_ROOT);
		CASESTRRET(NONE);
	}

	return "Unknown";
}

#undef CASESTRRET

struct ev_ewmh_active_win_request {
	struct x_async_request_base base;
	session_t *ps;
};

static void
update_ewmh_active_win(struct x_connection *c, struct x_async_request_base *req_base,
                       const xcb_raw_generic_event_t *reply_or_error) {
	auto ps = ((struct ev_ewmh_active_win_request *)req_base)->ps;
	free(req_base);

	ps->pending_focus_check = false;

	if (reply_or_error == NULL) {

		return;
	}

	if (reply_or_error->response_type == 0) {
		log_error("Failed to get _NET_ACTIVE_WINDOW: %s",
		          x_strerror(c, (xcb_generic_error_t *)reply_or_error));
		return;
	}

	auto reply = (const xcb_get_property_reply_t *)reply_or_error;
	if (reply->type == XCB_NONE || xcb_get_property_value_length(reply) < 4) {
		log_debug("EWMH _NET_ACTIVE_WINDOW not set.");
		return;
	}

	auto wid = *(xcb_window_t *)xcb_get_property_value(reply);
	log_debug("EWMH _NET_ACTIVE_WINDOW is %#010x", wid);

	auto cursor = wm_find_by_client(ps->wm, wid);
	wm_ref_set_focused(ps->wm, cursor);
	ps->pending_updates = true;
	log_debug("%#010x (%s) focused.", wid, win_wm_ref_name(cursor));
}

struct ev_recheck_focus_request {
	struct x_async_request_base base;
	session_t *ps;
};

static void recheck_focus(struct x_connection *c, struct x_async_request_base *req_base,
                          const xcb_raw_generic_event_t *reply_or_error) {
	auto ps = ((struct ev_ewmh_active_win_request *)req_base)->ps;
	free(req_base);

	ps->pending_focus_check = false;

	if (reply_or_error == NULL) {

		return;
	}

	if (reply_or_error->response_type == 0) {

		auto e = (xcb_generic_error_t *)reply_or_error;
		log_error_x_error(c, e, "Failed to get focused window.");
		return;
	}

	auto reply = (const xcb_get_input_focus_reply_t *)reply_or_error;
	xcb_window_t wid = reply->focus;
	log_debug("Current focused window is %#010x", wid);
	if (wid == XCB_NONE || wid == XCB_INPUT_FOCUS_POINTER_ROOT ||
	    wid == ps->c.screen_info->root) {

		return;
	}

	auto cursor = wm_find(ps->wm, wid);
	assert(cursor != NULL || !wm_is_consistent(ps->wm));

	if (cursor != NULL) {
		cursor = wm_ref_toplevel_of(ps->wm, cursor);
		assert(cursor != NULL || !wm_is_consistent(ps->wm));
	}

	wm_ref_set_focused(ps->wm, cursor);
	ps->pending_updates = true;
	log_debug("%#010x (%s) focused.", wid, win_wm_ref_name(cursor));
}

void ev_update_focused(struct session *ps) {
	if (ps->pending_focus_check) {
		return;
	}

	if (ps->o.use_ewmh_active_win) {
		auto req = ccalloc(1, struct ev_ewmh_active_win_request);
		req->base.sequence =
		    xcb_get_property(ps->c.c, 0, ps->c.screen_info->root,
		                     ps->atoms->a_NET_ACTIVE_WINDOW, XCB_ATOM_WINDOW, 0, 1)
		        .sequence;
		req->base.callback = update_ewmh_active_win;
		req->ps = ps;
		x_await_request(&ps->c, &req->base);
		log_debug("Started async request to get _NET_ACTIVE_WINDOW");
	} else {
		auto req = ccalloc(1, struct ev_recheck_focus_request);
		req->base.sequence = xcb_get_input_focus(ps->c.c).sequence;
		req->base.callback = recheck_focus;
		req->ps = ps;
		x_await_request(&ps->c, &req->base);
		log_debug("Started async request to recheck focus");
	}

	ps->pending_focus_check = true;
}

static inline void ev_focus_change(session_t *ps) {
	if (ps->o.use_ewmh_active_win) {

		return;
	}
	ev_update_focused(ps);
}

static inline void ev_focus_in(session_t *ps, xcb_focus_in_event_t *ev) {
	log_debug("{ mode: %s, detail: %s }", ev_focus_mode_name(ev),
	          ev_focus_detail_name(ev));
	ev_focus_change(ps);
}

static inline void ev_focus_out(session_t *ps, xcb_focus_out_event_t *ev) {
	log_debug("{ mode: %s, detail: %s }", ev_focus_mode_name(ev),
	          ev_focus_detail_name(ev));
	ev_focus_change(ps);
}

static inline void ev_create_notify(session_t *ps, xcb_create_notify_event_t *ev) {
	auto parent = wm_find(ps->wm, ev->parent);
	if (parent == NULL) {
		log_error("Create notify received for window %#010x, but its parent "
		          "window %#010x is not in our tree. Expect malfunction.",
		          ev->window, ev->parent);
		assert(false);
	}
	wm_import_start(ps->wm, &ps->c, ps->atoms, ev->window, parent);
}

static void configure_win(session_t *ps, xcb_configure_notify_event_t *ce) {
	auto cursor = wm_find(ps->wm, ce->window);

	if (!cursor) {
		if (wm_is_consistent(ps->wm)) {
			log_error("Configure event received for unknown window %#010x",
			          ce->window);
			assert(false);
		}
		return;
	}

	wm_stack_move_to_above(ps->wm, cursor, ce->above_sibling);

	auto w = wm_ref_deref(cursor);
	if (!w) {
		log_debug("Window %#010x is unmanaged.", ce->window);
		return;
	}

	bool changed = win_set_pending_geometry(w, win_geometry_from_configure_notify(ce)) |
	               (w->a.override_redirect != ce->override_redirect);
	w->a.override_redirect = ce->override_redirect;

	if (w->state == WSTATE_MAPPED) {
		ps->pending_updates |= changed;
	}
}

static inline void ev_configure_notify(session_t *ps, xcb_configure_notify_event_t *ev) {
	log_debug("{ event: %#010x, id: %#010x, above: %#010x, override_redirect: %d }",
	          ev->event, ev->window, ev->above_sibling, ev->override_redirect);

	if (ps->overlay && ev->window == ps->overlay) {
		return;
	}

	if (ev->window == ps->c.screen_info->root) {
		configure_root(ps);
	} else {
		if (ev->window == ev->event) {
			return;
		}

		configure_win(ps, ev);
	}
}

static inline void ev_destroy_notify(session_t *ps, xcb_destroy_notify_event_t *ev) {
	log_debug("{ event: %#010x, id: %#010x }", ev->event, ev->window);

	if (ev->event != ev->window) {
		wm_disconnect(ps->wm, ev->window, ev->event, XCB_NONE);
	} else {
		wm_destroy(ps->wm, ev->window);
	}
}

static inline void ev_map_notify(session_t *ps, xcb_map_notify_event_t *ev) {
	if (ev->window == ev->event) {
		return;
	}

	if (ps->overlay && ev->window == ps->overlay) {
		if (!ps->redirected) {
			log_debug("Overlay is mapped while we are not redirected");
			auto succeeded =
			    XCB_AWAIT_VOID(xcb_unmap_window, &ps->c, ps->overlay);
			if (!succeeded) {
				log_error("Failed to unmap the overlay window");
			}
		}

		return;
	}

	auto cursor = wm_find(ps->wm, ev->window);
	if (cursor == NULL) {
		if (wm_is_consistent(ps->wm)) {
			log_debug("Map event received for unknown window %#010x, overlay "
			          "is %#010x",
			          ev->window, ps->overlay);
			assert(false);
		}
		return;
	}

	auto w = wm_ref_deref(cursor);
	if (w == NULL) {
		return;
	}
	win_set_flags(w, WIN_FLAGS_MAPPED);

	w->ever_damaged = false;

	ps->pending_updates = true;
}

static inline void ev_unmap_notify(session_t *ps, xcb_unmap_notify_event_t *ev) {
	if (ps->overlay && ev->window == ps->overlay) {
		return;
	}

	if (ev->event == ev->window) {
		return;
	}

	auto cursor = wm_find(ps->wm, ev->window);
	if (cursor == NULL) {
		if (wm_is_consistent(ps->wm)) {
			log_error("Unmap event received for unknown window %#010x", ev->window);
			assert(false);
		}
		return;
	}
	auto w = wm_ref_deref(cursor);
	if (w != NULL) {
		unmap_win_start(w);
	}
}

static inline void ev_reparent_notify(session_t *ps, xcb_reparent_notify_event_t *ev) {
	log_debug("Window %#010x has new parent: %#010x, override_redirect: %d, "
	          "send_event: %#010x",
	          ev->window, ev->parent, ev->override_redirect, ev->event);
	if (ev->event == ev->window) {
		return;
	}
	if (ev->parent != ev->event) {
		wm_disconnect(ps->wm, ev->window, ev->event, ev->parent);
	} else {
		wm_reparent(ps->wm, &ps->c, ps->atoms, ev->window, ev->parent);
	}
}

static inline void ev_circulate_notify(session_t *ps, xcb_circulate_notify_event_t *ev) {
	if (ev->event == ev->window) {
		return;
	}

	auto cursor = wm_find(ps->wm, ev->window);

	if (cursor == NULL) {
		if (wm_is_consistent(ps->wm)) {
			log_debug("Circulate event received for unknown window %#010x",
			          ev->window);
			assert(false);
		}
		return;
	}

	log_debug("Moving window %#010x (%s) to the %s", ev->window,
	          ev_window_name(ps, ev->window), ev->place == PlaceOnTop ? "top" : "bottom");
	wm_stack_move_to_end(ps->wm, cursor, ev->place == XCB_PLACE_ON_BOTTOM);
}

static inline void ev_expose(session_t *ps, xcb_expose_event_t *ev) {
	if (ev->window != ps->c.screen_info->root &&
	    (ps->overlay == XCB_NONE || ev->window != ps->overlay)) {
		return;
	}

	if (ev->count == 0) {
		force_repaint(ps);
	}
}

static inline void ev_property_notify(session_t *ps, xcb_property_notify_event_t *ev) {
	log_debug("{ atom = %#010x, window = %#010x, state = %d }", ev->atom, ev->window,
	          ev->state);
	if (unlikely(log_get_level_tls() <= LOG_LEVEL_TRACE)) {

		xcb_get_atom_name_reply_t *reply = xcb_get_atom_name_reply(
		    ps->c.c, xcb_get_atom_name(ps->c.c, ev->atom), NULL);
		const char *name = "?";
		int name_len = 1;
		if (reply) {
			name = xcb_get_atom_name_name(reply);
			name_len = xcb_get_atom_name_name_length(reply);
		}

		log_debug("{ atom = %.*s }", name_len, name);
		free(reply);
	}

	if (ps->c.screen_info->root == ev->window) {
		if (ps->o.use_ewmh_active_win && ps->atoms->a_NET_ACTIVE_WINDOW == ev->atom) {
			ev_update_focused(ps);
		} else {

			if (x_is_root_back_pixmap_atom(ps->atoms, ev->atom)) {
				root_damaged(ps);
			}
		}

		return;
	}

	ps->pending_updates = true;
	auto cursor = wm_find(ps->wm, ev->window);
	if (cursor == NULL) {
		if (wm_is_consistent(ps->wm)) {
			log_error("Property notify received for unknown window %#010x",
			          ev->window);
			assert(false);
		}
		return;
	}

	auto toplevel_cursor = wm_ref_toplevel_of(ps->wm, cursor);
	if (ev->atom == ps->atoms->aWM_STATE) {
		log_debug("WM_STATE changed for window %#010x (%s): %s", ev->window,
		          ev_window_name(ps, ev->window),
		          ev->state == XCB_PROPERTY_DELETE ? "deleted" : "set");
		wm_set_has_wm_state(ps->wm, cursor, ev->state != XCB_PROPERTY_DELETE);
	}

	if (toplevel_cursor == NULL) {
		assert(!wm_is_consistent(ps->wm));
		return;
	}

	auto client_cursor = wm_ref_client_of(toplevel_cursor) ?: toplevel_cursor;
	if (cursor != client_cursor && cursor != toplevel_cursor) {
		return;
	}

	if (ev->atom == ps->atoms->a_NET_WM_BYPASS_COMPOSITOR) {

		queue_redraw(ps);
	}

	auto toplevel = wm_ref_deref(toplevel_cursor);
	if (toplevel) {
		win_set_property_stale(toplevel, ev->atom);
	}

	if (ev->atom == ps->atoms->a_NET_WM_WINDOW_OPACITY && toplevel != NULL) {

		win_set_property_stale(toplevel, ev->atom);
	}

	if (c2_state_is_property_tracked(ps->c2_state, ev->atom)) {
		bool change_is_on_client = cursor == client_cursor;
		if (toplevel) {
			c2_window_state_mark_dirty(ps->c2_state, &toplevel->c2_state,
			                           ev->atom, change_is_on_client);

			win_set_flags(toplevel, WIN_FLAGS_FACTOR_CHANGED);
		}
	}
}

static inline void repair_win(session_t *ps, struct win *w) {

	assert(w->state == WSTATE_MAPPED || win_check_flags_all(w, WIN_FLAGS_MAPPED));

	region_t parts;
	pixman_region32_init(&parts);

	if (!w->ever_damaged) {
		auto e = xcb_request_check(
		    ps->c.c,
		    xcb_damage_subtract_checked(ps->c.c, w->damage, XCB_NONE, XCB_NONE));
		if (e) {
			if (ps->o.show_all_xerrors) {
				x_print_error(&ps->c, e->sequence, e->major_code,
				              e->minor_code, e->error_code);
			}
			free(e);
		}
		win_extents(w, &parts);
		log_debug("Window %#010x (%s) has been damaged the first time", win_id(w),
		          w->name);
	} else {
		auto cookie = xcb_damage_subtract(ps->c.c, w->damage, XCB_NONE, ps->x_region);
		if (!ps->o.show_all_xerrors) {
			x_set_error_action_ignore(&ps->c, cookie);
		}
		x_fetch_region(&ps->c, ps->x_region, &parts);
		pixman_region32_translate(&parts, w->g.x + w->g.border_width,
		                          w->g.y + w->g.border_width);
	}

	log_trace("Mark window %#010x (%s) as having received damage", win_id(w), w->name);
	w->ever_damaged = true;
	w->pixmap_damaged = true;

	if (!ps->redirected) {
		pixman_region32_fini(&parts);
		return;
	}

	pixman_region32_translate(&parts, -w->g.x, -w->g.y);
	pixman_region32_union(&w->damaged, &w->damaged, &parts);
	pixman_region32_fini(&parts);
}

static inline void ev_damage_notify(session_t *ps, xcb_damage_notify_event_t *de) {
	auto cursor = wm_find(ps->wm, de->drawable);

	if (cursor == NULL) {
		log_error("Damage notify received for unknown window %#010x", de->drawable);
		return;
	}

	auto w = wm_ref_deref(cursor);
	if (w != NULL) {
		repair_win(ps, w);
	}
}

static inline void ev_shape_notify(session_t *ps, xcb_shape_notify_event_t *ev) {
	auto cursor = wm_find(ps->wm, ev->affected_window);
	if (cursor == NULL) {
		log_error("Shape notify received for unknown window %#010x",
		          ev->affected_window);
		return;
	}

	auto w = wm_ref_deref(cursor);
	if (w == NULL || w->a.map_state == XCB_MAP_STATE_UNMAPPED) {
		return;
	}

	win_set_flags(w, WIN_FLAGS_SIZE_STALE);
	ps->pending_updates = true;
}

static inline void
ev_selection_clear(session_t *ps, xcb_selection_clear_event_t attr_unused *ev) {

	log_fatal("Another composite manager started and took the _NET_WM_CM_Sn "
	          "selection.");
	quit(ps);
}

void ev_handle(session_t *ps, xcb_generic_event_t *ev) {
	if (ps->backend_event && ps->backend_event(ps, ev)) {
		return;
	}
	xcb_window_t wid = ev_window(ps, ev);
	if (ev->response_type != ps->c.e.damage_event + XCB_DAMAGE_NOTIFY) {
		log_debug("event %10.10s serial %#010x window %#010x \"%s\"",
		          ev_name(ps, ev), ev->full_sequence, wid, ev_window_name(ps, wid));
	} else {
		log_trace("event %10.10s serial %#010x window %#010x \"%s\"",
		          ev_name(ps, ev), ev->full_sequence, wid, ev_window_name(ps, wid));
	}

	auto response_type = XCB_EVENT_RESPONSE_TYPE(ev);
	auto proc = XESetWireToEvent(ps->c.dpy, response_type, 0);
	if (proc) {
		XESetWireToEvent(ps->c.dpy, response_type, proc);
		XEvent dummy;

		uint16_t seq = ev->sequence;
		ev->sequence = (uint16_t)(LastKnownRequestProcessed(ps->c.dpy) & 0xffff);
		proc(ps->c.dpy, &dummy, (xEvent *)ev);

		ev->sequence = seq;
	}

	queue_redraw(ps);

	switch (ev->response_type) {
	case XCB_FOCUS_IN: ev_focus_in(ps, (xcb_focus_in_event_t *)ev); break;
	case XCB_FOCUS_OUT: ev_focus_out(ps, (xcb_focus_out_event_t *)ev); break;
	case XCB_CREATE_NOTIFY:
		ev_create_notify(ps, (xcb_create_notify_event_t *)ev);
		break;
	case XCB_CONFIGURE_NOTIFY:
		ev_configure_notify(ps, (xcb_configure_notify_event_t *)ev);
		break;
	case XCB_DESTROY_NOTIFY:
		ev_destroy_notify(ps, (xcb_destroy_notify_event_t *)ev);
		break;
	case XCB_MAP_NOTIFY: ev_map_notify(ps, (xcb_map_notify_event_t *)ev); break;
	case XCB_UNMAP_NOTIFY: ev_unmap_notify(ps, (xcb_unmap_notify_event_t *)ev); break;
	case XCB_REPARENT_NOTIFY:
		ev_reparent_notify(ps, (xcb_reparent_notify_event_t *)ev);
		break;
	case XCB_CIRCULATE_NOTIFY:
		ev_circulate_notify(ps, (xcb_circulate_notify_event_t *)ev);
		break;
	case XCB_EXPOSE: ev_expose(ps, (xcb_expose_event_t *)ev); break;
	case XCB_PROPERTY_NOTIFY:
		ev_property_notify(ps, (xcb_property_notify_event_t *)ev);
		break;
	case XCB_SELECTION_CLEAR:
		ev_selection_clear(ps, (xcb_selection_clear_event_t *)ev);
		break;
	default:
		if (ps->c.e.has_shape && ev->response_type == ps->c.e.shape_event) {
			ev_shape_notify(ps, (xcb_shape_notify_event_t *)ev);
			break;
		}
		if (ps->c.e.has_randr &&
		    ev->response_type ==
		        (ps->c.e.randr_event + XCB_RANDR_SCREEN_CHANGE_NOTIFY)) {
			x_update_monitors_async(&ps->c, &ps->monitors);
			break;
		}
		if (ps->c.e.damage_event + XCB_DAMAGE_NOTIFY == ev->response_type) {
			ev_damage_notify(ps, (xcb_damage_notify_event_t *)ev);
			break;
		}
	}
}
