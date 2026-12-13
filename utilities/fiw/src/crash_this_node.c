/**
 * @file crash_this_node.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief mpirun style gated launcher: waits for the configured AEL
 *        event, then runs the passed program as a child process and
 *        exits with its status, so no --crashpid is needed.
 * @version 0.3
 * @date Created: 2026-12-13
 * @modified Last Modified: 2026-12-13
 *
 * @copyright Copyright (c) 2026
 */

#include "fiw/fiw.h"

#include "log.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static void _usage(void) {
    fprintf(stderr,
            "Usage: crash_this_node [fiw options] -- <program> [program "
            "args]\n"
            "Fiw options: as crash_this_node_<tool>, minus --crashpid: the\n"
            "program is launched after the event and runs normally\n");
}

int main(int argc, char **argv) {
    /* mpirun style split: fiw options up to "--" (or up to the first
     * non-option), then the program and its arguments */
    int split = -1;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--") == 0) {
            split = i + 1;
            break;
        }
        if (argv[i][0] != '-') {
            split = i;
            break;
        }
    }
    if (split < 0 || split >= argc) {
        _usage();
        return 1;
    }

    /* The program is launched only after the event fires, so there is no
     * crash target at parse time. The parser requires --crashpid, so feed
     * it a placeholder: this wrapper never reads crash_pid back */
    char **fiwArgv = calloc((size_t) split + 2, sizeof(*fiwArgv));
    if (!fiwArgv) {
        log_error("Bad Alloc??");
        return 1;
    }
    int n = 0;
    fiwArgv[n++] = argv[0];
    for (int i = 1; i < split; i++) {
        if (strcmp(argv[i], "--") == 0) {
            continue;
        }
        fiwArgv[n++] = argv[i];
    }
    fiwArgv[n++] = "--crashpid=1";

    int fiwArgc = n;
    fiw_config_t *pConfig = fiw_config_create(&fiwArgc, fiwArgv);
    free(fiwArgv);
    if (!pConfig) {
        return 1;
    }

    /* Launching a child needs no special permissions */
    if (!fiw_check_conditions(false)) {
        fiw_config_destroy(&pConfig);
        return 1;
    }

    log_info("Waiting for the AEL event before launching %s", argv[split]);
    bool fired = fiw_injection_wait(pConfig);
    fiw_config_destroy(&pConfig);
    if (!fired) {
        return 1;
    }

    /* Event met: the program starts now and runs normally */
    pid_t child = fork();
    if (child < 0) {
        log_error("Fork Error: %s", strerror(errno));
        return 1;
    }
    if (child == 0) {
        execvp(argv[split], &argv[split]);
        fprintf(stderr, "crash_this_node: cannot run %s: %s\n",
                argv[split], strerror(errno));
        _exit(127);
    }

    /* The wrapper owns the child: exit with its status, signal included */
    int status = 0;
    if (waitpid(child, &status, 0) < 0) {
        log_error("Wait Error: %s", strerror(errno));
        return 1;
    }
    if (WIFEXITED(status)) {
        return WEXITSTATUS(status);
    }
    return 128 + WTERMSIG(status);
}