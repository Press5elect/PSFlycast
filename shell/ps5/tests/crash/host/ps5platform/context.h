/*
	PSFlyCast - the console's machine context names (FreeBSD's mcontext_t: mc_rip and the rest)
	on Linux's mcontext_t (gregs[REG_...]), for ps5_diag.cpp's test on a PC (shell/ps5/tests/crash).

	Copyright 2026 Press5elect and the PSFlyCast contributors
	SPDX-License-Identifier: GPL-2.0-or-later
*/
#pragma once
#include <ucontext.h>

#define mc_rip gregs[REG_RIP]
#define mc_rsp gregs[REG_RSP]
#define mc_rax gregs[REG_RAX]
#define mc_rbx gregs[REG_RBX]
#define mc_rcx gregs[REG_RCX]
#define mc_rdx gregs[REG_RDX]
#define mc_rsi gregs[REG_RSI]
#define mc_rdi gregs[REG_RDI]
#define mc_rbp gregs[REG_RBP]
#define mc_r8 gregs[REG_R8]
#define mc_r9 gregs[REG_R9]
#define mc_r10 gregs[REG_R10]
#define mc_r11 gregs[REG_R11]
#define mc_r12 gregs[REG_R12]
#define mc_r13 gregs[REG_R13]
#define mc_r14 gregs[REG_R14]
#define mc_r15 gregs[REG_R15]
