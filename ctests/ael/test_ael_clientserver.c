/**
 * @file test_ael_clientserver.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AEL two-instance client/server integration tests: a receive-only
 *        server and a sending client on a kernel-picked random loopback
 *        port, exercising the full check/wait/recv exchange across every
 *        event family plus queue-state behavior.
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

// Direct field checks on received messages need the internal layout
#define AEL_INTERNAL
#include "ael/ael.h"

#include <CppUTest/TestHarness_c.h>

#include <netinet/in.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

TEST_GROUP_C_SETUP(clientserver) { }

TEST_GROUP_C_TEARDOWN(clientserver) { }

/* Random free UDP port on loopback: ask the kernel, close it, hand it to
 * AEL. Every run gets its own port, so the tests never collide with each
 * other, with fixed test ports, or with anything else on the host. */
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

/* One client/server pair on a fresh random port: server receive-only,
 * client sends with the server as its only recipient. */
typedef struct {
    ael_hndl *server;
    ael_hndl *client;
    const aoc_connection_t *conn;
    uint16_t port;
} ael_cs_pair_t;

static bool ael_cs_pair_new(ael_cs_pair_t *p) {
    memset(p, 0, sizeof(*p));
    p->port = random_udp_port();
    if (p->port == 0) {
        return false;
    }
    p->server = ael_create_instance(eAEL_ORIGIN_ARE, 0, 0, 1, p->port, 0);
    if (p->server == NULL) {
        return false;
    }
    p->client = ael_create_instance(eAEL_ORIGIN_AUL, 1, 42, 2, 0, 1);
    if (p->client == NULL) {
        ael_destroy_instance(&p->server);
        return false;
    }
    p->conn = aoc_connection_create_ip("127.0.0.1", p->port);
    if (p->conn == NULL) {
        ael_destroy_instance(&p->client);
        ael_destroy_instance(&p->server);
        return false;
    }
    if (ael_add_recipient(p->client, p->conn) != eAEL_OK) {
        aoc_connection_destroy(&p->conn);
        ael_destroy_instance(&p->client);
        ael_destroy_instance(&p->server);
        return false;
    }
    return true;
}

static void ael_cs_pair_free(ael_cs_pair_t *p) {
    if (p->conn != NULL) {
        aoc_connection_destroy(&p->conn);
    }
    if (p->client != NULL) {
        ael_destroy_instance(&p->client);
    }
    if (p->server != NULL) {
        ael_destroy_instance(&p->server);
    }
}

/* Two live instances exchange one datagram of every event family (five
 * wrappers plus one heap ael_message_t via ael_send_message) over a random
 * port; the server decodes and verifies each one. */
TEST_C(clientserver, exchange_all_families)
{
    ael_cs_pair_t p;
    CHECK_C(ael_cs_pair_new(&p));
    if (p.server == NULL) {
        return;
    }

    CHECK_EQUAL_C_INT(eAEL_OK, ael_send_connect(p.client, "client up"));
    CHECK_EQUAL_C_INT(
        eAEL_OK,
        ael_send_region(p.client, eAEL_EVENT_REGION_ADD, 7, 4096, "heap",
                        "region added"));
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_send_checkpoint(p.client,
                                          eAEL_EVENT_CHECKPOINT_START, 3, 5,
                                          "snap1", "saving"));
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_send_failure(p.client, -11, "segv", "rank died"));

    ael_message_t *pMsg =
        ael_message_create(eAEL_ORIGIN_HOST, 99, 7, "boot");
    CHECK_C(pMsg != NULL);
    if (pMsg != NULL) {
        CHECK_EQUAL_C_INT(
            eAEL_OK,
            ael_message_init_region(pMsg, eAEL_EVENT_REGION_REMOVE, 8, 1024,
                                    "old"));
        CHECK_EQUAL_C_INT(eAEL_OK, ael_send_message(p.client, pMsg));
        free(pMsg);
    }
    CHECK_EQUAL_C_INT(eAEL_OK, ael_send_disconnect(p.client, "client down"));

    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.server, 2000));

    int received = 0;
    bool seen_connect = false, seen_region_add = false, seen_ckpt = false;
    bool seen_failure = false, seen_region_remove = false;
    bool seen_disconnect = false;
    while (received < 6) {
        ael_message_t m;
        eAEL_error rx = ael_recv_message(p.server, &m);
        if (rx == eAEL_ERR_TIMEOUT) {
            break;
        }
        CHECK_EQUAL_C_INT(eAEL_OK, rx);
        if (rx != eAEL_OK) {
            break;
        }
        received++;
        /* Verify by event code, not position: order is not contractual */
        switch (m.event) {
        case eAEL_EVENT_CLI_CONNECT:
            seen_connect = (m.origin == eAEL_ORIGIN_AUL && m.rank == 1 &&
                            m.group_id == 42 &&
                            m.payload.id_version == 42 &&
                            m.payload.size == 2 &&
                            m.from_ip == INADDR_LOOPBACK &&
                            m.from_port != 0 &&
                            strcmp(m.event_message, "client up") == 0);
            break;
        case eAEL_EVENT_REGION_ADD:
            seen_region_add = (m.payload.id_version == 7 &&
                               m.payload.size == 4096 &&
                               strcmp(m.payload.name, "heap") == 0);
            break;
        case eAEL_EVENT_CHECKPOINT_START:
            seen_ckpt = (m.payload.id_version == 3 && m.payload.size == 5 &&
                         strcmp(m.payload.name, "snap1") == 0);
            break;
        case eAEL_EVENT_CLI_FAILURE:
            seen_failure = (m.payload.id_version == -11 &&
                            strcmp(m.payload.name, "segv") == 0);
            break;
        case eAEL_EVENT_REGION_REMOVE:
            seen_region_remove = (m.origin == eAEL_ORIGIN_HOST &&
                                  m.rank == 99 && m.group_id == 7 &&
                                  m.payload.id_version == 8 &&
                                  strcmp(m.payload.name, "old") == 0 &&
                                  strcmp(m.event_message, "boot") == 0);
            break;
        case eAEL_EVENT_CLI_DISCONNECT:
            seen_disconnect = true;
            break;
        default:
            break;
        }
    }

    CHECK_EQUAL_C_INT(6, received);
    CHECK_C(seen_connect);
    CHECK_C(seen_region_add);
    CHECK_C(seen_ckpt);
    CHECK_C(seen_failure);
    CHECK_C(seen_region_remove);
    CHECK_C(seen_disconnect);

    /* Socket drained: empty and timing out again */
    size_t pending = 12345;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_size(p.server, &pending));
    CHECK_EQUAL_C_ULONG(0, pending);
    ael_message_t leftover;
    CHECK_EQUAL_C_INT(eAEL_ERR_TIMEOUT, ael_recv_message(p.server, &leftover));

    ael_cs_pair_free(&p);
}

/* Queue state across a random-port pair: empty reports 0 and times out,
 * one send makes the datagram pending, receiving drains it. */
TEST_C(clientserver, queue_state)
{
    ael_cs_pair_t p;
    CHECK_C(ael_cs_pair_new(&p));
    if (p.server == NULL) {
        return;
    }

    size_t pending = 12345;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_size(p.server, &pending));
    CHECK_EQUAL_C_ULONG(0, pending);

    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_ERR_TIMEOUT, ael_recv_message(p.server, &m));

    CHECK_EQUAL_C_INT(eAEL_OK, ael_send_connect(p.client, "ping"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(p.server, 1000));

    pending = 0;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_size(p.server, &pending));
    CHECK_C(pending >= 1);

    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(p.server, &m));
    pending = 12345;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_size(p.server, &pending));
    CHECK_EQUAL_C_ULONG(0, pending);

    ael_cs_pair_free(&p);
}