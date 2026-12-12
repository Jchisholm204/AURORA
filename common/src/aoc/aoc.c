/**
 * @file aoc.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AOC deconstruction and standard getter interface
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#define AOC_INTERNAL

#include "aoc/aoc.h"

#include "log.h"

#include <malloc.h>

void aoc_destroy_instance(aoc_hndl **ppConfig) {
    if (!ppConfig || !*ppConfig) {
        return;
    }
    free(*ppConfig);
    *ppConfig = NULL;
}

uint64_t aoc_get_rank(const aoc_hndl *pConfig) {
    if (!pConfig) {
        log_error("NULL Parameter");
        return 0;
    }
    return pConfig->rank;
}

uint64_t aoc_get_group_id(const aoc_hndl *pConfig) {
    if (!pConfig) {
        log_error("NULL Parameter");
        return 0;
    }
    return pConfig->group_id;
}

uint64_t aoc_get_group_size(const aoc_hndl *pConfig) {
    if (!pConfig) {
        log_error("NULL Parameter");
        return 0;
    }
    return pConfig->group_size;
}

const char *aoc_get_persistent_path(const aoc_hndl *pConfig) {
    if (!pConfig) {
        log_error("NULL Parameter");
        return NULL;
    }
    return pConfig->persistent_path;
}

int aoc_get_watchdog_interval(const aoc_hndl *pConfig) {
    if (!pConfig) {
        log_error("NULL Parameter");
        return 0;
    }
    return pConfig->watchdog_interval;
}

int aoc_get_watchdog_retries(const aoc_hndl *pConfig) {
    if (!pConfig) {
        log_error("NULL Parameter");
        return 0;
    }
    return pConfig->watchdog_retries;
}

bool aoc_get_auto_launch(const aoc_hndl *pConfig) {
    if (!pConfig) {
        log_error("NULL Parameter");
        return false;
    }
    return pConfig->auto_launch;
}

bool aoc_get_auto_discovery(const aoc_hndl *pConfig) {
    if (!pConfig) {
        log_error("NULL Parameter");
        return false;
    }
    return pConfig->auto_discover;
}

const aoc_connection_t *aoc_get_are(const aoc_hndl *pConfig) {
    if (!pConfig) {
        log_error("NULL Parameter");
        return NULL;
    }
    // No configured connection: rely on auto discovery
    if (pConfig->are.ip[0] == '\0') {
        return NULL;
    }
    return &pConfig->are;
}

const aoc_connection_t *aoc_get_logging_clients(const aoc_hndl *pConfig) {
    if (!pConfig) {
        log_error("NULL Parameter");
        return NULL;
    }
    return pConfig->log_clients;
}

size_t aoc_get_logging_clients_size(const aoc_hndl *pConfig) {
    if (!pConfig) {
        log_error("NULL Parameter");
        return 0;
    }
    size_t n_clients = pConfig->n_log_clients;
    return (n_clients > AOC_MAX_CLIENTS) ? AOC_MAX_CLIENTS : n_clients;
}

eAOC_error aoc_get_checkpoint_strategy(const aoc_hndl *pConfig,
                                       eAOC_ckptstrat *out_strategy) {
    if (!pConfig || !out_strategy) {
        log_error("NULL Parameter");
        return eAOC_ERR_NULL;
    }
    if (pConfig->ckpt_strategy == eAOC_CKPTSTRAT_NULL) {
        *out_strategy = eAOC_CKPTSTRAT_DEFAULT;
        return eAOC_WARN_DEFAULT;
    }
    *out_strategy = pConfig->ckpt_strategy;
    return eAOC_OK;
}

eAOC_error aoc_get_memory_strategy(const aoc_hndl *pConfig,
                                   eAOC_memstrat *out_strategy) {
    if (!pConfig || !out_strategy) {
        log_error("NULL Parameter");
        return eAOC_ERR_NULL;
    }
    if (pConfig->mem_strategy == eAOC_MEMSTRAT_NULL) {
        *out_strategy = eAOC_MEMSTRAT_DEFAULT;
        return eAOC_WARN_DEFAULT;
    }
    *out_strategy = pConfig->mem_strategy;
    return eAOC_OK;
}

eAOC_error aoc_get_restore_strategy(const aoc_hndl *pConfig,
                                    eAOC_restorestrat *out_strategy) {
    if (!pConfig || !out_strategy) {
        log_error("NULL Parameter");
        return eAOC_ERR_NULL;
    }
    if (pConfig->restore_strategy == eAOC_RESTORESTRAT_NULL) {
        *out_strategy = eAOC_RESTORESTRAT_DEFAULT;
        return eAOC_WARN_DEFAULT;
    }
    *out_strategy = pConfig->restore_strategy;
    return eAOC_OK;
}

eAOC_error aoc_get_print_level(const aoc_hndl *pConfig,
                               eAOC_log_level *out_level) {
    if (!pConfig || !out_level) {
        log_error("NULL Parameter");
        return eAOC_ERR_NULL;
    }
    *out_level = (pConfig->print_level == eAOC_LOG_LEVEL_UNSET)
                     ? eAOC_LOG_LEVEL_DEFAULT
                     : pConfig->print_level;
    return eAOC_OK;
}

eAOC_error aoc_get_file_level(const aoc_hndl *pConfig,
                              eAOC_log_level *out_level) {
    if (!pConfig || !out_level) {
        log_error("NULL Parameter");
        return eAOC_ERR_NULL;
    }
    *out_level = (pConfig->file_level == eAOC_LOG_LEVEL_UNSET)
                     ? eAOC_LOG_LEVEL_DEFAULT
                     : pConfig->file_level;
    return eAOC_OK;
}

eAOC_error aoc_get_log_file_dir(const aoc_hndl *pConfig, char **out_dir) {
    if (!pConfig || !out_dir) {
        log_error("NULL Parameter");
        return eAOC_ERR_NULL;
    }
    // The directory points into the instance block; the spec exposes it as a
    // non-const out parameter but the caller must not free or modify it
    *out_dir = (char *) pConfig->log_file_dir;
    return eAOC_OK;
}