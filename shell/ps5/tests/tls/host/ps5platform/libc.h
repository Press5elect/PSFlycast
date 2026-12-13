/*
	PSFlyCast - the one name of the payload SDK's ps5platform/libc.h that ps5_tls.cpp uses, for
	its test on a PC (shell/ps5/tests/tls). tls_test.cpp gives it the PC's randomness.

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-3.0-or-later
*/
#pragma once
#include <cstddef>

extern "C" void ps5_arc4random_buf(void *buffer, size_t bytes);

// The console's sockaddr_in has BSD's sin_len; Linux's has none. The test sets the first
// padding byte in its place, which Linux does not read.
#define sin_len sin_zero[0]
