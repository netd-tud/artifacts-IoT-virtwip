/*
 * Copyright (C) 2021 Inria
 * Copyright (C) 2021 Koen Zandberg <koen@bergzand.net>
 *
 * This file is subject to the terms and conditions of the GNU Lesser
 * General Public License v2.1. See the file LICENSE in the top level
 * directory for more details.
 */

#ifndef FEMTOCONTAINER_CONFIG_H
#define FEMTOCONTAINER_CONFIG_H

#ifndef FEMTO_CONTAINER_ENABLE_ALU32
#  define FEMTO_CONTAINER_ENABLE_ALU32 (1)
#endif


#ifndef FEMTO_CONTAINER_CALL_DEPTH
#  define FEMTO_CONTAINER_CALL_DEPTH 8
#endif

#ifndef FEMTO_CONTAINER_STACK_SIZE
#  define FEMTO_CONTAINER_STACK_SIZE 512
#endif

#endif /* FEMTOCONTAINER_CONFIG_H */
