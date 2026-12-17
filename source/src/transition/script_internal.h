// SPDX-License-Identifier: MPL-2.0
// Copyright (c) Yuxuan Shui <yshuiv7@gmail.com>

#pragma once

#include <uthash.h>

#include "curve.h"

#define OPERATORS                                                                        \
	X(OP_ADD)                                                                        \
	X(OP_SUB)                                                                        \
	X(OP_MUL)                                                                        \
	X(OP_DIV)                                                                        \
	                                                                    \
	X(OP_EXP)                                                                        \
	                                                                    \
	X(OP_NEG)                                                                        \
	X(OP_MAX)

#define X(x) x,
enum op { OPERATORS };
#undef X

enum instruction_type {

	INST_IMM = 0,

	INST_OP,

	INST_LOAD,

	INST_LOAD_CTX,

	INST_STORE,

	INST_STORE_OVER_NAN,

	INST_CURVE,

	INST_BRANCH_ONCE,

	INST_BRANCH,
	INST_HALT,
};

struct variable_allocation {
	UT_hash_handle hh;
	char *name;
	unsigned index;

	unsigned slot;
};

struct instruction {
	enum instruction_type type;
	union {
		double imm;
		enum op op;

		unsigned slot;

		ptrdiff_t ctx;

		int rel;

		struct curve curve;
	};
};

struct overridable_slot {
	UT_hash_handle hh;
	char *name;
	unsigned slot;
};

struct script {
	unsigned len;
	unsigned n_slots;

	unsigned elapsed_slot;
	unsigned stack_size;
	struct variable_allocation *vars;
	struct overridable_slot *overrides;
	struct instruction instrs[];
};
