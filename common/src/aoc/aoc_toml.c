/**
 * @file aoc_toml.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AOC instance loading from a TOML configuration file
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#define AOC_INTERNAL

#include "aoc/aoc.h"

#include "log.h"
#include "tomlc17.h"

#include <assert.h>
#include <malloc.h>
#include <strings.h>

// Case-insensitive name -> enum lookup shared by the TOML strategy and
// log-level parsers. An unmatched name logs and returns `unset`, the enum's
// "use the compiled default" sentinel.
struct _aoc_name_value {
    const char *name;
    int value;
};

static int _aoc_lookup_name(const struct _aoc_name_value *table, size_t n,
                            const char *s, int unset, const char *what) {
    assert(table != NULL);
    assert(what != NULL);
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
    assert(dst != NULL);
    if (!src) {
        return false;
    }
    *dst = *src;
    return true;
}

// A known key present with the wrong type is a hard error: the config says
// something the loader cannot read, and silently defaulting would hide it.
// An absent key (TOML_UNKNOWN) is fine — the caller applies its default.
static bool _aoc_type_ok(toml_datum_t datum, toml_type_t expect,
                         const char *key) {
    if (datum.type == TOML_UNKNOWN || datum.type == expect) {
        return true;
    }
    log_error("TOML: %s has the wrong type", key);
    return false;
}

// Every optional key the loader knows and its required type. The required
// checkpointing.persistent_path is checked separately (missing is an error).
static const struct _aoc_typed_key {
    const char *key;
    toml_type_t type;
} OPTIONAL_KEYS[] = {
    {"remote_engine.auto_launch", TOML_BOOLEAN},
    {"remote_engine.auto_discovery", TOML_BOOLEAN},
    {"remote_engine.watchdog_interval", TOML_INT64},
    {"remote_engine.watchdog_retries", TOML_INT64},
    {"remote_engine.port", TOML_INT64},
    {"remote_engine.ip", TOML_STRING},
    {"remote_engine.hostname", TOML_STRING},
    {"external_logger", TOML_ARRAY},
    {"strategies.checkpointing", TOML_STRING},
    {"strategies.memory", TOML_STRING},
    {"strategies.restore", TOML_STRING},
    {"logging.print_level", TOML_STRING},
    {"logging.file_level", TOML_STRING},
    {"logging.log_directory", TOML_STRING},
};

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

    // Reject the whole file if any known optional key has the wrong type
    for (size_t i = 0;
         i < sizeof(OPTIONAL_KEYS) / sizeof(OPTIONAL_KEYS[0]); i++) {
        if (!_aoc_type_ok(toml_seek(res.toptab, OPTIONAL_KEYS[i].key),
                          OPTIONAL_KEYS[i].type, OPTIONAL_KEYS[i].key)) {
            toml_free(res);
            return NULL;
        }
    }

    // Required: persistent checkpoint path (wrong type or missing both fail)
    toml_datum_t pp = toml_seek(res.toptab, "checkpointing.persistent_path");
    if (!_aoc_type_ok(pp, TOML_STRING, "checkpointing.persistent_path")) {
        toml_free(res);
        return NULL;
    }
    if (!pp.u.s) {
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

    int watchdog_interval = -1; // < 0 selects the compiled default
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
            if (!_aoc_type_ok(eip, TOML_STRING, "external_logger.ip") ||
                !_aoc_type_ok(ehost, TOML_STRING,
                              "external_logger.hostname") ||
                !_aoc_type_ok(eport, TOML_INT64, "external_logger.port")) {
                free(log_clients);
                toml_free(res);
                return NULL;
            }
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
