// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui <yshuiv7@gmail.com>

#include <uthash.h>
#include <xcb/xproto.h>

#include "log.h"
#include "utils/list.h"
#include "utils/misc.h"

#include "wm.h"
#include "wm_internal.h"

struct wm_tree_change_list {
	struct wm_tree_change item;
	struct list_node siblings;
};

void wm_tree_reap_zombie(struct wm_tree_node *zombie) {
	BUG_ON(!zombie->is_zombie);
	list_remove(&zombie->siblings);
	free(zombie);
}

static void wm_tree_enqueue_change(struct wm_tree *tree, struct wm_tree_change change) {
	struct wm_tree_change_list *change_list;
	if (!list_is_empty(&tree->free_changes)) {
		change_list = list_entry(tree->free_changes.next,
		                         struct wm_tree_change_list, siblings);
		list_remove(&change_list->siblings);
	} else {
		change_list = cmalloc(struct wm_tree_change_list);
	}

	change_list->item = change;
	list_insert_before(&tree->changes, &change_list->siblings);
}

static bool wm_tree_enqueue_toplevel_killed(struct wm_tree *tree, wm_treeid toplevel,
                                            struct wm_tree_node *zombie) {

	bool found = false;
	list_foreach_safe(struct wm_tree_change_list, i, &tree->changes, siblings) {
		if (!wm_treeid_eq(i->item.toplevel, toplevel)) {
			continue;
		}
		if (i->item.type == WM_TREE_CHANGE_TOPLEVEL_NEW) {
			list_remove(&i->siblings);
			list_insert_after(&tree->free_changes, &i->siblings);
			found = true;
		} else if (found) {

			list_remove(&i->siblings);
			list_insert_after(&tree->free_changes, &i->siblings);
		} else if (i->item.type == WM_TREE_CHANGE_CLIENT) {

			i->item.client.toplevel = zombie;
		}
	}
	if (found) {
		wm_tree_reap_zombie(zombie);
		return true;
	}

	wm_tree_enqueue_change(tree, (struct wm_tree_change){
	                                 .toplevel = toplevel,
	                                 .type = WM_TREE_CHANGE_TOPLEVEL_KILLED,
	                                 .killed = zombie,
	                             });
	return false;
}

static void wm_tree_enqueue_client_change(struct wm_tree *tree, struct wm_tree_node *toplevel,
                                          wm_treeid old_client, wm_treeid new_client) {

	list_foreach_safe(struct wm_tree_change_list, i, &tree->changes, siblings) {
		if (!wm_treeid_eq(i->item.toplevel, toplevel->id) ||
		    i->item.type != WM_TREE_CHANGE_CLIENT) {
			continue;
		}

		if (!wm_treeid_eq(i->item.client.new_, old_client)) {
			log_warn("Inconsistent client change for toplevel "
			         "%#010x. Missing changes from %#010x to %#010x. "
			         "Possible bug.",
			         toplevel->id.x, i->item.client.new_.x, old_client.x);
		}

		i->item.client.new_ = new_client;
		if (wm_treeid_eq(i->item.client.old, new_client)) {
			list_remove(&i->siblings);
			list_insert_after(&tree->free_changes, &i->siblings);
		}
		return;
	}
	wm_tree_enqueue_change(tree, (struct wm_tree_change){
	                                 .toplevel = toplevel->id,
	                                 .type = WM_TREE_CHANGE_CLIENT,
	                                 .client =
	                                     {
	                                         .toplevel = toplevel,
	                                         .old = old_client,
	                                         .new_ = new_client,
	                                     },
	                             });
}

static void wm_tree_enqueue_toplevel_new(struct wm_tree *tree, struct wm_tree_node *toplevel) {

	wm_tree_enqueue_change(tree, (struct wm_tree_change){
	                                 .toplevel = toplevel->id,
	                                 .type = WM_TREE_CHANGE_TOPLEVEL_NEW,
	                                 .new_ = toplevel,
	                             });
}

static void wm_tree_enqueue_toplevel_restacked(struct wm_tree *tree) {
	list_foreach(struct wm_tree_change_list, i, &tree->changes, siblings) {
		if (i->item.type == WM_TREE_CHANGE_TOPLEVEL_RESTACKED ||
		    i->item.type == WM_TREE_CHANGE_TOPLEVEL_NEW ||
		    i->item.type == WM_TREE_CHANGE_TOPLEVEL_KILLED) {

			return;
		}
	}
	wm_tree_enqueue_change(tree, (struct wm_tree_change){
	                                 .type = WM_TREE_CHANGE_TOPLEVEL_RESTACKED,
	                             });
}

struct wm_tree_change wm_tree_dequeue_change(struct wm_tree *tree) {
	if (list_is_empty(&tree->changes)) {
		return (struct wm_tree_change){.type = WM_TREE_CHANGE_NONE};
	}

	auto change = list_entry(tree->changes.next, struct wm_tree_change_list, siblings);
	list_remove(&change->siblings);
	list_insert_after(&tree->free_changes, &change->siblings);
	return change->item;
}

struct wm_tree_node *wm_tree_next(struct wm_tree_node *node, struct wm_tree_node *subroot) {
	if (node == NULL) {
		return NULL;
	}

	if (!list_is_empty(&node->children)) {

		return list_entry(node->children.next, struct wm_tree_node, siblings);
	}

	while (node != subroot && node->siblings.next == &node->parent->children) {

		node = node->parent;
	}
	if (node == subroot) {

		return NULL;
	}
	return list_entry(node->siblings.next, struct wm_tree_node, siblings);
}

struct wm_tree_node *attr_pure wm_tree_find_client(struct wm_tree_node *subroot) {
	if (subroot->has_wm_state) {
		log_debug("Toplevel %#010x has WM_STATE set, weird. Using itself as its "
		          "client window.",
		          subroot->id.x);
		return subroot;
	}

	BUG_ON(subroot->parent == NULL);

	for (auto curr = subroot; curr != NULL; curr = wm_tree_next(curr, subroot)) {
		if (curr->has_wm_state) {
			return curr;
		}
	}

	return NULL;
}

struct wm_tree_node *wm_tree_find(const struct wm_tree *tree, xcb_window_t id) {
	struct wm_tree_node *node = NULL;
	HASH_FIND_INT(tree->nodes, &id, node);
	return node;
}

struct wm_tree_node *
wm_tree_find_toplevel_for(const struct wm_tree *tree, struct wm_tree_node *node) {
	BUG_ON_NULL(node);
	BUG_ON_NULL(node->parent);

	struct wm_tree_node *toplevel;
	for (auto curr = node; curr->parent != NULL; curr = curr->parent) {
		toplevel = curr;
	}
	return toplevel->parent == tree->root ? toplevel : NULL;
}

void wm_tree_set_wm_state(struct wm_tree *tree, struct wm_tree_node *node, bool has_wm_state) {
	BUG_ON(node == NULL);

	if (node->has_wm_state == has_wm_state) {
		log_debug("WM_STATE unchanged call (window %#010x, WM_STATE %d).",
		          node->id.x, has_wm_state);
		return;
	}

	node->has_wm_state = has_wm_state;
	BUG_ON(node->parent == NULL);

	struct wm_tree_node *toplevel = wm_tree_find_toplevel_for(tree, node);
	if (toplevel == NULL) {
		return;
	}

	if (toplevel == node) {
		log_debug("Setting WM_STATE on a toplevel window %#010x, weird.", node->id.x);
	}

	if (!has_wm_state && toplevel->client_window == node) {
		auto new_client = wm_tree_find_client(toplevel);
		toplevel->client_window = new_client;
		wm_tree_enqueue_client_change(
		    tree, toplevel, node->id,
		    new_client != NULL ? new_client->id : WM_TREEID_NONE);
	} else if (has_wm_state && toplevel->client_window == NULL) {
		toplevel->client_window = node;
		wm_tree_enqueue_client_change(tree, toplevel, WM_TREEID_NONE, node->id);
	} else if (has_wm_state) {

		log_debug("Toplevel window %#010x already has a client window "
		          "%#010x, ignoring new client window %#010x. I don't "
		          "like your window manager.",
		          toplevel->id.x, toplevel->client_window->id.x, node->id.x);
	}
}

struct wm_tree_node *wm_tree_new_window(struct wm_tree *tree, xcb_window_t id) {
	auto node = ccalloc(1, struct wm_tree_node);
	node->id.x = id;
	node->id.gen = tree->gen++;
	node->has_wm_state = false;
	node->receiving_events = false;
	node->is_zombie = false;
	node->visited = false;
	node->leader = id;
	list_init_head(&node->children);
	return node;
}

void wm_tree_add_window(struct wm_tree *tree, struct wm_tree_node *node) {
	HASH_ADD_INT(tree->nodes, id.x, node);
}

static void
wm_tree_refresh_client_and_queue_change(struct wm_tree *tree, struct wm_tree_node *toplevel) {
	BUG_ON_NULL(toplevel);
	BUG_ON_NULL(toplevel->parent);
	BUG_ON(toplevel->parent->parent != NULL);
	auto new_client = wm_tree_find_client(toplevel);
	if (new_client != toplevel->client_window) {
		wm_treeid old_client_id = WM_TREEID_NONE, new_client_id = WM_TREEID_NONE;
		if (toplevel->client_window != NULL) {
			old_client_id = toplevel->client_window->id;
		}
		if (new_client != NULL) {
			new_client_id = new_client->id;
		}
		log_debug("Toplevel window %#010x had client window %#010x, now has "
		          "%#010x.",
		          toplevel->id.x, old_client_id.x, new_client_id.x);
		toplevel->client_window = new_client;
		wm_tree_enqueue_client_change(tree, toplevel, old_client_id, new_client_id);
	}
}

struct wm_tree_node *wm_tree_detach(struct wm_tree *tree, struct wm_tree_node *subroot) {
	BUG_ON(subroot == NULL);
	BUG_ON(subroot->parent == NULL);

	auto toplevel = wm_tree_find_toplevel_for(tree, subroot);
	struct wm_tree_node *zombie = NULL;
	if (toplevel != subroot) {
		list_remove(&subroot->siblings);
		if (toplevel != NULL) {
			wm_tree_refresh_client_and_queue_change(tree, toplevel);
		}
	} else {

		log_debug("Detaching toplevel window %#010x.", subroot->id.x);
		zombie = ccalloc(1, struct wm_tree_node);
		zombie->parent = subroot->parent;
		zombie->id = subroot->id;
		zombie->is_zombie = true;
		list_init_head(&zombie->children);
		list_replace(&subroot->siblings, &zombie->siblings);
		if (wm_tree_enqueue_toplevel_killed(tree, subroot->id, zombie)) {
			zombie = NULL;
		}

		subroot->id.gen = tree->gen++;
		subroot->client_window = NULL;
	}
	subroot->parent = NULL;
	return zombie;
}

void wm_tree_attach(struct wm_tree *tree, struct wm_tree_node *child,
                    struct wm_tree_node *parent) {
	BUG_ON(child->parent != NULL);

	child->parent = parent;
	if (parent == NULL) {
		BUG_ON(tree->root != NULL);

		tree->root = child;
		return;
	}

	list_insert_after(&parent->children, &child->siblings);

	auto toplevel = wm_tree_find_toplevel_for(tree, child);
	if (child == toplevel) {
		wm_tree_enqueue_toplevel_new(tree, child);
	}
	if (toplevel != NULL) {
		wm_tree_refresh_client_and_queue_change(tree, toplevel);
	}
}

void wm_tree_move_to_end(struct wm_tree *tree, struct wm_tree_node *node, bool to_bottom) {
	BUG_ON(node == NULL);
	BUG_ON(node->parent == NULL);

	if ((node->parent->children.next == &node->siblings && !to_bottom) ||
	    (node->parent->children.prev == &node->siblings && to_bottom)) {

		return;
	}
	list_remove(&node->siblings);
	if (to_bottom) {
		list_insert_before(&node->parent->children, &node->siblings);
	} else {
		list_insert_after(&node->parent->children, &node->siblings);
	}
	if (node->parent == tree->root) {
		wm_tree_enqueue_toplevel_restacked(tree);
	}
}

void wm_tree_move_to_above(struct wm_tree *tree, struct wm_tree_node *node,
                           struct wm_tree_node *other) {
	BUG_ON(node == NULL);
	BUG_ON(node->parent == NULL);
	BUG_ON(other == NULL);
	BUG_ON(node->parent != other->parent);

	if (node->siblings.next == &other->siblings) {

		return;
	}

	list_remove(&node->siblings);
	list_insert_before(&other->siblings, &node->siblings);
	if (node->parent == tree->root) {
		wm_tree_enqueue_toplevel_restacked(tree);
	}
}

void wm_tree_clear(struct wm_tree *tree) {
	struct wm_tree_node *cur, *tmp;
	HASH_ITER(hh, tree->nodes, cur, tmp) {
		HASH_DEL(tree->nodes, cur);
		free(cur);
	}
	list_foreach_safe(struct wm_tree_change_list, i, &tree->changes, siblings) {
		list_remove(&i->siblings);
		free(i);
	}
	list_foreach_safe(struct wm_tree_change_list, i, &tree->free_changes, siblings) {
		list_remove(&i->siblings);
		free(i);
	}
}

TEST_CASE(tree_manipulation) {
	struct wm_tree tree;
	wm_tree_init(&tree);

	wm_tree_add_window(&tree, wm_tree_new_window(&tree, 1));
	auto root = wm_tree_find(&tree, 1);
	TEST_NOTEQUAL(root, NULL);
	TEST_EQUAL(root->parent, NULL);

	tree.root = root;

	auto change = wm_tree_dequeue_change(&tree);
	TEST_EQUAL(change.type, WM_TREE_CHANGE_NONE);

	auto node2 = wm_tree_new_window(&tree, 2);
	wm_tree_add_window(&tree, node2);
	wm_tree_attach(&tree, node2, root);
	TEST_NOTEQUAL(node2, NULL);
	TEST_EQUAL(node2, wm_tree_find(&tree, 2));
	TEST_EQUAL(node2->parent, root);

	change = wm_tree_dequeue_change(&tree);
	TEST_EQUAL(change.toplevel.x, 2);
	TEST_EQUAL(change.type, WM_TREE_CHANGE_TOPLEVEL_NEW);
	TEST_TRUE(wm_treeid_eq(node2->id, change.toplevel));

	auto node3 = wm_tree_new_window(&tree, 3);
	wm_tree_add_window(&tree, node3);
	wm_tree_attach(&tree, node3, root);

	change = wm_tree_dequeue_change(&tree);
	TEST_EQUAL(change.toplevel.x, 3);
	TEST_EQUAL(change.type, WM_TREE_CHANGE_TOPLEVEL_NEW);

	auto zombie = wm_tree_detach(&tree, node2);
	wm_tree_attach(&tree, node2, node3);
	TEST_EQUAL(node2->parent, node3);
	TEST_EQUAL(node3->children.next, &node2->siblings);

	change = wm_tree_dequeue_change(&tree);
	TEST_EQUAL(change.toplevel.x, 2);
	TEST_EQUAL(change.type, WM_TREE_CHANGE_TOPLEVEL_KILLED);
	TEST_EQUAL(change.killed, zombie);
	wm_tree_reap_zombie(change.killed);

	wm_tree_set_wm_state(&tree, node2, true);
	change = wm_tree_dequeue_change(&tree);
	TEST_EQUAL(change.toplevel.x, 3);
	TEST_EQUAL(change.type, WM_TREE_CHANGE_CLIENT);
	TEST_TRUE(wm_treeid_eq(change.client.old, WM_TREEID_NONE));
	TEST_EQUAL(change.client.new_.x, 2);

	auto node4 = wm_tree_new_window(&tree, 4);
	wm_tree_add_window(&tree, node4);
	wm_tree_attach(&tree, node4, node3);
	change = wm_tree_dequeue_change(&tree);
	TEST_EQUAL(change.type, WM_TREE_CHANGE_NONE);

	wm_tree_set_wm_state(&tree, node4, true);
	change = wm_tree_dequeue_change(&tree);

	TEST_EQUAL(change.type, WM_TREE_CHANGE_NONE);

	TEST_EQUAL(wm_tree_detach(&tree, node2), NULL);
	HASH_DEL(tree.nodes, node2);
	free(node2);
	change = wm_tree_dequeue_change(&tree);
	TEST_EQUAL(change.toplevel.x, 3);
	TEST_EQUAL(change.type, WM_TREE_CHANGE_CLIENT);
	TEST_EQUAL(change.client.old.x, 2);
	TEST_EQUAL(change.client.new_.x, 4);

	TEST_EQUAL(wm_tree_detach(&tree, node4), NULL);
	HASH_DEL(tree.nodes, node4);
	free(node4);
	node4 = wm_tree_new_window(&tree, 4);
	wm_tree_add_window(&tree, node4);
	wm_tree_attach(&tree, node4, node3);
	wm_tree_set_wm_state(&tree, node4, true);

	change = wm_tree_dequeue_change(&tree);
	TEST_EQUAL(change.toplevel.x, 3);
	TEST_EQUAL(change.type, WM_TREE_CHANGE_CLIENT);
	TEST_EQUAL(change.client.old.x, 4);
	TEST_EQUAL(change.client.new_.x, 4);

	auto node5 = wm_tree_new_window(&tree, 5);
	wm_tree_add_window(&tree, node5);
	wm_tree_attach(&tree, node5, root);
	TEST_EQUAL(wm_tree_detach(&tree, node5), NULL);
	HASH_DEL(tree.nodes, node5);
	free(node5);
	change = wm_tree_dequeue_change(&tree);
	TEST_EQUAL(change.type, WM_TREE_CHANGE_NONE);

	wm_tree_clear(&tree);
}
