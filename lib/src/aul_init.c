/**
 * @file aul_init.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @author Qwen4-35B-A3B-GGUF AtomicChat OpenCode
 * @brief AURORA User Library - Initialization
 * @version 0.3
 * @date Created: 2026-04-02
 * @modified Last Modified: 2026-12-13
 *
 * @copyright Copyright (c) 2026
 */

#define AUL_INTERNAL
// aoc_create_instance takes a contiguous client array and no public API
// allocates one, so the complete connection type is needed here
#define AOC_INTERNAL

#include "ads/ads.h"
#include "aul.h"
#include "aul_internal.h"
#include "log.h"

#include <arpa/inet.h>
#include <assert.h>
#include <netdb.h>
#include <unistd.h>

// Returns NULL on failure
static char *find_host_name_ip(char *hostname) {
    if (!hostname) {
        log_trace("NULL Parameter");
        return NULL;
    }

    log_trace("Server Hostname: %s", hostname);
    struct hostent *he;

    he = gethostbyname(hostname);
    if (he && he->h_addr_list && he->h_addr_list[0]) {
        struct in_addr in_addr;
        (void) memcpy(&in_addr, he->h_addr_list[0], sizeof(struct in_addr));
        return inet_ntoa(in_addr);
    }

    log_warn("Hostname %s not found", hostname);

    return NULL;
}

// Converts the struct's external logger list into the contiguous connection
// array that aoc_create_instance expects. Invalid entries are skipped with a
// warning, not fatal. The caller frees the array once the instance is built
// (the AOC block keeps its own copy). Returns 0, or -1 on allocation failure.
static int _aul_build_log_clients(const aul_el_client_t *pClients,
                                  size_t nClients, aoc_connection_t **ppClients,
                                  size_t *pnClients) {
    assert(pClients != NULL || nClients == 0);

    *ppClients = NULL;
    *pnClients = 0;
    if (nClients == 0) {
        return 0;
    }

    aoc_connection_t *clients = calloc(nClients, sizeof(*clients));
    if (!clients) {
        // ERROR: Bad Alloc??
        log_error("Bad Alloc??");
        return -1;
    }

    size_t n = 0;
    for (size_t i = 0; i < nClients; i++) {
        const aoc_connection_t *conn =
            aoc_connection_create_ip(pClients[i].ip, pClients[i].port);
        if (!conn) {
            log_warn("external_logger[%zu]: invalid or unresolvable", i);
            continue;
        }
        clients[n++] = *conn;
        aoc_connection_destroy(&conn);
    }

    *ppClients = clients;
    *pnClients = n;
    return 0;
}

// Registers every logging client the AOC config holds with the AEL instance.
// The clients come from either the struct list or the TOML file's
// [[external_logger]] entries; AOC holds the merged view either way.
static void _aul_add_log_recipients(ael_hndl *pAEL, const aoc_hndl *pConfig) {
    assert(pAEL != NULL);
    assert(pConfig != NULL);

    const aoc_connection_t *clients = aoc_get_logging_clients(pConfig);
    if (!clients) {
        return;
    }

    size_t n = aoc_get_logging_clients_size(pConfig);
    for (size_t i = 0; i < n; i++) {
        eAEL_error status = ael_add_recipient(pAEL, &clients[i]);
        if (status != eAEL_OK) {
            log_warn("Configuration Failed = 0x%x", status);
        }
    }
}

int AUL_Init(const aul_configuration_t *pCFG) {
    if (!pCFG) {
        log_error("No Configuration Provided");
        return -1;
    }

    log_set_level(LOG_TRACE);

    // Setup the log file
    if (pCFG->opt_log_file) {
        _aul_ctx.log_file = fopen(pCFG->opt_log_file, "a");
        if (_aul_ctx.log_file) {
            log_add_fp(_aul_ctx.log_file, LOG_TRACE);
            log_set_level(LOG_INFO);
        }
    }

    // Configuration Trace
    log_info("Initializing AUL");
    log_debug("\tSAVE: %s", pCFG->persistent_path);
    log_trace("\tEC: %d", pCFG->use_error_correction);
    log_trace("\tCon Mode: %d", pCFG->connection_mode);
    log_trace("\tOpt IP: %s", pCFG->opt_ip);
    log_debug("\tLog File: %s", pCFG->opt_log_file);
    log_debug("\tRank: %d", pCFG->rank);
    log_trace("\tOpt GID: %d", pCFG->opt_group_id);
    log_trace("\tOpt GSize: %d", pCFG->opt_group_size);
    log_debug("\tTOML: %s", pCFG->opt_toml_config);

    // opt_group_size < 1 (default -1): a single-rank group, the AOC minimum
    const uint64_t group_size =
        pCFG->opt_group_size > 0 ? (uint64_t) pCFG->opt_group_size : 1;

    aoc_hndl *pConfig = NULL;
    if (pCFG->opt_toml_config) {
        // Every option comes from the TOML file; rank/group are still passed
        // per rank because one file is shared by the whole group
        pConfig = aoc_load_instance(pCFG->opt_toml_config, pCFG->rank,
                                    pCFG->opt_group_id, group_size);
    } else {
        aoc_connection_t *log_clients = NULL;
        size_t n_log_clients = 0;
        if (_aul_build_log_clients(pCFG->opt_AEL_configs,
                                   pCFG->opt_n_AEL_configs, &log_clients,
                                   &n_log_clients) == 0) {
            pConfig = aoc_create_instance(
                pCFG->rank, pCFG->opt_group_id, group_size,
                pCFG->persistent_path, 0, 0, false,
                pCFG->connection_mode == eAULCModeAuto, NULL,
                // NULL: AOC's field is a log directory; opt_log_file is a file
                // path
                NULL, eAOC_LOG_LEVEL_UNSET, eAOC_LOG_LEVEL_UNSET, log_clients,
                n_log_clients, eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL,
                eAOC_RESTORESTRAT_NULL);
        }
        // The AOC block holds its own copy of the client list
        free(log_clients);
    }
    _aul_ctx.pConfig = pConfig;

    if (!_aul_ctx.pConfig) {
        log_error("Configuration Failed");
        if (_aul_ctx.log_file) {
            fclose(_aul_ctx.log_file);
            _aul_ctx.log_file = NULL;
        }
        return -2;
    }

    // The AEL instance is sized by the logging clients the AOC config holds
    _aul_ctx.pAEL =
        ael_create_instance(eAEL_ORIGIN_AUL, aoc_get_rank(_aul_ctx.pConfig),
                            aoc_get_group_id(_aul_ctx.pConfig),
                            aoc_get_group_size(_aul_ctx.pConfig), 0,
                            aoc_get_logging_clients_size(_aul_ctx.pConfig));

    if (!_aul_ctx.pAEL) {
        log_warn("External Logging Disabled");
    } else {
        _aul_add_log_recipients(_aul_ctx.pAEL, _aul_ctx.pConfig);
    }

    _aul_ctx.pAFV = afv_create_instance(
        aoc_get_rank(_aul_ctx.pConfig), aoc_get_group_id(_aul_ctx.pConfig),
        aoc_get_group_size(_aul_ctx.pConfig),
        aoc_get_persistent_path(_aul_ctx.pConfig), pCFG->use_error_correction);

    if (!_aul_ctx.pAFV) {
        log_fatal("Configuration Failed");
        ael_destroy_instance(&_aul_ctx.pAEL);
        aoc_destroy_instance(&_aul_ctx.pConfig);
        if (_aul_ctx.log_file) {
            fclose(_aul_ctx.log_file);
            _aul_ctx.log_file = NULL;
        }
        return -2;
    }

    eAEL_error ael_status = ael_send_connect(_aul_ctx.pAEL, NULL);
    // Don't report no clients failures
    if (ael_status != eAEL_OK &&
        ael_status != (eAEL_ERR_FATAL | eAEL_ERR_SEND)) {
        log_warn("AEL Failure 0x%x", ael_status);
    }

    ads_exchange_data_t ads_data_tx = {0};

    // Pack Configuration Data
    ads_data_tx.config.data = _aul_ctx.pConfig;
    ads_data_tx.config.size = aoc_instance_size(_aul_ctx.pConfig);
    if (!ads_data_tx.config.data) {
        log_fatal("Bad Alloc??");
        AUL_Finalize();
        return -1;
    }

    // Initialize ACI
    _aul_ctx.pACI = aci_create_instance(&ads_data_tx.comm);
    if (!_aul_ctx.pACI) {
        log_fatal("Could not create the ACI instance");
        AUL_Finalize();
        return -1;
    }
    // Initialize ACN
    _aul_ctx.pACN = acn_create_instance(_aul_ctx.pACI, &ads_data_tx.notif);
    if (!_aul_ctx.pACN) {
        log_fatal("Could not create the ACN instance");
        AUL_Finalize();
        return -1;
    }

    ads_exchange_data_t *ads_data_rx = NULL;

    // Use ADS to finalize ACI
    ads_conf_t ads_conf = {
        .timeout_ms = 15000,
        .opt_server_ip = NULL,
    };
    if (pCFG->opt_toml_config) {
        // The TOML file owns the connection: a pinned engine (ip or
        // hostname, already resolved to IPv4 by AOC) or mDNS discovery.
        // A NULL opt_server_ip selects dynamic discovery inside ADS.
        const aoc_connection_t *are = aoc_get_are(_aul_ctx.pConfig);
        const bool auto_discover = aoc_get_auto_discovery(_aul_ctx.pConfig);
        if (are) {
            // ads_conf takes a mutable char*; AOC's stored IP is read-only
            ads_conf.opt_server_ip = (char *) are->ip;
            ads_data_rx = ads_request_exchange(&ads_conf, &ads_data_tx);
            if (!ads_data_rx && auto_discover) {
                log_warn("Pinned Remote Engine unreachable, "
                         "falling back to discovery");
                ads_conf.opt_server_ip = NULL;
                ads_data_rx = ads_request_exchange(&ads_conf, &ads_data_tx);
            }
        } else if (auto_discover) {
            ads_data_rx = ads_request_exchange(&ads_conf, &ads_data_tx);
        } else {
            log_error("No Remote Engine pinned and auto discovery disabled");
        }
    } else {
        switch (pCFG->connection_mode) {
        default:
            /* fallthrough */
        case eAULCModeAuto:
            log_trace("Automatic Connection Enabled");
            /* fallthrough */
        case eAULCModeHostName:
            // Find BF through hostname search
            // Returns NULL on Failure or if Hostname is NULL
            ads_conf.opt_server_ip = find_host_name_ip(pCFG->opt_hostname);
            ads_data_rx = NULL;
            // Check to see if a valid IP was returned
            if (ads_conf.opt_server_ip) {
                // Request an exchange with the IP(opt_hostname)
                ads_data_rx = ads_request_exchange(&ads_conf, &ads_data_tx);
            } else {
                log_warn("IP Lookup Failed");
            }
            if (ads_data_rx || pCFG->connection_mode == eAULCModeHostName) {
                break;
            }
            log_warn("Connection to Hostname Failed");
            /* fallthrough */
        case eAULCModeLocalHost:
            ads_conf.opt_server_ip = "127.0.0.1";
            ads_data_rx = ads_request_exchange(&ads_conf, &ads_data_tx);
            if (ads_data_rx || pCFG->connection_mode == eAULCModeLocalHost) {
                break;
            }
            log_warn("Connection to LocalHost Failed");
            /* fallthrough */
        case eAULCModeTargetIP:
            ads_conf.opt_server_ip = pCFG->opt_ip;
            ads_data_rx = ads_request_exchange(&ads_conf, &ads_data_tx);
            if (ads_data_rx || pCFG->connection_mode == eAULCModeTargetIP) {
                break;
            }
            log_warn("Connection to Target Server Failed");
        }
    }

    if (!ads_data_rx) {
        log_fatal("All connection methods have failed");
        (void) AUL_Finalize();
        return -1;
    }

    int status = 0;

    // Finalize the ACI with the ADS exchange data
    if ((status = aci_connect_instance(_aul_ctx.pACI, &ads_data_tx.comm,
                                       &ads_data_rx->comm)) != 0) {
        log_fatal("ACI Connection Failed");
        (void) AUL_Finalize();
        return -1;
    }

    // Setup the ACN (Completion Notifications)
    if ((status = acn_connect_instance(_aul_ctx.pACN, &ads_data_tx.notif,
                                       &ads_data_rx->notif)) != 0) {
        log_fatal("ACN Connection Failed");
        (void) AUL_Finalize();
        return -1;
    }

    free(ads_data_rx);

    // Setup the ARM (Region Manager)
    _aul_ctx.pARM = arm_create_instance(_aul_ctx.pACI, _aul_ctx.pACN);

    if (!_aul_ctx.pARM) {
        log_fatal("Failed to create ARM");
        (void) AUL_Finalize();
        return -1;
    }

    return 0;
}

int AUL_Finalize(void) {
    if (_aul_ctx.log_file) {
        fclose(_aul_ctx.log_file);
        _aul_ctx.log_file = NULL;
    }
    (void) ael_send_disconnect(_aul_ctx.pAEL, NULL);

    // All handlers placed here must be able to handle a hardfault

    aoc_destroy_instance(&_aul_ctx.pConfig);
    arm_destroy_instance(&_aul_ctx.pARM);
    acn_destroy_instance(&_aul_ctx.pACN);
    aci_destroy_instance(&_aul_ctx.pACI);
    afv_destroy_instance(&_aul_ctx.pAFV);
    ael_destroy_instance(&_aul_ctx.pAEL);
    return 0;
}
