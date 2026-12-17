// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui <yshuiv7@gmail.com>

#pragma once

#include <stddef.h>

#include "misc.h"

struct dynarr_header {
	size_t len;
	size_t cap;
};

static inline void *dynarr_new_impl(size_t size, size_t nelem) {
	struct dynarr_header *ret = calloc(1, sizeof(struct dynarr_header) + size * nelem);
	allocchk(ret);
	ret->len = 0;
	ret->cap = nelem;
	return ret + 1;
}

static inline void *dynarr_reserve_impl(size_t size, void *arr, size_t nelem) {
	struct dynarr_header *hdr = (struct dynarr_header *)arr - 1;
	if (hdr->len + nelem > hdr->cap) {
		hdr->cap = max2(max2(1, hdr->cap * 2), hdr->len + nelem);
		auto new_hdr = realloc(hdr, sizeof(struct dynarr_header) + hdr->cap * size);
		allocchk(new_hdr);
		hdr = new_hdr;
	}
	return hdr + 1;
}

static inline void *dynarr_shrink_to_fit_impl(size_t size, void *arr) {
	struct dynarr_header *hdr = (struct dynarr_header *)arr - 1;
	if (hdr->len < hdr->cap) {
		hdr->cap = hdr->len;
		auto new_hdr = realloc(hdr, sizeof(struct dynarr_header) + hdr->cap * size);
		allocchk(new_hdr);
		hdr = new_hdr;
	}
	return hdr + 1;
}

static inline void dynarr_remove_impl(size_t size, void *arr, size_t idx) {
	struct dynarr_header *hdr = (struct dynarr_header *)arr - 1;
	BUG_ON(idx >= hdr->len);
	memmove((char *)arr + idx * size, (char *)arr + (idx + 1) * size,
	        (hdr->len - idx - 1) * size);
	hdr->len--;
}

static inline void dynarr_remove_swap_impl(size_t size, void *arr, size_t idx) {
	struct dynarr_header *hdr = (struct dynarr_header *)arr - 1;
	BUG_ON(idx >= hdr->len);
	hdr->len--;
	if (idx != hdr->len) {
		memcpy((char *)arr + idx * size, (char *)arr + hdr->len * size, size);
	}
}

#define dynarr_new(type, cap) ((type *)dynarr_new_impl(sizeof(type), (cap)))

#define dynarr_free(arr, dtor)                                                           \
	do {                                                                             \
		dynarr_clear(arr, dtor);                                                 \
		free((struct dynarr_header *)(arr) - 1);                                 \
		(arr) = NULL;                                                            \
	} while (0)
#define dynarr_free_pod(arr) dynarr_free(arr, (void (*)(typeof(arr)))NULL)

#define dynarr_reserve(arr, nelem)                                                       \
	((arr) = dynarr_reserve_impl(sizeof(typeof(*(arr))), (void *)(arr), (nelem)))

#define dynarr_resize(arr, newlen, init, dtor)                                           \
	do {                                                                             \
		BUG_ON((arr) == NULL);                                                   \
		dynarr_reserve((arr), (newlen) - dynarr_len(arr));                       \
		if ((init) != NULL) {                                                    \
			for (size_t i = dynarr_len(arr); i < (newlen); i++) {            \
				(init)((arr) + i);                                       \
			}                                                                \
		}                                                                        \
		if ((dtor) != NULL) {                                                    \
			for (size_t i = (newlen); i < dynarr_len(arr); i++) {            \
				(dtor)((arr) + i);                                       \
			}                                                                \
		}                                                                        \
		dynarr_len(arr) = (newlen);                                              \
	} while (0)

#define dynarr_resize_pod(arr, newlen)                                                   \
	dynarr_resize(arr, newlen, (void (*)(typeof(arr)))NULL, (void (*)(typeof(arr)))NULL)

#define dynarr_shrink_to_fit(arr)                                                        \
	((arr) = dynarr_shrink_to_fit_impl(sizeof(typeof(*(arr))), (void *)(arr)))

#define dynarr_push(arr, item)                                                           \
	do {                                                                             \
		dynarr_reserve(arr, 1);                                                  \
		(arr)[dynarr_len(arr)++] = (item);                                       \
	} while (0)

#define dynarr_pop(arr) ((arr)[--dynarr_len(arr)])

#define dynarr_remove(arr, idx)                                                          \
	dynarr_remove_impl(sizeof(typeof(*(arr))), (void *)(arr), idx)

#define dynarr_remove_swap(arr, idx)                                                     \
	dynarr_remove_swap_impl(sizeof(typeof(*(arr))), (void *)(arr), idx)

#define dynarr_len(arr) (((struct dynarr_header *)(arr) - 1)->len)

#define dynarr_cap(arr) (((struct dynarr_header *)(arr) - 1)->cap)

#define dynarr_last(arr) ((arr)[dynarr_len(arr) - 1])

#define dynarr_end(arr) ((arr) + dynarr_len(arr))

#define dynarr_is_empty(arr) (dynarr_len(arr) == 0)

#define dynarr_truncate(arr, n, dtor)                                                    \
	do {                                                                             \
		if ((dtor) != NULL) {                                                    \
			for (size_t __dynarr_i = n; __dynarr_i < dynarr_len(arr);        \
			     __dynarr_i++) {                                             \
				(dtor)((arr) + __dynarr_i);                              \
			}                                                                \
		}                                                                        \
		dynarr_len(arr) = n;                                                     \
	} while (0)
#define dynarr_truncate_pod(arr, n) dynarr_truncate(arr, n, (void (*)(typeof(arr)))NULL)

#define dynarr_clear(arr, dtor) dynarr_truncate(arr, 0, dtor)
#define dynarr_clear_pod(arr) dynarr_truncate_pod(arr, 0)

#define dynarr_extend_from(arr, other, n)                                                \
	do {                                                                             \
		if ((n) > 0) {                                                           \
			dynarr_reserve(arr, n);                                          \
			memcpy(dynarr_end(arr), other, sizeof(typeof(*(arr))[(n)]));     \
			dynarr_len(arr) += (n);                                          \
		}                                                                        \
	} while (0)

#define dynarr_extend_with(arr, init, n)                                                 \
	do {                                                                             \
		if ((n) > 0) {                                                           \
			dynarr_resize(arr, dynarr_len(arr) + (n), init,                  \
			              (void (*)(typeof(arr)))NULL);                      \
		}                                                                        \
	} while (0)

#define dynarr_foreach(arr, i) for (typeof(arr)(i) = (arr); (i) < dynarr_end(arr); (i)++)
#define dynarr_foreach_rev(arr, i)                                                       \
	for (typeof(arr)(i) = dynarr_end(arr) - 1; (i) >= (arr); (i)--)

#define dynarr_find_pod(arr, needle)                                                     \
	({                                                                               \
		ptrdiff_t dynarr_find_ret = -1;                                          \
		dynarr_foreach(arr, dynarr_find_i) {                                     \
			if (*dynarr_find_i == (needle)) {                                \
				dynarr_find_ret = dynarr_find_i - (arr);                 \
				break;                                                   \
			}                                                                \
		}                                                                        \
		dynarr_find_ret;                                                         \
	})

char *dynarr_join(char **arr, const char *sep);
