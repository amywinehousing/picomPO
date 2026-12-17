#pragma once

#include <stdalign.h>

#include <uthash.h>
#include <xcb/xproto.h>

#include "utils/list.h"

#include "wm.h"

struct wm_tree {

	uint64_t gen;

	struct wm_tree_node *nodes;
	struct wm_tree_node *root;

	struct list_node changes;
	struct list_node free_changes;
};

struct wm_query_tree_request;

struct wm_tree_node {
	UT_hash_handle hh;

	struct list_node siblings;
	struct list_node children;

	wm_treeid id;

	struct win *win;
	struct wm_tree_node *parent;

	struct wm_tree_node *client_window;

	struct wm_tree_node *leader_final;
	xcb_window_t leader;

	bool has_wm_state : 1;

	bool is_zombie : 1;
	bool visited : 1;

	bool receiving_events : 1;

	bool tree_queried : 1;
};

struct wm_tree_change {
	wm_treeid toplevel;
	union {

		struct {
			struct wm_tree_node *toplevel;

			wm_treeid old, new_;
		} client;

		struct wm_tree_node *killed;
		struct wm_tree_node *new_;
	};

	enum wm_tree_change_type type;
};

void wm_tree_clear(struct wm_tree *tree);
struct wm_tree_node *attr_pure wm_tree_find(const struct wm_tree *tree, xcb_window_t id);

struct wm_tree_node *attr_pure wm_tree_find_toplevel_for(const struct wm_tree *tree,
                                                         struct wm_tree_node *node);
struct wm_tree_node *attr_pure wm_tree_next(struct wm_tree_node *node,
                                            struct wm_tree_node *subroot);

struct wm_tree_node *wm_tree_new_window(struct wm_tree *tree, xcb_window_t id);
void wm_tree_add_window(struct wm_tree *tree, struct wm_tree_node *node);
void wm_tree_destroy_window(struct wm_tree *tree, struct wm_tree_node *node);

struct wm_tree_node *must_use wm_tree_detach(struct wm_tree *tree, struct wm_tree_node *subroot);

void wm_tree_attach(struct wm_tree *tree, struct wm_tree_node *child,
                    struct wm_tree_node *parent);
void wm_tree_move_to_above(struct wm_tree *tree, struct wm_tree_node *node,
                           struct wm_tree_node *other);

void wm_tree_move_to_end(struct wm_tree *tree, struct wm_tree_node *node, bool to_bottom);
struct wm_tree_change wm_tree_dequeue_change(struct wm_tree *tree);
void wm_tree_reap_zombie(struct wm_tree_node *zombie);
void wm_tree_set_wm_state(struct wm_tree *tree, struct wm_tree_node *node, bool has_wm_state);
struct wm_tree_node *attr_pure wm_tree_find_client(struct wm_tree_node *subroot);

static inline void wm_tree_init(struct wm_tree *tree) {
	tree->nodes = NULL;
	tree->gen = 1;
	list_init_head(&tree->changes);
	list_init_head(&tree->free_changes);
}
