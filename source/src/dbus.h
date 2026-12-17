// SPDX-License-Identifier: MIT
// Copyright (c) 2011-2013, Christopher Jeffrey
// Copyright (c) 2018 Yuxuan Shui <yshuiv7@gmail.com>

#include <stdbool.h>

typedef struct session session_t;
struct win;
struct cdbus_data;

#ifdef CONFIG_DBUS
#include <dbus/dbus.h>

static inline const char *cdbus_repr_msgtype(DBusMessage *msg) {
	return dbus_message_type_to_string(dbus_message_get_type(msg));
}

struct cdbus_data *cdbus_init(session_t *ps, const char *uniq_name);

void cdbus_destroy(struct cdbus_data *cd);

void cdbus_ev_win_added(struct cdbus_data *cd, struct win *w);

void cdbus_ev_win_destroyed(struct cdbus_data *cd, struct win *w);

void cdbus_ev_win_mapped(struct cdbus_data *cd, struct win *w);

void cdbus_ev_win_unmapped(struct cdbus_data *cd, struct win *w);

void cdbus_ev_win_focusout(struct cdbus_data *cd, struct win *w);

void cdbus_ev_win_focusin(struct cdbus_data *cd, struct win *w);

#else

static inline void
cdbus_ev_win_unmapped(struct cdbus_data *cd attr_unused, struct win *w attr_unused) {
}

static inline void
cdbus_ev_win_mapped(struct cdbus_data *cd attr_unused, struct win *w attr_unused) {
}

static inline void
cdbus_ev_win_destroyed(struct cdbus_data *cd attr_unused, struct win *w attr_unused) {
}

static inline void
cdbus_ev_win_added(struct cdbus_data *cd attr_unused, struct win *w attr_unused) {
}

static inline void
cdbus_ev_win_focusout(struct cdbus_data *cd attr_unused, struct win *w attr_unused) {
}

static inline void
cdbus_ev_win_focusin(struct cdbus_data *cd attr_unused, struct win *w attr_unused) {
}

#endif
