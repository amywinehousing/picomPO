// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui

#include <stddef.h>
#include <uthash.h>
#include <xcb/xproto.h>

#include "common.h"
#include "log.h"
#include "utils/list.h"
#include "x.h"

#include "win.h"
#include "wm.h"
#include "wm_internal.h"

struct wm_query_tree_request {
	struct x_async_request_base base;
	struct wm *wm;
	struct atom *atoms;
	xcb_window_t wid;
};

struct wm_get_property_request {
	struct x_async_request_base base;
	struct wm *wm;
	xcb_window_t wid;
};

struct wm {

	struct wm_tree_node *focused_win;
	struct wm_tree tree;

	struct wm_tree_node orphan_root;

	unsigned n_pending_imports;

	bool needs_leader_refresh;
};

struct wm_ref {
	struct list_node inner;
};
static_assert(offsetof(struct wm_ref, inner) == 0, "wm_cursor should be usable as a "
                                                   "wm_tree_node");
static_assert(alignof(struct wm_ref) == alignof(struct list_node),
              "wm_cursor should have the same alignment as wm_tree_node");

static inline const struct wm_tree_node *to_tree_node(const struct wm_ref *cursor) {
	return cursor != NULL ? list_entry(&cursor->inner, struct wm_tree_node, siblings)
	                      : NULL;
}

static inline struct wm_tree_node *to_tree_node_mut(struct wm_ref *cursor) {
	return cursor != NULL ? list_entry(&cursor->inner, struct wm_tree_node, siblings)
	                      : NULL;
}

xcb_window_t wm_ref_win_id(const struct wm_ref *cursor) {
	return to_tree_node(cursor)->id.x;
}

wm_treeid wm_ref_treeid(const struct wm_ref *cursor) {
	return to_tree_node(cursor)->id;
}

struct win *wm_ref_deref(const struct wm_ref *cursor) {
	auto node = to_tree_node(cursor);
	if (node->parent == NULL) {
		log_error("Trying to dereference a root node. Expect malfunction.");
		return NULL;
	}
	if (node->parent->parent != NULL) {

		return NULL;
	}
	return node->win;
}

void wm_ref_set(struct wm_ref *cursor, struct win *w) {
	to_tree_node_mut(cursor)->win = w;
}

void wm_ref_set_focused(struct wm *wm, struct wm_ref *cursor) {
	auto node = to_tree_node_mut(cursor);
	if (wm->focused_win == node) {
		return;
	}

	log_debug("Focused window changed from %#010x to %#010x",
	          wm->focused_win ? wm->focused_win->id.x : 0, node ? node->id.x : 0);
	wm->focused_win = node;
}

void wm_ref_set_leader(struct wm *wm, struct wm_ref *cursor, xcb_window_t leader) {

	struct wm_tree_node *node =
	    wm_tree_find_toplevel_for(&wm->tree, to_tree_node_mut(cursor));
	if (node->leader == leader) {
		return;
	}

	wm->needs_leader_refresh = true;
	node->leader = leader;
}

struct wm_ref *wm_focused_win(struct wm *wm) {
	return wm->focused_win ? (struct wm_ref *)&wm->focused_win->siblings : NULL;
}

const struct wm_ref *wm_focused_leader(struct wm *wm) {
	return wm->focused_win != NULL
	           ? (struct wm_ref *)&wm->focused_win->leader_final->siblings
	           : NULL;
}

const struct wm_ref *wm_ref_leader(const struct wm_ref *cursor) {
	auto node = to_tree_node(cursor);
	return (struct wm_ref *)&node->leader_final->siblings;
}

bool wm_ref_is_zombie(const struct wm_ref *cursor) {
	return to_tree_node(cursor)->is_zombie;
}

struct wm_ref *wm_ref_below(const struct wm_ref *cursor) {
	return &to_tree_node(cursor)->parent->children != cursor->inner.next
	           ? (struct wm_ref *)cursor->inner.next
	           : NULL;
}

struct wm_ref *wm_ref_above(const struct wm_ref *cursor) {
	return &to_tree_node(cursor)->parent->children != cursor->inner.prev
	           ? (struct wm_ref *)cursor->inner.prev
	           : NULL;
}

struct wm_ref *wm_root_ref(const struct wm *wm) {
	return (struct wm_ref *)&wm->tree.root->siblings;
}

struct wm_ref *wm_ref_topmost_child(const struct wm_ref *cursor) {
	auto node = to_tree_node(cursor);
	return !list_is_empty(&node->children) ? (struct wm_ref *)node->children.next : NULL;
}

struct wm_ref *wm_ref_bottommost_child(const struct wm_ref *cursor) {
	auto node = to_tree_node(cursor);
	return !list_is_empty(&node->children) ? (struct wm_ref *)node->children.prev : NULL;
}

struct wm_ref *wm_find(const struct wm *wm, xcb_window_t id) {
	auto node = wm_tree_find(&wm->tree, id);
	return node != NULL ? (struct wm_ref *)&node->siblings : NULL;
}

struct wm_ref *wm_find_by_client(const struct wm *wm, xcb_window_t client) {
	auto node = wm_tree_find(&wm->tree, client);
	if (node == NULL || node->parent == NULL) {

		return NULL;
	}
	auto toplevel = wm_tree_find_toplevel_for(&wm->tree, node);
	return toplevel != NULL ? (struct wm_ref *)&toplevel->siblings : NULL;
}

struct wm_ref *wm_ref_toplevel_of(const struct wm *wm, struct wm_ref *cursor) {
	auto toplevel = wm_tree_find_toplevel_for(&wm->tree, to_tree_node_mut(cursor));
	return toplevel != NULL ? (struct wm_ref *)&toplevel->siblings : NULL;
}

struct wm_ref *wm_ref_client_of(struct wm_ref *cursor) {
	auto client = to_tree_node(cursor)->client_window;
	return client != NULL ? (struct wm_ref *)&client->siblings : NULL;
}

struct wm_ref *wm_stack_end(struct wm *wm) {
	return (struct wm_ref *)&wm->tree.root->children;
}

static struct wm_tree_node *wm_find_leader(struct wm *wm, struct wm_tree_node *node) {
	if (node->leader_final != NULL) {
		if (node->visited) {
			log_warn("Window %#010x is part of a cycle in the leadership "
			         "tree",
			         node->id.x);
		}
		return node->leader_final;
	}

	node->leader_final = node;
	if (node->leader != node->id.x) {
		auto leader_node = wm_tree_find(&wm->tree, node->leader);
		if (leader_node == NULL) {
			return node->leader_final;
		}
		leader_node = wm_tree_find_toplevel_for(&wm->tree, leader_node);
		if (leader_node == NULL) {
			log_debug("Cannot find toplevel for leader %#010x of window "
			          "%#010x. tree consistency: %d",
			          node->leader, node->id.x, wm_is_consistent(wm));
			wm->needs_leader_refresh = true;
			return node->leader_final;
		}
		node->visited = true;
		node->leader_final = wm_find_leader(wm, leader_node);
		node->visited = false;
	}
	return node->leader_final;
}

void wm_refresh_leaders(struct wm *wm) {
	if (!wm->needs_leader_refresh) {
		return;
	}
	log_debug("Refreshing window leaders, tree consistency: %d", wm_is_consistent(wm));
	wm->needs_leader_refresh = false;
	list_foreach(struct wm_tree_node, i, &wm->tree.root->children, siblings) {
		if (i->is_zombie) {

			continue;
		}
		i->leader_final = NULL;
	}
	list_foreach(struct wm_tree_node, i, &wm->tree.root->children, siblings) {
		if (i->is_zombie) {
			continue;
		}
		wm_find_leader(wm, i);
		BUG_ON_NULL(i->leader_final);
		log_verbose("Window %#010x has leader %#010x", i->id.x,
		            i->leader_final->id.x);
	}
	if (wm->needs_leader_refresh) {
		log_debug("Leaders not fully resolved, will try again later.");
	}
}

void wm_stack_move_to_above(struct wm *wm, struct wm_ref *cursor, xcb_window_t below) {
	BUG_ON_NULL(cursor);
	auto node = to_tree_node_mut(cursor);
	if (node->parent == &wm->orphan_root) {

		log_debug("Ignoring restack request for orphaned window %#010x", node->id.x);
		return;
	}
	if (below == XCB_NONE) {

		wm_tree_move_to_end(&wm->tree, node,  true);
		return;
	}

	auto below_node = wm_tree_find(&wm->tree, below);
	if (below_node == NULL) {
		log_error("Trying to restack window %#010x, but its sibling window "
		          "%#010x is not in our tree. Expect malfunction.",
		          node->id.x, below);
		assert(false);
		return;
	}
	wm_tree_move_to_above(&wm->tree, node, below_node);
}

void wm_stack_move_to_end(struct wm *wm, struct wm_ref *cursor, bool to_bottom) {
	auto node = to_tree_node_mut(cursor);
	if (node->parent == &wm->orphan_root) {
		return;
	}
	wm_tree_move_to_end(&wm->tree, node, to_bottom);
}

struct wm *wm_new(void) {
	auto wm = ccalloc(1, struct wm);
	wm_tree_init(&wm->tree);
	list_init_head(&wm->orphan_root.children);
	wm->n_pending_imports = 0;
	return wm;
}

void wm_free(struct wm *wm) {

	if (wm->tree.root != NULL) {
		wm_stack_foreach_safe(wm, i, next) {
			auto w = wm_ref_deref(i);
			auto tree_node = to_tree_node_mut(i);
			free(w);

			if (tree_node->is_zombie) {

				log_debug("Leftover zombie node for window %#010x",
				          tree_node->id.x);
				wm_tree_reap_zombie(tree_node);
			}
		}
	}
	wm_tree_clear(&wm->tree);
	assert(wm_is_consistent(wm));
	assert(list_is_empty(&wm->orphan_root.children));

	free(wm);
}

static void wm_move_win(struct wm_tree_node *from, struct wm_tree_node *to) {
	if (from->win != NULL) {
		from->win->tree_ref = (struct wm_ref *)&to->siblings;
	}
	to->win = from->win;
	from->win = NULL;
}

static void wm_detach_inner(struct wm *wm, struct wm_tree_node *child) {
	auto zombie = wm_tree_detach(&wm->tree, child);
	assert(zombie != NULL || child->win == NULL);
	if (zombie != NULL) {
		wm_move_win(child, zombie);
	}
}

void wm_disconnect(struct wm *wm, xcb_window_t child, xcb_window_t parent,
                   xcb_window_t new_parent) {
	auto parent_node = wm_tree_find(&wm->tree, parent);
	auto new_parent_node = wm_tree_find(&wm->tree, new_parent);
	BUG_ON_NULL(parent_node);

	auto child_node = wm_tree_find(&wm->tree, child);
	if (child_node == NULL) {

		log_debug("Child window %#010x of %#010x is not in our tree, ignoring",
		          child, parent);
		return;
	}

	BUG_ON(child_node->parent != parent_node &&
	       (parent_node->tree_queried || child_node->parent != &wm->orphan_root));

	wm_detach_inner(wm, child_node);
	if ((new_parent_node != NULL && new_parent_node->receiving_events) ||
	    child_node->receiving_events) {

		log_debug("Disconnecting window %#010x from window %#010x", child, parent);
		wm_tree_attach(&wm->tree, child_node, &wm->orphan_root);
	} else {

		log_debug("Destroy window %#010x because we can't keep track of it", child);
		HASH_DEL(wm->tree.nodes, child_node);
		free(child_node);
	}
}

void wm_destroy(struct wm *wm, xcb_window_t wid) {
	struct wm_tree_node *node = wm_tree_find(&wm->tree, wid);
	BUG_ON_NULL(node);

	log_debug("Destroying window %#010x", wid);

	if (!list_is_empty(&node->children)) {
		log_error("Window %#010x is destroyed but it still has children. "
		          "Orphaning them.",
		          wid);
		list_foreach(struct wm_tree_node, i, &node->children, siblings) {
			log_error("  Child: %#010x", i->id.x);
		}
		list_splice(&node->children, &wm->orphan_root.children);
	}

	if (node == wm->focused_win) {
		wm->focused_win = NULL;
	}

	wm_detach_inner(wm, node);

	HASH_DEL(wm->tree.nodes, node);
	free(node);
}

void wm_reap_zombie(struct wm_ref *zombie) {
	wm_tree_reap_zombie(to_tree_node_mut(zombie));
}

struct wm_wid_or_node {
	union {
		xcb_window_t wid;
		struct wm_tree_node *node;
	};
	bool is_wid;
};

static void wm_import_start_inner(struct wm *wm, struct x_connection *c, struct atom *atoms,
                                  xcb_window_t wid, struct wm_tree_node *parent);

static void wm_reparent_inner(struct wm *wm, struct x_connection *c, struct atom *atoms,
                              xcb_window_t wid, struct wm_tree_node *new_parent) {
	BUG_ON_NULL(new_parent);
	auto window = wm_tree_find(&wm->tree, wid);

	if (window == NULL) {
		if (new_parent->tree_queried) {

			wm_import_start_inner(wm, c, atoms, wid, new_parent);
		}
		return;
	}

	if (window->parent == new_parent) {

		BUG_ON(!new_parent->tree_queried);
		wm_tree_move_to_end(&wm->tree, window, false);
		return;
	}

	BUG_ON(window->parent != &wm->orphan_root);

	if (!new_parent->tree_queried) {
		log_debug("Window %#010x is attached to window %#010x that is currently "
		          "been queried, orphaning.",
		          window->id.x, new_parent->id.x);
		return;
	}

	log_debug("Reparented window %#010x to window %#010x", window->id.x,
	          new_parent->id.x);
	BUG_ON(wm_tree_detach(&wm->tree, window) != NULL);
	wm_tree_attach(&wm->tree, window, new_parent);
}

void wm_reparent(struct wm *wm, struct x_connection *c, struct atom *atoms,
                 xcb_window_t wid, xcb_window_t parent) {
	return wm_reparent_inner(wm, c, atoms, wid, wm_tree_find(&wm->tree, parent));
}

void wm_set_has_wm_state(struct wm *wm, struct wm_ref *cursor, bool has_wm_state) {
	wm_tree_set_wm_state(&wm->tree, to_tree_node_mut(cursor), has_wm_state);
}

static const xcb_event_mask_t WM_IMPORT_EV_MASK = XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY |
                                                  XCB_EVENT_MASK_STRUCTURE_NOTIFY |
                                                  XCB_EVENT_MASK_PROPERTY_CHANGE;

static void
wm_handle_query_tree_reply(struct x_connection *c, struct x_async_request_base *base,
                           const xcb_raw_generic_event_t *reply_or_error) {
	auto req = (struct wm_query_tree_request *)base;
	auto atoms = req->atoms;
	auto wm = req->wm;
	auto node = wm_tree_find(&wm->tree, req->wid);
	free(req);

	wm->n_pending_imports--;

	if (reply_or_error == NULL) {

		return;
	}

	if (node == NULL) {

		if (reply_or_error->response_type != 0) {
			log_debug("Ignoring query tree reply for window not in our "
			          "tree.");
			BUG_ON(wm_is_consistent(wm));
		}
		return;
	}

	if (!node->receiving_events) {
		log_debug("Window ID %#010x is destroyed then reused, and hasn't had "
		          "event mask set yet.",
		          node->id.x);
		return;
	}

	if (reply_or_error->response_type == 0) {

		xcb_generic_error_t *err = (xcb_generic_error_t *)reply_or_error;
		log_error("Query tree request for window %#010x failed with error %s.",
		          node == NULL ? 0 : node->id.x, x_strerror(c, err));
		BUG_ON(false);
	}

	if (node->tree_queried) {
		log_debug("Window %#010x has already been queried.", node->id.x);
		return;
	}

	node->tree_queried = true;

	auto reply = (const xcb_query_tree_reply_t *)reply_or_error;
	log_debug("Finished querying tree for window %#010x", node->id.x);

	auto children = xcb_query_tree_children(reply);
	log_debug("Window %#010x has %d children", node->id.x,
	          xcb_query_tree_children_length(reply));
	for (int i = 0; i < xcb_query_tree_children_length(reply); i++) {
		auto child = children[i];

		wm_reparent_inner(wm, c, atoms, child, node);
	}
}

static void
wm_handle_get_wm_state_reply(struct x_connection *c, struct x_async_request_base *base,
                             const xcb_raw_generic_event_t *reply_or_error) {
	auto req = (struct wm_get_property_request *)base;
	if (reply_or_error == NULL) {
		free(req);
		return;
	}

	if (reply_or_error->response_type == 0) {

		xcb_generic_error_t *err = (xcb_generic_error_t *)reply_or_error;
		log_debug("Get WM_STATE request for window %#010x failed with "
		          "error %s",
		          req->wid, x_strerror(c, err));
		free(req);
		return;
	}

	auto node = wm_tree_find(&req->wm->tree, req->wid);
	if (node == NULL) {

		free(req);
		return;
	}
	auto reply = (const xcb_get_property_reply_t *)reply_or_error;
	wm_tree_set_wm_state(&req->wm->tree, node, reply->type != XCB_NONE);
	free(req);
}

struct wm_set_event_mask_request {
	struct x_async_request_base base;
	struct wm *wm;
	struct atom *atoms;
	xcb_window_t wid;
};

static void
wm_handle_set_event_mask_reply(struct x_connection *c, struct x_async_request_base *base,
                               const xcb_raw_generic_event_t *reply_or_error) {
	auto req = (struct wm_set_event_mask_request *)base;
	auto wm = req->wm;
	auto atoms = req->atoms;
	auto wid = req->wid;
	free(req);

	if (reply_or_error == NULL) {
		goto end_import;
	}
	if (reply_or_error->response_type == 0) {
		log_debug("Failed to set event mask for window %#010x: %s, ignoring this "
		          "window.",
		          wid, x_strerror(c, (const xcb_generic_error_t *)reply_or_error));
		goto end_import;
	}

	auto node = wm_tree_find(&wm->tree, wid);
	if (node == NULL) {

		node = wm_tree_new_window(&wm->tree, wid);
		wm_tree_add_window(&wm->tree, node);
		wm_tree_attach(&wm->tree, node, &wm->orphan_root);
	}

	if (node->receiving_events) {

		log_debug("Event mask already set for window %#010x", wid);
		goto end_import;
	}

	log_debug("Event mask set for window %#010x, sending query tree.", wid);
	node->receiving_events = true;

	{
		auto req2 = ccalloc(1, struct wm_query_tree_request);
		req2->base.callback = wm_handle_query_tree_reply;
		req2->wid = node->id.x;
		req2->wm = wm;
		req2->atoms = atoms;
		x_async_query_tree(c, node->id.x, &req2->base);
	}

	{
		auto req2 = ccalloc(1, struct wm_get_property_request);
		req2->base.callback = wm_handle_get_wm_state_reply;
		req2->wm = wm;
		req2->wid = node->id.x;
		x_async_get_property(c, node->id.x, atoms->aWM_STATE, XCB_ATOM_ANY, 0, 2,
		                     &req2->base);
	}
	return;

end_import:
	wm->n_pending_imports--;
}

static void wm_import_start_inner(struct wm *wm, struct x_connection *c, struct atom *atoms,
                                  xcb_window_t wid, struct wm_tree_node *parent) {

	auto new = wm_tree_new_window(&wm->tree, wid);
	wm_tree_add_window(&wm->tree, new);
	wm_tree_attach(&wm->tree, new, parent);

	log_debug("Starting import process for window %#010x", new->id.x);

	auto req = ccalloc(1, struct wm_set_event_mask_request);
	req->base.callback = wm_handle_set_event_mask_reply;
	req->wid = wid;
	req->atoms = atoms;
	req->wm = wm;
	x_async_change_window_attributes(
	    c, wid, XCB_CW_EVENT_MASK, (const uint32_t[]){WM_IMPORT_EV_MASK}, &req->base);

	wm->n_pending_imports++;
}

void wm_import_start(struct wm *wm, struct x_connection *c, struct atom *atoms,
                     xcb_window_t wid, struct wm_ref *parent) {
	struct wm_tree_node *parent_node = parent != NULL ? to_tree_node_mut(parent) : NULL;
	if (parent_node != NULL && !parent_node->tree_queried) {

		return;
	}

	wm_import_start_inner(wm, c, atoms, wid, parent_node);
}

bool wm_is_consistent(const struct wm *wm) {
	return wm->n_pending_imports == 0 && list_is_empty(&wm->orphan_root.children);
}

bool wm_has_tree_changes(const struct wm *wm) {
	return !list_is_empty(&wm->tree.changes);
}

struct wm_change wm_dequeue_change(struct wm *wm) {
	auto tree_change = wm_tree_dequeue_change(&wm->tree);
	struct wm_change ret = {
	    .type = tree_change.type,
	    .toplevel = NULL,
	};
	switch (tree_change.type) {
	case WM_TREE_CHANGE_CLIENT:
		ret.client.old = tree_change.client.old;
		ret.client.new_ = tree_change.client.new_;
		ret.toplevel = (struct wm_ref *)&tree_change.client.toplevel->siblings;
		break;
	case WM_TREE_CHANGE_TOPLEVEL_KILLED:
		ret.toplevel = (struct wm_ref *)&tree_change.killed->siblings;
		wm->needs_leader_refresh = true;
		break;
	case WM_TREE_CHANGE_TOPLEVEL_NEW:
		ret.toplevel = (struct wm_ref *)&tree_change.new_->siblings;
		wm->needs_leader_refresh = true;
		break;
	default: break;
	}
	return ret;
}

struct wm_ref *wm_new_mock_window(struct wm *wm, xcb_window_t wid) {
	auto node = wm_tree_new_window(&wm->tree, wid);
	return (struct wm_ref *)&node->siblings;
}
void wm_free_mock_window(struct wm *  , struct wm_ref *cursor) {
	free(to_tree_node_mut(cursor));
}
