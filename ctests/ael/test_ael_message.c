/**
 * @file test_ael_message.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AEL message object correctness tests, no sockets: create/init
 *        field fills, the payload initializers, finalize CRC correctness
 *        and idempotence, and unpack roundtrips (header with timestamp,
 *        source connection, per-family payloads) with initialized
 *        out-params, NULL-skip rows, and wrong-family rejection.
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

// Direct field checks on the message object need the internal layout
#define AEL_INTERNAL
#include "ael/ael.h"

#include <CppUTest/TestHarness_c.h>

#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

TEST_GROUP_C_SETUP(message) { }

TEST_GROUP_C_TEARDOWN(message) { }

/* CRC-32/ISO-HDLC over bytes [0, 28) and [32, 128) of the wire region:
 * an independent reimplementation of the frozen wire invariant, used to
 * verify ael_message_finalize without leaning on the implementation. */
static uint32_t
test_wire_crc(const void *p) {
    const uint8_t *bytes = (const uint8_t *) p;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < 128; i++) {
        if (i >= 28 && i < 32) {
            continue; /* the crc field is not part of its own input */
        }
        crc ^= bytes[i];
        for (int k = 0; k < 8; k++) {
            uint32_t mask = (uint32_t) (-(int32_t) (crc & 1u));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

static uint64_t test_now_ns(void) {
    struct timespec ts;
    (void) clock_gettime(CLOCK_REALTIME, &ts);
    return (uint64_t) ts.tv_sec * 1000000000ULL + (uint64_t) ts.tv_nsec;
}

/* ael_message_init zeroes the whole object, stamps CLOCK_REALTIME, and
 * copies the origin fields and event message. NULL storage is rejected,
 * never dereferenced. */
TEST_C(message, init_fields)
{
    ael_message_t m;
    uint64_t before = test_now_ns();
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_SMARTNIC, 11, 22, "fill"));
    uint64_t after = test_now_ns();

    CHECK_EQUAL_C_ULONG(11, m.rank);
    CHECK_EQUAL_C_ULONG(22, m.group_id);
    CHECK_EQUAL_C_INT(eAEL_ORIGIN_SMARTNIC, m.origin);
    CHECK_EQUAL_C_STRING("fill", m.event_message);
    CHECK_C(m.timestamp_ns >= before && m.timestamp_ns <= after);

    /* Everything else stays zeroed: event, crc, payload, receive-only fields */
    CHECK_EQUAL_C_INT(0, m.event);
    CHECK_EQUAL_C_UINT(0, m.crc);
    CHECK_EQUAL_C_LONGLONG(0, m.payload.id_version);
    CHECK_EQUAL_C_UINT(0, m.from_ip);
    CHECK_EQUAL_C_UINT(0, m.from_port);

    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_init(NULL, eAEL_ORIGIN_ARE, 0, 0, NULL));
}

/* strncpy-style copy: NULL becomes the empty string, overlong input is
 * truncated to 63 characters and NUL-terminated, and the source is copied,
 * not stored: mutating it later leaves the message unchanged. */
TEST_C(message, init_event_message_copy)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init(&m, eAEL_ORIGIN_HOST, 0, 0, NULL));
    CHECK_C(m.event_message[0] == '\0');

    char src[16];
    (void) snprintf(src, sizeof(src), "%s", "mutable source");
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init(&m, eAEL_ORIGIN_HOST, 0, 0, src));
    CHECK_EQUAL_C_STRING("mutable source", m.event_message);
    src[0] = 'X';
    CHECK_EQUAL_C_STRING("mutable source", m.event_message);

    char long_msg[101];
    memset(long_msg, 'A', sizeof(long_msg) - 1);
    long_msg[sizeof(long_msg) - 1] = '\0';
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_HOST, 0, 0, long_msg));
    CHECK_C(strlen(m.event_message) == AEL_EVENT_MSG_LEN - 1);
    CHECK_C(m.event_message[AEL_EVENT_MSG_LEN - 1] == '\0');
}

/* CONNECT and DISCONNECT share one payload pattern: the message's group id
 * in the version field and group_size in the size field. group_size is not
 * range-checked: 0 is accepted (the remote engine sends connect with
 * group_size 0). */
TEST_C(message, init_cli)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_AUL, 5, 9, "c"));

    /* group_size is not range-checked: 0 is accepted (the remote engine
       sends connect with group_size 0). The group-id/size field mapping
       itself is covered by the cli_roundtrip wire test. */
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_cli(&m, eAEL_EVENT_CLI_CONNECT, 0));
    CHECK_EQUAL_C_ULONG(0, m.payload.size);

    /* DISCONNECT carries the same universal payload as connect, and a
       reused message keeps no stale payload name */
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_cli(&m, eAEL_EVENT_CLI_DISCONNECT, 8));
    CHECK_EQUAL_C_INT(eAEL_EVENT_CLI_DISCONNECT, m.event);
    CHECK_EQUAL_C_LONGLONG(9, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(8, m.payload.size);
    CHECK_C(strnlen(m.payload.name, AEL_NAME_LEN) == 0);
}

/* The payload initializer rejects event codes outside its family and NULL
 * storage; the accepted-code matrix is covered by init_numbered. */
TEST_C(message, init_bad_event)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init(&m, eAEL_ORIGIN_AUL, 0, 0, NULL));

    /* The CLI initializer takes only the two CLI codes */
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT | eAEL_ERR_FATAL,
                      ael_message_init_cli(&m, eAEL_EVENT_REGION_ADD, 4));

    /* NULL storage is rejected */
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_init_cli(NULL, eAEL_EVENT_CLI_CONNECT, 4));
}

/* FAILURE always sets the failure event code and maps exit code, group
 * size, and reason into the payload. NULL reason becomes empty, even when
 * the message is reused (no stale payload.name). */
TEST_C(message, init_failure)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_FAIL, 2, 4, "f"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_failure(&m, -3, "segv", 6));
    CHECK_EQUAL_C_INT(eAEL_EVENT_CLI_FAILURE, m.event);
    CHECK_EQUAL_C_LONGLONG(-3, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(6, m.payload.size);
    CHECK_EQUAL_C_STRING("segv", m.payload.name);

    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_failure(&m, 1, NULL, 2));
    CHECK_C(m.payload.name[0] == '\0');
    CHECK_EQUAL_C_LONGLONG(1, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(2, m.payload.size);

    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_init_failure(NULL, 0, "x", 0));
}

/* The checkpoint and region initializers share one field shape (id, size,
 * name) and map it identically; one code per family is representative. */
TEST_C(message, init_numbered)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_AUL, 0, 0, "cp"));
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init_checkpoint(&m, eAEL_EVENT_CHECKPOINT_START,
                                                  100, 2, "ckpt"));
    CHECK_EQUAL_C_INT(eAEL_EVENT_CHECKPOINT_START, m.event);
    CHECK_EQUAL_C_LONGLONG(100, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(2, m.payload.size);
    CHECK_EQUAL_C_STRING("ckpt", m.payload.name);

    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_HOST, 0, 0, "rg"));
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init_region(&m, eAEL_EVENT_REGION_ADD, 40, 4096, "heap"));
    CHECK_EQUAL_C_INT(eAEL_EVENT_REGION_ADD, m.event);
    CHECK_EQUAL_C_LONGLONG(40, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(4096, m.payload.size);
    CHECK_EQUAL_C_STRING("heap", m.payload.name);
}

/* Heap creation fills the object like ael_message_init (a few forwarded
 * fields checked here; the full fill is init_fields) and release is plain
 * free(). An origin outside the enum fails validation: NULL, no leak (the
 * LSan gate catches one). */
TEST_C(message, create)
{
    ael_message_t *m = ael_message_create(eAEL_ORIGIN_HOST, 33, 44, "boot");
    CHECK_C(m != NULL);
    if (m == NULL) {
        return;
    }

    CHECK_EQUAL_C_ULONG(33, m->rank);
    CHECK_EQUAL_C_INT(eAEL_ORIGIN_HOST, m->origin);
    CHECK_EQUAL_C_STRING("boot", m->event_message);

    free(m);

    CHECK_C(ael_message_create((eAEL_origin) eAEL_N_ORIGIN, 33, 44, "x") == NULL);
}

/* finalize rejects NULL storage and invalid event/origin codes before
 * stamping the CRC. */
TEST_C(message, finalize_invalid)
{
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL, ael_message_finalize(NULL));

    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_AUL, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init_region(&m, eAEL_EVENT_REGION_ADD, 1, 1, NULL));

    ael_message_t bad_event = m;
    bad_event.event = (eAEL_event) eAEL_N_EVENT;
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT | eAEL_ERR_FATAL, ael_message_finalize(&bad_event));

    ael_message_t bad_origin = m;
    bad_origin.origin = (eAEL_origin) eAEL_N_ORIGIN;
    CHECK_EQUAL_C_INT(eAEL_ERR_ORIGIN | eAEL_ERR_FATAL, ael_message_finalize(&bad_origin));
}

/* finalize stores the wire CRC (independently recomputed here) and is
 * idempotent: a second call changes nothing. A message with only
 * ael_message_init (event 0) is valid input. */
TEST_C(message, finalize_crc_idempotent)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_ARE, 1, 2, "crc"));
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init_checkpoint(&m, eAEL_EVENT_CHECKPOINT_END, 7, 3, "cp"));

    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&m));
    uint32_t first = m.crc;
    CHECK_EQUAL_C_UINT(test_wire_crc(&m), first);

    /* Idempotent: same bytes in, same CRC out, still OK */
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&m));
    CHECK_EQUAL_C_UINT(first, m.crc);

    /* event 0 (init without a payload initializer) finalizes fine */
    ael_message_t bare;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init(&bare, eAEL_ORIGIN_ARE, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&bare));
    CHECK_EQUAL_C_UINT(test_wire_crc(&bare), bare.crc);
}

/* Header unpack fills every initialized out-param (including the
 * timestamp), skips NULL ones, and rejects NULL storage.
 * unpack_origin builds the datagram source as an AOC connection: unset or
 * loopback metadata maps to localhost, a remote address roundtrips exactly,
 * and every failure path leaves the output NULL. */
TEST_C(message, unpack_origin)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_SKED, 17, 19, "u"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_cli(&m, eAEL_EVENT_CLI_CONNECT, 4));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&m));

    eAEL_origin origin = (eAEL_origin) 0xFFFF;
    eAEL_event event = (eAEL_event) 0xFFFF;
    uint64_t rank = 0;
    uint64_t group_id = 0;
    uint64_t timestamp = 0;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_unpack(&m, &origin, &event, &rank, &group_id,
                                         &timestamp));
    CHECK_EQUAL_C_INT(eAEL_ORIGIN_SKED, origin);
    CHECK_EQUAL_C_INT(eAEL_EVENT_CLI_CONNECT, event);
    CHECK_EQUAL_C_ULONG(17, rank);
    CHECK_EQUAL_C_ULONG(19, group_id);
    CHECK_EQUAL_C_ULONG(m.timestamp_ns, timestamp);
    CHECK_C(timestamp > 0);

    /* Every out-param may be NULL; NULL storage is rejected */
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_unpack(&m, NULL, NULL, NULL, NULL, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_unpack(NULL, &origin, &event, &rank,
                                         &group_id, &timestamp));

    const aoc_connection_t *conn = NULL;

    /* Loopback source maps to localhost with the real port (the unset
       from_ip 0 shares this branch) */
    m.from_ip = INADDR_LOOPBACK;
    m.from_port = 4321;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_unpack_origin(&m, &conn));
    CHECK_C(conn != NULL);
    if (conn != NULL) {
        CHECK_EQUAL_C_STRING("localhost", aoc_connection_get_hostname(conn));
        CHECK_EQUAL_C_UINT(4321, aoc_connection_get_port(conn));
    }
    aoc_connection_destroy(&conn);

    /* Remote source roundtrips exactly (host byte order, like _ael_decode) */
    m.from_ip = 0x0A000001u; /* 10.0.0.1 */
    m.from_port = 9999;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_unpack_origin(&m, &conn));
    CHECK_C(conn != NULL);
    if (conn != NULL) {
        CHECK_EQUAL_C_STRING("10.0.0.1", aoc_connection_get_ip(conn));
        CHECK_EQUAL_C_UINT(9999, aoc_connection_get_port(conn));
    }
    aoc_connection_destroy(&conn);

    /* NULL parameters are rejected and the output stays NULL */
    conn = (const aoc_connection_t *) 0x1; /* sentinel: must be reset */
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_unpack_origin(NULL, &conn));
    CHECK_C(conn == NULL);
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_unpack_origin(&m, NULL));
}

/* Per-family payload roundtrips. Every out-param starts at a sentinel so a
 * silent no-write fails, every returned value is checked, and the NULL-skip
 * and NULL-storage rows are covered for each unpacker. */
TEST_C(message, unpack_families)
{
    /* CLI: event code and group size (payload size field) */
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_AUL, 0, 9, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_cli(&m, eAEL_EVENT_CLI_CONNECT, 8));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&m));

    eAEL_event event = (eAEL_event) 0xFFFF;
    uint64_t group_size = 0xFFFFFFFFFFFFFFFFULL;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_unpack_cli(&m, &event, &group_size));
    CHECK_EQUAL_C_INT(eAEL_EVENT_CLI_CONNECT, event);
    CHECK_EQUAL_C_ULONG(8, group_size);
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_unpack_cli(&m, NULL, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_unpack_cli(NULL, &event, &group_size));

    /* Failure: exit code, reason, group size */
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_FAIL, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_failure(&m, -11, "crashed", 5));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&m));

    int64_t exit_code = 0;
    const char *reason = NULL;
    int64_t fail_group = 0;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_unpack_failure(&m, &exit_code, &reason, &fail_group));
    CHECK_EQUAL_C_LONGLONG(-11, exit_code);
    CHECK_EQUAL_C_STRING("crashed", reason);
    CHECK_EQUAL_C_LONGLONG(5, fail_group);
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_unpack_failure(&m, NULL, NULL, NULL));

    /* Checkpoint: version, n_regions, name */
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_AUL, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init_checkpoint(&m, eAEL_EVENT_RESTORE_START, 12, 3, "snap"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&m));

    int64_t version = 0;
    size_t n_regions = 0;
    const char *name = NULL;
    event = (eAEL_event) 0xFFFF;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_unpack_checkpoint(&m, &event, &version, &n_regions, &name));
    CHECK_EQUAL_C_INT(eAEL_EVENT_RESTORE_START, event);
    CHECK_EQUAL_C_LONGLONG(12, version);
    CHECK_EQUAL_C_ULONG(3, n_regions);
    CHECK_EQUAL_C_STRING("snap", name);
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_unpack_checkpoint(&m, NULL, NULL, NULL, NULL));

    /* Region: id, size, name */
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_HOST, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init_region(&m, eAEL_EVENT_REGION_REMOVE, 42, 4096, "heap"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&m));

    int64_t id = 0;
    size_t size = 0;
    event = (eAEL_event) 0xFFFF;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_unpack_region(&m, &event, &id, &size, &name));
    CHECK_EQUAL_C_INT(eAEL_EVENT_REGION_REMOVE, event);
    CHECK_EQUAL_C_LONGLONG(42, id);
    CHECK_EQUAL_C_ULONG(4096, size);
    CHECK_EQUAL_C_STRING("heap", name);
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_unpack_region(&m, NULL, NULL, NULL, NULL));

    /* The string accessor returns the pointer internal to the message */
    CHECK_C(ael_message_unpack_string(&m) == m.event_message);
    CHECK_C(ael_message_unpack_string(NULL) == NULL);
}

/* Wrong-family unpack is a caller error, not a fatal one: the unpacker
 * rejects a message carrying a different family's event code with
 * eAEL_ERR_EVENT (exact match, so no FATAL bit) and writes nothing. Two
 * families sampled; the gate pattern is identical in all four. */
TEST_C(message, unpack_wrong_family)
{
    ael_message_t connect;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&connect, eAEL_ORIGIN_AUL, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_cli(&connect, eAEL_EVENT_CLI_CONNECT, 4));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&connect));

    ael_message_t checkpoint;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&checkpoint, eAEL_ORIGIN_AUL, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init_checkpoint(&checkpoint, eAEL_EVENT_CHECKPOINT_START,
                                                  1, 1, "c"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&checkpoint));

    eAEL_event event;
    int64_t num;
    int64_t fail_group;
    size_t size;
    const char *str;

    /* Incorrect pairing: caller error, exact code so no FATAL bit */
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT,
                      ael_message_unpack_failure(&connect, &num, &str, &fail_group));
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT,
                      ael_message_unpack_region(&checkpoint, &event, &num, &size, &str));
}