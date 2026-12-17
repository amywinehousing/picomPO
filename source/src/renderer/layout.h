// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui <yshuiv7@gmail.com>

#pragma once
#include <pixman.h>
#include <stdint.h>
#include <xcb/xproto.h>

#include <picom/types.h>

#include "config.h"
#include "region.h"
#include "wm/wm.h"

struct layer {

	wm_treeid key;

	struct win *win;
	struct window_options options;

	region_t damaged;

	struct ibox window;

	struct ibox shadow;

	vec2 scale;

	vec2 shadow_scale;

	float opacity;

	float blur_opacity;

	struct color shadow_color;

	float saved_image_blend;

	struct ibox crop;

	unsigned number_of_commands;

	int prev_rank;

	int next_rank;

};

struct layout {
	ivec2 size;

	uint64_t root_image_generation;

	struct layer *layers;

	unsigned number_of_commands;

	unsigned first_layer_start;

	struct backend_command *commands;
};

struct wm;
struct layout_manager;

void layout_manager_append_layout(struct layout_manager *lm, struct wm *wm,
                                  uint64_t root_pixmap_generation, ivec2 size);

struct layout *layout_manager_layout(struct layout_manager *lm, unsigned age);
void layout_manager_free(struct layout_manager *lm);

void layout_manager_clear(struct layout_manager *lm);

struct layout_manager *layout_manager_new(unsigned max_buffer_age);

void layout_manager_collect_window_damage(const struct layout_manager *lm, unsigned index,
                                          unsigned buffer_age, region_t *damage);

int layer_prev_rank(struct layout_manager *lm, unsigned buffer_age, unsigned index_);

int layer_next_rank(struct layout_manager *lm, unsigned buffer_age, unsigned index_);
unsigned layout_manager_max_buffer_age(const struct layout_manager *lm);
