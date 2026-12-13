/**
 * @file test_ael_clientserver.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AEL two-instance client/server integration tests: a receive-only
 *        server and sending clients on a kernel-picked random loopback
 *        port, exercising the full check/wait/recv exchange across every
 *        event family with a complete multi-pending drain, and three
 *        distinct clients feeding one server.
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
 * client sends with the server as its only recipient. The port lives in the
 * recipient connection, not in the pair. */
typedef struct {
    ael_hndl *server;
    ael_hndl *client;
    const aoc_connection_t *conn;
} ael_cs_pair_t;

static bool ael_cs_pair_new(ael_cs_pair_t *p) {
    memset(p, 0, sizeof(*p));
    uint16_t port = random_udp_port();
    if (port == 0) {
        return false;
    }
    p->server = ael_create_instance(eAEL_ORIGIN_ARE, 0, 0, 1, port, 0);
    if (p->server == NULL) {
        return false;
    }
    p->client = ael_create_instance(eAEL_ORIGIN_AUL, 1, 42, 2, 0, 1);
    if (p->client == NULL) {
        ael_destroy_instance(&p->server);
        return false;
    }
    p->conn = aoc_connection_create_ip("127.0.0.1", port);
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
        /* Verify by event code, not position: order is not contractual, and
           each family's payload mapping is covered by the wire tests */
        switch (m.event) {
        case eAEL_EVENT_CLI_CONNECT:
            seen_connect = true;
            break;
        case eAEL_EVENT_REGION_ADD:
            seen_region_add = true;
            break;
        case eAEL_EVENT_CHECKPOINT_START:
            seen_ckpt = true;
            break;
        case eAEL_EVENT_CLI_FAILURE:
            seen_failure = true;
            break;
        case eAEL_EVENT_REGION_REMOVE:
            /* Heap-message sample: identity and payload came from the
               message object, not the sending handle */
            seen_region_remove = (m.origin == eAEL_ORIGIN_HOST &&
                                  m.rank == 99 && m.group_id == 7 &&
                                  strcmp(m.payload.name, "old") == 0 &&
                                  strcmp(m.event_message, "boot") == 0 &&
                                  m.timestamp_ns > 0);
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

/* Three clients with distinct origins, ranks, and groups send to one
 * receive-only server. Every datagram is attributed to its sender exactly
 * once, and each arrived from its own source port. */
TEST_C(clientserver, multi_client)
{
    const struct {
        eAEL_origin origin;
        uint64_t rank;
        uint64_t group_id;
        const char *text;
    } clients[3] = {
        {eAEL_ORIGIN_AUL, 1, 42, "alpha"},
        {eAEL_ORIGIN_ARE, 2, 43, "beta"},
        {eAEL_ORIGIN_SKED, 3, 44, "gamma"},
    };

    uint16_t port = random_udp_port();
    CHECK_C(port != 0);
    if (port == 0) {
        return;
    }

    ael_hndl *server = ael_create_instance(eAEL_ORIGIN_ARE, 0, 0, 0, port, 0);
    CHECK_C(server != NULL);
    if (server == NULL) {
        return;
    }

    ael_hndl *handles[3] = {NULL, NULL, NULL};
    const aoc_connection_t *conns[3] = {NULL, NULL, NULL};
    bool ok = true;
    for (int i = 0; i < 3 && ok; i++) {
        handles[i] = ael_create_instance(clients[i].origin, clients[i].rank,
                                         clients[i].group_id, 1, 0, 1);
        if (handles[i] == NULL) {
            ok = false;
            break;
        }
        conns[i] = aoc_connection_create_ip("127.0.0.1", port);
        if (conns[i] == NULL ||
            ael_add_recipient(handles[i], conns[i]) != eAEL_OK) {
            ok = false;
        }
    }
    CHECK_C(ok);

    if (ok) {
        for (int i = 0; i < 3; i++) {
            CHECK_EQUAL_C_INT(eAEL_OK,
                              ael_send_connect(handles[i], clients[i].text));
        }
        CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(server, 2000));

        bool seen[3] = {false, false, false};
        uint16_t src_ports[3] = {0, 0, 0};
        int received = 0;
        while (received < 3) {
            ael_message_t m;
            eAEL_error rx = ael_recv_message(server, &m);
            if (rx == eAEL_ERR_TIMEOUT) {
                break;
            }
            CHECK_EQUAL_C_INT(eAEL_OK, rx);
            if (rx != eAEL_OK) {
                break;
            }
            received++;

            /* Attribute by origin, not position: each client has a distinct
               origin */
            int match = -1;
            for (int i = 0; i < 3; i++) {
                if (!seen[i] && m.origin == clients[i].origin) {
                    match = i;
                    break;
                }
            }
            CHECK_C(match >= 0);
            if (match >= 0) {
                seen[match] = true;
                src_ports[match] = m.from_port;
            }
        }
        CHECK_EQUAL_C_INT(3, received);
        for (int i = 0; i < 3; i++) {
            CHECK_C(seen[i]);
            CHECK_C(src_ports[i] != 0);
            for (int j = i + 1; j < 3; j++) {
                CHECK_C(src_ports[i] != src_ports[j]);
            }
        }
    }

    for (int i = 2; i >= 0; i--) {
        aoc_connection_destroy(&conns[i]);
        if (handles[i] != NULL) {
            ael_destroy_instance(&handles[i]);
        }
    }
    ael_destroy_instance(&server);
}