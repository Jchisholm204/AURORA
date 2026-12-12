/**
 * @file aoc_init.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AOC instance creation: in-code configuration, TOML loading, block
 *        layout, and receive-side pointer initialization
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#define AOC_INTERNAL

#include "aoc/aoc.h"

#include "log.h"
#include "tomlc17.h"

#include <malloc.h>
#include <string.h>
#include <strings.h>

// Block layout (single contiguous allocation, safe to send over the network):
//   [aoc_hndl struct][log_clients array][persistent_path string]
//   [log_file_dir string]
// String offsets are stored in the struct so a received block can rebuild its
// internal pointers with aoc_ptr_init.

static aoc_hndl *_aoc_alloc(size_t n_log_clients, size_t persistent_len,
                            size_t log_file_dir_len) {
    const size_t clients_size = n_log_clients * sizeof(aoc_connection_t);
    const size_t total =
        sizeof(aoc_hndl) + clients_size + persistent_len + log_file_dir_len;

    uint8_t *block = calloc(1, total);
    if (!block) {
        return NULL;
    }

    aoc_hndl *pConfig = (aoc_hndl *) block;
    char *base = (char *) block;

    if (n_log_clients > 0) {
        pConfig->log_clients = (aoc_connection_t *) (base + sizeof(aoc_hndl));
    }

    pConfig->persistent_path_offset =
        (uint32_t) (sizeof(aoc_hndl) + clients_size);
    pConfig->persistent_path = base + pConfig->persistent_path_offset;

    if (log_file_dir_len > 0) {
        pConfig->log_file_dir_offset =
            (uint32_t) (pConfig->persistent_path_offset + persistent_len);
        pConfig->log_file_dir = base + pConfig->log_file_dir_offset;
    }

    return pConfig;
}

aoc_hndl *aoc_create_instance(
    uint64_t rank, uint64_t group_id, uint64_t group_size,
    char *persistent_path, int watchdog_interval, int watchdog_retries,
    bool auto_are_launch, bool auto_are_discover,
    aoc_connection_t opt_remote_engine_connection, char *log_file_path,
    eAOC_log_level print, eAOC_log_level file, aoc_connection_t *log_clients,
    size_t n_log_clients, eAOC_ckptstrat default_checkpoint_strategy,
    eAOC_memstrat default_memory_strategy,
    eAOC_restorestrat default_restore_strategy) {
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

    pConfig->watchdog_interval = watchdog_interval <= 0
                                     ? AOC_WATCHDOG_INTERVAL_DEFAULT
                                     : watchdog_interval;
    pConfig->watchdog_retries = watchdog_retries < 0
                                    ? AOC_WATCHDOG_RETRIES_DEFAULT
                                    : watchdog_retries;

    pConfig->auto_launch = auto_are_launch;
    pConfig->auto_discover = auto_are_discover;
    pConfig->are = opt_remote_engine_connection;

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

aoc_hndl *aoc_ptr_init(void *ptr, size_t size) {
    if (!ptr || size < sizeof(aoc_hndl)) {
        log_error("NULL Parameter");
        return NULL;
    }

    aoc_hndl *pConfig = (aoc_hndl *) ptr;
    if (pConfig->n_log_clients > AOC_MAX_CLIENTS) {
        // Overflow Error
        log_warn("OOB");
        pConfig->n_log_clients = AOC_MAX_CLIENTS;
    }

    char *base = (char *) ptr;
    if (size < sizeof(aoc_hndl) +
                    pConfig->n_log_clients * sizeof(aoc_connection_t)) {
        // Truncated block: not enough room for the client array
        log_error("Truncated AOC block");
        return NULL;
    }

    pConfig->log_clients = pConfig->n_log_clients > 0
                               ? (aoc_connection_t *) (base + sizeof(aoc_hndl))
                               : NULL;

    // Strings: offsets must point past the struct and client array (an
    // offset inside either is a corrupted block), fit in the block, and each
    // string must be NUL-terminated inside it without overlapping the
    // previous one (a truncated send leaves no terminator)
    const size_t strings_start =
        sizeof(aoc_hndl) +
        (size_t) pConfig->n_log_clients * sizeof(aoc_connection_t);
    if (pConfig->persistent_path_offset < strings_start ||
        pConfig->persistent_path_offset >= size) {
        log_error("Truncated AOC block");
        return NULL;
    }
    pConfig->persistent_path = base + pConfig->persistent_path_offset;
    const size_t pp_len =
        strnlen(pConfig->persistent_path, size - pConfig->persistent_path_offset);
    if (pp_len == size - pConfig->persistent_path_offset) {
        // Unterminated: no NUL within the received bytes
        log_error("Truncated AOC block");
        return NULL;
    }

    if (pConfig->log_file_dir_offset > 0) {
        if (pConfig->log_file_dir_offset <=
                pConfig->persistent_path_offset + pp_len ||
            pConfig->log_file_dir_offset >= size) {
            // Overlaps the persistent string (or its NUL) or runs off the end
            log_error("Truncated AOC block");
            return NULL;
        }
        pConfig->log_file_dir = base + pConfig->log_file_dir_offset;
        if (strnlen(pConfig->log_file_dir,
                    size - pConfig->log_file_dir_offset) ==
            size - pConfig->log_file_dir_offset) {
            log_error("Truncated AOC block");
            return NULL;
        }
    } else {
        pConfig->log_file_dir = NULL;
    }

    return pConfig;
}

size_t aoc_instance_size(aoc_hndl *pHndl) {
    if (!pHndl) {
        log_error("NULL Parameter");
        return 0;
    }

    size_t n_clients = pHndl->n_log_clients;
    if (n_clients > AOC_MAX_CLIENTS) {
        log_error("Overflow");
        n_clients = AOC_MAX_CLIENTS;
    }

    size_t size = sizeof(aoc_hndl) + n_clients * sizeof(aoc_connection_t);
    if (pHndl->log_file_dir_offset > 0 && pHndl->log_file_dir) {
        size = pHndl->log_file_dir_offset + strlen(pHndl->log_file_dir) + 1;
    } else if (pHndl->persistent_path_offset > 0 && pHndl->persistent_path) {
        size =
            pHndl->persistent_path_offset + strlen(pHndl->persistent_path) + 1;
    }
    return size;
}

// Case-insensitive name -> enum lookup shared by the TOML strategy and
// log-level parsers. An unmatched name logs and returns `unset`, the enum's
// "use the compiled default" sentinel.
struct _aoc_name_value {
    const char *name;
    int value;
};

static int _aoc_lookup_name(const struct _aoc_name_value *table, size_t n,
                            const char *s, int unset, const char *what) {
    if (!s) {
        return unset;
    }
    for (size_t i = 0; i < n; i++) {
        if (strcasecmp(table[i].name, s) == 0) {
            return table[i].value;
        }
    }
    log_warn("Unknown %s: %s", what, s);
    return unset;
}

#define _AOC_LOOKUP(table, s, unset, what) \
    _aoc_lookup_name((table), sizeof(table) / sizeof((table)[0]), (s), \
                     (unset), (what))

static const struct _aoc_name_value LOG_LEVEL_NAMES[] = {
    {"TRACE", eAOC_LOG_LEVEL_TRACE},   {"DEBUG", eAOC_LOG_LEVEL_DEBUG},
    {"INFO", eAOC_LOG_LEVEL_INFO},     {"WARN", eAOC_LOG_LEVEL_WARN},
    {"ERROR", eAOC_LOG_LEVEL_ERROR},   {"FATAL", eAOC_LOG_LEVEL_FATAL},
};
static const struct _aoc_name_value CKPTSTRAT_NAMES[] = {
    {"FULL", eAOC_CKPTSTRAT_FULL},
    {"INCREMENTAL", eAOC_CKPTSTRAT_INCREMENTAL},
};
static const struct _aoc_name_value MEMSTRAT_NAMES[] = {
    {"ALL", eAOC_MEMSTRAT_ALL},
    {"POOL", eAOC_MEMSTRAT_POOL},
};
static const struct _aoc_name_value RESTORESTRAT_NAMES[] = {
    {"LOCAL", eAOC_RESTORESTRAT_LOCAL},
    {"REMOTE", eAOC_RESTORESTRAT_REMOTE},
};

// Copy a standalone connection into an embedded one; the standalone object is
// always freed. Returns false when the source is NULL (lookup/alloc failed).
static bool _aoc_copy_connection(const aoc_connection_t *src,
                                 aoc_connection_t *dst) {
    if (!src) {
        return false;
    }
    *dst = *src;
    return true;
}

aoc_hndl *aoc_load_instance(char *toml_path, uint64_t rank, uint64_t group_id,
                            uint64_t group_size) {
    if (!toml_path) {
        log_error("NULL Parameter");
        return NULL;
    }

    toml_result_t res = toml_parse_file_ex(toml_path);
    if (!res.ok) {
        log_error("TOML Error: %s", res.errmsg);
        toml_free(res);
        return NULL;
    }

    // Required: persistent checkpoint path
    toml_datum_t pp = toml_seek(res.toptab, "checkpointing.persistent_path");
    if (pp.type != TOML_STRING || !pp.u.s) {
        log_error("TOML: Missing checkpointing.persistent_path");
        toml_free(res);
        return NULL;
    }

    // Remote engine: omitted options default to auto-discovery
    bool auto_launch = false;
    bool auto_discover = true;
    toml_datum_t datum = toml_seek(res.toptab, "remote_engine.auto_launch");
    if (datum.type == TOML_BOOLEAN) {
        auto_launch = datum.u.boolean;
    }
    datum = toml_seek(res.toptab, "remote_engine.auto_discovery");
    if (datum.type == TOML_BOOLEAN) {
        auto_discover = datum.u.boolean;
    }

    int watchdog_interval = 0; // <= 0 selects the compiled default
    int watchdog_retries = -1; // < 0 selects the compiled default
    datum = toml_seek(res.toptab, "remote_engine.watchdog_interval");
    if (datum.type == TOML_INT64) {
        watchdog_interval = (int) datum.u.int64;
    }
    datum = toml_seek(res.toptab, "remote_engine.watchdog_retries");
    if (datum.type == TOML_INT64) {
        watchdog_retries = (int) datum.u.int64;
    }

    aoc_connection_t are = {0};
    uint16_t are_port = 0;
    datum = toml_seek(res.toptab, "remote_engine.port");
    if (datum.type == TOML_INT64) {
        are_port = (uint16_t) datum.u.int64;
    }
    datum = toml_seek(res.toptab, "remote_engine.ip");
    if (datum.type == TOML_STRING && datum.u.s) {
        const aoc_connection_t *conn =
            aoc_connection_create_ip((char *) datum.u.s, are_port);
        if (!_aoc_copy_connection(conn, &are)) {
            // An explicit engine that fails to resolve falls back to auto
            // discovery only when discovery is enabled (the default)
            if (auto_discover) {
                log_warn("TOML: Remote Engine IP connection failed, "
                         "falling back to auto discovery");
            } else {
                log_error("TOML: Remote Engine IP connection failed "
                          "(auto discovery disabled)");
                toml_free(res);
                return NULL;
            }
        }
        aoc_connection_destroy(&conn);
    } else {
        datum = toml_seek(res.toptab, "remote_engine.hostname");
        if (datum.type == TOML_STRING && datum.u.s) {
            const aoc_connection_t *conn =
                aoc_connection_create_hostname((char *) datum.u.s, are_port);
            if (!_aoc_copy_connection(conn, &are)) {
                if (auto_discover) {
                    log_warn("TOML: Remote Engine hostname lookup failed, "
                             "falling back to auto discovery");
                } else {
                    log_error("TOML: Remote Engine hostname lookup failed "
                              "(auto discovery disabled)");
                    toml_free(res);
                    return NULL;
                }
            }
            aoc_connection_destroy(&conn);
        }
    }

    // External loggers: [[external_logger]] array of ip/hostname + port
    aoc_connection_t *log_clients = NULL;
    size_t n_log_clients = 0;
    datum = toml_get(res.toptab, "external_logger");
    if (datum.type == TOML_ARRAY && datum.u.arr.size > 0) {
        size_t requested = (size_t) datum.u.arr.size;
        if (requested > AOC_MAX_CLIENTS) {
            log_warn("Requested %zu exceeds maximum %d", requested,
                     AOC_MAX_CLIENTS);
            requested = AOC_MAX_CLIENTS;
        }
        log_clients = calloc(requested, sizeof(aoc_connection_t));
        if (!log_clients) {
            // ERROR: Bad Alloc??
            log_error("Bad Alloc??");
            toml_free(res);
            return NULL;
        }
        for (size_t i = 0; i < (size_t) datum.u.arr.size &&
                           n_log_clients < requested;
             i++) {
            toml_datum_t entry = datum.u.arr.elem[i];
            if (entry.type != TOML_TABLE) {
                log_warn("external_logger[%zu]: not a table", i);
                continue;
            }
            toml_datum_t eip = toml_get(entry, "ip");
            toml_datum_t ehost = toml_get(entry, "hostname");
            toml_datum_t eport = toml_get(entry, "port");
            uint16_t port =
                (eport.type == TOML_INT64) ? (uint16_t) eport.u.int64 : 0;

            const aoc_connection_t *conn = NULL;
            if (eip.type == TOML_STRING && eip.u.s) {
                conn = aoc_connection_create_ip((char *) eip.u.s, port);
            } else if (ehost.type == TOML_STRING && ehost.u.s) {
                conn = aoc_connection_create_hostname((char *) ehost.u.s,
                                                      port);
            }
            if (!_aoc_copy_connection(conn, &log_clients[n_log_clients])) {
                log_warn("external_logger[%zu]: invalid or unresolvable", i);
                continue;
            }
            n_log_clients++;
            aoc_connection_destroy(&conn);
        }
    }

    // Default strategies: missing options stay NULL (compiled defaults)
    eAOC_ckptstrat ckpt = eAOC_CKPTSTRAT_NULL;
    eAOC_memstrat mem = eAOC_MEMSTRAT_NULL;
    eAOC_restorestrat restore = eAOC_RESTORESTRAT_NULL;
    datum = toml_seek(res.toptab, "strategies.checkpointing");
    if (datum.type == TOML_STRING) {
        ckpt = _AOC_LOOKUP(CKPTSTRAT_NAMES, datum.u.s, eAOC_CKPTSTRAT_NULL,
                           "checkpoint strategy");
    }
    datum = toml_seek(res.toptab, "strategies.memory");
    if (datum.type == TOML_STRING) {
        mem = _AOC_LOOKUP(MEMSTRAT_NAMES, datum.u.s, eAOC_MEMSTRAT_NULL,
                          "memory strategy");
    }
    datum = toml_seek(res.toptab, "strategies.restore");
    if (datum.type == TOML_STRING) {
        restore = _AOC_LOOKUP(RESTORESTRAT_NAMES, datum.u.s,
                              eAOC_RESTORESTRAT_NULL, "restore strategy");
    }

    // Logging
    eAOC_log_level print = eAOC_LOG_LEVEL_UNSET;
    eAOC_log_level file = eAOC_LOG_LEVEL_UNSET;
    datum = toml_seek(res.toptab, "logging.print_level");
    if (datum.type == TOML_STRING) {
        print = _AOC_LOOKUP(LOG_LEVEL_NAMES, datum.u.s, eAOC_LOG_LEVEL_UNSET,
                            "log level");
    }
    datum = toml_seek(res.toptab, "logging.file_level");
    if (datum.type == TOML_STRING) {
        file = _AOC_LOOKUP(LOG_LEVEL_NAMES, datum.u.s, eAOC_LOG_LEVEL_UNSET,
                           "log level");
    }
    char *log_file_dir = NULL;
    datum = toml_seek(res.toptab, "logging.log_directory");
    if (datum.type == TOML_STRING && datum.u.s) {
        log_file_dir = (char *) datum.u.s;
    }

    aoc_hndl *pConfig = aoc_create_instance(
        rank, group_id, group_size, (char *) pp.u.s, watchdog_interval,
        watchdog_retries, auto_launch, auto_discover, are, log_file_dir, print,
        file, log_clients, n_log_clients, ckpt, mem, restore);

    free(log_clients);
    toml_free(res);
    return pConfig;
}