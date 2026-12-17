// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui <yshuiv7@gmail.com>

#pragma once
#include <stdlib.h>
#include "compiler.h"

typedef struct conv {
	int w, h;
	double *rsum;
	double data[];
} conv;

double attr_pure sum_kernel(const conv *map, int x, int y, int width, int height);
double attr_pure sum_kernel_normalized(const conv *map, int x, int y, int width, int height);

conv *gaussian_kernel(double r, int size);

double gaussian_kernel_std_for_size(double size, double row_limit);

conv *gaussian_kernel_autodetect_deviation(double shadow_radius);

void sum_kernel_preprocess(conv *map);

static inline void free_conv(conv *k) {
	free(k->rsum);
	free(k);
}
