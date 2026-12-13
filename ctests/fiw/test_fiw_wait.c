/**
 * @file test_fiw_wait.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief FIW injection wait loop correctness: the fire path over real UDP
 *        loopback (instant and all-ranks completion) and the timeout path.
 * @version 0.2
 * @date Created: 2026-12-13
 * @modified Last Modified: 2026-12-13
 *
 * @copyright Copyright (c) 2026
 */

#include "fiw/fiw.h"

#include "ael/ael.h"
#include "aoc/aoc_connection.h"

#include <CppUTest/TestHarness_c.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <pthread.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

TEST_GROUP_C_SETUP(wait) { }
TEST_GROUP_C_TEARDOWN(wait) { }

#define WAIT_GROUP 5
#define WAIT_VERSION 1

/* Random free UDP port on loopback: ask the kernel, close it, hand it to
 * AEL. Every test gets its own port, so the tests never collide with each
 * other or with anything else on the host and can run in parallel (same
 * pattern as the ael clientserver tests). */
static uint16_t random_udp_port(void) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in a;
    socklen_t len;

    if (fd < 0) {
        return 0;
    }
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(fd, (struct sockaddr *) &a, sizeof(a)) < 0) {
        close(fd);
        return 0;
    }
    len = sizeof(a);
    if (getsockname(fd, (struct sockaddr *) &a, &len) < 0) {
        close(fd);
        return 0;
    }
    close(fd);
    return ntohs(a.sin_port);
}

struct wait_sender_args {
    uint16_t rx_port;
    size_t n_members;         /* ranks that send connect datagrams */
    volatile size_t n_report; /* of those, ranks that also send the event */
    volatile bool *pStop;
};

/**
 * @brief Send connect datagrams from all n_members simulated AUL ranks and
 *        event datagrams from the first n_report of them
 *
 * Retries every 50ms until the wait returns or 2.5s elapse: ALG
 * de-duplicates repeated connects from the same rank and connection, and
 * extra event reports cannot break the completion check, so datagrams
 * lost before the wrapper binds its socket are harmless.
 */
static void *_wait_sender_thread(void *pArg) {
    struct wait_sender_args *pArgs = pArg;
    /* Two sender slots: the tests simulate at most two group members */
    ael_hndl *ppTx[2];
    size_t nMembers = pArgs->n_members;

    for (size_t i = 0; i < nMembers; i++) {
        ppTx[i] = ael_create_instance(eAEL_ORIGIN_AUL, i + 1, WAIT_GROUP,
                                      (uint64_t) nMembers, 0, 1);
        if (!ppTx[i]) {
            return NULL;
        }
        const aoc_connection_t *pConn =
            aoc_connection_create_ip((char *) "127.0.0.1", pArgs->rx_port);
        if (!pConn || ael_add_recipient(ppTx[i], pConn) != eAEL_OK) {
            aoc_connection_destroy(&pConn);
            ael_destroy_instance(&ppTx[i]);
            return NULL;
        }
        aoc_connection_destroy(&pConn);
    }

    for (int round = 0; round < 50 && !*pArgs->pStop; round++) {
        size_t nReport = pArgs->n_report;
        for (size_t i = 0; i < nMembers; i++) {
            (void) ael_send_connect(ppTx[i], NULL);
            if (i < nReport) {
                (void) ael_send_checkpoint(ppTx[i],
                                           eAEL_EVENT_CHECKPOINT_START,
                                           WAIT_VERSION, 1, "ck", NULL);
            }
        }
        usleep(50 * 1000);
    }

    for (size_t i = 0; i < nMembers; i++) {
        ael_destroy_instance(&ppTx[i]);
    }
    return NULL;
}

/**
 * @brief Watch configuration for the wait tests: group 5, checkpoint_start@1
 */
static fiw_config_t _wait_config(uint16_t port, bool instant,
                                 int64_t timeout_ms) {
    fiw_config_t config = {
        .port = port,
        .instant = instant,
        .timeout_ms = timeout_ms,
        .poll_ms = 50,
        .pAelTargets = NULL,
        .nAelTargets = 0,
        .crash_pid = 4242,
        .origin = eAEL_ORIGIN_AUL,
        .event = eAEL_EVENT_CHECKPOINT_START,
        .payload_id = WAIT_VERSION,
        .group_id = WAIT_GROUP,
    };
    return config;
}

TEST_C(wait, fires_when_event_arrives) {
    uint16_t port = random_udp_port();
    CHECK_C(port != 0);
    if (port == 0) {
        return;
    }

    bool stop = false;
    struct wait_sender_args args = {
        .rx_port = port,
        .n_members = 2,
        .n_report = 1,
        .pStop = &stop,
    };

    pthread_t tid;
    CHECK_C(pthread_create(&tid, NULL, _wait_sender_thread, &args) == 0);

    /* Instant: two members connect but only one reports the event.
     * alg_completed_all would refuse until both report, so firing here
     * proves the wait uses the any-member rule */
    fiw_config_t config = _wait_config(port, true, 3000);
    CHECK_C(fiw_injection_wait(&config));

    stop = true;
    pthread_join(tid, NULL);
}

TEST_C(wait, fires_when_all_ranks_complete) {
    uint16_t port = random_udp_port();
    CHECK_C(port != 0);
    if (port == 0) {
        return;
    }

    bool stop = false;
    struct wait_sender_args args = {
        .rx_port = port,
        .n_members = 2,
        .n_report = 1,
        .pStop = &stop,
    };

    pthread_t tid;
    CHECK_C(pthread_create(&tid, NULL, _wait_sender_thread, &args) == 0);

    /* 1 of 2 members reported: the wait must time out, not fire early */
    fiw_config_t config = _wait_config(port, false, 500);
    CHECK_C(!fiw_injection_wait(&config));

    /* 2 of 2 reported: the wait must now fire */
    args.n_report = 2;
    fiw_config_t full = _wait_config(port, false, 3000);
    CHECK_C(fiw_injection_wait(&full));

    stop = true;
    pthread_join(tid, NULL);
}

TEST_C(wait, times_out_without_event) {
    uint16_t port = random_udp_port();
    CHECK_C(port != 0);
    if (port == 0) {
        return;
    }

    /* No sender: the wait must give up at the timeout, not hang */
    fiw_config_t config = _wait_config(port, false, 300);
    CHECK_C(!fiw_injection_wait(&config));
}

TEST_C(wait, notifies_all_targets) {
    uint16_t fiwPort = random_udp_port();
    uint16_t port1 = random_udp_port();
    uint16_t port2 = random_udp_port();
    CHECK_C(fiwPort != 0 && port1 != 0 && port2 != 0);
    if (fiwPort == 0 || port1 == 0 || port2 == 0) {
        return;
    }

    /* Two AEL listeners standing in for external failure event targets,
     * bound before the wait so FIW's notifications have somewhere to go */
    ael_hndl *rx1 = ael_create_instance(eAEL_ORIGIN_HOST, 0, 0, 0, port1, 0);
    ael_hndl *rx2 = ael_create_instance(eAEL_ORIGIN_HOST, 0, 0, 0, port2, 0);
    CHECK_C(rx1 != NULL && rx2 != NULL);

    const aoc_connection_t *targets[2] = {NULL, NULL};
    targets[0] = aoc_connection_create_ip((char *) "127.0.0.1", port1);
    targets[1] = aoc_connection_create_ip((char *) "127.0.0.1", port2);

    if (rx1 && rx2 && targets[0] && targets[1]) {
        fiw_config_t config = _wait_config(fiwPort, true, 3000);
        config.pAelTargets = targets;
        config.nAelTargets = 2;

        bool stop = false;
        struct wait_sender_args args = {
            .rx_port = fiwPort,
            .n_members = 1,
            .n_report = 1,
            .pStop = &stop,
        };
        pthread_t tid;
        CHECK_C(pthread_create(&tid, NULL, _wait_sender_thread, &args) == 0);

        CHECK_C(fiw_injection_wait(&config));

        stop = true;
        pthread_join(tid, NULL);

        /* Every target must have received FIW's notifications */
        size_t n1 = 0;
        size_t n2 = 0;
        CHECK_C(ael_recv_size(rx1, &n1) == eAEL_OK);
        CHECK_C(ael_recv_size(rx2, &n2) == eAEL_OK);
        CHECK_C(n1 > 0);
        CHECK_C(n2 > 0);
    }

    for (int i = 0; i < 2; i++) {
        if (targets[i]) {
            aoc_connection_destroy(&targets[i]);
        }
    }
    ael_destroy_instance(&rx1);
    ael_destroy_instance(&rx2);
}