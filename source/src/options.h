// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui <yshuiv7@gmail.com>
#pragma once

#include <stdbool.h>
#include <xcb/render.h>

#include <picom/types.h>

#include "compiler.h"
#include "config.h"

typedef struct session session_t;

bool get_early_config(int argc, char *const *argv, char **config_file, bool *all_xerrors,
                      bool *fork, int *exit_code);

bool must_use get_cfg(options_t *opt, int argc, char *const *argv);
void options_postprocess_c2_lists(struct c2_state *state, struct x_connection *c,
                                  struct options *option);
void options_destroy(struct options *options);
