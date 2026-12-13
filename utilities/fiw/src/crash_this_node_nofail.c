/**
 * @file crash_this_node_nofail.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief Nofail failure injection wrapper: waits for the configured AEL
 *        event and prints a marker instead of injecting a fault, used to
 *        test fault injection timing and the wrapper plumbing.
 * @version 0.1
 * @date Created: 2026-12-12
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#include "fiw/fiw.h"

#include <stdio.h>

int main(int argc, char **argv) {
    fiw_config_t *pConfig = fiw_config_create(&argc, argv);
    if (!pConfig) {
        return 1;
    }

    /* Nofail injects nothing, so no root permissions are needed */
    if (!fiw_check_conditions(false)) {
        fiw_config_destroy(&pConfig);
        return 1;
    }

    bool fired = fiw_injection_wait(pConfig);
    fiw_config_destroy(&pConfig);

    if (!fired) {
        return 1;
    }

    printf("Code should fail NOW!\n");
    return 0;
}