/**
 * @file test_ael_validation.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AEL hostile-datagram validation tests on loopback: raw 128-byte
 *        packets built with the internal _ael_packet_* helpers, corrupted
 *        size/CRC/event/origin rejected with the exact error code, the
 *        caller's message left untouched, the validation order pinned, and
 *        the socket proven usable after every rejection.
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#define AEL_INTERNAL
#include "ael/ael.h"

#include <CppUTest/TestHarness_c.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define AEL_VAL_PORT 18336
#define AEL_VAL_SENTINEL 0xA5

TEST_GROUP_C_SETUP(validation) { }

TEST_GROUP_C_TEARDOWN(validation) { }

/* DUT receiver on the fixed test port plus a raw sender socket. */
typedef struct {
    int tx_fd;
    ael_hndl *rx;
} ael_val_ctx_t;

static bool ael_val_ctx_new(ael_val_ctx_t *c) {
    c->tx_fd = -1;
    c->rx = ael_create_instance(eAEL_ORIGIN_HOST, 0, 0, 1, AEL_VAL_PORT, 0);
    if (c->rx == NULL) {
        return false;
    }
    c->tx_fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (c->tx_fd < 0) {
        ael_destroy_instance(&c->rx);
        return false;
    }
    return true;
}

static void ael_val_ctx_free(ael_val_ctx_t *c) {
    if (c->tx_fd >= 0) {
        (void) close(c->tx_fd);
        c->tx_fd = -1;
    }
    if (c->rx != NULL) {
        ael_destroy_instance(&c->rx);
    }
}

/* Send len bytes from a raw buffer to the DUT receiver on loopback. */
static void ael_val_send(int tx_fd, const void *buf, size_t len) {
    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port = htons(AEL_VAL_PORT);
    dst.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    ssize_t sent =
        sendto(tx_fd, buf, len, 0, (struct sockaddr *) &dst, sizeof(dst));
    CHECK_C(sent == (ssize_t) len);
}

/* Build a packet with the frozen internal helpers. Fields are filled by
 * hand (not _ael_packet_init, which asserts on out-of-range event codes)
 * and only _ael_packet_finalize stamps the CRC, so hostile event/origin
 * codes can be constructed with an otherwise valid CRC. */
static void ael_val_build(ael_packet_t *pkt, eAEL_event event,
                          eAEL_origin origin) {
    memset(pkt, 0, sizeof(*pkt));
    pkt->rank = 7;
    pkt->group_id = 3;
    pkt->timestamp = 123456789ULL;
    pkt->event = event;
    pkt->origin = origin;
    _ael_packet_set_payload(&pkt->payload, 42, 4096, "rgn-val");
    (void) snprintf(pkt->event_message, AEL_EVENT_MSG_LEN, "%s", "hostile");
    _ael_packet_finalize(pkt);
}

/* A rejected datagram must not write a single byte of the output message. */
static void ael_val_check_untouched(const ael_message_t *msg) {
    const uint8_t *bytes = (const uint8_t *) msg;
    for (size_t i = 0; i < sizeof(*msg); i++) {
        CHECK_C(bytes[i] == AEL_VAL_SENTINEL);
    }
}

/* Common rejection pattern: send the hostile datagram, expect the exact
 * error code, verify pMsg is untouched, then prove the socket survives by
 * receiving a valid datagram sent right after. */
static void ael_val_expect_reject(ael_val_ctx_t *c, const void *buf, size_t len,
                                  eAEL_error expected) {
    ael_val_send(c->tx_fd, buf, len);
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(c->rx, 200));

    ael_message_t msg;
    memset(&msg, AEL_VAL_SENTINEL, sizeof(msg));
    CHECK_EQUAL_C_INT(expected, ael_recv_message(c->rx, &msg));
    ael_val_check_untouched(&msg);

    /* Socket still usable: a valid datagram after the hostile one decodes */
    ael_packet_t pkt;
    ael_val_build(&pkt, eAEL_EVENT_REGION_ADD, eAEL_ORIGIN_HOST);
    ael_val_send(c->tx_fd, &pkt, sizeof(pkt));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(c->rx, 200));
    ael_message_t good;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(c->rx, &good));
    CHECK_EQUAL_C_INT(eAEL_EVENT_REGION_ADD, good.event);
    CHECK_EQUAL_C_ULONG(7, good.rank);
}

/* Wrong-size datagrams (undersized and oversized) are rejected with
 * eAEL_ERR_SIZE before anything else is looked at. */
TEST_C(validation, wrong_size)
{
    ael_val_ctx_t c;
    CHECK_C(ael_val_ctx_new(&c));
    if (c.tx_fd < 0) {
        return;
    }

    uint8_t undersized[64];
    memset(undersized, 0, sizeof(undersized));
    ael_val_expect_reject(&c, undersized, sizeof(undersized), eAEL_ERR_SIZE);

    uint8_t oversized[256];
    memset(oversized, 0, sizeof(oversized));
    ael_val_expect_reject(&c, oversized, sizeof(oversized), eAEL_ERR_SIZE);

    ael_val_ctx_free(&c);
}

/* Correct size but corrupted payload after the CRC was stamped: rejected
 * with eAEL_ERR_CRC. */
TEST_C(validation, bad_crc)
{
    ael_val_ctx_t c;
    CHECK_C(ael_val_ctx_new(&c));
    if (c.tx_fd < 0) {
        return;
    }

    ael_packet_t pkt;
    ael_val_build(&pkt, eAEL_EVENT_REGION_ADD, eAEL_ORIGIN_HOST);
    pkt.event_message[0] ^= 0xFF; /* breaks the stamped CRC */
    ael_val_expect_reject(&c, &pkt, sizeof(pkt), eAEL_ERR_CRC);

    ael_val_ctx_free(&c);
}

/* Valid CRC but an event code outside the enum: rejected with
 * eAEL_ERR_EVENT. */
TEST_C(validation, bad_event)
{
    ael_val_ctx_t c;
    CHECK_C(ael_val_ctx_new(&c));
    if (c.tx_fd < 0) {
        return;
    }

    /* Bad event stamped before finalize so the CRC itself is valid */
    ael_packet_t pkt;
    ael_val_build(&pkt, (eAEL_event) eAEL_N_EVENT, eAEL_ORIGIN_HOST);
    ael_val_expect_reject(&c, &pkt, sizeof(pkt), eAEL_ERR_EVENT);

    ael_val_ctx_free(&c);
}

/* Valid CRC and event but an origin code outside the enum: rejected with
 * eAEL_ERR_ORIGIN. */
TEST_C(validation, bad_origin)
{
    ael_val_ctx_t c;
    CHECK_C(ael_val_ctx_new(&c));
    if (c.tx_fd < 0) {
        return;
    }

    ael_packet_t pkt;
    ael_val_build(&pkt, eAEL_EVENT_REGION_ADD, (eAEL_origin) eAEL_N_ORIGIN);
    ael_val_expect_reject(&c, &pkt, sizeof(pkt), eAEL_ERR_ORIGIN);

    ael_val_ctx_free(&c);
}

/* Validation order: size, then CRC, then event, then origin. */
TEST_C(validation, validation_order)
{
    ael_val_ctx_t c;
    CHECK_C(ael_val_ctx_new(&c));
    if (c.tx_fd < 0) {
        return;
    }

    /* Bad CRC beats bad event: CRC is checked first */
    ael_packet_t crc_event;
    ael_val_build(&crc_event, (eAEL_event) eAEL_N_EVENT, eAEL_ORIGIN_HOST);
    crc_event.payload.id_version ^= 0xFF; /* breaks the CRC after the fact */
    ael_val_expect_reject(&c, &crc_event, sizeof(crc_event), eAEL_ERR_CRC);

    /* Bad event beats bad origin: event is checked before origin */
    ael_packet_t event_origin;
    ael_val_build(&event_origin, (eAEL_event) eAEL_N_EVENT,
                  (eAEL_origin) eAEL_N_ORIGIN);
    ael_val_expect_reject(&c, &event_origin, sizeof(event_origin),
                          eAEL_ERR_EVENT);

    ael_val_ctx_free(&c);
}

/* Fully filled (unterminated) string fields are force-terminated on
 * decode, never handed back as open buffers. */
TEST_C(validation, force_terminate_strings)
{
    ael_val_ctx_t c;
    CHECK_C(ael_val_ctx_new(&c));
    if (c.tx_fd < 0) {
        return;
    }

    ael_packet_t pkt;
    ael_val_build(&pkt, eAEL_EVENT_REGION_ADD, eAEL_ORIGIN_HOST);
    memset(pkt.payload.name, 'A', AEL_NAME_LEN);
    memset(pkt.event_message, 'A', AEL_EVENT_MSG_LEN);
    _ael_packet_finalize(&pkt); /* re-stamp the CRC over the filled strings */
    ael_val_send(c.tx_fd, &pkt, sizeof(pkt));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(c.rx, 200));

    ael_message_t msg;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(c.rx, &msg));
    CHECK_C(strnlen(msg.payload.name, AEL_NAME_LEN) == AEL_NAME_LEN - 1);
    CHECK_C(msg.payload.name[AEL_NAME_LEN - 1] == '\0');
    CHECK_C(strnlen(msg.event_message, AEL_EVENT_MSG_LEN) ==
                AEL_EVENT_MSG_LEN - 1);
    CHECK_C(msg.event_message[AEL_EVENT_MSG_LEN - 1] == '\0');

    ael_val_ctx_free(&c);
}

/* Empty string fields decode as empty, not garbage. */
TEST_C(validation, empty_strings_ok)
{
    ael_val_ctx_t c;
    CHECK_C(ael_val_ctx_new(&c));
    if (c.tx_fd < 0) {
        return;
    }

    ael_packet_t pkt;
    ael_val_build(&pkt, eAEL_EVENT_CLI_CONNECT, eAEL_ORIGIN_AUL);
    memset(pkt.payload.name, 0, AEL_NAME_LEN);
    memset(pkt.event_message, 0, AEL_EVENT_MSG_LEN);
    _ael_packet_finalize(&pkt);
    ael_val_send(c.tx_fd, &pkt, sizeof(pkt));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_wait(c.rx, 200));

    ael_message_t msg;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_recv_message(c.rx, &msg));
    CHECK_EQUAL_C_INT(eAEL_EVENT_CLI_CONNECT, msg.event);
    CHECK_C(msg.payload.name[0] == '\0');
    CHECK_C(msg.event_message[0] == '\0');

    ael_val_ctx_free(&c);
}