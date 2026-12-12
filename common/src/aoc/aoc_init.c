/**
 * @file aoc_init.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AOC instance creation from in-code configuration
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#define AOC_INTERNAL

#include "aoc/aoc.h"

#include "log.h"

#include <string.h>

aoc_hndl *aoc_create_instance(
    uint64_t rank, uint64_t group_id, uint64_t group_size,
    const char *persistent_path, int watchdog_interval, int watchdog_retries,
    bool auto_are_launch, bool auto_are_discover,
    const aoc_connection_t *opt_remote_engine_connection,
    const char *log_file_path, eAOC_log_level print, eAOC_log_level file,
    const aoc_connection_t *log_clients, size_t n_log_clients,
    eAOC_ckptstrat default_checkpoint_strategy, eAOC_memstrat
    default_memory_strategy, eAOC_restorestrat default_restore_strategy) {
    if (!persistent_path) {
        log_error("NULL Parameter");
        return NULL;
    }

    if (group_size < 1) {
        // A group always contains at least the creating rank
        log_error("Group size must be at least 1");
        return NULL;
    }

    if (n_log_clients > AOC_MAX_CLIENTS) {
        log_warn("Requested %zu exceeds maximum %d", n_log_clients,
                 AOC_MAX_CLIENTS);
        n_log_clients = AOC_MAX_CLIENTS;
    }
    if (n_log_clients > 0 && !log_clients) {
        log_error("NULL Parameter");
        return NULL;
    }

    const size_t persistent_len = strlen(persistent_path) + 1;
    const size_t log_file_dir_len =
        log_file_path ? strlen(log_file_path) + 1 : 0;

    aoc_hndl *pConfig =
        _aoc_alloc(n_log_clients, persistent_len, log_file_dir_len);
    if (!pConfig) {
        // ERROR: Bad Alloc??
        log_error("Bad Alloc??");
        return NULL;
    }

    pConfig->rank = rank;
    pConfig->group_id = group_id;
    pConfig->group_size = group_size;

    // 0 disables the watchdog; only a negative value selects the default
    pConfig->watchdog_interval = watchdog_interval < 0
                                     ? AOC_WATCHDOG_INTERVAL_DEFAULT
                                     : watchdog_interval;
    pConfig->watchdog_retries = watchdog_retries < 0
                                    ? AOC_WATCHDOG_RETRIES_DEFAULT
                                    : watchdog_retries;

    pConfig->auto_launch = auto_are_launch;
    pConfig->auto_discover = auto_are_discover;
    if (opt_remote_engine_connection) {
        pConfig->are = *opt_remote_engine_connection;
    }

    pConfig->ckpt_strategy = default_checkpoint_strategy;
    pConfig->mem_strategy = default_memory_strategy;
    pConfig->restore_strategy = default_restore_strategy;

    // Out-of-range levels are treated as unset
    pConfig->print_level =
        (print > eAOC_LOG_LEVEL_UNSET && print <= eAOC_LOG_LEVEL_FATAL)
            ? print
            : eAOC_LOG_LEVEL_UNSET;
    pConfig->file_level =
        (file > eAOC_LOG_LEVEL_UNSET && file <= eAOC_LOG_LEVEL_FATAL)
            ? file
            : eAOC_LOG_LEVEL_UNSET;

    pConfig->n_log_clients = n_log_clients;

    (void) strcpy(pConfig->persistent_path, persistent_path);
    if (log_file_path) {
        (void) strcpy(pConfig->log_file_dir, log_file_path);
    }
    if (n_log_clients > 0) {
        (void) memcpy(pConfig->log_clients, log_clients,
                      n_log_clients * sizeof(aoc_connection_t));
    }

    return pConfig;
}
