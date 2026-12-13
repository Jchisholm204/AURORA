/**
 * @file test_alg_tracking.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief ALG group-tracking correctness tests (alg.c): instance lifecycle,
 *        group identity and size learning (incl. the size-0 sender fault),
 *        member identity and dedupe, member identity queries, keyed
 *        checkpoint events, latest payload_id resolution, unkeyed lifecycle
 *        events, run reset after disconnect/failure, no reset on duplicate
 *        connect, origin separation, tracker cap drop, and NULL/unknown-input
 *        safety.
 * @version 0.4
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#include "alg/alg.h"

#include <CppUTest/TestHarness_c.h>

// Build one message the way a received datagram would look: group identity
// (origin, group_id), member identity (rank, from_ip, from_port), the event
// code, and the payload (id_version + size). All values host order.
static ael_message_t alg_test_msg(eAEL_origin origin, uint64_t group_id,
                                  uint64_t rank, uint32_t ip, uint16_t port,
                                  eAEL_event event, int64_t id_version,
                                  uint64_t size) {
    ael_message_t msg = {0};
    msg.origin = origin;
    msg.group_id = group_id;
    msg.rank = rank;
    msg.from_ip = ip;
    msg.from_port = port;
    msg.event = event;
    msg.payload.id_version = id_version;
    msg.payload.size = size;
    return msg;
}

// Fresh instance: no groups; destroy frees it and NULLs the caller's
// pointer. A NULL pointer-to-pointer and a pointer-to-NULL are no-ops.
TEST_C(tracking, create_destroy) {
    alg_hndl *h = alg_create_instance();
    CHECK_C(h != NULL);
    if (h) {
        CHECK_EQUAL_C_ULONG(0, alg_n_groups(h));
        alg_destroy_instance(&h);
        CHECK_C(h == NULL);
    }

    alg_destroy_instance(NULL);

    alg_hndl *null_hndl = NULL;
    alg_destroy_instance(&null_hndl);
    CHECK_C(null_hndl == NULL);
}

// Connect learning: one connect creates the group, learns the size from
// payload.size, and counts the member once; completed_all stays false until
// every member reports, completed_any is true. A duplicate datagram does not
// advance the count; the same rank from a different endpoint is a second
// member (rank alone is not unique).
TEST_C(tracking, connect_basic) {
    alg_hndl *h = alg_create_instance();
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    ael_message_t msg = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001, 40000,
                                     eAEL_EVENT_CLI_CONNECT, 7, 3);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &msg));

    CHECK_EQUAL_C_ULONG(1, alg_n_groups(h));
    CHECK_EQUAL_C_ULONG(3, alg_group_size(h, eAEL_ORIGIN_AUL, 7));
    CHECK_EQUAL_C_ULONG(1, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_CONNECT, 0));
    CHECK_C(
        !alg_completed_all(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT, 0));
    CHECK_C(
        alg_completed_any(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT, 0));

    // Identical datagram again: the member is already counted
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &msg));
    CHECK_EQUAL_C_ULONG(1, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_CONNECT, 0));

    // Same rank, different endpoint: a second member
    ael_message_t msg2 = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000002, 40000,
                                      eAEL_EVENT_CLI_CONNECT, 7, 3);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &msg2));
    CHECK_EQUAL_C_ULONG(2, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_CONNECT, 0));
    CHECK_C(
        !alg_completed_all(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT, 0));
    CHECK_EQUAL_C_ULONG(3, alg_group_size(h, eAEL_ORIGIN_AUL, 7));

    alg_destroy_instance(&h);
}

// Member identity query: alg_has_member answers the (rank, connection)
// identity the counters use. A recorded member is true; the same rank from
// a different endpoint, another member, an unknown group or event are
// false. (A run reset clears the old members; see run_reset_disconnect.)
TEST_C(tracking, has_member) {
    alg_hndl *h = alg_create_instance();
    CHECK_C(h != NULL);

    const aoc_connection_t *c_1 = aoc_connection_create_ip("127.0.0.1", 40000);
    const aoc_connection_t *c_2 = aoc_connection_create_ip("127.0.0.2", 40000);
    const aoc_connection_t *c_3 = aoc_connection_create_ip("127.0.0.1", 40001);
    CHECK_C(c_1 != NULL);
    CHECK_C(c_2 != NULL);
    CHECK_C(c_3 != NULL);

    if (h && c_1 && c_2 && c_3) {
        ael_message_t a = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001, 40000,
                                       eAEL_EVENT_CLI_CONNECT, 7, 2);
        CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &a));

        // The recorded member is found
        CHECK_C(alg_has_member(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT, 0,
                               0, c_1));

        // Identity is (rank, connection): any part differing is another
        // member
        CHECK_C(!alg_has_member(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT,
                                0, 0, c_2));
        CHECK_C(!alg_has_member(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT,
                                0, 0, c_3));
        CHECK_C(!alg_has_member(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT,
                                0, 1, c_1));

        // Unknown group and event without members: false
        CHECK_C(!alg_has_member(h, eAEL_ORIGIN_AUL, 8, eAEL_EVENT_CLI_CONNECT,
                                0, 0, c_1));
        CHECK_C(!alg_has_member(h, eAEL_ORIGIN_AUL, 7,
                                eAEL_EVENT_CHECKPOINT_END, 1, 0, c_1));

        // A NULL member identifies nobody
        CHECK_C(!alg_has_member(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT,
                                0, 0, NULL));
    }

    aoc_connection_destroy(&c_1);
    aoc_connection_destroy(&c_2);
    aoc_connection_destroy(&c_3);
    alg_destroy_instance(&h);
}

// Keyed events: checkpoint events are tracked per (event, payload
// id_version); a negative payload_id resolves to the latest recorded
// version. Event types stay independent of each other.
TEST_C(tracking, keyed_events) {
    alg_hndl *h = alg_create_instance();
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    // Establish group (MPI, 7), size 3, members A and B connected
    ael_message_t a = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001, 40000,
                                   eAEL_EVENT_CLI_CONNECT, 7, 3);
    ael_message_t b = alg_test_msg(eAEL_ORIGIN_AUL, 7, 1, 0x7f000002, 40001,
                                   eAEL_EVENT_CLI_CONNECT, 7, 3);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &a));
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &b));

    // checkpoint_start v1 from two members
    ael_message_t start_v1_a =
        alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001, 40000,
                     eAEL_EVENT_CHECKPOINT_START, 1, 3);
    ael_message_t start_v1_b =
        alg_test_msg(eAEL_ORIGIN_AUL, 7, 1, 0x7f000002, 40001,
                     eAEL_EVENT_CHECKPOINT_START, 1, 3);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &start_v1_a));
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &start_v1_b));
    CHECK_EQUAL_C_ULONG(2, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CHECKPOINT_START, 1));

    // checkpoint_start v2 from one member
    ael_message_t start_v2_a =
        alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001, 40000,
                     eAEL_EVENT_CHECKPOINT_START, 2, 3);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &start_v2_a));
    CHECK_EQUAL_C_ULONG(2, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CHECKPOINT_START, 1));
    CHECK_EQUAL_C_ULONG(1, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CHECKPOINT_START, 2));
    // Negative payload_id resolves to the latest recorded version (v2)
    CHECK_EQUAL_C_ULONG(1, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CHECKPOINT_START, -1));
    CHECK_C(alg_completed_any(h, eAEL_ORIGIN_AUL, 7,
                              eAEL_EVENT_CHECKPOINT_START, -1));
    CHECK_C(!alg_completed_all(h, eAEL_ORIGIN_AUL, 7,
                               eAEL_EVENT_CHECKPOINT_START, -1));
    // v1 still incomplete (2 of 3)
    CHECK_C(!alg_completed_all(h, eAEL_ORIGIN_AUL, 7,
                               eAEL_EVENT_CHECKPOINT_START, 1));

    // Event types are independent: checkpoint_end never seen, also at the
    // latest (negative) payload id
    CHECK_EQUAL_C_ULONG(0, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CHECKPOINT_END, 1));
    CHECK_EQUAL_C_ULONG(0, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CHECKPOINT_END, -1));
    CHECK_C(!alg_completed_any(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CHECKPOINT_END,
                               1));

    alg_destroy_instance(&h);
}

// Size learning: payload.size is learned from connect messages; a size of 0
// is a sender fault, logged and ignored (the group size stays as-is). A
// different size from a later member is warned about, then updates the
// learned size.
TEST_C(tracking, size_learning) {
    alg_hndl *h = alg_create_instance();
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    // Size 0 in a connect is a sender fault: ignored, size stays as-is
    // (nothing learned yet, so still 0).
    ael_message_t fault = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001, 40000,
                                       eAEL_EVENT_CLI_CONNECT, 7, 0);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &fault));
    CHECK_EQUAL_C_ULONG(0, alg_group_size(h, eAEL_ORIGIN_AUL, 7));

    // A valid size is learned from the next connect
    ael_message_t ok = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001, 40000,
                                    eAEL_EVENT_CLI_CONNECT, 7, 3);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &ok));
    CHECK_EQUAL_C_ULONG(3, alg_group_size(h, eAEL_ORIGIN_AUL, 7));

    // A different size from a new member (run not ended, so no reset):
    // warned about, then updated
    ael_message_t c = alg_test_msg(eAEL_ORIGIN_AUL, 7, 2, 0x7f000003, 40002,
                                   eAEL_EVENT_CLI_CONNECT, 7, 5);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &c));
    CHECK_EQUAL_C_ULONG(5, alg_group_size(h, eAEL_ORIGIN_AUL, 7));
    CHECK_EQUAL_C_ULONG(2, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_CONNECT, 0));
    CHECK_C(
        !alg_completed_all(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT, 0));

    alg_destroy_instance(&h);
}

// Run reset: a size-2 group completes its connect run; a member disconnects
// (the run has ended); a connect from a brand-new member starts a new run
// and clears every tracker, keeping the group identity and the learned
// size. A re-send from an existing member does not reset the run, and a
// failure ends the run like a disconnect.
TEST_C(tracking, run_reset_disconnect) {
    alg_hndl *h = alg_create_instance();
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    ael_message_t a = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001, 40000,
                                   eAEL_EVENT_CLI_CONNECT, 7, 2);
    ael_message_t b = alg_test_msg(eAEL_ORIGIN_AUL, 7, 1, 0x7f000002, 40001,
                                   eAEL_EVENT_CLI_CONNECT, 7, 2);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &a));
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &b));
    CHECK_EQUAL_C_ULONG(2, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_CONNECT, 0));
    CHECK_C(
        alg_completed_all(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT, 0));

    // A re-send from an existing member does not reset the run
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &a));
    CHECK_EQUAL_C_ULONG(2, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_CONNECT, 0));

    // Member A disconnects: the run has ended
    ael_message_t disc = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001, 40000,
                                      eAEL_EVENT_CLI_DISCONNECT, 0, 0);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &disc));
    CHECK_EQUAL_C_ULONG(1, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_DISCONNECT, 0));
    CHECK_EQUAL_C_ULONG(1, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_DISCONNECT, 123));
    // Unkeyed: any payload id, negative included, hits the same tracker
    CHECK_EQUAL_C_ULONG(1, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_DISCONNECT, -5));
    // The connect tracker is untouched until a reset
    CHECK_EQUAL_C_ULONG(2, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_CONNECT, 0));

    // New member C connects: previous run ended -> reset every tracker
    ael_message_t c = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000003, 40002,
                                   eAEL_EVENT_CLI_CONNECT, 7, 2);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &c));
    CHECK_EQUAL_C_ULONG(1, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_CONNECT, 0));
    CHECK_EQUAL_C_ULONG(0, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_DISCONNECT, 0));
    CHECK_EQUAL_C_ULONG(2, alg_group_size(h, eAEL_ORIGIN_AUL, 7));
    CHECK_EQUAL_C_ULONG(1, alg_n_groups(h));
    CHECK_C(
        !alg_completed_all(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT, 0));
    CHECK_C(
        alg_completed_any(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT, 0));

    // A failure ends the run like a disconnect: member C fails, then a
    // new member D connects and resets again (failure is tracked unkeyed)
    ael_message_t fail = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000003, 40002,
                                      eAEL_EVENT_CLI_FAILURE, 3, 2);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &fail));
    CHECK_EQUAL_C_ULONG(1, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_FAILURE, 3));
    ael_message_t d = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001, 40000,
                                   eAEL_EVENT_CLI_CONNECT, 7, 2);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &d));
    CHECK_EQUAL_C_ULONG(0, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_FAILURE, 0));
    CHECK_EQUAL_C_ULONG(1, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_CONNECT, 0));
    const aoc_connection_t *c_d = aoc_connection_create_ip("127.0.0.1", 40000);
    const aoc_connection_t *c_c = aoc_connection_create_ip("127.0.0.3", 40002);
    CHECK_C(c_d != NULL);
    CHECK_C(c_c != NULL);
    CHECK_C(alg_has_member(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT, 0, 0,
                           c_d));
    CHECK_C(!alg_has_member(h, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT, 0, 0,
                            c_c));
    aoc_connection_destroy(&c_d);
    aoc_connection_destroy(&c_c);

    alg_destroy_instance(&h);
}

// Origin separation: group identity is (origin, group_id); the same numeric
// group_id under two origins is two independent groups. Unknown groups
// report 0/false.
TEST_C(tracking, origin_separation) {
    alg_hndl *h = alg_create_instance();
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    ael_message_t mpi_msg = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001,
                                         40000, eAEL_EVENT_CLI_CONNECT, 7, 2);
    ael_message_t are_msg = alg_test_msg(eAEL_ORIGIN_ARE, 7, 0, 0x0a000001,
                                         50000, eAEL_EVENT_CLI_CONNECT, 7, 3);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &mpi_msg));
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &are_msg));

    CHECK_EQUAL_C_ULONG(2, alg_n_groups(h));
    CHECK_EQUAL_C_ULONG(2, alg_group_size(h, eAEL_ORIGIN_AUL, 7));
    CHECK_EQUAL_C_ULONG(3, alg_group_size(h, eAEL_ORIGIN_ARE, 7));
    CHECK_EQUAL_C_ULONG(1, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_CONNECT, 0));
    CHECK_EQUAL_C_ULONG(1, alg_completed(h, eAEL_ORIGIN_ARE, 7,
                                         eAEL_EVENT_CLI_CONNECT, 0));

    // Unknown group: 0 / false, never a crash
    CHECK_EQUAL_C_ULONG(0, alg_group_size(h, eAEL_ORIGIN_AUL, 8));
    CHECK_EQUAL_C_ULONG(0, alg_completed(h, eAEL_ORIGIN_AUL, 8,
                                         eAEL_EVENT_CLI_CONNECT, 0));
    CHECK_C(
        !alg_completed_all(h, eAEL_ORIGIN_AUL, 8, eAEL_EVENT_CLI_CONNECT, 0));
    CHECK_C(
        !alg_completed_any(h, eAEL_ORIGIN_AUL, 8, eAEL_EVENT_CLI_CONNECT, 0));

    alg_destroy_instance(&h);
}

// NULL safety: every entry point rejects NULL handles (or NULL message /
// AEL arguments) with the documented 0 / false / error result and never
// crashes.
TEST_C(tracking, null_safety) {
    alg_hndl *h = alg_create_instance();
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    ael_message_t msg = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001, 40000,
                                     eAEL_EVENT_CLI_CONNECT, 7, 3);

    CHECK_C(alg_process_msg(NULL, &msg) != eAEL_OK);
    CHECK_C(alg_process_msg(h, NULL) != eAEL_OK);

    ael_hndl *pAEL = ael_create_instance(eAEL_ORIGIN_AUL, 0, 0, 0, 0, 0);
    CHECK_C(pAEL != NULL);
    if (pAEL) {
        CHECK_C(alg_process_all(NULL, pAEL) < 0);
        ael_destroy_instance(&pAEL);
    }
    CHECK_C(alg_process_all(h, NULL) < 0);

    CHECK_EQUAL_C_ULONG(0, alg_n_groups(NULL));
    CHECK_EQUAL_C_ULONG(0, alg_group_size(NULL, eAEL_ORIGIN_AUL, 7));
    CHECK_EQUAL_C_ULONG(0, alg_completed(NULL, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CLI_CONNECT, 0));
    CHECK_C(!alg_completed_all(NULL, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT,
                               0));
    CHECK_C(!alg_completed_any(NULL, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT,
                               0));
    const aoc_connection_t *c = aoc_connection_create_ip("127.0.0.1", 40000);
    CHECK_C(c != NULL);
    CHECK_C(!alg_has_member(NULL, eAEL_ORIGIN_AUL, 7, eAEL_EVENT_CLI_CONNECT, 0,
                            0, c));
    aoc_connection_destroy(&c);

    alg_destroy_instance(&h);
    CHECK_C(h == NULL);
}

// Tracker cap: each (event, payload id_version) is one tracker and a group
// keeps at most ALG_MAX_TRACKERS of them. The connect takes one; the first
// event past the cap is dropped (process still succeeds, the event is simply
// untracked) while every earlier version stays queryable and "latest"
// resolves to the newest tracked version, not the dropped one.
TEST_C(tracking, tracker_cap) {
    alg_hndl *h = alg_create_instance();
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }

    ael_message_t c = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001, 40000,
                                   eAEL_EVENT_CLI_CONNECT, 7, 2);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &c));

    // Versions 1..ALG_MAX_TRACKERS-1 fill the remaining trackers
    for (int64_t v = 1; v < ALG_MAX_TRACKERS; v++) {
        ael_message_t m = alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001, 40000,
                                       eAEL_EVENT_CHECKPOINT_START, v, 2);
        CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &m));
    }

    // The last version that fit is tracked; the next one is dropped
    CHECK_EQUAL_C_ULONG(1, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CHECKPOINT_START,
                                         ALG_MAX_TRACKERS - 1));
    ael_message_t over =
        alg_test_msg(eAEL_ORIGIN_AUL, 7, 0, 0x7f000001, 40000,
                     eAEL_EVENT_CHECKPOINT_START, ALG_MAX_TRACKERS, 2);
    CHECK_EQUAL_C_INT(eAEL_OK, alg_process_msg(h, &over));
    CHECK_EQUAL_C_ULONG(0, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CHECKPOINT_START,
                                         ALG_MAX_TRACKERS));

    // "Latest" resolves to the newest tracked version, not the dropped one
    CHECK_EQUAL_C_ULONG(1, alg_completed(h, eAEL_ORIGIN_AUL, 7,
                                         eAEL_EVENT_CHECKPOINT_START, -1));

    alg_destroy_instance(&h);
}