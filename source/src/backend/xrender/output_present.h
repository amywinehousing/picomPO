// SPDX-License-Identifier: MPL-2.0
#pragma once

#include "common.h"

struct output_present;
struct output_present *output_present_new(session_t *ps, xcb_window_t target);
void output_present_set_scene(struct output_present *p, xcb_pixmap_t scene);
void output_present_free(struct output_present *p);
void output_present_damage(struct output_present *p, const region_t *damage);
bool output_present_event(struct output_present *p, xcb_generic_event_t *ev);
