/**
 * @file aul_init.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @brief AURORA User Library - Initialization
 * @version 0.3
 * @date Created: 2026-04-02
 * @modified Last Modified: 2026-12-12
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

int AUL_Init(const aul_configuration_t *pCFG) {
    if (!pCFG) {
        log_error("No Configuration Provided");
        return -1;
    }

    log_set_level(LOG_DEBUG);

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

    // Build the external logger connection list for the AOC block
    aoc_connection_t *log_clients = NULL;
    size_t n_log_clients = 0;
    if (pCFG->opt_AEL_configs && pCFG->opt_n_AEL_configs > 0) {
        log_clients =
            calloc(pCFG->opt_n_AEL_configs, sizeof(aoc_connection_t));
        if (!log_clients) {
            // ERROR: Bad Alloc??
            log_error("Bad Alloc??");
            if (_aul_ctx.log_file) {
                fclose(_aul_ctx.log_file);
                _aul_ctx.log_file = NULL;
            }
            return -2;
        }
        for (size_t i = 0; i < pCFG->opt_n_AEL_configs; i++) {
            struct aul_external_logger_client_configuration *client =
                &pCFG->opt_AEL_configs[i];
            const aoc_connection_t *conn =
                aoc_connection_create_ip(client->ip, client->port);
            if (!conn) {
                // Mirrors the TOML loader: a bad entry is skipped, not fatal
                log_warn("external_logger[%zu]: invalid or unresolvable", i);
                continue;
            }
            log_clients[n_log_clients++] = *conn;
            aoc_connection_destroy(&conn);
        }
    }

    _aul_ctx.pConfig = aoc_create_instance(
        pCFG->rank, pCFG->opt_group_id,
        // opt_group_size < 1 (default -1): a single-rank group, the AOC minimum
        pCFG->opt_group_size > 0 ? (uint64_t) pCFG->opt_group_size : 1,
        pCFG->persistent_path, 0, 0, false,
        pCFG->connection_mode == eAULCModeAuto, NULL,
        // NULL: AOC's field is a log directory; opt_log_file is a file path
        NULL, eAOC_LOG_LEVEL_UNSET, eAOC_LOG_LEVEL_UNSET,
        log_clients, n_log_clients,
        eAOC_CKPTSTRAT_NULL, eAOC_MEMSTRAT_NULL, eAOC_RESTORESTRAT_NULL);
    // The AOC block holds its own copy of the client list
    free(log_clients);
    if (!_aul_ctx.pConfig) {
        log_error("Configuration Failed");
        if (_aul_ctx.log_file) {
            fclose(_aul_ctx.log_file);
            _aul_ctx.log_file = NULL;
        }
        return -2;
    }

    _aul_ctx.pAEL = ael_create_instance(eAEL_ORIGIN_MPI,
                                        aoc_get_rank(_aul_ctx.pConfig),
                                        aoc_get_group_id(_aul_ctx.pConfig),
                                        aoc_get_group_size(_aul_ctx.pConfig), 0,
                                        aoc_get_logging_clients_size(
                                            _aul_ctx.pConfig));

    if (!_aul_ctx.pAEL) {
        log_warn("External Logging Disabled");
    }

    // Register External Logger recipients if any
    if (pCFG->opt_AEL_configs && pCFG->opt_n_AEL_configs > 0) {
        for (size_t i = 0; i < pCFG->opt_n_AEL_configs && i < AOC_MAX_CLIENTS;
             i++) {
            struct aul_external_logger_client_configuration *client =
                &pCFG->opt_AEL_configs[i];

            eAEL_error ael_status =
                ael_add_recipient(_aul_ctx.pAEL, client->ip, client->port);
            if (ael_status != eAEL_OK) {
                log_warn("Configuration Failed = 0x%x", ael_status);
            }
        }
    }

    _aul_ctx.pAFV =
        afv_create_instance(aoc_get_rank(_aul_ctx.pConfig),
                            aoc_get_group_id(_aul_ctx.pConfig),
                            aoc_get_group_size(_aul_ctx.pConfig),
                            aoc_get_persistent_path(_aul_ctx.pConfig),
                            pCFG->use_error_correction);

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
