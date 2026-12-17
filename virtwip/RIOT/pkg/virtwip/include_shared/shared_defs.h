#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Handles of RIOT sema_t, mutex_t and mbox_t objects that live in host tables
 * (contrib/sync.c). The VM only stores and passes these integers; the host
 * resolves them, so no kernel object or host pointer sits in VM memory.
 * 0 means "no object" (lwIP's sys_*_valid()). Encoding, host side only:
 * bits 0..7 slot index + 1, bits 8..15 slot generation. */
typedef uint32_t sys_sem_t;
typedef uint32_t sys_mutex_t;
typedef uint32_t sys_mbox_t;

/** Messages an mbox holds (lwIP's size argument is ignored, as upstream) */
#define SYS_MBOX_SIZE (8)

typedef int16_t sys_thread_t;      /**< Thread typed to  */

#ifdef __cplusplus
}
#endif
