/**
 * @file fiw.h
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief Failure Injection Wrapper common interface: command line
 *        configuration, the AEL event wait loop, and pre-injection
 *        condition checks shared by every crash_this_node_* tool.
 * @version 0.2
 * @date Created: 2026-12-12
 * @modified Last Modified: 2026-12-13
 *
 * @copyright Copyright (c) 2026
 */

#ifndef _FIW_H_
#define _FIW_H_

#include "ael/ael.h"
#include "aoc/aoc_connection.h"

#include <stdbool.h>
#include <stdint.h>
#include <sys/types.h>

/**
 * @brief Parsed launch configuration of a failure injection wrapper.
 *
 * Read only: wrappers read these fields and never write them. The
 * configuration is owned by whoever created it; the injection wait loop
 * consumes it without taking ownership.
 */
typedef struct fiw_config {
    /** AEL listen port of the wrapper's own socket (default 8821) */
    uint16_t port;
    /** true: fire after the first rank completes; false: after all ranks */
    bool instant;
    /** Overall wait budget in milliseconds; negative waits forever */
    int64_t timeout_ms;
    /** AEL event polling interval in milliseconds (default 100) */
    int64_t poll_ms;
    /** AEL recipients for failure/disconnect notifications; NULL for none */
    const aoc_connection_t **pAelTargets;
    /** Number of entries in pAelTargets */
    size_t nAelTargets;
    /** PID of the program to inject faults into */
    pid_t crash_pid;
    /** Origin group to watch (AUL, ARE) */
    eAEL_origin origin;
    /** Event type to fire on */
    eAEL_event event;
    /** Payload id to fire on; negative resolves to the latest recorded */
    int64_t payload_id;
    /** Group id of the watched group */
    uint64_t group_id;
} fiw_config_t;

/**
 * @brief Parse the universal launch arguments of a failure injection
 *        wrapper.
 *
 * Missing optional arguments are substituted with defaults. The launch
 * usage is printed when parsing fails. The returned configuration is
 * read only; free it with fiw_config_destroy.
 *
 * @param argc Argument count (not consumed)
 * @param argv Argument vector
 * @return Configuration, or NULL if a required argument is missing or
 *         invalid
 */
extern fiw_config_t *fiw_config_create(int *argc, char **argv);

/**
 * @brief Free a parsed configuration; NULLs the caller's pointer.
 *
 * @param ppConfig Configuration pointer to destroy
 */
extern void fiw_config_destroy(fiw_config_t **ppConfig);

/**
 * @brief Wait for the configured AEL event, then report whether the
 *        injection condition was met.
 *
 * Creates a FAIL origin AEL endpoint on the configured port, sends its
 * connection message, and polls ALG until the watched group event has
 * been completed (all ranks, or the first rank with instant). Within the
 * timeout a failure message is sent to the configured target and true is
 * returned; on timeout a disconnection message is sent and false is
 * returned. The configuration stays owned by the caller; this function
 * cleans up only the AEL and ALG instances it created.
 *
 * @param pConfig Configuration from fiw_config_create
 * @return true when the event fired within the timeout, false on timeout
 *         or failure
 */
extern bool fiw_injection_wait(fiw_config_t *pConfig);

/**
 * @brief Check whether this process may run a node crashing injection.
 *
 * Verifies root permissions when the injection requires them and warns
 * that the system will crash when the injection fires.
 *
 * @param requires_sudo true when the injection crashes the node
 * @return true when the conditions are met; false with logs explaining
 *         why not
 */
extern bool fiw_check_conditions(bool requires_sudo);

#endif /* _FIW_H_ */