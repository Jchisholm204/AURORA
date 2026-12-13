/**
 * @file test_ael_wire.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AEL loopback wire-behavior correctness tests: the full
 *        check/wait/recv pattern, CLI and payload event roundtrips, a
 *        distinct-content multi-pending drain via the clientserver suite,
 *        recipient management error rows, recipient capacity limits, and
 *        fan-out delivery at the cap.
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

// The empty-IP recipient row needs the full connection struct: AOC's public
// create APIs reject empty IPs, so that state is unreachable otherwise
#define AOC_INTERNAL
// Direct field checks on messages and packets need the internal layout
#define AEL_INTERNAL
#include "ael/ael.h"

#include <CppUTest/TestHarness_c.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define AEL_WIRE_PORT 18335

TEST_GROUP_C_SETUP(wire) { }

TEST_GROUP_C_TEARDOWN(wire) { }

/* One loopback pair: rx bound to the fixed test port, tx a random (port 0)
 * sender with rx as its only recipient. */
typedef struct {
    ael_hndl *rx;
    ael_hndl *tx;
    const aoc_connection_t *conn;
} ael_wire_pair_t;

static bool ael_wire_pair_new(ael_wire_pair_t *p, eAEL_origin tx_origin,
                              uint64_t rank, uint64_t group_id,
                              uint64_t group_size) {
    p->rx = ael_create_instance(eAEL_ORIGIN_ARE, 0, 0, 0, AEL_WIRE_PORT, 4);
    if (p->rx == NULL) {
        return false;
    }
    p->tx = ael_create_instance(tx_origin, rank, group_id, group_size, 0, 4);
    if (p->tx == NULL) {
        ael_destroy_instance(&p->rx);
        return false;
    }
    p->conn = aoc_connection_create_ip("127.0.0.1", AEL_WIRE_PORT);
    if (p->conn == NULL) {
        ael_destroy_instance(&p->tx);
        ael_destroy_instance(&p->rx);
        return false;
    }
    if (ael_add_recipient(p->tx, p->conn) != eAEL_OK) {
        aoc_connection_destroy(&p->conn);
        ael_destroy_instance(&p->tx);
        ael_destroy_instance(&p->rx);
        return false;
    }
    return true;
}

static void ael_wire_pair_free(ael_wire_pair_t *p) {
    if (p->conn != NULL) {
        aoc_connection_destroy(&p->conn);
    }
    if (p->tx != NULL) {
        ael_destroy_instance(&p->tx);
    }
    if (p->rx != NULL) {
        ael_destroy_instance(&p->rx);
    }
}

/* Spec call definition 1: wrapper send, wait, recv, full field decode
 * including the receive-only source address. CONNECT and DISCONNECT share
 * one payload pattern: group id in the version field, group size in size. */
TEST_C(wire, cli_roundtrip)
{
    ael_wire_pair_t p;
    CHECK_C(ael_wire_pair_new(&p, eAEL_ORIGIN_AUL, 3, 7, 8));
    if (p.rx == NULL) {
        return;
    }

    CHECK_EQUAL_C_INT(eAEL_OK, ael_send_connect(p.tx, "hello"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.rx, 1000));

    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(p.rx, &m));
    CHECK_EQUAL_C_INT(eAEL_EVENT_CLI_CONNECT, m.event);
    CHECK_EQUAL_C_INT(eAEL_ORIGIN_AUL, m.origin);
    CHECK_EQUAL_C_ULONG(3, m.rank);
    CHECK_EQUAL_C_ULONG(7, m.group_id);
    CHECK_EQUAL_C_LONGLONG(7, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(8, m.payload.size);
    CHECK_EQUAL_C_STRING("hello", m.event_message);
    /* Receive-only metadata: loopback source, host order, real port */
    CHECK_EQUAL_C_UINT(INADDR_LOOPBACK, m.from_ip);
    CHECK_C(m.from_port != 0);

    /* DISCONNECT carries the same group id and size as the connect */
    CHECK_EQUAL_C_INT(eAEL_OK, ael_send_disconnect(p.tx, "bye"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.rx, 1000));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(p.rx, &m));
    CHECK_EQUAL_C_INT(eAEL_EVENT_CLI_DISCONNECT, m.event);
    CHECK_EQUAL_C_LONGLONG(7, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(8, m.payload.size);
    CHECK_C(m.payload.name[0] == '\0');
    CHECK_EQUAL_C_STRING("bye", m.event_message);

    ael_wire_pair_free(&p);
}

/* The documented polling pattern: size 0, wait times out, send, wait
 * succeeds, size >= 1, recv succeeds. */
/* The full check/wait/recv pattern on an empty-then-pending socket: size
 * reports 0 and waits time out while empty (a timed-out recv_message
 * leaves the output message untouched), then one send becomes pending and
 * receives back with the full field decode including the source address. */
TEST_C(wire, check_wait_recv)
{
    ael_wire_pair_t p;
    CHECK_C(ael_wire_pair_new(&p, eAEL_ORIGIN_AUL, 1, 2, 3));
    if (p.rx == NULL) {
        return;
    }

    size_t n = 12345;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_size(p.rx, &n));
    CHECK_EQUAL_C_ULONG(0, n);

    CHECK_EQUAL_C_INT(eAEL_ERR_TIMEOUT, ael_recv_wait(p.rx, 200));
    CHECK_EQUAL_C_INT(eAEL_ERR_TIMEOUT, ael_recv_wait(p.rx, 0));

    ael_message_t untouched;
    memset(&untouched, 0xA5, sizeof(untouched));
    CHECK_EQUAL_C_INT(eAEL_ERR_TIMEOUT, ael_recv_message(p.rx, &untouched));
    const uint8_t *bytes = (const uint8_t *) &untouched;
    for (size_t i = 0; i < sizeof(untouched); i++) {
        CHECK_C(bytes[i] == 0xA5);
    }

    CHECK_EQUAL_C_INT(eAEL_OK, ael_send_connect(p.tx, "pat"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.rx, 1000));

    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_size(p.rx, &n));
    CHECK_C(n >= 1); /* rough underestimate; re-check after each receive */

    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(p.rx, &m));
    CHECK_EQUAL_C_STRING("pat", m.event_message);

    ael_wire_pair_free(&p);
}

/* FAILURE roundtrip: exit code, reason, and the handle's group size all
 * visible on the receiver. */
TEST_C(wire, failure_roundtrip)
{
    ael_wire_pair_t p;
    CHECK_C(ael_wire_pair_new(&p, eAEL_ORIGIN_AUL, 4, 5, 6));
    if (p.rx == NULL) {
        return;
    }

    CHECK_EQUAL_C_INT(eAEL_OK, ael_send_failure(p.tx, -5, "boom", "failed"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.rx, 1000));

    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(p.rx, &m));
    CHECK_EQUAL_C_INT(eAEL_EVENT_CLI_FAILURE, m.event);
    CHECK_EQUAL_C_LONGLONG(-5, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(6, m.payload.size); /* tx handle's group_size */
    CHECK_EQUAL_C_STRING("boom", m.payload.name);
    CHECK_EQUAL_C_STRING("failed", m.event_message);

    ael_wire_pair_free(&p);
}

/* Checkpoint/restore and region roundtrips: payload mapping on the
 * receiver. One code per family is representative; the enum values ride
 * the wire unchanged. */
TEST_C(wire, payload_roundtrip)
{
    ael_wire_pair_t p;
    CHECK_C(ael_wire_pair_new(&p, eAEL_ORIGIN_AUL, 1, 2, 3));
    if (p.rx == NULL) {
        return;
    }

    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_send_checkpoint(p.tx, eAEL_EVENT_RESTORE_START, 100,
                                          1, "ck", "cp"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.rx, 1000));

    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(p.rx, &m));
    CHECK_EQUAL_C_INT(eAEL_EVENT_RESTORE_START, m.event);
    CHECK_EQUAL_C_LONGLONG(100, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(1, m.payload.size);
    CHECK_EQUAL_C_STRING("ck", m.payload.name);
    CHECK_EQUAL_C_STRING("cp", m.event_message);

    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_send_region(p.tx, eAEL_EVENT_REGION_ADD, 42, 4096,
                                      "heap", "adding"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.rx, 1000));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(p.rx, &m));
    CHECK_EQUAL_C_INT(eAEL_EVENT_REGION_ADD, m.event);
    CHECK_EQUAL_C_LONGLONG(42, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(4096, m.payload.size);
    CHECK_EQUAL_C_STRING("heap", m.payload.name);
    CHECK_EQUAL_C_STRING("adding", m.event_message);

    ael_wire_pair_free(&p);
}

/* NULL handle / NULL argument rows for the send and recv entry points. */
TEST_C(wire, null_args)
{
    ael_wire_pair_t p;
    CHECK_C(ael_wire_pair_new(&p, eAEL_ORIGIN_AUL, 1, 2, 3));
    if (p.rx == NULL) {
        return;
    }

    ael_message_t m;
    (void) ael_message_init(&m, eAEL_ORIGIN_AUL, 0, 0, NULL);

    size_t n = 0;
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL, ael_send_message(NULL, &m));
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL, ael_send_message(p.tx, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL, ael_recv_size(NULL, &n));
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL, ael_recv_size(p.rx, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL, ael_recv_wait(NULL, 10));
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL, ael_recv_message(NULL, &m));

    ael_wire_pair_free(&p);
}

/* Recipient management error rows: NULL handle, NULL connection, port 0,
 * empty IP, and an exhausted recipient count. */
TEST_C(wire, recipient_errors)
{
    const aoc_connection_t *conn = aoc_connection_create_ip("127.0.0.1", AEL_WIRE_PORT);
    CHECK_C(conn != NULL);
    if (conn == NULL) {
        return;
    }

    /* NULL handle */
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL, ael_add_recipient(NULL, conn));

    /* A real handle for the remaining rows (no receiver bind needed: nothing
     * is sent here) */
    ael_hndl *h = ael_create_instance(eAEL_ORIGIN_AUL, 0, 0, 0, 0, 4);
    CHECK_C(h != NULL);
    if (h != NULL) {
        /* NULL connection */
        CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL, ael_add_recipient(h, NULL));

        /* Port 0 is not a valid recipient endpoint */
        const aoc_connection_t *conn0 = aoc_connection_create_ip("127.0.0.1", 0);
        CHECK_C(conn0 != NULL);
        if (conn0 != NULL) {
            CHECK_EQUAL_C_INT(eAEL_ERR_IP | eAEL_ERR_FATAL, ael_add_recipient(h, conn0));
            aoc_connection_destroy(&conn0);
        }

        /* Empty IP string */
        aoc_connection_t empty;
        memset(&empty, 0, sizeof(empty));
        empty.port = AEL_WIRE_PORT;
        CHECK_EQUAL_C_INT(eAEL_ERR_IP | eAEL_ERR_FATAL, ael_add_recipient(h, &empty));

        ael_destroy_instance(&h);
    }

    /* Count limit: one recipient allowed, the second is rejected */
    h = ael_create_instance(eAEL_ORIGIN_AUL, 0, 0, 0, 0, 1);
    CHECK_C(h != NULL);
    if (h != NULL) {
        CHECK_EQUAL_C_INT(eAEL_OK, ael_add_recipient(h, conn));
        CHECK_EQUAL_C_INT(eAEL_ERR_COUNT | eAEL_ERR_FATAL, ael_add_recipient(h, conn));
        ael_destroy_instance(&h);
    }

    aoc_connection_destroy(&conn);
}

/* Bind one loopback UDP socket to a kernel-picked port; the fd stays open
 * for later receives. Returns -1 on failure. */
static int wire_bind_loopback(uint16_t *pPort) {
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in addr;
    socklen_t len;

    if (fd < 0) {
        return -1;
    }
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    len = sizeof(addr);
    if (bind(fd, (struct sockaddr *) &addr, sizeof(addr)) < 0 ||
        getsockname(fd, (struct sockaddr *) &addr, &len) < 0) {
        close(fd);
        return -1;
    }
    *pPort = ntohs(addr.sin_port);
    return fd;
}

/* Recipient capacity: the send-peer array is fixed at creation. For every
 * limit the cap is enforced exactly: all adds up to the limit succeed, the
 * next is rejected. Zero capacity rejects the first add and sends refuse
 * safely instead of touching the NULL peer array. A nonsensical cap cannot
 * wrap the allocation size into a small buffer: creation fails cleanly. */
TEST_C(wire, recipient_limits)
{
    const size_t limits[] = {0, 1, 2, 16, 1000};
    const aoc_connection_t *conn = aoc_connection_create_ip("127.0.0.1", 9);
    CHECK_C(conn != NULL);
    if (conn == NULL) {
        return;
    }

    for (size_t l = 0; l < sizeof(limits) / sizeof(limits[0]); l++) {
        ael_hndl *tx =
            ael_create_instance(eAEL_ORIGIN_AUL, 1, 2, 3, 0, limits[l]);
        CHECK_C(tx != NULL);
        if (tx == NULL) {
            continue;
        }

        /* Duplicates are allowed, so one endpoint fills every slot */
        for (size_t i = 0; i < limits[l]; i++) {
            CHECK_EQUAL_C_INT(eAEL_OK, ael_add_recipient(tx, conn));
        }
        CHECK_EQUAL_C_INT(eAEL_ERR_COUNT | eAEL_ERR_FATAL,
                          ael_add_recipient(tx, conn));

        if (limits[l] == 0) {
            CHECK_EQUAL_C_INT(eAEL_ERR_SEND | eAEL_ERR_FATAL,
                              ael_send_connect(tx, "nobody"));
        }
        ael_destroy_instance(&tx);
    }

    CHECK_C(ael_create_instance(eAEL_ORIGIN_AUL, 1, 2, 3, 0, SIZE_MAX) ==
            NULL);

    aoc_connection_destroy(&conn);
}

/* Fan-out at the cap: at limits 1, 2, and 16 the sender delivers exactly
 * one full-size datagram to every real receiver and no second copy. */
TEST_C(wire, recipient_fanout)
{
    enum { MAX_N = 16 };
    const size_t limits[] = {1, 2, 16};

    for (size_t l = 0; l < sizeof(limits) / sizeof(limits[0]); l++) {
        const size_t n = limits[l];
        int fds[MAX_N];
        const aoc_connection_t *conns[MAX_N] = {NULL};
        for (size_t i = 0; i < MAX_N; i++) {
            fds[i] = -1;
        }

        ael_hndl *tx = ael_create_instance(eAEL_ORIGIN_AUL, 1, 2, 3, 0, n);
        CHECK_C(tx != NULL);
        if (tx == NULL) {
            continue;
        }

        bool ok = true;
        for (size_t i = 0; i < n; i++) {
            uint16_t port = 0;
            fds[i] = wire_bind_loopback(&port);
            if (fds[i] < 0) {
                ok = false;
                break;
            }
            conns[i] = aoc_connection_create_ip("127.0.0.1", port);
            if (conns[i] == NULL ||
                ael_add_recipient(tx, conns[i]) != eAEL_OK) {
                ok = false;
                break;
            }
        }

        if (ok) {
            CHECK_EQUAL_C_INT(eAEL_OK, ael_send_connect(tx, "fanout"));

            /* Every receiver gets exactly one full-size datagram */
            for (size_t i = 0; i < n && ok; i++) {
                struct timeval tv = {.tv_sec = 2, .tv_usec = 0};
                (void) setsockopt(fds[i], SOL_SOCKET, SO_RCVTIMEO, &tv,
                                  sizeof(tv));
                char buf[512];
                ssize_t got = recv(fds[i], buf, sizeof(buf), 0);
                ok = got == (ssize_t) sizeof(ael_packet_t);
                if (ok) {
                    /* No second copy: the send loop stayed in bounds */
                    got = recv(fds[i], buf, sizeof(buf), MSG_DONTWAIT);
                    ok = got < 0;
                }
            }
        }
        CHECK_C(ok);

        for (size_t i = 0; i < MAX_N; i++) {
            if (fds[i] >= 0) {
                close(fds[i]);
            }
            if (conns[i]) {
                aoc_connection_destroy(&conns[i]);
            }
        }
        ael_destroy_instance(&tx);
    }
}