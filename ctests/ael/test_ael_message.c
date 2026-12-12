/**
 * @file test_ael_message.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AEL message object correctness tests, no sockets: create/init
 *        field fills, the four payload initializers, finalize CRC
 *        correctness and idempotence, heap create + free, and unpack
 *        roundtrips with NULL out-params and wrong-family rejection.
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

#include <stdlib.h>
#include <string.h>
#include <time.h>

TEST_GROUP_C_SETUP(message) { }

TEST_GROUP_C_TEARDOWN(message) { }

/* CRC-32/ISO-HDLC over bytes [0, 28) and [32, 128) of the wire region:
 * an independent reimplementation of the frozen wire invariant, used to
 * verify ael_message_finalize without leaning on the implementation. */
static uint32_t test_wire_crc(const void *p) {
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
 * copies the origin fields and event message. */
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
    CHECK_EQUAL_C_ULONG(0, m.payload.size);
    CHECK_EQUAL_C_UINT(0, m.from_ip);
    CHECK_EQUAL_C_UINT(0, m.from_port);
    for (int i = 0; i < AEL_NAME_LEN; i++) {
        CHECK_C(m.payload.name[i] == '\0');
    }
}

/* Trust boundary: NULL storage is rejected, never dereferenced. */
TEST_C(message, init_null)
{
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_init(NULL, eAEL_ORIGIN_ARE, 0, 0, NULL));
}

/* Origin codes outside the enum are rejected with the origin error. */
TEST_C(message, init_bad_origin)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_ERR_ORIGIN | eAEL_ERR_FATAL,
                      ael_message_init(&m, (eAEL_origin) eAEL_N_ORIGIN, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_ORIGIN | eAEL_ERR_FATAL,
                      ael_message_init(&m, (eAEL_origin) (eAEL_ORIGIN_PMI + 100), 0, 0, NULL));
}

/* strncpy-style copy: NULL becomes the empty string, overlong input is
 * truncated to 63 characters and NUL-terminated. */
TEST_C(message, init_event_message_copy)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init(&m, eAEL_ORIGIN_HOST, 0, 0, NULL));
    CHECK_C(m.event_message[0] == '\0');

    char long_msg[101];
    memset(long_msg, 'A', sizeof(long_msg) - 1);
    long_msg[sizeof(long_msg) - 1] = '\0';
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_HOST, 0, 0, long_msg));
    CHECK_C(strlen(m.event_message) == AEL_EVENT_MSG_LEN - 1);
    CHECK_C(m.event_message[AEL_EVENT_MSG_LEN - 1] == '\0');
    for (int i = 0; i < AEL_EVENT_MSG_LEN - 1; i++) {
        CHECK_C(m.event_message[i] == 'A');
    }
}

/* CONNECT carries the message's group id in the version field and the
 * group_size argument in the size field. group_size is not range-checked:
 * 0 is accepted (the remote engine sends connect with group_size 0). */
TEST_C(message, init_cli_connect)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_AUL, 5, 9, "c"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_cli(&m, eAEL_EVENT_CLI_CONNECT, 8));
    CHECK_EQUAL_C_INT(eAEL_EVENT_CLI_CONNECT, m.event);
    CHECK_EQUAL_C_LONGLONG(9, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(8, m.payload.size);

    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_cli(&m, eAEL_EVENT_CLI_CONNECT, 0));
    CHECK_EQUAL_C_ULONG(0, m.payload.size);
}

/* DISCONNECT zeroes the payload (old wire bytes). */
TEST_C(message, init_cli_disconnect)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_AUL, 5, 9, "c"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_cli(&m, eAEL_EVENT_CLI_CONNECT, 8));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_cli(&m, eAEL_EVENT_CLI_DISCONNECT, 0));
    CHECK_EQUAL_C_INT(eAEL_EVENT_CLI_DISCONNECT, m.event);
    CHECK_EQUAL_C_LONGLONG(0, m.payload.id_version);
    CHECK_EQUAL_C_ULONG(0, m.payload.size);
    for (int i = 0; i < AEL_NAME_LEN; i++) {
        CHECK_C(m.payload.name[i] == '\0');
    }
}

/* Only the two CLI events are accepted by the CLI initializer. */
TEST_C(message, init_cli_bad_event)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init(&m, eAEL_ORIGIN_AUL, 0, 0, NULL));

    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT | eAEL_ERR_FATAL,
                      ael_message_init_cli(&m, eAEL_EVENT_REGION_ADD, 4));
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT | eAEL_ERR_FATAL,
                      ael_message_init_cli(&m, eAEL_EVENT_CHECKPOINT_START, 4));
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT | eAEL_ERR_FATAL,
                      ael_message_init_cli(&m, (eAEL_event) 0xFFFF, 4));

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

/* All four checkpoint/restore codes are accepted; fields map per spec. */
TEST_C(message, init_checkpoint)
{
    const eAEL_event codes[4] = {
        eAEL_EVENT_CHECKPOINT_START, eAEL_EVENT_CHECKPOINT_END,
        eAEL_EVENT_RESTORE_START, eAEL_EVENT_RESTORE_END
    };
    for (int i = 0; i < 4; i++) {
        ael_message_t m;
        CHECK_EQUAL_C_INT(eAEL_OK,
                          ael_message_init(&m, eAEL_ORIGIN_AUL, 0, 0, "cp"));
        CHECK_EQUAL_C_INT(eAEL_OK,
                          ael_message_init_checkpoint(&m, codes[i], 100 + i,
                                                      (size_t) (2 + i), "ckpt"));
        CHECK_EQUAL_C_INT(codes[i], m.event);
        CHECK_EQUAL_C_LONGLONG(100 + i, m.payload.id_version);
        CHECK_EQUAL_C_ULONG((uint64_t) (2 + i), m.payload.size);
        CHECK_EQUAL_C_STRING("ckpt", m.payload.name);
    }

    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_init_checkpoint(NULL, eAEL_EVENT_CHECKPOINT_START,
                                                  1, 1, NULL));
}

/* Any event outside the four checkpoint/restore codes is rejected. */
TEST_C(message, init_checkpoint_bad_event)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init(&m, eAEL_ORIGIN_AUL, 0, 0, NULL));

    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT | eAEL_ERR_FATAL,
                      ael_message_init_checkpoint(&m, eAEL_EVENT_CLI_CONNECT, 1, 1, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT | eAEL_ERR_FATAL,
                      ael_message_init_checkpoint(&m, eAEL_EVENT_CLI_FAILURE, 1, 1, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT | eAEL_ERR_FATAL,
                      ael_message_init_checkpoint(&m, eAEL_EVENT_REGION_ADD, 1, 1, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT | eAEL_ERR_FATAL,
                      ael_message_init_checkpoint(&m, (eAEL_event) 0xFFFF, 1, 1, NULL));
}

/* REGION_ADD and REGION_REMOVE are accepted; fields map per spec. */
TEST_C(message, init_region)
{
    const eAEL_event codes[2] = {eAEL_EVENT_REGION_ADD, eAEL_EVENT_REGION_REMOVE};
    for (int i = 0; i < 2; i++) {
        ael_message_t m;
        CHECK_EQUAL_C_INT(eAEL_OK,
                          ael_message_init(&m, eAEL_ORIGIN_HOST, 0, 0, "rg"));
        CHECK_EQUAL_C_INT(eAEL_OK,
                          ael_message_init_region(&m, codes[i], 40 + i,
                                                  (size_t) (4096 * (i + 1)), "heap"));
        CHECK_EQUAL_C_INT(codes[i], m.event);
        CHECK_EQUAL_C_LONGLONG(40 + i, m.payload.id_version);
        CHECK_EQUAL_C_ULONG((uint64_t) (4096 * (i + 1)), m.payload.size);
        CHECK_EQUAL_C_STRING("heap", m.payload.name);
    }

    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_init_region(NULL, eAEL_EVENT_REGION_ADD, 1, 1, NULL));
}

/* Any event outside the two region codes is rejected. */
TEST_C(message, init_region_bad_event)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init(&m, eAEL_ORIGIN_HOST, 0, 0, NULL));

    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT | eAEL_ERR_FATAL,
                      ael_message_init_region(&m, eAEL_EVENT_CLI_CONNECT, 1, 1, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT | eAEL_ERR_FATAL,
                      ael_message_init_region(&m, eAEL_EVENT_RESTORE_END, 1, 1, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT | eAEL_ERR_FATAL,
                      ael_message_init_region(&m, (eAEL_event) 0xFFFF, 1, 1, NULL));
}

/* Heap creation fills the object like ael_message_init; release is plain
 * free() (the struct is public). */
TEST_C(message, create_fields)
{
    ael_message_t *m = ael_message_create(eAEL_ORIGIN_HOST, 33, 44, "boot");
    CHECK_C(m != NULL);
    if (m == NULL) {
        return;
    }

    CHECK_EQUAL_C_ULONG(33, m->rank);
    CHECK_EQUAL_C_ULONG(44, m->group_id);
    CHECK_EQUAL_C_INT(eAEL_ORIGIN_HOST, m->origin);
    CHECK_EQUAL_C_STRING("boot", m->event_message);
    CHECK_C(m->timestamp_ns > 0);
    CHECK_EQUAL_C_INT(0, m->event);
    CHECK_EQUAL_C_UINT(0, m->crc);
    CHECK_EQUAL_C_LONGLONG(0, m->payload.id_version);

    free(m);
}

/* An origin outside the enum fails allocation-side validation: NULL, no
 * leak (the LSan gate catches a leak here). */
TEST_C(message, create_bad_origin)
{
    CHECK_C(ael_message_create((eAEL_origin) (eAEL_ORIGIN_PMI + 100), 0, 0, "x") == NULL);
    CHECK_C(ael_message_create((eAEL_origin) eAEL_N_ORIGIN, 0, 0, "x") == NULL);
}

/* NULL storage is rejected by finalize. */
TEST_C(message, finalize_null)
{
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL, ael_message_finalize(NULL));
}

/* finalize validates the event and origin codes before stamping the CRC. */
TEST_C(message, finalize_invalid)
{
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

/* unpack copies the origin details into the non-NULL out-params; NULL
 * out-params are skipped without error. */
TEST_C(message, unpack_origin)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_SKED, 17, 19, "u"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_cli(&m, eAEL_EVENT_CLI_CONNECT, 4));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&m));

    eAEL_origin origin;
    eAEL_event event;
    uint64_t rank;
    uint64_t group_id;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_unpack(&m, &origin, &event, &rank, &group_id));
    CHECK_EQUAL_C_INT(eAEL_ORIGIN_SKED, origin);
    CHECK_EQUAL_C_INT(eAEL_EVENT_CLI_CONNECT, event);
    CHECK_EQUAL_C_ULONG(17, rank);
    CHECK_EQUAL_C_ULONG(19, group_id);

    /* Every out-param may be NULL */
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_unpack(&m, NULL, NULL, NULL, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_unpack(NULL, &origin, &event, &rank, &group_id));
}

/* unpack_string returns the event message; NULL storage gives NULL. */
TEST_C(message, unpack_string)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_AUL, 0, 0, "the message"));
    CHECK_EQUAL_C_STRING("the message", ael_message_unpack_string(&m));
    CHECK_C(ael_message_unpack_string(NULL) == NULL);
}

/* CLI roundtrip: event code and group size (payload size field). */
TEST_C(message, unpack_cli)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_AUL, 0, 9, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_cli(&m, eAEL_EVENT_CLI_CONNECT, 8));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&m));

    eAEL_event event;
    uint64_t group_size;
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_unpack_cli(&m, &event, &group_size));
    CHECK_EQUAL_C_INT(eAEL_EVENT_CLI_CONNECT, event);
    CHECK_EQUAL_C_ULONG(8, group_size);

    /* NULL out-params are skipped */
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_unpack_cli(&m, NULL, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_unpack_cli(NULL, &event, &group_size));
}

/* Failure roundtrip: exit code, reason, group size. */
TEST_C(message, unpack_failure)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_FAIL, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_failure(&m, -11, "crashed", 5));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&m));

    int64_t exit_code;
    const char *reason;
    int64_t group_size;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_unpack_failure(&m, &exit_code, &reason, &group_size));
    CHECK_EQUAL_C_LONGLONG(-11, exit_code);
    CHECK_EQUAL_C_STRING("crashed", reason);
    CHECK_EQUAL_C_LONGLONG(5, group_size);

    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_unpack_failure(&m, NULL, NULL, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_unpack_failure(NULL, &exit_code, &reason, &group_size));
}

/* Checkpoint roundtrip: version, n_regions, name. */
TEST_C(message, unpack_checkpoint)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_AUL, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init_checkpoint(&m, eAEL_EVENT_RESTORE_START, 12, 3, "snap"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&m));

    eAEL_event event;
    int64_t version;
    size_t n_regions;
    const char *name;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_unpack_checkpoint(&m, &event, &version, &n_regions, &name));
    CHECK_EQUAL_C_INT(eAEL_EVENT_RESTORE_START, event);
    CHECK_EQUAL_C_LONGLONG(12, version);
    CHECK_EQUAL_C_ULONG(3, n_regions);
    CHECK_EQUAL_C_STRING("snap", name);

    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_unpack_checkpoint(&m, NULL, NULL, NULL, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_unpack_checkpoint(NULL, &event, &version,
                                                    &n_regions, &name));
}

/* Region roundtrip: id, size, name. */
TEST_C(message, unpack_region)
{
    ael_message_t m;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&m, eAEL_ORIGIN_HOST, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init_region(&m, eAEL_EVENT_REGION_REMOVE, 42, 4096, "heap"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&m));

    eAEL_event event;
    int64_t id;
    size_t size;
    const char *name;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_unpack_region(&m, &event, &id, &size, &name));
    CHECK_EQUAL_C_INT(eAEL_EVENT_REGION_REMOVE, event);
    CHECK_EQUAL_C_LONGLONG(42, id);
    CHECK_EQUAL_C_ULONG(4096, size);
    CHECK_EQUAL_C_STRING("heap", name);

    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_unpack_region(&m, NULL, NULL, NULL, NULL));
    CHECK_EQUAL_C_INT(eAEL_ERR_NULL | eAEL_ERR_FATAL,
                      ael_message_unpack_region(NULL, &event, &id, &size, &name));
}

/* Wrong-family unpack is a caller error, not a fatal one: each unpacker
 * rejects a message carrying a different family's event code with
 * eAEL_ERR_EVENT and no FATAL bit. */
TEST_C(message, unpack_wrong_family)
{
    ael_message_t connect;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&connect, eAEL_ORIGIN_AUL, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_cli(&connect, eAEL_EVENT_CLI_CONNECT, 4));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&connect));

    ael_message_t failure;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&failure, eAEL_ORIGIN_FAIL, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_init_failure(&failure, 1, "r", 2));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&failure));

    ael_message_t checkpoint;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&checkpoint, eAEL_ORIGIN_AUL, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init_checkpoint(&checkpoint, eAEL_EVENT_CHECKPOINT_START,
                                                  1, 1, "c"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&checkpoint));

    ael_message_t region;
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init(&region, eAEL_ORIGIN_HOST, 0, 0, NULL));
    CHECK_EQUAL_C_INT(eAEL_OK,
                      ael_message_init_region(&region, eAEL_EVENT_REGION_ADD, 1, 1, "r"));
    CHECK_EQUAL_C_INT(eAEL_OK, ael_message_finalize(&region));

    eAEL_event event;
    uint64_t group_size;
    int64_t num;
    int64_t fail_group;
    size_t size;
    const char *str;

    /* failure unpacker on a connect message (spec table row) */
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT,
                      ael_message_unpack_failure(&connect, &num, &str, &fail_group));
    /* cli unpacker on a checkpoint message */
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT, ael_message_unpack_cli(&checkpoint, &event, &group_size));
    /* checkpoint unpacker on a region message */
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT,
                      ael_message_unpack_checkpoint(&region, &event, &num, &size, &str));
    /* region unpacker on a failure message */
    CHECK_EQUAL_C_INT(eAEL_ERR_EVENT,
                      ael_message_unpack_region(&failure, &event, &num, &size, &str));

    /* none of them carry the FATAL bit */
    CHECK_C((ael_message_unpack_failure(&connect, NULL, NULL, NULL) & eAEL_ERR_FATAL) == 0);
    CHECK_C((ael_message_unpack_cli(&checkpoint, NULL, NULL) & eAEL_ERR_FATAL) == 0);
    CHECK_C((ael_message_unpack_checkpoint(&region, NULL, NULL, NULL, NULL) & eAEL_ERR_FATAL) == 0);
    CHECK_C((ael_message_unpack_region(&failure, NULL, NULL, NULL, NULL) & eAEL_ERR_FATAL) == 0);
}