/*
 * Copyright (C) 2020 Inria
 * Copyright (C) 2020 Koen Zandberg <koen@bergzand.net>
 *
 * This file is subject to the terms and conditions of the GNU Lesser
 * General Public License v2.1. See the file LICENSE in the top level
 * directory for more details.
 */

#ifndef FEMTO_BENCH_SHARED_H
#define FEMTO_BENCH_SHARED_H

#ifdef __cplusplus
extern "C" {
#endif

/* Application helper IDs, shared by the host (user_helper.c) and the VM code
 * (helpers.h). The builtins (pkg/femto-container include_vm/builtin_shared.h,
 * 0x100001-0x100008) are resolved first, so keep clear of that range. */
enum {
  BPF_FUNC_USER_TEST_HELPER = 0x200001,
};

#ifdef __cplusplus
}
#endif
#endif /* FEMTO_BENCH_SHARED_H */
