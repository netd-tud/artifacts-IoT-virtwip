/*
 * SPDX-FileCopyrightText: 2016 Kaspar Schleiser <kaspar@schleiser.de>
 * SPDX-License-Identifier: LGPL-2.1-only
 */

/**
 * @file
 * @ingroup cpu_native
 * @ingroup drivers_periph_pm
 * @brief   Native Power Management implementation
 * @author  Kaspar Schleiser <kaspar@schleiser.de>
 */

#include <err.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>

#include "periph/pm.h"
#include "native_internal.h"
#include "async_read.h"
#include "tty_uart.h"

#ifdef MODULE_PERIPH_SPIDEV_LINUX
#include "spidev_linux.h"
#endif
#ifdef MODULE_PERIPH_GPIO_LINUX
#include "gpiodev_linux.h"
#endif

#define ENABLE_DEBUG 0
#include "debug.h"

unsigned _native_retval = EXIT_SUCCESS;

static void _native_sleep(void)
{
    sigset_t block, wait_mask;

    _native_pending_syscalls_up(); /* no switching here */

    /* With _native_pending_syscalls set, the signal handler only counts a
     * signal. One that arrived between here and pause() would be counted,
     * and pause() would then wait for the next signal: if nothing else comes
     * (e.g. the only event is the timer that just fired), forever. So block
     * the signals, check for counted ones, and let sigsuspend() unblock and
     * wait atomically. */
    if (sigfillset(&block) == -1) {
        err(EXIT_FAILURE, "_native_sleep: sigfillset");
    }
    if (sigprocmask(SIG_BLOCK, &block, &wait_mask) == -1) {
        err(EXIT_FAILURE, "_native_sleep: sigprocmask");
    }
    if (_native_pending_signals == 0) {
        sigsuspend(&wait_mask); /* returns -1/EINTR after a handler ran */
    }
    if (sigprocmask(SIG_SETMASK, &wait_mask, NULL) == -1) {
        err(EXIT_FAILURE, "_native_sleep: sigprocmask");
    }

    _native_pending_syscalls_down();

    if (_native_pending_signals > 0) {
        _native_pending_syscalls_up();
        _native_syscall_leave();
    }
}

#if !defined(MODULE_PM_LAYERED)
void pm_set_lowest(void)
{
    _native_sleep();
}
#endif

void pm_set(unsigned mode)
{
    if (mode == 0) {
        _native_sleep();
    }
}

void pm_off(void)
{
    puts("\nnative: exiting");
#ifdef MODULE_PERIPH_SPIDEV_LINUX
    spidev_linux_teardown();
#endif
#ifdef MODULE_PERIPH_GPIO_LINUX
    gpio_linux_teardown();
#endif
#ifdef MODULE_VFS_DEFAULT
    extern void auto_unmount_vfs(void);
    auto_unmount_vfs();
#endif
    real_exit(_native_retval);
}

void pm_reboot(void)
{
    printf("\n\n\t\t!! REBOOT !!\n\n");

    native_async_read_cleanup();
#ifdef MODULE_PERIPH_SPIDEV_LINUX
    spidev_linux_teardown();
#endif
#ifdef MODULE_PERIPH_GPIO_LINUX
    gpio_linux_teardown();
#endif
#ifdef MODULE_VFS_DEFAULT
    extern void auto_unmount_vfs(void);
    auto_unmount_vfs();
#endif

    if (real_execve(_native_argv[0], _native_argv, NULL) == -1) {
        err(EXIT_FAILURE, "reboot: execve");
    }

    errx(EXIT_FAILURE, "reboot: this should not have been reached");
}
