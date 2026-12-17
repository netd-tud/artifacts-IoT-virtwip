/*
 * SPDX-FileCopyrightText: 2015 Martine Lenders <mlenders@inf.fu-berlin.de>
 * SPDX-License-Identifier: LGPL-2.1-only
 */

#pragma once

/**
 * @defgroup    pkg_lwip_sys    Porting layer
 * @ingroup     pkg_lwip
 * @brief       System abstraction layer
 * @{
 *
 * @file
 * @brief   OS abstraction layer
 * @see     https://www.nongnu.org/lwip/2_1_x/group__sys__os.html
 *
 * @author  Martine Lenders <mlenders@inf.fu-berlin.de>
 */

#include <stdbool.h>
#include <stdint.h>

#include "shared_defs.h"

/* lwIP's sys.h requires a SYS_ARCH_PROTECT implementation. lwIP itself runs
 * in the VM (include_vm/arch/sys_arch.h, a helper-backed host lock); the host
 * glue must never enter one of lwIP's protected sections. Using these on the
 * host fails at link time: the function is declared but never defined. */
void virtwip_sys_arch_protect_is_vm_only(void);
#define SYS_ARCH_DECL_PROTECT(x)
#define SYS_ARCH_PROTECT(x)         virtwip_sys_arch_protect_is_vm_only()
#define SYS_ARCH_UNPROTECT(x)       virtwip_sys_arch_protect_is_vm_only()

/** @} */
