// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui <yshuiv7@gmail.com>

#pragma once
#include <assert.h>
#include <stdalign.h>
#include <stdbool.h>
#include <stddef.h>

#include <uthash.h>

struct script_context_info {
	const char *name;
	ptrdiff_t offset;
};

struct script_specialization_context {
	ptrdiff_t offset;
	double value;
};

struct script_output_info {
	const char *name;

	int slot;
};

struct script_parse_config {
	const struct script_context_info *context_info;

	struct script_output_info *output_info;
};
struct script;
struct script_instance {
	const struct script *script;
	double memory[];
};
enum script_evaluation_result {

	SCRIPT_EVAL_ERROR_INF,

	SCRIPT_EVAL_ERROR_NAN,

	SCRIPT_EVAL_OK,
};
typedef struct config_setting_t config_setting_t;

#define SCRIPT_CTX_PLACEHOLDER_BASE (0x40000000)

struct script *
script_compile(config_setting_t *setting, struct script_parse_config cfg, char **out_err);
void script_free(struct script *script);

enum script_evaluation_result script_instance_evaluate(struct script_instance *instance,
                                                       void *context, bool do_branch_once);

void script_instance_resume_from(struct script_instance *old, struct script_instance *new_);
struct script_instance *script_instance_new(const struct script *script);

unsigned script_total_duration_slot(const struct script *script);
unsigned script_elapsed_slot(const struct script *script);

void script_specialize(struct script *script,
                       const struct script_specialization_context *context,
                       unsigned n_context);

static inline bool script_instance_is_finished(const struct script_instance *instance) {
	return instance->memory[script_elapsed_slot(instance->script)] >=
	       instance->memory[script_total_duration_slot(instance->script)];
}

char *script_to_c(const struct script *script, const struct script_output_info *outputs);
