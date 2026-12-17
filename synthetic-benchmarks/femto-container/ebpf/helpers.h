/*
 * Copyright (C) 2020 Inria
 * Copyright (C) 2020 Koen Zandberg <koen@bergzand.net>
 *
 * This file is subject to the terms and conditions of the GNU Lesser
 * General Public License v2.1. See the file LICENSE in the top level
 * directory for more details.
 */

#ifndef FEMTO_BENCH_HELPERS_H
#define FEMTO_BENCH_HELPERS_H

#include <stdint.h>
#include "shared.h"

/* Application helpers callable from VM code, implemented in user_helper.c */
static uint32_t (*bpf_user_test_helper)(void) = (void *)BPF_FUNC_USER_TEST_HELPER;

#endif /* FEMTO_BENCH_HELPERS_H */
