/**
 * @file fiw_config.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief Failure Injection Wrapper launch argument parsing and
 *        configuration lifecycle.
 * @version 0.2
 * @date Created: 2026-12-13
 * @modified Last Modified: 2026-12-13
 *
 * @copyright Copyright (c) 2026
 */

#define FIW_INTERNAL
#include "fiw/fiw.h"

#include "log.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIW_DEFAULT_PORT 8821
#define FIW_DEFAULT_TIMEOUT_MS (-1)
#define FIW_DEFAULT_POLL_MS 100

static void _fiw_usage(void) {
    fprintf(stderr,
            "Usage: crash_this_node_<tool> --origin={AUL|ARE} "
            "--event={checkpoint_start|checkpoint_end|region_add|"
            "region_remove} --id=<payload id, negative for latest> "
            "--group=<group id> --crashpid=<pid> "
            "[--port=<ael listen port, default %d>] [--instant] "
            "[--timeout=<ms before giving up, default %d for forever>] "
            "[--poll=<ael polling ms, default %d>] "
            "[--ael=<ip>:<port> failure event target, repeatable]\n",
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

/**
 * @brief Append a target to the config's recipient list; on success the
 * list owns pConn
 */
static bool _fiw_add_target(fiw_config_t *pConfig,
                            const aoc_connection_t *pConn) {
    const aoc_connection_t **pNew =
        realloc((void *) pConfig->pAelTargets,
                (pConfig->nAelTargets + 1) * sizeof(*pNew));
    if (!pNew) {
        return false;
    }
    pNew[pConfig->nAelTargets++] = pConn;
    pConfig->pAelTargets = pNew;
    return true;
}

/**
 * @brief Free every target connection and the array holding them
 */
static void _fiw_free_targets(fiw_config_t *pConfig) {
    for (size_t i = 0; i < pConfig->nAelTargets; i++) {
        aoc_connection_destroy(&pConfig->pAelTargets[i]);
    }
    free(pConfig->pAelTargets);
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
            /* Every --ael appends: the wrapper notifies all of them */
            if (!_fiw_add_target(pConfig, pTarget)) {
                aoc_connection_destroy(&pTarget);
                log_error("Bad Alloc??");
                goto fail;
            }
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
    _fiw_free_targets(pConfig);
    free(pConfig);
    return NULL;
}

void fiw_config_destroy(fiw_config_t **ppConfig) {
    if (!ppConfig || !*ppConfig) {
        return;
    }
    fiw_config_t *pConfig = *ppConfig;
    _fiw_free_targets(pConfig);
    free(pConfig);
    *ppConfig = NULL;
}