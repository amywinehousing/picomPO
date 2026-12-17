// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui <yshuiv7@gmail.com>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <xcb/render.h>
#include <xcb/xcb_image.h>
#include <xcb/xcb_renderutil.h>

#include "common.h"
#include "config.h"
#include "log.h"
#include "utils/kernel.h"
#include "utils/misc.h"
#include "wm/win.h"
#include "x.h"

#include "backend_common.h"

xcb_render_picture_t
solid_picture(struct x_connection *c, bool argb, double a, double r, double g, double b) {
	xcb_pixmap_t pixmap;
	xcb_render_picture_t picture;
	xcb_render_create_picture_value_list_t pa;
	xcb_render_color_t col;
	xcb_rectangle_t rect;

	pixmap = x_create_pixmap(c, argb ? 32 : 8, 1, 1);
	if (!pixmap) {
		return XCB_NONE;
	}

	pa.repeat = XCB_RENDER_REPEAT_NORMAL;
	picture = x_create_picture_with_standard_and_pixmap(
	    c, argb ? XCB_PICT_STANDARD_ARGB_32 : XCB_PICT_STANDARD_A_8, pixmap,
	    XCB_RENDER_CP_REPEAT, &pa);

	if (!picture) {
		xcb_free_pixmap(c->c, pixmap);
		return XCB_NONE;
	}

	col.alpha = (uint16_t)(a * 0xffff);
	col.red = (uint16_t)(r * 0xffff);
	col.green = (uint16_t)(g * 0xffff);
	col.blue = (uint16_t)(b * 0xffff);

	rect.x = 0;
	rect.y = 0;
	rect.width = 1;
	rect.height = 1;

	xcb_render_fill_rectangles(c->c, XCB_RENDER_PICT_OP_SRC, picture, col, 1, &rect);
	xcb_free_pixmap(c->c, pixmap);

	return picture;
}

uint8_t *make_shadow(struct x_connection *c, const conv *kernel, ivec2 window_size,
                     ivec2 *out_shadow_size, int *out_shadow_stride) {

	const double *shadow_sum = kernel->rsum;
	assert(shadow_sum);

	assert(kernel->w == kernel->h);
	int width = window_size.width, height = window_size.height;
	int d = kernel->w;
	int r = d / 2;
	int swidth = width + r * 2, sheight = height + r * 2;

	assert(d % 2 == 1);
	assert(d > 0);

	int scanline_pad = 0;
	auto setup = xcb_get_setup(c->c);
	xcb_format_t *fmt = xcb_setup_pixmap_formats(setup);
	xcb_format_t *fmtend = fmt + xcb_setup_pixmap_formats_length(setup);
	for (; fmt != fmtend; ++fmt) {
		if (fmt->depth == 8) {
			scanline_pad = fmt->scanline_pad;
			break;
		}
	}
	if (scanline_pad == 0) {
		log_error("Couldn't find valid pixmap format with depth 8.");
		return NULL;
	}
	scanline_pad = scanline_pad / 8 - 1;
	int sstride = (swidth + scanline_pad) & (~scanline_pad);

	uint8_t *data = calloc((size_t)sheight, (size_t)sstride);
	if (!data) {
		log_error("failed to allocate memory for shadow mask");
		return NULL;
	}

	out_shadow_size->width = swidth;
	out_shadow_size->height = sheight;
	*out_shadow_stride = sstride;

	if (width < r * 2 && height < r * 2) {
		for (int y = 0; y < sheight; y++) {
			for (int x = 0; x < swidth; x++) {
				double sum = sum_kernel_normalized(
				    kernel, d - x - 1, d - y - 1, width, height);
				data[y * sstride + x] = (uint8_t)(sum * 255.0);
			}
		}
		return data;
	}

	if (height < r * 2) {

		for (int y = 0; y < sheight; y++) {
			for (int x = 0; x < r * 2; x++) {
				double sum = sum_kernel_normalized(kernel, d - x - 1,
				                                   d - y - 1, d, height) *
				             255.0;
				data[y * sstride + x] = (uint8_t)sum;
				data[y * sstride + swidth - x - 1] = (uint8_t)sum;
			}
		}
		for (int y = 0; y < sheight; y++) {
			double sum =
			    sum_kernel_normalized(kernel, 0, d - y - 1, d, height) * 255.0;
			memset(&data[y * sstride + r * 2], (uint8_t)sum,
			       (size_t)(width - 2 * r));
		}
		return data;
	}
	if (width < r * 2) {

		for (int y = 0; y < r * 2; y++) {
			for (int x = 0; x < swidth; x++) {
				double sum = sum_kernel_normalized(kernel, d - x - 1,
				                                   d - y - 1, width, d) *
				             255.0;
				data[y * sstride + x] = (uint8_t)sum;
				data[(sheight - y - 1) * sstride + x] = (uint8_t)sum;
			}
		}
		for (int x = 0; x < swidth; x++) {
			double sum =
			    sum_kernel_normalized(kernel, d - x - 1, 0, width, d) * 255.0;
			for (int y = r * 2; y < height; y++) {
				data[y * sstride + x] = (uint8_t)sum;
			}
		}
		return data;
	}

	for (int y = r; y < height + r; y++) {
		memset(data + (ptrdiff_t)sstride * y + r, 0xff, (size_t)width);
	}

	for (int y = 0; y < r * 2; y++) {
		for (int x = 0; x < r * 2; x++) {
			double tmpsum = shadow_sum[y * d + x] * 255.0;
			data[y * sstride + x] = (uint8_t)tmpsum;
			data[(sheight - y - 1) * sstride + x] = (uint8_t)tmpsum;
			data[(sheight - y - 1) * sstride + (swidth - x - 1)] = (uint8_t)tmpsum;
			data[y * sstride + (swidth - x - 1)] = (uint8_t)tmpsum;
		}
	}

	for (int y = 0; y < r * 2; y++) {
		double tmpsum = shadow_sum[d * y + d - 1] * 255.0;
		memset(&data[y * sstride + r * 2], (uint8_t)tmpsum, (size_t)(width - r * 2));
		memset(&data[(sheight - y - 1) * sstride + r * 2], (uint8_t)tmpsum,
		       (size_t)(width - r * 2));
	}

	for (int x = 0; x < r * 2; x++) {
		double tmpsum = shadow_sum[d * (d - 1) + x] * 255.0;
		for (int y = r * 2; y < height; y++) {
			data[y * sstride + x] = (uint8_t)tmpsum;
			data[y * sstride + (swidth - x - 1)] = (uint8_t)tmpsum;
		}
	}

	return data;
}

static struct conv **generate_box_blur_kernel(struct box_blur_args *args, int *kernel_count) {
	int r = args->size * 2 + 1;
	assert(r > 0);
	auto ret = ccalloc(2, struct conv *);
	ret[0] = cvalloc(sizeof(struct conv) + sizeof(double) * (size_t)r);
	ret[1] = cvalloc(sizeof(struct conv) + sizeof(double) * (size_t)r);
	ret[0]->w = r;
	ret[0]->h = 1;
	ret[1]->w = 1;
	ret[1]->h = r;
	for (int i = 0; i < r; i++) {
		ret[0]->data[i] = 1;
		ret[1]->data[i] = 1;
	}
	*kernel_count = 2;
	return ret;
}

static struct conv **
generate_gaussian_blur_kernel(struct gaussian_blur_args *args, int *kernel_count) {
	int r = args->size * 2 + 1;
	assert(r > 0);
	auto ret = ccalloc(2, struct conv *);
	ret[0] = cvalloc(sizeof(struct conv) + sizeof(double) * (size_t)r);
	ret[1] = cvalloc(sizeof(struct conv) + sizeof(double) * (size_t)r);
	ret[0]->w = r;
	ret[0]->h = 1;
	ret[1]->w = 1;
	ret[1]->h = r;
	for (int i = 0; i <= args->size; i++) {
		ret[0]->data[i] = ret[0]->data[r - i - 1] =
		    1.0 / (sqrt(2.0 * M_PI) * args->deviation) *
		    exp(-(args->size - i) * (args->size - i) /
		        (2 * args->deviation * args->deviation));
		ret[1]->data[i] = ret[1]->data[r - i - 1] = ret[0]->data[i];
	}
	*kernel_count = 2;
	return ret;
}

struct conv **
generate_blur_kernel(enum blur_method method, struct blur_args *args, int *kernel_count) {
	switch (method) {
	case BLUR_METHOD_BOX:
		return generate_box_blur_kernel((struct box_blur_args *)args, kernel_count);
	case BLUR_METHOD_GAUSSIAN:
		return generate_gaussian_blur_kernel((struct gaussian_blur_args *)args,
		                                     kernel_count);
	default: break;
	}
	return NULL;
}

struct dual_kawase_params *generate_dual_kawase_params(struct blur_args *args) {
	auto blur_args = (struct dual_kawase_blur_args *)args;
	static const struct {
		int iterations;
		float offset;
		int min_radius;

	} strength_levels[20] = {
	    {.iterations = 1, .offset = 1.25F, .min_radius = 1},
	    {.iterations = 1, .offset = 2.25F, .min_radius = 6},
	    {.iterations = 2, .offset = 2.00F, .min_radius = 11},
	    {.iterations = 2, .offset = 3.00F, .min_radius = 17},
	    {.iterations = 2, .offset = 4.25F, .min_radius = 24},
	    {.iterations = 3, .offset = 2.50F, .min_radius = 32},
	    {.iterations = 3, .offset = 3.25F, .min_radius = 40},
	    {.iterations = 3, .offset = 4.25F, .min_radius = 51},
	    {.iterations = 3, .offset = 5.50F, .min_radius = 67},
	    {.iterations = 4, .offset = 3.25F, .min_radius = 83},
	    {.iterations = 4, .offset = 4.00F, .min_radius = 101},
	    {.iterations = 4, .offset = 5.00F, .min_radius = 123},
	    {.iterations = 4, .offset = 6.00F, .min_radius = 148},
	    {.iterations = 4, .offset = 7.25F, .min_radius = 178},
	    {.iterations = 4, .offset = 8.25F, .min_radius = 208},
	    {.iterations = 5, .offset = 4.50F, .min_radius = 236},
	    {.iterations = 5, .offset = 5.25F, .min_radius = 269},
	    {.iterations = 5, .offset = 6.25F, .min_radius = 309},
	    {.iterations = 5, .offset = 7.25F, .min_radius = 357},
	    {.iterations = 5, .offset = 8.50F, .min_radius = 417},
	};

	auto params = ccalloc(1, struct dual_kawase_params);
	params->iterations = 0;
	params->offset = 1.0F;

	if (blur_args->strength <= 0 && blur_args->size) {

		int lvl = 1;
		while (strength_levels[lvl - 1].min_radius < blur_args->size && lvl < 20) {
			++lvl;
		}
		blur_args->strength = lvl;
	}
	if (blur_args->strength <= 0) {

		blur_args->strength = 5;
	}

	assert(blur_args->strength > 0 && blur_args->strength <= 20);
	params->iterations = strength_levels[blur_args->strength - 1].iterations;
	params->offset = strength_levels[blur_args->strength - 1].offset;

	params->expand = (1 << params->iterations) * 2 * (int)ceilf(params->offset) + 1;

	return params;
}

void init_backend_base(struct backend_base *base, session_t *ps) {
	base->c = &ps->c;
	base->loop = ps->loop;
	base->busy = false;
	base->ops = (struct backend_operations){};
}

uint32_t backend_no_quirks(struct backend_base *base attr_unused) {
	return 0;
}
