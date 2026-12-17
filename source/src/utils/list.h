// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui <yshuiv7@gmail.com>

#pragma once
#include <stdbool.h>

struct list_node {
	struct list_node *next, *prev;
};

#define list_entry(ptr, type, node) container_of(ptr, type, node)
#define list_next_entry(ptr, node) list_entry((ptr)->node.next, __typeof__(*(ptr)), node)
#define list_prev_entry(ptr, node) list_entry((ptr)->node.prev, __typeof__(*(ptr)), node)

static inline void __list_insert_between(struct list_node *prev, struct list_node *next,
                                         struct list_node *new_) {
	new_->prev = prev;
	new_->next = next;
	next->prev = new_;
	prev->next = new_;
}

static inline void list_insert_after(struct list_node *curr, struct list_node *new_) {
	__list_insert_between(curr, curr->next, new_);
}

static inline void list_insert_before(struct list_node *curr, struct list_node *new_) {
	__list_insert_between(curr->prev, curr, new_);
}

static inline void __list_link(struct list_node *prev, struct list_node *next) {
	next->prev = prev;
	prev->next = next;
}

static inline void list_remove(struct list_node *to_remove) {
	__list_link(to_remove->prev, to_remove->next);
	to_remove->prev = (void *)-1;
	to_remove->next = (void *)-2;
}

static inline void list_move_before(struct list_node *to_move, struct list_node *new_next) {
	list_remove(to_move);
	list_insert_before(new_next, to_move);
}

static inline void list_move_after(struct list_node *to_move, struct list_node *new_prev) {
	list_remove(to_move);
	list_insert_after(new_prev, to_move);
}

static inline void list_init_head(struct list_node *head) {
	head->next = head->prev = head;
}

static inline void list_replace(struct list_node *old, struct list_node *n) {
	__list_insert_between(old->prev, old->next, n);
	old->prev = (void *)-1;
	old->next = (void *)-2;
}

static inline bool list_is_empty(const struct list_node *head) {
	return head->prev == head;
}

static inline void list_splice(struct list_node *from, struct list_node *to) {
	if (list_is_empty(from)) {
		return;
	}
	__list_link(from->prev, to->next);
	__list_link(to, from->next);
	list_init_head(from);
}

static inline bool
list_node_is_first(const struct list_node *head, const struct list_node *to_check) {
	return head->next == to_check;
}

static inline bool
list_node_is_last(const struct list_node *head, const struct list_node *to_check) {
	return head->prev == to_check;
}

#define list_foreach(type, i, head, member)                                              \
	for (type *i = list_entry((head)->next, type, member); &i->member != (head);     \
	     i = list_next_entry(i, member))

#define list_foreach_safe(type, i, head, member)                                         \
	for (type *i = list_entry((head)->next, type, member),                           \
	          *__tmp = list_next_entry(i, member);                                   \
	     &i->member != (head); i = __tmp, __tmp = list_next_entry(i, member))
