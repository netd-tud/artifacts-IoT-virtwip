#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "shared_defs.h"

#ifdef __cplusplus
extern "C" {
#endif

/* prefer mutexes rather than binary semaphores */
#define LWIP_COMPAT_MUTEX   (0)

/* SYS_ARCH_PROTECT: one recursive lock on the host (nested sections are
 * allowed, see lwIP's sys.h). The level variable is not needed. */
void virtwip_sys_protect(void);
void virtwip_sys_unprotect(void);
#define SYS_ARCH_DECL_PROTECT(x)
#define SYS_ARCH_PROTECT(x)         virtwip_sys_protect()
#define SYS_ARCH_UNPROTECT(x)       virtwip_sys_unprotect()

/* Sync objects are handles (shared_defs.h), 0 = invalid */
static inline bool sys_sem_valid(sys_sem_t *sem)
{
    return (sem != NULL) && (*sem != 0);
}

static inline bool sys_mutex_valid(sys_mutex_t *mutex)
{
    return (mutex != NULL) && (*mutex != 0);
}

static inline bool sys_mbox_valid(sys_mbox_t *mbox)
{
    return (mbox != NULL) && (*mbox != 0);
}

#define sys_sem_valid(sem)              (sys_sem_valid(sem))
#define sys_sem_set_invalid(sem)        do { *(sem) = 0; } while (0)
#define sys_mutex_valid(mutex)          (sys_mutex_valid(mutex))
#define sys_mutex_set_invalid(mutex)    do { *(mutex) = 0; } while (0)
#define sys_mbox_valid(mbox)            (sys_mbox_valid(mbox))
#define sys_mbox_set_invalid(mbox)      do { *(mbox) = 0; } while (0)

void sys_lock_tcpip_core(void);
#define LOCK_TCPIP_CORE()          sys_lock_tcpip_core()
void sys_unlock_tcpip_core(void);
#define UNLOCK_TCPIP_CORE()        sys_unlock_tcpip_core()

#ifdef MODULE_RANDOM
#define LWIP_RAND()                     (random_uint32())
#endif

#ifdef __cplusplus
}
#endif
