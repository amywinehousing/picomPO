// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui <yshuiv7@gmail.com>

#pragma once

#include <picom/types.h>

typedef struct pixman_region32 region_t;
struct layout;
struct layout_manager;
struct backend_mask;

void commands_cull_with_damage(struct layout *layout, const region_t *damage,
                               ivec2 blur_size, region_t *culled_mask);

void commands_uncull(struct layout *layout);

void layout_manager_damage(struct layout_manager *lm, unsigned buffer_age,
                           ivec2 blur_size, region_t *damage);
