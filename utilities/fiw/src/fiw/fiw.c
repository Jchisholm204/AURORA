/**
 * @file fiw.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief Failure Injection Wrapper core: the AEL/ALG injection wait
 *        loop and the pre-injection condition check.
 * @version 0.2
 * @date Created: 2026-12-12
 * @modified Last Modified: 2026-12-13
 *
 * @copyright Copyright (c) 2026
 */

#define FIW_INTERNAL
#include "fiw/fiw.h"

#include "alg/alg.h"
#include "log.h"

#include <limits.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

/* Exit code reported in the failure message when the injection fires;
 * the wrapper itself does not exit (the injected fault takes the node
 * down), so a generic failure code is used */
#define FIW_FAILURE_EXIT_CODE 1

bool fiw_check_conditions(bool requires_sudo) {
    if (requires_sudo && geteuid() != 0) {
        log_error("Root permissions required to crash this node");
        return false;
    }
    if (requires_sudo) {
        /* stderr, not log_warn: log level filtering must not silence it */
        fprintf(stderr, "WARNING: This program will crash the system "
                        "when the event fires\n");
    }
    return true;
}

static int64_t _fiw_monotonic_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t) ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

bool fiw_injection_wait(fiw_config_t *pConfig) {
    if (!pConfig) {
        log_error("NULL Parameter");
        return false;
    }

    bool fired = false;
    bool errored = false;

    alg_hndl *pALG = alg_create_instance();
    if (!pALG) {
        return false;
    }

    ael_hndl *pAEL = ael_create_instance(eAEL_ORIGIN_FAIL, 0,
                                         pConfig->group_id, 1,
                                         pConfig->port,
                                         pConfig->nAelTargets);
    if (!pAEL) {
        goto done;
    }

    /* All notifications are optional: with no target configured there is
     * nowhere to send them (AEL rejects sends without recipients) */
    if (pConfig->nAelTargets > 0) {
        for (size_t i = 0; i < pConfig->nAelTargets; i++) {
            eAEL_error rc =
                ael_add_recipient(pAEL, pConfig->pAelTargets[i]);
            if (rc != eAEL_OK) {
                log_error("AEL Error: %d", (int) rc);
                goto done;
            }
        }

        eAEL_error rc =
            ael_send_connect(pAEL, "failure injection wrapper listening");
        if (rc != eAEL_OK) {
            log_error("AEL Error: %d", (int) rc);
            goto done;
        }
    }

    int64_t deadline;
    if (pConfig->timeout_ms < 0) {
        deadline = INT64_MAX;
    } else {
        int64_t now = _fiw_monotonic_ms();
        deadline = (INT64_MAX - now < pConfig->timeout_ms)
                       ? INT64_MAX
                       : now + pConfig->timeout_ms;
    }

    for (;;) {
        ssize_t processed = alg_process_all(pALG, pAEL);
        if (processed < 0) {
            log_error("ALG Error: %zd", processed);
            errored = true;
            break;
        }

        fired = pConfig->instant
                    ? alg_completed_any(pALG, pConfig->origin,
                                        pConfig->group_id, pConfig->event,
                                        pConfig->payload_id)
                    : alg_completed_all(pALG, pConfig->origin,
                                        pConfig->group_id, pConfig->event,
                                        pConfig->payload_id);
        if (fired) {
            break;
        }

        int64_t now = _fiw_monotonic_ms();
        if (now >= deadline) {
            break;
        }

        int64_t slice = deadline - now;
        if (slice > pConfig->poll_ms) {
            slice = pConfig->poll_ms;
        }
        if (slice > INT_MAX) {
            slice = INT_MAX;
        }

        eAEL_error rc = ael_recv_wait(pAEL, (int) slice);
        if (rc == eAEL_OK || rc == eAEL_ERR_TIMEOUT ||
            rc == eAEL_ERR_INTR) {
            continue;
        }
        log_error("AEL Error: %d", (int) rc);
        errored = true;
        break;
    }

    if (errored) {
        goto done;
    }

    if (fired) {
        log_info("Injection event met, failing now");
        if (pConfig->nAelTargets > 0) {
            eAEL_error rc = ael_send_failure(
                pAEL, FIW_FAILURE_EXIT_CODE, "failure injection fired", NULL);
            if (rc != eAEL_OK) {
                log_error("AEL Error: %d", (int) rc);
            }
        }
    } else {
        log_warn("Injection event not received before timeout");
        if (pConfig->nAelTargets > 0) {
            eAEL_error rc =
                ael_send_disconnect(pAEL, "failure injection wrapper giving up");
            if (rc != eAEL_OK) {
                log_error("AEL Error: %d", (int) rc);
            }
        }
    }

done:
    /* pAEL is NULL when ael_create_instance failed: destroying it would
     * log a misleading NULL Parameter on top of the real error */
    if (pAEL) {
        ael_destroy_instance(&pAEL);
    }
    alg_destroy_instance(&pALG);
    return fired;
}