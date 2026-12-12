/**
 * @file acr_cmd_connection.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @brief Connection Commands (part of the AURORA Command Runner)
 * @version 0.1
 * @date Created: 2026-04-02
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#define ACR_INTERNAL
// aoc_get_logging_clients hands out a contiguous array; indexing it needs
// the complete connection type
#define AOC_INTERNAL
#include "acr/acr.h"
#include "ads/ads.h"
#include "ael/ael.h"
#include "aim.h"
#include "log.h"
#include "aoc/aoc.h"

#include <assert.h>
#include <stdio.h>
#include <time.h>

#ifdef BENCHMARKING_ENABLED

#define BENCH(name, func)                                                      \
    do {                                                                       \
        struct timespec start, end;                                            \
        clock_gettime(CLOCK_MONOTONIC, &start);                                \
        func;                                                                  \
        clock_gettime(CLOCK_MONOTONIC, &end);                                  \
        double t_local = (double) (end.tv_sec - start.tv_sec) +                \
                         (double) (end.tv_nsec - start.tv_nsec) / 1e9;         \
        printf("__BENCH__ {\"id\":\"%s\",\"time_ms\":%.9f}\n", name,           \
               t_local * 1000.0);                                              \
    } while (0)
#else
#define BENCH(name, func) func
#endif

void *acr_cmd_connection_up(void *arg) {
    // BENCH("connection_up", {
    struct aurora_command_ctx *pCtx = arg;
    if (!pCtx) {
        log_error("NULL Parameter");
        return NULL;
    }

    log_trace("Attempting to accept new connection");

    aim_entry_t *pCli = aim_add_entry(pCtx->pAIM);
    if (!pCli) {
        log_error("Failed to retrieve memory for new AIM entry");
        (void) _acr_ctx_release_retry(pCtx, 2);
        return NULL;
    }
    ads_exchange_data_t ads_data_tx = {0};
    ads_exchange_data_t *ads_data_rx = NULL;

    pCli->pACI = aci_create_instance(&ads_data_tx.comm);
    pCli->pACN = acn_create_instance(pCli->pACI, &ads_data_tx.notif);

    if (!pCli->pACI || !pCli->pACN) {
        log_error("Instance Failure");
        acn_destroy_instance(&pCli->pACN);
        aci_destroy_instance(&pCli->pACI);
        aim_remove_entry(pCtx->pAIM, pCli);
        (void) _acr_ctx_release_retry(pCtx, 2);
        return NULL;
    }

    BENCH("exchange",
          { ads_data_rx = ads_exchange(pCtx->flags, &ads_data_tx); });

    if (!ads_data_rx) {
        log_error("ADS Exchange failure.");
        acn_destroy_instance(&pCli->pACN);
        aci_destroy_instance(&pCli->pACI);
        aim_remove_entry(pCtx->pAIM, pCli);
        (void) _acr_ctx_release_retry(pCtx, 2);
        return NULL;
    }

    if (!ads_data_rx->config.data) {
        log_error("No/Invalid Configuration??");
        acn_destroy_instance(&pCli->pACN);
        aci_destroy_instance(&pCli->pACI);
        aim_remove_entry(pCtx->pAIM, pCli);
        (void) _acr_ctx_release_retry(pCtx, 2);
        return NULL;
    }

    aoc_hndl *pConfig =
        aoc_ptr_init(ads_data_rx->config.data, ads_data_rx->config.size);
    if (!pConfig) {
        log_error("No/Invalid Configuration??");
        acn_destroy_instance(&pCli->pACN);
        aci_destroy_instance(&pCli->pACI);
        aim_remove_entry(pCtx->pAIM, pCli);
        (void) _acr_ctx_release_retry(pCtx, 2);
        return NULL;
    }

    log_debug("connection=(rank=%lu gid=%lu gsize=%lu) "
              "chkpt_opts(pp=%s) log=(n=%zu)",
              aoc_get_rank(pConfig), aoc_get_group_id(pConfig),
              aoc_get_group_size(pConfig), aoc_get_persistent_path(pConfig),
              aoc_get_logging_clients_size(pConfig));

    int aci_status = 0;
    BENCH("aci_connect", {
        aci_status = aci_connect_instance(pCli->pACI, &ads_data_tx.comm,
                                          &ads_data_rx->comm);
    });
    if (aci_status != 0) {
        log_error("Instance Failure");
        acn_destroy_instance(&pCli->pACN);
        aci_destroy_instance(&pCli->pACI);
        aim_remove_entry(pCtx->pAIM, pCli);
        aoc_destroy_instance(&pConfig);
        (void) _acr_ctx_release_retry(pCtx, 2);
        return NULL;
    }
    eACN_error acn_status = eACN_OK;
    acn_status = acn_connect_instance(pCli->pACN, &ads_data_tx.notif,
                                      &ads_data_rx->notif);
    if (acn_status != eACN_OK) {
        log_error("Instance Failure");
        acn_destroy_instance(&pCli->pACN);
        aci_destroy_instance(&pCli->pACI);
        aim_remove_entry(pCtx->pAIM, pCli);
        aoc_destroy_instance(&pConfig);
        (void) _acr_ctx_release_retry(pCtx, 2);
        return NULL;
    }

    // ARM must be created after ACI/ACN
    pCli->pARM = arm_create_instance(pCli->pACI, pCli->pACN);

    if (!pCli->pARM) {
        log_error("Instance Failure");
        acn_destroy_instance(&pCli->pACN);
        aci_destroy_instance(&pCli->pACI);
        aim_remove_entry(pCtx->pAIM, pCli);
        aoc_destroy_instance(&pConfig);
        (void) _acr_ctx_release_retry(pCtx, 2);
        return NULL;
    }

    BENCH("afv", {
        // Error correction is not implemented in the AOC v0.2.0 API
        pCli->pAFV = afv_create_instance(
            aoc_get_rank(pConfig), aoc_get_group_id(pConfig),
            aoc_get_group_size(pConfig),
            aoc_get_persistent_path(pConfig), false);
    });

    if (!pCli->pAFV) {
        log_error("Instance Failure");
        arm_destroy_instance(&pCli->pARM);
        acn_destroy_instance(&pCli->pACN);
        aci_destroy_instance(&pCli->pACI);
        ael_destroy_instance(&pCli->pAEL);
        aim_remove_entry(pCtx->pAIM, pCli);
        aoc_destroy_instance(&pConfig);
        (void) _acr_ctx_release_retry(pCtx, 2);
        return NULL;
    }

    // AEL - mirror lib/src/aul_init.c
    pCli->pAEL = ael_create_instance(eAEL_ORIGIN_ARE, 0,
                                     aoc_get_group_id(pConfig),
                                     aoc_get_group_size(pConfig), 0,
                                     aoc_get_logging_clients_size(pConfig));

    if (!pCli->pAEL) {
        log_warn("External Logging Disabled");
    }

    const aoc_connection_t *log_clients = aoc_get_logging_clients(pConfig);
    size_t n_log_clients = aoc_get_logging_clients_size(pConfig);
    for (size_t i = 0; i < n_log_clients && log_clients; i++) {
        const char *ip = aoc_connection_get_ip(&log_clients[i]);
        if (!ip) {
            log_warn("external logger %zu has no IP", i);
            continue;
        }
        eAEL_error err = ael_add_recipient(
            pCli->pAEL, ip, aoc_connection_get_port(&log_clients[i]));
        if (err != eAEL_OK) {
            log_error("Failed to add AEL recipient %zu: 0x%x", i, err);
        }
    }

    // Send CONNECT event immediately after setup (mirrors client behavior)
    eAEL_error ael_status =
        ael_send_connect(pCli->pAEL, "Server connection established");
    // Don't report no clients failures
    if (ael_status != eAEL_OK &&
        ael_status != (eAEL_ERR_FATAL | eAEL_ERR_SEND)) {
        log_warn("AEL Failure 0x%x", ael_status);
    }

    // Free the configuration chunk
    aoc_destroy_instance(&pConfig);

    if (ads_data_rx) {
        free(ads_data_rx);
        ads_data_rx = NULL;
    }

    log_trace("New connection accepted.");
    // Deal with AIM
    if (aim_enqueue(pCtx->pAIM, pCli) != 0) {
        log_fatal("Could Not Enqueue! A thread lost a connection");
        return NULL;
    }
    // Handler cleanup
    pCtx->pInstance = NULL;

    // Release the thread context
    (void) _acr_ctx_release_retry(pCtx, 2);

    return NULL;
}

void *acr_cmd_connection_down(void *arg) {
    if (!arg) {
        log_fatal("NULL Parameter");
        return NULL;
    }
    struct aurora_command_ctx *pCtx = arg;

    log_info("Closing Connection");

    // Send CLI_DISCONNECT event before cleanup
    if (pCtx->pInstance->pAEL) {
        ael_send_disconnect(pCtx->pInstance->pAEL,
                            "Connection closed gracefully");
    }

    // Run the command stuffs
    arm_destroy_instance(&pCtx->pInstance->pARM);
    acn_destroy_instance(&pCtx->pInstance->pACN);
    aci_disconnect_instance(pCtx->pInstance->pACI);
    aci_destroy_instance(&pCtx->pInstance->pACI);
    afv_destroy_instance(&pCtx->pInstance->pAFV);
    ael_destroy_instance(&pCtx->pInstance->pAEL);
    if (aim_remove_entry(pCtx->pAIM, pCtx->pInstance)) {
        log_error("Failed to remove AIM entry");
        return NULL;
    }
    // Handler cleanup
    pCtx->pInstance = NULL;

    // Release the thread context
    (void) _acr_ctx_release_retry(pCtx, 2);
    return NULL;
}
