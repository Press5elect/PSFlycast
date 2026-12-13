/*
	PSFlyCast - FreeBSD's <pthread_np.h>, as ps5_diag.cpp uses it, on Linux (glibc's names), for
	its test on a PC (shell/ps5/tests/crash).

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once
#include <pthread.h>

static inline void pthread_set_name_np(pthread_t thread, const char *name)
{
	pthread_setname_np(thread, name);
}

// FreeBSD's fills an attribute made with pthread_attr_init; glibc's makes it itself.
static inline int pthread_attr_get_np(pthread_t thread, pthread_attr_t *attributes)
{
	pthread_attr_destroy(attributes);
	return pthread_getattr_np(thread, attributes);
}
