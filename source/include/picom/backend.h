// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui <yshuiv7@gmail.com>

#pragma once

#include <pixman-1/pixman.h>
#include <stdbool.h>
#include <xcb/xproto.h>

#include "types.h"

#define PICOM_BACKEND_MAJOR (2UL)
#define PICOM_BACKEND_MINOR (0UL)
#define PICOM_BACKEND_MAKE_VERSION(major, minor) ((major) * 1000 + (minor))

typedef pixman_region32_t region_t;
struct shader_specification;

struct xvisual_info {

	int red_size;

	int green_size;

	int blue_size;

	int alpha_size;

	int visual_depth;

	xcb_visualid_t visual;
};

typedef struct session session_t;
struct win;

struct ev_loop;
struct backend_operations;

typedef struct backend_base backend_t;

enum device_status {
	DEVICE_STATUS_NORMAL,
	DEVICE_STATUS_RESETTING,
};

enum shader_attributes {

	SHADER_ATTRIBUTE_ANIMATED = 1,
};

struct blur_args {
	int noise_radius;
	double noise_scale;
};

struct gaussian_blur_args {
	struct blur_args base;
	int size;
	double deviation;
};

struct box_blur_args {
	struct blur_args base;
	int size;
};

struct kernel_blur_args {
	struct blur_args base;
	struct conv **kernels;
	int kernel_count;
};

struct dual_kawase_blur_args {
	struct blur_args base;
	int size;
	int strength;
};

typedef struct image_handle {

} *image_handle;

typedef struct shader_handle {

} *shader_handle;

struct backend_mask_image {

	image_handle image;

	double corner_radius;

	vec2 origin;

	bool inverted;
};

struct backend_blur_args {

	void *blur_context;

	const struct backend_mask_image *source_mask;

	vec2 source_mask_scale;

	const region_t *target_mask;

	image_handle source_image;

	double opacity;
};

struct backend_blit_args {

	image_handle source_image;

	const struct backend_mask_image *source_mask;

	const region_t *target_mask;

	shader_handle shader;

	struct color tint;

	double max_brightness;

	vec2 scale;

	double corner_radius;

	ivec2 effective_size;

	int border_width;

	bool color_inverted;
};

enum backend_image_format {

	BACKEND_IMAGE_FORMAT_PIXMAP,

	BACKEND_IMAGE_FORMAT_PIXMAP_HIGH,

	BACKEND_IMAGE_FORMAT_MASK,
};

enum backend_image_capability {

	BACKEND_IMAGE_CAP_SRC = 1 << 0,

	BACKEND_IMAGE_CAP_DST = 1 << 1,
};

enum backend_quirk {

	BACKEND_QUIRK_SLOW_BLUR = 1 << 0,
};

struct backend_operations {

	backend_t *(*init)(session_t *, xcb_window_t) __attribute__((nonnull(1)));
	void (*deinit)(backend_t *backend_data) __attribute__((nonnull(1)));

	void (*pause)(backend_t *backend_data, session_t *ps);

	void (*resume)(backend_t *backend_data, session_t *ps);

	void (*root_change)(backend_t *backend_data, session_t *ps);

	void (*prepare)(backend_t *backend_data, const region_t *reg_damage);

	bool (*apply_alpha)(struct backend_base *backend_data, image_handle target,
	                    double alpha, const region_t *region)
	    __attribute__((nonnull(1, 2, 4)));

	bool (*blit)(struct backend_base *backend_data, ivec2 origin, image_handle target,
	             const struct backend_blit_args *args) __attribute__((nonnull(1, 3, 4)));

	bool (*blur)(struct backend_base *backend_data, ivec2 origin, image_handle target,
	             const struct backend_blur_args *args) __attribute__((nonnull(1, 3, 4)));

	bool (*copy_area)(struct backend_base *backend_data, ivec2 origin,
	                  image_handle target, image_handle source, const region_t *region)
	    __attribute__((nonnull(1, 3, 4, 5)));

	bool (*copy_area_quantize)(struct backend_base *backend_data, ivec2 origin,
	                           image_handle target, image_handle source,
	                           const region_t *region)
	    __attribute__((nonnull(1, 3, 4, 5)));

	bool (*clear)(struct backend_base *backend_data, image_handle target,
	              struct color color) __attribute__((nonnull(1, 2)));

	bool (*present)(struct backend_base *backend_data) __attribute__((nonnull(1)));

	void *(*create_shader)(backend_t *backend_data, const struct shader_specification *,
	                       const char *source) __attribute__((nonnull(1, 2, 3)));

	void (*destroy_shader)(backend_t *backend_data, shader_handle shader)
	    __attribute__((nonnull(1, 2)));

	image_handle (*new_image)(struct backend_base *backend_data,
	                          enum backend_image_format format, ivec2 size)
	    __attribute__((nonnull(1)));

	image_handle (*new_image_from_pixels)(struct backend_base *backend_data,
	                                      enum backend_image_format format, ivec2 size,
	                                      int stride, const uint8_t *pixels)
	    __attribute__((nonnull(1)));

	image_handle (*bind_pixmap)(struct backend_base *backend_data, xcb_pixmap_t pixmap,
	                            struct xvisual_info fmt) __attribute__((nonnull(1)));

	image_handle (*back_buffer)(struct backend_base *backend_data);

	xcb_pixmap_t (*release_image)(struct backend_base *backend_data, image_handle image)
	    __attribute__((nonnull(1, 2)));

	uint32_t (*quirks)(struct backend_base *backend_data) __attribute__((nonnull(1)));

	void (*version)(struct backend_base *backend_data, uint64_t *major, uint64_t *minor)
	    __attribute__((nonnull(1, 2, 3)));

	bool (*is_format_supported)(struct backend_base *backend_data,
	                            enum backend_image_format format)
	    __attribute__((nonnull(1)));

	uint32_t (*image_capabilities)(struct backend_base *backend_data, image_handle image)
	    __attribute__((nonnull(1, 2)));

	uint64_t (*get_shader_attributes)(backend_t *backend_data, shader_handle shader)
	    __attribute__((nonnull(1, 2)));

	int (*buffer_age)(backend_t *backend_data);

	bool (*last_render_time)(backend_t *backend_data, struct timespec *ts);

	int (*max_buffer_age)(backend_t *backend_data);

	void *(*create_blur_context)(backend_t *base, enum blur_method,
	                             enum backend_image_format format, struct blur_args *args);

	void (*destroy_blur_context)(backend_t *base, void *ctx);

	void (*get_blur_size)(void *blur_context, int *width, int *height);

	enum driver (*detect_driver)(backend_t *backend_data);

	void (*diagnostics)(backend_t *backend_data);

	enum device_status (*device_status)(backend_t *backend_data);
};

struct backend_base {
	struct backend_operations ops;
	struct x_connection *c;
	struct ev_loop *loop;

	bool busy;

};

bool backend_register(uint64_t major, uint64_t minor, const char *name,
                      struct backend_base *(*init)(session_t *ps, xcb_window_t target),
                      bool can_present);

#define BACKEND_ENTRYPOINT(func) static void __attribute__((constructor(202))) func(void)
