/**
 * @file test_alg_loopback.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief ALG UDP loopback correctness test: two AEL senders deliver connect
 *        and checkpoint datagrams over 127.0.0.1 to a local rx socket;
 *        alg_process_all drains them and the group counters reflect every
 *        sender. Also limit testing on the public API: malformed, truncated,
 *        and oversized datagrams are skipped without corrupting tracking,
 *        and member and group floods grow the internal arrays without
 *        breaking the counters.
 * @version 0.2
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#include "ael/ael.h"
#include "alg/alg.h"
#include "aoc/aoc_connection.h"

#include <CppUTest/TestHarness_c.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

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

/* One sender on a fresh ephemeral port with rx_port as its only recipient.
 * The recipient connection is copied into the instance, so it is destroyed
 * right after being added. */
static ael_hndl *loopback_sender(uint64_t rank, uint64_t group_id,
                                 uint64_t group_size, uint16_t rx_port) {
    ael_hndl *tx =
        ael_create_instance(eAEL_ORIGIN_AUL, rank, group_id, group_size, 0, 1);
    if (!tx) {
        return NULL;
    }
    const aoc_connection_t *conn =
        aoc_connection_create_ip((char *) "127.0.0.1", rx_port);
    if (!conn || ael_add_recipient(tx, conn) != eAEL_OK) {
        aoc_connection_destroy(&conn);
        ael_destroy_instance(&tx);
        return NULL;
    }
    aoc_connection_destroy(&conn);
    return tx;
}

// End-to-end over real UDP loopback on a kernel-assigned port: two AUL
// senders of group 5 (size 2) send connects, and sender 1 sends one
// checkpoint. A single process_all drains all three datagrams; the group
// size is learned from the connects, the connect run completes at 2/2, and
// the second drain finds nothing pending.
TEST_C(loopback, udp_roundtrip)
{
    uint16_t port = random_udp_port();
    CHECK_C(port != 0);
    if (port == 0) {
        return;
    }

    ael_hndl *rx = ael_create_instance(eAEL_ORIGIN_HOST, 0, 0, 0, port, 0);
    ael_hndl *tx1 = loopback_sender(0, 5, 2, port);
    ael_hndl *tx2 = loopback_sender(1, 5, 2, port);
    CHECK_C(rx != NULL);
    CHECK_C(tx1 != NULL);
    CHECK_C(tx2 != NULL);
    if (!rx || !tx1 || !tx2) {
        ael_destroy_instance(&rx);
        ael_destroy_instance(&tx1);
        ael_destroy_instance(&tx2);
        return;
    }

    CHECK_EQUAL_C_INT(eAEL_OK, ael_send_connect(tx1, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_send_connect(tx2, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_send_checkpoint(tx1,
                                                   eAEL_EVENT_CHECKPOINT_START,
                                                   1, 1, "ck", NULL));

    alg_hndl *alg = alg_create_instance();
    CHECK_C(alg != NULL);
    if (alg) {
        CHECK_EQUAL_C_LONG(3, alg_process_all(alg, rx));
        CHECK_EQUAL_C_ULONG(2, alg_group_size(alg, eAEL_ORIGIN_AUL, 5));
        CHECK_EQUAL_C_ULONG(2, alg_completed(alg, eAEL_ORIGIN_AUL, 5,
                                              eAEL_EVENT_CLI_CONNECT, 0));
        CHECK_C(alg_completed_all(alg, eAEL_ORIGIN_AUL, 5,
                                  eAEL_EVENT_CLI_CONNECT, 0));
        CHECK_EQUAL_C_ULONG(1, alg_completed(alg, eAEL_ORIGIN_AUL, 5,
                                              eAEL_EVENT_CHECKPOINT_START,
                                              1));

        // Socket drained: nothing pending
        CHECK_EQUAL_C_LONG(0, alg_process_all(alg, rx));

        alg_destroy_instance(&alg);
    }

    ael_destroy_instance(&tx1);
    ael_destroy_instance(&tx2);
    ael_destroy_instance(&rx);
}

// Limit testing on the wire: truncated, garbage, and oversized datagrams
// must be rejected by AEL and skipped by alg_process_all without creating
// groups or corrupting tracking; a valid connect after the garbage is still
// processed and counted.
TEST_C(loopback, garbage_datagrams)
{
    uint16_t port = random_udp_port();
    CHECK_C(port != 0);
    if (port == 0) {
        return;
    }

    // rx exists before the garbage is sent, so AEL really sees the datagrams
    ael_hndl *rx = ael_create_instance(eAEL_ORIGIN_HOST, 0, 0, 0, port, 0);
    CHECK_C(rx != NULL);
    if (!rx) {
        return;
    }

    // A raw peer: datagrams no valid AEL packet could produce. The size
    // fields of all three are garbage-large, so AEL rejects them on size.
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    CHECK_C(fd >= 0);
    if (fd < 0) {
        ael_destroy_instance(&rx);
        return;
    }
    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port = htons(port);
    dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    char tiny[] = "junk";
    CHECK_C(sendto(fd, tiny, sizeof(tiny), 0,
                   (struct sockaddr *) &dst, sizeof(dst)) > 0);
    char garbage[512];
    for (size_t i = 0; i < sizeof(garbage); i++) {
        garbage[i] = (char) (i * 7 + 1);
    }
    CHECK_C(sendto(fd, garbage, sizeof(garbage), 0,
                   (struct sockaddr *) &dst, sizeof(dst)) > 0);
    static char huge[65500]; // UDP maximum datagram payload
    for (size_t i = 0; i < sizeof(huge); i++) {
        huge[i] = (char) (i * 31 + 5);
    }
    CHECK_C(sendto(fd, huge, sizeof(huge), 0,
                   (struct sockaddr *) &dst, sizeof(dst)) > 0);
    close(fd);

    // A valid connect after the garbage must still be tracked
    ael_hndl *tx = loopback_sender(0, 42, 1, port);
    CHECK_C(tx != NULL);
    if (tx) {
        CHECK_EQUAL_C_INT(eAEL_OK, ael_send_connect(tx, NULL));
    }

    alg_hndl *alg = alg_create_instance();
    CHECK_C(alg != NULL);
    if (alg) {
        // Only the valid connect is processed; the garbage is skipped
        CHECK_EQUAL_C_LONG(1, alg_process_all(alg, rx));
        CHECK_EQUAL_C_ULONG(1, alg_n_groups(alg));
        CHECK_EQUAL_C_ULONG(1, alg_completed(alg, eAEL_ORIGIN_AUL, 42,
                                              eAEL_EVENT_CLI_CONNECT, 0));
        CHECK_C(alg_completed_all(alg, eAEL_ORIGIN_AUL, 42,
                                  eAEL_EVENT_CLI_CONNECT, 0));

        alg_destroy_instance(&alg);
    }

    ael_destroy_instance(&tx);
    ael_destroy_instance(&rx);
}

// Limit testing of the member array: a flood of distinct members far past
// the array's initial capacity grows it without breaking the counters, and
// a re-send flood is deduplicated (counts never advance twice for a member).
TEST_C(loopback, member_flood)
{
    enum { N_MEMBERS = 128 };
    uint16_t port = random_udp_port();
    CHECK_C(port != 0);
    if (port == 0) {
        return;
    }

    ael_hndl *rx = ael_create_instance(eAEL_ORIGIN_HOST, 0, 0, 0, port, 0);
    ael_hndl *tx[N_MEMBERS] = {0};
    CHECK_C(rx != NULL);
    bool ok = rx != NULL;
    for (size_t i = 0; ok && i < N_MEMBERS; i++) {
        tx[i] = loopback_sender(i, 9, N_MEMBERS, port);
        ok = tx[i] != NULL;
    }
    if (!ok) {
        for (size_t i = 0; i < N_MEMBERS; i++) {
            ael_destroy_instance(&tx[i]);
        }
        ael_destroy_instance(&rx);
        return;
    }

    for (size_t i = 0; i < N_MEMBERS; i++) {
        CHECK_EQUAL_C_INT(eAEL_OK, ael_send_connect(tx[i], NULL));
    }

    alg_hndl *alg = alg_create_instance();
    CHECK_C(alg != NULL);
    if (alg) {
        CHECK_EQUAL_C_LONG(N_MEMBERS, alg_process_all(alg, rx));
        CHECK_EQUAL_C_ULONG(N_MEMBERS, alg_completed(alg, eAEL_ORIGIN_AUL, 9,
                                                      eAEL_EVENT_CLI_CONNECT,
                                                      0));
        CHECK_C(alg_completed_all(alg, eAEL_ORIGIN_AUL, 9,
                                  eAEL_EVENT_CLI_CONNECT, 0));

        // Re-send flood: every member is already tracked, so the counters
        // do not advance
        for (size_t i = 0; i < N_MEMBERS; i++) {
            CHECK_EQUAL_C_INT(eAEL_OK, ael_send_connect(tx[i], NULL));
        }
        CHECK_EQUAL_C_LONG(N_MEMBERS, alg_process_all(alg, rx));
        CHECK_EQUAL_C_ULONG(N_MEMBERS, alg_completed(alg, eAEL_ORIGIN_AUL, 9,
                                                      eAEL_EVENT_CLI_CONNECT,
                                                      0));

        alg_destroy_instance(&alg);
    }

    for (size_t i = 0; i < N_MEMBERS; i++) {
        ael_destroy_instance(&tx[i]);
    }
    ael_destroy_instance(&rx);
}

// Limit testing of the group array: a flood of distinct group ids grows the
// group array without breaking lookups; every group still learns its size
// and tracks its member, and a second drain finds nothing pending.
TEST_C(loopback, group_flood)
{
    enum { N_GROUPS = 100 };
    uint16_t port = random_udp_port();
    CHECK_C(port != 0);
    if (port == 0) {
        return;
    }

    ael_hndl *rx = ael_create_instance(eAEL_ORIGIN_HOST, 0, 0, 0, port, 0);
    ael_hndl *tx[N_GROUPS] = {0};
    CHECK_C(rx != NULL);
    bool ok = rx != NULL;
    for (size_t i = 0; ok && i < N_GROUPS; i++) {
        tx[i] = loopback_sender(0, 1000 + i, 1, port);
        ok = tx[i] != NULL;
    }
    if (!ok) {
        for (size_t i = 0; i < N_GROUPS; i++) {
            ael_destroy_instance(&tx[i]);
        }
        ael_destroy_instance(&rx);
        return;
    }

    for (size_t i = 0; i < N_GROUPS; i++) {
        CHECK_EQUAL_C_INT(eAEL_OK, ael_send_connect(tx[i], NULL));
    }

    alg_hndl *alg = alg_create_instance();
    CHECK_C(alg != NULL);
    if (alg) {
        CHECK_EQUAL_C_LONG(N_GROUPS, alg_process_all(alg, rx));
        CHECK_EQUAL_C_ULONG(N_GROUPS, alg_n_groups(alg));
        CHECK_EQUAL_C_ULONG(1, alg_group_size(alg, eAEL_ORIGIN_AUL, 1050));
        CHECK_EQUAL_C_ULONG(1, alg_completed(alg, eAEL_ORIGIN_AUL, 1050,
                                              eAEL_EVENT_CLI_CONNECT, 0));
        CHECK_EQUAL_C_LONG(0, alg_process_all(alg, rx));

        alg_destroy_instance(&alg);
    }

    for (size_t i = 0; i < N_GROUPS; i++) {
        ael_destroy_instance(&tx[i]);
    }
    ael_destroy_instance(&rx);
}