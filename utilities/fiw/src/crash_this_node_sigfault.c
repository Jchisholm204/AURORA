/**
 * @file crash_this_node_sigfault.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief SIGSEGV failure injection wrapper: waits for the configured AEL
 *        event, then crashes the target program (--crashpid) with a
 *        segmentation fault.
 * @version 0.1
 * @date Created: 2026-12-12
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#include "fiw/fiw.h"

#include "log.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>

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

    bool fired = fiw_injection_wait(pConfig);
    pid_t target = pConfig->crash_pid;
    fiw_config_destroy(&pConfig);

    if (!fired) {
        return 1;
    }

    if (kill(target, SIGSEGV) != 0) {
        log_error("SIGSEGV Error: %d", errno);
        return 1;
    }

    printf("SIGSEGV injected into pid %d\n", (int) target);
    return 0;
}