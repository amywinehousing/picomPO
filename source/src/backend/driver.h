// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui <yshuiv7@gmail.com>

#pragma once

#include <stddef.h>
#include <stdio.h>
#include <xcb/xcb.h>

#include "config.h"
#include "utils/misc.h"

struct session;
struct backend_base;

enum driver {
	DRIVER_AMDGPU = 1,
	DRIVER_RADEON = 2,
	DRIVER_FGLRX = 4,
	DRIVER_NVIDIA = 8,
	DRIVER_NOUVEAU = 16,
	DRIVER_INTEL = 32,
	DRIVER_MODESETTING = 64,
};

static const char *driver_names[] = {
    "AMDGPU", "Radeon", "fglrx", "NVIDIA", "nouveau", "Intel", "modesetting",
};

enum driver detect_driver(xcb_connection_t *, struct backend_base *, xcb_window_t);

void apply_driver_workarounds(struct session *ps, enum driver);

enum vblank_scheduler_type choose_vblank_scheduler(enum driver driver);

static inline void print_drivers(enum driver drivers) {
	const char *seen_drivers[ARR_SIZE(driver_names)];
	int driver_count = 0;
	for (size_t i = 0; i < ARR_SIZE(driver_names); i++) {
		if (drivers & (1UL << i)) {
			seen_drivers[driver_count++] = driver_names[i];
		}
	}

	if (driver_count > 0) {
		printf("%s", seen_drivers[0]);
		for (int i = 1; i < driver_count; i++) {
			printf(", %s", seen_drivers[i]);
		}
	}
	printf("\n");
}
