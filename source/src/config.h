// SPDX-License-Identifier: MIT
// Copyright (c) 2011-2013, Christopher Jeffrey
// Copyright (c) 2013 Richard Grenville <pyxlcy@gmail.com>
// Copyright (c) 2018 Yuxuan Shui <yshuiv7@gmail.com>

#pragma once

#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <uthash.h>
#include <xcb/render.h>
#include <xcb/xcb.h>
#include <xcb/xfixes.h>

#include <libconfig.h>
#include <picom/types.h>

#include "compiler.h"
#include "log.h"
#include "utils/kernel.h"
#include "utils/list.h"
#include "utils/misc.h"
#include "wm/defs.h"

typedef struct session session_t;

typedef struct win_option_mask {
	bool shadow : 1;
	bool fade : 1;
	bool focus : 1;
	bool blur_background : 1;
	bool full_shadow : 1;
	bool redir_ignore : 1;
	bool opacity : 1;
	bool clip_shadow_above : 1;
} win_option_mask_t;

typedef struct win_option {
	bool shadow;
	bool fade;
	bool focus;
	bool blur_background;
	bool full_shadow;
	bool redir_ignore;
	double opacity;
	bool clip_shadow_above;
} win_option_t;

enum vblank_scheduler_type {

	VBLANK_SCHEDULER_PRESENT,

	VBLANK_SCHEDULER_SGI_VIDEO_SYNC,

	LAST_VBLANK_SCHEDULER,
};

enum animation_trigger {

	ANIMATION_TRIGGER_SHOW = 0,

	ANIMATION_TRIGGER_HIDE,

	ANIMATION_TRIGGER_INCREASE_OPACITY,

	ANIMATION_TRIGGER_DECREASE_OPACITY,

	ANIMATION_TRIGGER_OPEN,

	ANIMATION_TRIGGER_CLOSE,

	ANIMATION_TRIGGER_SIZE,

	ANIMATION_TRIGGER_POSITION,

	ANIMATION_TRIGGER_COLOR,

	ANIMATION_TRIGGER_INVALID,
	ANIMATION_TRIGGER_COUNT = ANIMATION_TRIGGER_INVALID,

	ANIMATION_TRIGGER_ALIAS_GEOMETRY,
};

static const char *animation_trigger_names[] attr_unused = {
    [ANIMATION_TRIGGER_SHOW] = "show",
    [ANIMATION_TRIGGER_HIDE] = "hide",
    [ANIMATION_TRIGGER_INCREASE_OPACITY] = "increase-opacity",
    [ANIMATION_TRIGGER_DECREASE_OPACITY] = "decrease-opacity",
    [ANIMATION_TRIGGER_OPEN] = "open",
    [ANIMATION_TRIGGER_CLOSE] = "close",
    [ANIMATION_TRIGGER_SIZE] = "size",
    [ANIMATION_TRIGGER_POSITION] = "position",
    [ANIMATION_TRIGGER_COLOR] = "color",
    [ANIMATION_TRIGGER_ALIAS_GEOMETRY] = "geometry",
};

struct shader_specification {
	size_t size;
	char data[];
};

struct shader_defines_iter {
	const char *name;
	const char *value;
};

static inline struct shader_specification *shader_spec_from_path(const char *path) {
	auto len = strlen(path) + 1;
	struct shader_specification *ret =
	    calloc(1, offsetof(struct shader_specification, data[len]));
	BUG_ON(ret == NULL);
	ret->size = len;
	strcpy(ret->data, path);
	return ret;
}

static inline const char *shader_spec_get_path(const struct shader_specification *spec) {
	return spec->data;
}

static inline bool shader_spec_get_defines(const struct shader_specification *spec,
                                           struct shader_defines_iter *iter) {
	const char *end = &spec->data[spec->size];
	const char *first = spec->data + strlen(spec->data) + 1;
	if (first >= end) {
		return false;
	}
	iter->name = first;
	iter->value = first + strlen(first) + 1;
	assert(iter->value < end);
	return true;
}

static inline bool shader_spec_defines_iter_next(const struct shader_specification *spec,
                                                 struct shader_defines_iter *iter) {
	const char *end = &spec->data[spec->size];
	const char *next = iter->value + strlen(iter->value) + 1;
	if (next >= end) {
		return false;
	}
	iter->name = next;
	iter->value = next + strlen(next) + 1;
	assert(iter->value < end);
	return true;
}

struct script;
struct win_script {

	uint64_t suppressions;
	struct script *script;

	int output_indices[NUM_OF_WIN_SCRIPT_OUTPUTS];
	bool is_generated;
};

extern const char *vblank_scheduler_str[];

struct debug_options {

	int smart_frame_pacing;

	int frame_trace;

	int glx_no_swap_wait;

	int per_output_present;

	int force_vblank_scheduler;

	int sgi_window_x, sgi_window_y;

	int always_rebind_pixmap;

	int consistent_buffer_age;
};

extern struct debug_options global_debug_options;

struct included_config_file {
	char *path;
	struct list_node siblings;
};

enum window_unredir_option {

	WINDOW_UNREDIR_WHEN_POSSIBLE_ELSE_TERMINATE,

	WINDOW_UNREDIR_WHEN_POSSIBLE,

	WINDOW_UNREDIR_TERMINATE,

	WINDOW_UNREDIR_PASSIVE,

	WINDOW_UNREDIR_FORCED,

	WINDOW_UNREDIR_INVALID,
};

struct shader_specification;

struct window_maybe_options {

	struct color shadow_color;

	double opacity;

	double blur_opacity;

	double dim;

	const struct shader_specification *shader;

	int corner_radius;

	enum tristate transparent_clipping;

	enum tristate shadow;

	enum tristate invert_color;

	enum tristate blur_background;

	enum tristate fade;

	enum tristate clip_shadow_above;

	enum tristate paint;

	enum window_unredir_option unredir;

	enum tristate full_shadow;

	bool is_shadow_color_set;

	struct win_script animations[ANIMATION_TRIGGER_COUNT];
};

struct window_options {
	struct color shadow_color;
	double opacity;
	double blur_opacity;
	double dim;
	const struct shader_specification *shader;
	unsigned int corner_radius;
	enum window_unredir_option unredir;
	bool transparent_clipping;
	bool shadow;
	bool invert_color;
	bool blur_background;
	bool fade;
	bool clip_shadow_above;
	bool paint;
	bool full_shadow;

	struct win_script animations[ANIMATION_TRIGGER_COUNT];
};

struct option_name {
	UT_hash_handle hh;
	const char *name;
};

typedef struct options {

	struct option_name *problematic_options;

	char *config_file_path;

	struct list_node included_config_files;

	bool monitor_repaint;
	bool print_diagnostics;

	bool debug_mode;

	bool inspect_monitor;
	xcb_window_t inspect_win;

	bool use_legacy_backends;

	char *write_pid_path;

	struct backend_info *backend;

	int log_level;

	bool xrender_sync_fence;

	bool glx_no_stencil;

	bool glx_no_rebind_pixmap;

	bool detect_rounded_corners;

	bool force_win_blend;

	int resize_damage;

	bool unredir_if_possible;

	struct list_node unredir_if_possible_blacklist;

	int unredir_if_possible_delay;

	switch_t redirected_force;

	switch_t stoppaint_force;

	bool dbus;

	char *logpath;

	int benchmark;

	xcb_window_t benchmark_wid;

	struct list_node paint_blacklist;

	bool show_all_xerrors;

	bool no_x_selection;

	win_option_t wintype_option[NUM_WINTYPES];
	struct win_option_mask wintype_option_mask[NUM_WINTYPES];

	bool use_realtime_scheduling;

	bool vsync;

	bool vsync_use_glfinish;

	bool use_damage;

	bool frame_pacing;

	double shadow_red, shadow_green, shadow_blue;
	int shadow_radius;
	int shadow_offset_x, shadow_offset_y;
	double shadow_opacity;

	struct list_node shadow_blacklist;

	bool shadow_ignore_shaped;

	bool crop_shadow_to_monitor;

	struct list_node shadow_clip_list;
	bool shadow_enable;

	double fade_in_step;

	double fade_out_step;

	int fade_delta;

	bool no_fading_openclose;

	bool no_fading_destroyed_argb;

	struct list_node fade_blacklist;
	bool fading_enable;

	double inactive_opacity;

	double active_opacity;

	bool inactive_opacity_override;

	double frame_opacity;

	bool detect_client_opacity;

	enum blur_method blur_method;

	int blur_radius;

	double blur_deviation;

	int blur_strength;

	int blur_noise_radius;

	double blur_noise_scale;

	bool blur_background_frame;

	bool blur_background_fixed;

	struct list_node blur_background_blacklist;

	struct conv **blur_kerns;

	int blur_kernel_count;

	struct shader_specification *root_pixmap_shader;

	struct shader_specification *window_shader_fg;

	struct list_node window_shader_fg_rules;

	double inactive_dim;

	bool inactive_dim_fixed;

	struct list_node invert_color_list;

	struct list_node opacity_rules;

	double max_brightness;

	int corner_radius;

	struct list_node rounded_corners_blacklist;

	struct list_node corner_radius_rules;

	bool mark_wmwin_focused;

	bool mark_ovredir_focused;

	bool use_ewmh_active_win;

	struct list_node focus_blacklist;

	bool detect_transient;

	bool detect_client_leader;

	bool track_leader;

	bool no_ewmh_fullscreen;

	bool transparent_clipping;

	struct list_node transparent_clipping_blacklist;

	bool dithered_present;

	struct win_script animations[ANIMATION_TRIGGER_COUNT];

	struct script **all_scripts;

	struct list_node rules;
	bool has_both_style_of_rules;
} options_t;

bool load_plugin(const char *name, const char *include_dir);
static inline void record_problematic_option(struct options *opt, const char *name) {
	struct option_name *record = calloc(1, sizeof(*record));
	record->name = name;
	HASH_ADD_STR(opt->problematic_options, name, record);
}

static inline void
report_deprecated_option(struct options *opt, const char *name, bool error) {
	struct option_name *record = NULL;
	HASH_FIND_STR(opt->problematic_options, name, record);
	if (record != NULL) {
		return;
	}
	enum log_level level = error ? LOG_LEVEL_ERROR : LOG_LEVEL_WARN;
	LOG_(level,
	     "Option \"%s\" is deprecated, please remove it from your config file and/or "
	     "command line options.",
	     name);
	record_problematic_option(opt, name);
}

bool must_use parse_long(const char *, long *);
bool must_use parse_int(const char *, int *);
struct conv **must_use parse_blur_kern_lst(const char *, int *count);

void *parse_window_shader_prefix(const char *src, const char **end, void *user_data);

void *parse_window_shader_prefix_with_cwd(const char *src, const char **end, void *);
void *parse_numeric_prefix(const char *src, const char **end, void *user_data);
char *must_use locate_auxiliary_file(const char *scope, const char *path,
                                     const char *include_dir);
int must_use parse_blur_method(const char *src);
void parse_debug_options(struct debug_options *);

const char *xdg_config_home(void);
char **xdg_config_dirs(void);

bool parse_config_libconfig(options_t *, const char *config_file);

bool parse_config(options_t *, const char *config_file);

static inline bool parse_vsync(const char *str) {
	if (strcmp(str, "no") == 0 || strcmp(str, "none") == 0 ||
	    strcmp(str, "false") == 0 || strcmp(str, "nah") == 0) {
		return false;
	}
	return true;
}

void generate_fading_config(struct options *opt);

static inline void log_warn_both_style_of_rules(struct options *opt, const char *option_name) {
	log_warn("Option \"%s\" is set along with \"rules\". \"rules\" will take "
	         "precedence, and \"%s\" will have no effect.",
	         option_name, option_name);
	opt->has_both_style_of_rules = true;
	record_problematic_option(opt, option_name);
}
enum animation_trigger parse_animation_trigger(const char *trigger);
