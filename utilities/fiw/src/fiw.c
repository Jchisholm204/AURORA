/**
 * @file fiw.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief Failure Injection Wrapper common implementation: launch
 *        argument parsing, the AEL/ALG injection wait loop, and the
 *        root permission condition check.
 * @version 0.1
 * @date Created: 2026-12-12
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#define FIW_INTERNAL
#include "fiw/fiw.h"

#include "alg/alg.h"
#include "log.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define FIW_DEFAULT_PORT 8821
#define FIW_DEFAULT_TIMEOUT_MS (-1)
#define FIW_DEFAULT_POLL_MS 100

/* Exit code reported in the failure message when the injection fires;
 * the wrapper itself does not exit (the injected fault takes the node
 * down), so a generic failure code is used */
#define FIW_FAILURE_EXIT_CODE 1

static void _fiw_usage(void) {
    fprintf(stderr,
            "Usage: crash_this_node_<tool> --origin={AUL|ARE} "
            "--event={checkpoint_start|checkpoint_end|region_add|"
            "region_remove} --id=<payload id, negative for latest> "
            "--group=<group id> --crashpid=<pid> "
            "[--port=<ael listen port, default %d>] [--instant] "
            "[--timeout=<ms before giving up, default %d for forever>] "
            "[--poll=<ael polling ms, default %d>] "
            "[--ael=<ip>:<port> failure event target]\n",
            FIW_DEFAULT_PORT, FIW_DEFAULT_TIMEOUT_MS, FIW_DEFAULT_POLL_MS);
}

/**
 * @brief Whether arg is exactly "key=value", returning the value tail
 */
static const char *_fiw_arg_value(const char *arg, const char *key) {
    size_t klen = strlen(key);
    if (strncmp(arg, key, klen) != 0 || arg[klen] != '=') {
        return NULL;
    }
    return arg + klen + 1;
}

/**
 * @brief Parse a fully consumed base 10 long
 */
static bool _fiw_parse_long(const char *s, long *pOut) {
    if (!s || s[0] == '\0') {
        return false;
    }
    char *pEnd = NULL;
    errno = 0;
    long v = strtol(s, &pEnd, 10);
    if (errno != 0 || *pEnd != '\0') {
        return false;
    }
    *pOut = v;
    return true;
}

static bool _fiw_parse_origin(const char *s, eAEL_origin *pOut) {
    if (strcmp(s, "AUL") == 0) {
        *pOut = eAEL_ORIGIN_AUL;
    } else if (strcmp(s, "ARE") == 0) {
        *pOut = eAEL_ORIGIN_ARE;
    } else {
        return false;
    }
    return true;
}

static bool _fiw_parse_event(const char *s, eAEL_event *pOut) {
    if (strcmp(s, "checkpoint_start") == 0) {
        *pOut = eAEL_EVENT_CHECKPOINT_START;
    } else if (strcmp(s, "checkpoint_end") == 0) {
        *pOut = eAEL_EVENT_CHECKPOINT_END;
    } else if (strcmp(s, "region_add") == 0) {
        *pOut = eAEL_EVENT_REGION_ADD;
    } else if (strcmp(s, "region_remove") == 0) {
        *pOut = eAEL_EVENT_REGION_REMOVE;
    } else {
        return false;
    }
    return true;
}

/**
 * @brief Parse an "ip:port" target into a connection object
 */
static const aoc_connection_t *_fiw_parse_target(const char *s) {
    const char *pColon = strchr(s, ':');
    if (!pColon || pColon == s) {
        return NULL;
    }

    size_t ip_len = (size_t) (pColon - s);
    if (ip_len >= AOC_IP_LEN) {
        return NULL;
    }
    char ip[AOC_IP_LEN];
    memcpy(ip, s, ip_len);
    ip[ip_len] = '\0';

    long port = 0;
    if (!_fiw_parse_long(pColon + 1, &port) || port < 1 || port > 65535) {
        return NULL;
    }
    /* create_ip validates the IPv4 form and logs its own failure */
    return aoc_connection_create_ip(ip, (uint16_t) port);
}

fiw_config_t *fiw_config_create(int *argc, char **argv) {
    if (!argc || !argv) {
        log_error("NULL Parameter");
        return NULL;
    }

    fiw_config_t *pConfig = calloc(1, sizeof(*pConfig));
    if (!pConfig) {
        log_error("Bad Alloc??");
        return NULL;
    }
    pConfig->port = FIW_DEFAULT_PORT;
    pConfig->timeout_ms = FIW_DEFAULT_TIMEOUT_MS;
    pConfig->poll_ms = FIW_DEFAULT_POLL_MS;

    bool has_origin = false;
    bool has_event = false;
    bool has_id = false;
    bool has_group = false;
    bool has_pid = false;

    for (int i = 1; i < *argc; i++) {
        const char *arg = argv[i];
        const char *val = NULL;

        if ((val = _fiw_arg_value(arg, "--origin")) != NULL) {
            if (!_fiw_parse_origin(val, &pConfig->origin)) {
                log_error("Invalid --origin value '%s'", val);
                goto fail;
            }
            has_origin = true;
        } else if ((val = _fiw_arg_value(arg, "--event")) != NULL) {
            if (!_fiw_parse_event(val, &pConfig->event)) {
                log_error("Invalid --event value '%s'", val);
                goto fail;
            }
            has_event = true;
        } else if ((val = _fiw_arg_value(arg, "--id")) != NULL) {
            long id = 0;
            if (!_fiw_parse_long(val, &id)) {
                log_error("Invalid --id value '%s'", val);
                goto fail;
            }
            pConfig->payload_id = (int64_t) id;
            has_id = true;
        } else if ((val = _fiw_arg_value(arg, "--group")) != NULL) {
            unsigned long group = 0;
            char *pEnd = NULL;
            errno = 0;
            group = strtoul(val, &pEnd, 10);
            /* val[0] check: strtoul wraps a negative group id instead of
             * reporting an error */
            if (errno != 0 || val[0] == '-' || pEnd == val || *pEnd != '\0') {
                log_error("Invalid --group value '%s'", val);
                goto fail;
            }
            pConfig->group_id = (uint64_t) group;
            has_group = true;
        } else if ((val = _fiw_arg_value(arg, "--crashpid")) != NULL) {
            long pid = 0;
            if (!_fiw_parse_long(val, &pid) || pid <= 0 || pid > INT_MAX) {
                log_error("Invalid --crashpid value '%s'", val);
                goto fail;
            }
            pConfig->crash_pid = (pid_t) pid;
            has_pid = true;
        } else if ((val = _fiw_arg_value(arg, "--port")) != NULL) {
            long port = 0;
            if (!_fiw_parse_long(val, &port) || port < 1 || port > 65535) {
                log_error("Invalid --port value '%s'", val);
                goto fail;
            }
            pConfig->port = (uint16_t) port;
        } else if ((val = _fiw_arg_value(arg, "--timeout")) != NULL) {
            long timeout = 0;
            if (!_fiw_parse_long(val, &timeout)) {
                log_error("Invalid --timeout value '%s'", val);
                goto fail;
            }
            pConfig->timeout_ms = (int64_t) timeout;
        } else if ((val = _fiw_arg_value(arg, "--poll")) != NULL) {
            long poll = 0;
            if (!_fiw_parse_long(val, &poll) || poll < 0) {
                log_error("Invalid --poll value '%s'", val);
                goto fail;
            }
            pConfig->poll_ms = (int64_t) poll;
        } else if ((val = _fiw_arg_value(arg, "--ael")) != NULL) {
            const aoc_connection_t *pTarget = _fiw_parse_target(val);
            if (!pTarget) {
                log_error("Invalid --ael value '%s' (want ip:port)", val);
                goto fail;
            }
            /* A repeated --ael replaces the earlier target */
            if (pConfig->pAelTarget) {
                aoc_connection_destroy(&pConfig->pAelTarget);
            }
            pConfig->pAelTarget = pTarget;
        } else if (strcmp(arg, "--instant") == 0) {
            pConfig->instant = true;
        } else {
            log_error("Unknown argument '%s'", arg);
            goto fail;
        }
    }

    if (!has_origin || !has_event || !has_id || !has_group || !has_pid) {
        log_error("Missing required argument (origin, event, id, group, "
                  "crashpid)");
        goto fail;
    }

    return pConfig;

fail:
    _fiw_usage();
    if (pConfig->pAelTarget) {
        aoc_connection_destroy(&pConfig->pAelTarget);
    }
    free(pConfig);
    return NULL;
}

void fiw_config_destroy(fiw_config_t **ppConfig) {
    if (!ppConfig || !*ppConfig) {
        return;
    }
    fiw_config_t *pConfig = *ppConfig;
    if (pConfig->pAelTarget) {
        aoc_connection_destroy(&pConfig->pAelTarget);
    }
    free(pConfig);
    *ppConfig = NULL;
}

bool fiw_check_conditions(bool requires_sudo) {
    if (requires_sudo && geteuid() != 0) {
        log_error("Root permissions required to crash this node");
        return false;
    }
    if (requires_sudo) {
        log_warn("This program will crash the system when the event fires");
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
                                         pConfig->port, 1);
    if (!pAEL) {
        goto done;
    }

    /* All notifications are optional: with no target configured there is
     * nowhere to send them (AEL rejects sends without recipients) */
    if (pConfig->pAelTarget) {
        eAEL_error rc = ael_add_recipient(pAEL, pConfig->pAelTarget);
        if (rc != eAEL_OK) {
            log_error("AEL Error: %d", (int) rc);
            goto done;
        }

        rc = ael_send_connect(pAEL, "failure injection wrapper listening");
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
        if (pConfig->pAelTarget) {
            eAEL_error rc = ael_send_failure(
                pAEL, FIW_FAILURE_EXIT_CODE, "failure injection fired", NULL);
            if (rc != eAEL_OK) {
                log_error("AEL Error: %d", (int) rc);
            }
        }
    } else {
        log_warn("Injection event not received before timeout");
        if (pConfig->pAelTarget) {
            eAEL_error rc =
                ael_send_disconnect(pAEL, "failure injection wrapper giving up");
            if (rc != eAEL_OK) {
                log_error("AEL Error: %d", (int) rc);
            }
        }
    }

done:
    ael_destroy_instance(&pAEL);
    alg_destroy_instance(&pALG);
    return fired;
}