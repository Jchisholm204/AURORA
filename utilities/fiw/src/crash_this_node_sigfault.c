/**
 * @file crash_this_node_sigfault.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief SIGSEGV failure injection wrapper: waits for the configured AEL
 *        event, then crashes the target program (--crashpid) with a
 *        segmentation fault.
 * @version 0.2
 * @date Created: 2026-12-12
 * @modified Last Modified: 2026-12-13
 *
 * @copyright Copyright (c) 2026
 */

#include "fiw/fiw.h"

#include "log.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/pidfd.h>
#include <unistd.h>

int main(int argc, char **argv) {
    fiw_config_t *pConfig = fiw_config_create(&argc, argv);
    if (!pConfig) {
        return 1;
    }

    /* SIGSEGV to a same-user process needs no root permissions */
    if (!fiw_check_conditions(false)) {
        fiw_config_destroy(&pConfig);
        return 1;
    }

    pid_t target = pConfig->crash_pid;

    /* Pin the target before waiting: pidfd_open fails fast on a dead or
     * mistyped PID, and the descriptor refers to that process instance,
     * so PID reuse during the wait cannot redirect the signal */
    int targetFd = pidfd_open(target, 0);
    if (targetFd < 0) {
        log_error("Cannot target pid %d: %s", (int) target, strerror(errno));
        fiw_config_destroy(&pConfig);
        return 1;
    }

    bool fired = fiw_injection_wait(pConfig);
    fiw_config_destroy(&pConfig);

    if (!fired) {
        close(targetFd);
        return 1;
    }

    int rc = pidfd_send_signal(targetFd, SIGSEGV, NULL, 0);
    close(targetFd);

    if (rc != 0) {
        log_error("SIGSEGV Error: %d", errno);
        return 1;
    }

    printf("SIGSEGV injected into pid %d\n", (int) target);
    return 0;
}