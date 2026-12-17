// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui <yshuiv7@gmail.com>

#pragma once

#include <uthash.h>

#define cache_entry(ptr, type, member) container_of(ptr, type, member)

struct cache;
struct cache_handle;

typedef int (*cache_getter_t)(struct cache *, const char *key, size_t keylen,
                              struct cache_handle **value, void *user_data);
typedef void (*cache_free_t)(struct cache *, struct cache_handle *value);

struct cache {
	struct cache_handle *entries;
};

static const struct cache CACHE_INIT = {NULL};

struct cache_handle {
	char *key;
	UT_hash_handle hh;
};

int cache_get_or_fetch(struct cache *, const char *key, size_t keylen,
                       struct cache_handle **value, void *user_data, cache_getter_t getter);

struct cache_handle *cache_get(struct cache *, const char *key, size_t keylen);

void cache_invalidate_all(struct cache *, cache_free_t free_fn);
