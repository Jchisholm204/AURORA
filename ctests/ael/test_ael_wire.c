/**
 * @file test_ael_wire.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AEL loopback wire-behavior correctness tests: the full
 *        check/wait/recv pattern, roundtrips of every event family via the
 *        wrappers and via ael_send_message with heap messages, payload
 *        mapping on the receiver, from_ip/from_port, multi-datagram drain,
 *        timeout behavior, and recipient management error rows.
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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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
 * including the receive-only source address. */
TEST_C(wire, connect_roundtrip)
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
    /* CONNECT payload: group id in the version field, group size in size */
    CHECK_EQUAL_C_LONGLONG(7, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(8, m.payload.size);
    CHECK_EQUAL_C_STRING("hello", m.event_message);
    /* Receive-only metadata: loopback source, host order, real port */
    CHECK_EQUAL_C_UINT(INADDR_LOOPBACK, m.from_ip);
    CHECK_C(m.from_port != 0);

    ael_wire_pair_free(&p);
}

/* The documented polling pattern: size 0, wait times out, send, wait
 * succeeds, size >= 1, recv succeeds. */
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

    CHECK_EQUAL_C_INT(eAEL_OK, ael_send_connect(p.tx, "pat"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.rx, 1000));

    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_size(p.rx, &n));
    CHECK_C(n >= 1); /* Linux saturates the count at 1 while pending */

    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(p.rx, &m));
    CHECK_EQUAL_C_STRING("pat", m.event_message);

    ael_wire_pair_free(&p);
}

/* DISCONNECT roundtrip: payload stays zeroed (old wire bytes). */
TEST_C(wire, disconnect_roundtrip)
{
    ael_wire_pair_t p;
    CHECK_C(ael_wire_pair_new(&p, eAEL_ORIGIN_AUL, 4, 5, 6));
    if (p.rx == NULL) {
        return;
    }

    CHECK_EQUAL_C_INT(eAEL_OK, ael_send_disconnect(p.tx, "bye"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.rx, 1000));

    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(p.rx, &m));
    CHECK_EQUAL_C_INT(eAEL_EVENT_CLI_DISCONNECT, m.event);
    CHECK_EQUAL_C_INT(eAEL_ORIGIN_AUL, m.origin);
    CHECK_EQUAL_C_LONGLONG(0, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(0, m.payload.size);
    CHECK_C(m.payload.name[0] == '\0');
    CHECK_EQUAL_C_STRING("bye", m.event_message);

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

/* All four checkpoint/restore codes roundtrip with their payload mapping. */
TEST_C(wire, checkpoint_roundtrip)
{
    const eAEL_event codes[4] = {
        eAEL_EVENT_CHECKPOINT_START, eAEL_EVENT_CHECKPOINT_END,
        eAEL_EVENT_RESTORE_START, eAEL_EVENT_RESTORE_END
    };

    ael_wire_pair_t p;
    CHECK_C(ael_wire_pair_new(&p, eAEL_ORIGIN_AUL, 1, 2, 3));
    if (p.rx == NULL) {
        return;
    }

    for (int i = 0; i < 4; i++) {
        char name[8];
        (void) snprintf(name, sizeof(name), "ck%d", i);
        CHECK_EQUAL_C_INT(eAEL_OK,
                          ael_send_checkpoint(p.tx, codes[i], 100 + i,
                                              (uint64_t) (i + 1), name, "cp"));
        CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.rx, 1000));

        ael_message_t m;
        CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(p.rx, &m));
        CHECK_EQUAL_C_INT(codes[i], m.event);
        CHECK_EQUAL_C_LONGLONG(100 + i, m.payload.id_version);
        CHECK_EQUAL_C_ULONG((uint64_t) (i + 1), m.payload.size);
        CHECK_EQUAL_C_STRING(name, m.payload.name);
        CHECK_EQUAL_C_STRING("cp", m.event_message);
    }

    ael_wire_pair_free(&p);
}

/* REGION_ADD and REGION_REMOVE roundtrip with their payload mapping. */
TEST_C(wire, region_roundtrip)
{
    ael_wire_pair_t p;
    CHECK_C(ael_wire_pair_new(&p, eAEL_ORIGIN_AUL, 1, 2, 3));
    if (p.rx == NULL) {
        return;
    }

    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_send_region(p.tx, eAEL_EVENT_REGION_ADD, 42, 4096,
                                      "heap", "adding"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.rx, 1000));
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(p.rx, &m));
    CHECK_EQUAL_C_INT(eAEL_EVENT_REGION_ADD, m.event);
    CHECK_EQUAL_C_LONGLONG(42, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(4096, m.payload.size);
    CHECK_EQUAL_C_STRING("heap", m.payload.name);
    CHECK_EQUAL_C_STRING("adding", m.event_message);

    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_send_region(p.tx, eAEL_EVENT_REGION_REMOVE, 7, 128,
                                      "old", "removing"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.rx, 1000));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(p.rx, &m));
    CHECK_EQUAL_C_INT(eAEL_EVENT_REGION_REMOVE, m.event);
    CHECK_EQUAL_C_LONGLONG(7, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(128, m.payload.size);
    CHECK_EQUAL_C_STRING("old", m.payload.name);

    ael_wire_pair_free(&p);
}

/* Spec call definition 2: heap message built through the public API, sent
 * with ael_send_message (finalize happens inside), decoded and unpacked
 * on the receiver. */
TEST_C(wire, send_message_roundtrip)
{
    ael_wire_pair_t p;
    CHECK_C(ael_wire_pair_new(&p, eAEL_ORIGIN_AUL, 1, 2, 3));
    if (p.rx == NULL) {
        return;
    }

    ael_message_t *m = ael_message_create(eAEL_ORIGIN_HOST, 0, 0, "boot");
    CHECK_C(m != NULL);
    if (m == NULL) {
        ael_wire_pair_free(&p);
        return;
    }
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init_region(m, eAEL_EVENT_REGION_ADD, 42, 4096,
                                              "heap"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_send_message(p.tx, m));
    free(m);

    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.rx, 1000));
    ael_message_t r;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(p.rx, &r));

    eAEL_event event;
    int64_t id;
    size_t size;
    const char *name;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_unpack_region(&r, &event, &id, &size, &name));
    CHECK_EQUAL_C_INT(eAEL_EVENT_REGION_ADD, event);
    CHECK_EQUAL_C_LONGLONG(42, id);
    CHECK_EQUAL_C_ULONG(4096, size);
    CHECK_EQUAL_C_STRING("heap", name);
    CHECK_EQUAL_C_STRING("boot", ael_message_unpack_string(&r));

    /* Origin details came from the heap message, not the tx handle */
    eAEL_origin origin;
    eAEL_event rx_event;
    uint64_t rank;
    uint64_t group_id;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_unpack(&r, &origin, &rx_event, &rank, &group_id));
    CHECK_EQUAL_C_INT(eAEL_ORIGIN_HOST, origin);
    CHECK_EQUAL_C_ULONG(0, rank);
    CHECK_EQUAL_C_ULONG(0, group_id);

    ael_wire_pair_free(&p);
}

/* Multiple queued datagrams: recv_size reports >= 1 while pending (Linux
 * saturates at 1), the queue drains via recv_message until TIMEOUT, and
 * recv_size reports 0 when empty. */
TEST_C(wire, multi_drain)
{
    ael_wire_pair_t p;
    CHECK_C(ael_wire_pair_new(&p, eAEL_ORIGIN_AUL, 1, 2, 3));
    if (p.rx == NULL) {
        return;
    }

    for (int i = 0; i < 5; i++) {
        CHECK_EQUAL_C_INT(eAEL_OK, ael_send_disconnect(p.tx, "five"));
    }
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.rx, 200));

    size_t n = 0;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_size(p.rx, &n));
    CHECK_C(n >= 1);

    ael_message_t m;
    int received = 0;
    for (int i = 0; i < 10; i++) {
        eAEL_error err = ael_recv_message(p.rx, &m);
        if (err == eAEL_ERR_TIMEOUT) {
            break;
        }
        CHECK_EQUAL_C_INT(eAEL_OK, err);
        CHECK_EQUAL_C_INT(eAEL_EVENT_CLI_DISCONNECT, m.event);
        received++;
    }
    CHECK_EQUAL_C_INT(5, received);

    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_size(p.rx, &n));
    CHECK_EQUAL_C_ULONG(0, n);

    ael_wire_pair_free(&p);
}

/* Wait timeouts on an empty socket: positive and zero both report
 * eAEL_ERR_TIMEOUT (status asserted, not timing precision). */
TEST_C(wire, recv_wait_timeout)
{
    ael_wire_pair_t p;
    CHECK_C(ael_wire_pair_new(&p, eAEL_ORIGIN_AUL, 1, 2, 3));
    if (p.rx == NULL) {
        return;
    }

    CHECK_EQUAL_C_INT(eAEL_ERR_TIMEOUT, ael_recv_wait(p.rx, 50));
    CHECK_EQUAL_C_INT(eAEL_ERR_TIMEOUT, ael_recv_wait(p.rx, 0));

    ael_wire_pair_free(&p);
}

/* Nothing queued: recv_message reports TIMEOUT and leaves the output
 * message untouched (sentinel pre-fill). */
TEST_C(wire, recv_message_untouched_on_timeout)
{
    ael_wire_pair_t p;
    CHECK_C(ael_wire_pair_new(&p, eAEL_ORIGIN_AUL, 1, 2, 3));
    if (p.rx == NULL) {
        return;
    }

    ael_message_t m;
    memset(&m, 0xA5, sizeof(m));
    CHECK_EQUAL_C_INT(eAEL_ERR_TIMEOUT, ael_recv_message(p.rx, &m));

    const uint8_t *bytes = (const uint8_t *) &m;
    for (size_t i = 0; i < sizeof(m); i++) {
        CHECK_C(bytes[i] == 0xA5);
    }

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