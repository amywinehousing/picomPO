// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui

#pragma once

#include <assert.h>
#include <stdalign.h>

#include <uthash.h>
#include <xcb/xproto.h>

#include <picom/types.h>

#include "compiler.h"

struct wm;
struct win;
struct list_node;
struct x_connection;

struct subwin {
	xcb_window_t id;
	xcb_window_t toplevel;
	enum tristate has_wm_state;
	UT_hash_handle hh;
};

enum wm_tree_change_type {

	WM_TREE_CHANGE_CLIENT,

	WM_TREE_CHANGE_TOPLEVEL_KILLED,

	WM_TREE_CHANGE_TOPLEVEL_NEW,

	WM_TREE_CHANGE_TOPLEVEL_RESTACKED,

	WM_TREE_CHANGE_NONE,
};

typedef struct wm_treeid {

	alignas(8) uint64_t gen;

	xcb_window_t x;

	char padding[4];
} wm_treeid;

static const wm_treeid WM_TREEID_NONE = {.gen = 0, .x = XCB_NONE};

static_assert(sizeof(wm_treeid) == 16, "wm_treeid size is not 16 bytes");
static_assert(alignof(wm_treeid) == 8, "wm_treeid alignment is not 8 bytes");

struct wm_change {
	enum wm_tree_change_type type;

	struct wm_ref *toplevel;
	struct {
		wm_treeid old;
		wm_treeid new_;
	} client;
};

struct wm_ref;
struct atom;

static inline bool wm_treeid_eq(wm_treeid a, wm_treeid b) {
	return a.gen == b.gen && a.x == b.x;
}

struct wm *wm_new(void);
void wm_free(struct wm *wm);

struct wm_ref *wm_focused_win(struct wm *wm);

const struct wm_ref *wm_focused_leader(struct wm *wm);

struct wm_ref *attr_pure wm_find(const struct wm *wm, xcb_window_t id);

struct wm_ref *attr_pure wm_find_by_client(const struct wm *wm, xcb_window_t client);

struct wm_ref *attr_pure wm_ref_toplevel_of(const struct wm *wm, struct wm_ref *cursor);

struct wm_ref *attr_pure wm_ref_client_of(struct wm_ref *cursor);

struct wm_ref *attr_pure wm_ref_below(const struct wm_ref *cursor);
struct wm_ref *attr_pure wm_ref_above(const struct wm_ref *cursor);
struct wm_ref *attr_pure wm_root_ref(const struct wm *wm);

struct wm_ref *attr_pure wm_ref_topmost_child(const struct wm_ref *cursor);
struct wm_ref *attr_pure wm_ref_bottommost_child(const struct wm_ref *cursor);

void wm_stack_move_to_above(struct wm *wm, struct wm_ref *cursor, xcb_window_t below);

void wm_stack_move_to_end(struct wm *wm, struct wm_ref *cursor, bool to_bottom);

struct win *attr_pure wm_ref_deref(const struct wm_ref *cursor);
xcb_window_t attr_pure wm_ref_win_id(const struct wm_ref *cursor);
wm_treeid attr_pure wm_ref_treeid(const struct wm_ref *cursor);

void wm_ref_set(struct wm_ref *cursor, struct win *w);

void wm_ref_set_focused(struct wm *wm, struct wm_ref *cursor);
void wm_ref_set_leader(struct wm *wm, struct wm_ref *cursor, xcb_window_t leader);

const struct wm_ref *wm_ref_leader(const struct wm_ref *cursor);
bool attr_pure wm_ref_is_zombie(const struct wm_ref *cursor);

void wm_refresh_leaders(struct wm *wm);

void wm_destroy(struct wm *wm, xcb_window_t wid);

void wm_reap_zombie(struct wm_ref *zombie);
void wm_reparent(struct wm *wm, struct x_connection *c, struct atom *atoms,
                 xcb_window_t wid, xcb_window_t parent);

void wm_disconnect(struct wm *wm, xcb_window_t child, xcb_window_t parent,
                   xcb_window_t new_parent);
void wm_set_has_wm_state(struct wm *wm, struct wm_ref *cursor, bool has_wm_state);

void wm_import_start(struct wm *wm, struct x_connection *c, struct atom *atoms,
                     xcb_window_t wid, struct wm_ref *parent);

bool wm_has_tree_changes(const struct wm *wm);

struct wm_change wm_dequeue_change(struct wm *wm);

bool wm_is_consistent(const struct wm *wm);

struct wm_ref *wm_new_mock_window(struct wm *wm, xcb_window_t wid);
void wm_free_mock_window(struct wm *wm, struct wm_ref *cursor);
