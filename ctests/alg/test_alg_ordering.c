/**
 * @file test_alg_ordering.c
 * @author Connor Leung (https://github.com/connor-leung)
 * @author Claude Opus 5.5 (claude-opus-5-5) Claude Code
 * @brief ALG arrival-order correctness tests. AEL is UDP with no ordering,
 *        ACK or retry, so ALG must give the same answer for any arrival
 *        order of the same datagrams. Each test builds the datagrams of a
 *        realistic job (AUL ranks on one host, one ARE connection per rank,
 *        the failure injection wrapper's FAIL group, and a relaunch after a
 *        crash), delivers them in many seeded random orders (optionally
 *        with duplicates), and checks the final group state. Failures report
 *        the permutation seed and the first condition that did not hold, so
 *        a failing order can be replayed. Payloads follow the AEL payload
 *        initializers: connect and disconnect carry (group ID, group size),
 *        failure carries (exit code, group size), and the FIW is its own
 *        FAIL group of size 1 (utilities/fiw on fiw-poc).
 * @version 0.2
 * @date Created: 2026-12-15
 * @modified Last Modified: 2026-12-15
 *
 * @copyright Copyright (c) 2026
 */

#include "alg/alg.h"

#include <CppUTest/TestHarness_c.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * Scenario parameters
 * ------------------------------------------------------------------------- */

// Permutations tried per randomized test; fixed seeds, so runs are repeatable
#define ORD_N_PERMS 200
#define ORD_MAX_MSGS 1024

#define ORD_GID 42
#define ORD_RANKS 4

// Sender addresses, host order. Both are loopback: ALG reverse-resolves each
// sender IP (aoc_connection_create_ip -> getnameinfo), and an address missing
// from /etc/hosts turns every datagram into a DNS query, which makes the test
// slow and dependent on the network. Members stay distinct by port.
#define ORD_HOST_IP 0x7F000001u // stands in for dummy02 (AUL ranks, FIW)
#define ORD_BF_IP 0x7F000001u   // stands in for dummy02bf2 (ARE)

// Source ports: every launch opens new sockets, so a relaunched rank is a new
// member (same rank, new endpoint)
#define ORD_AUL_PORT(launch, rank)                                             \
    ((uint16_t) (40000 + 1000 * (launch) + (rank)))
#define ORD_ARE_PORT(launch, rank)                                             \
    ((uint16_t) (50000 + 1000 * (launch) + (rank)))
#define ORD_FIW_PORT 45000

// The FIW's own group size and the exit code its failure event reports
#define ORD_FIW_SIZE 1
#define ORD_FIW_EXIT_CODE 1

static const int64_t ord_versions[] = {200, 400, 600};
#define ORD_N_VERSIONS (sizeof(ord_versions) / sizeof(ord_versions[0]))
#define ORD_N_REGIONS 2

/* ---------------------------------------------------------------------------
 * Message list and deterministic shuffling
 * ------------------------------------------------------------------------- */

typedef struct {
    ael_message_t msgs[ORD_MAX_MSGS];
    size_t n;
} ord_list_t;

// What one launch of the job sends
typedef struct {
    int launch;            // 0 = first launch, 1 = relaunch after the crash
    size_t first_ckpt;     // index into ord_versions of the first checkpoint
    size_t n_ckpts;        // number of checkpoints this launch completes
    int64_t restore;       // restored version, or -1 for no restore
    bool disconnect;       // the launch finishes and disconnects
} ord_launch_t;

// One watched (origin, event, id) query
typedef struct {
    eAEL_origin origin;
    eAEL_event event;
    int64_t id;
} ord_watch_t;

static void ord_add(ord_list_t *pList, eAEL_origin origin, uint64_t rank,
                    uint32_t ip, uint16_t port, eAEL_event event,
                    int64_t id_version, uint64_t size) {
    if (pList->n >= ORD_MAX_MSGS) {
        FAIL_TEXT_C("ord_list_t full; raise ORD_MAX_MSGS");
        return;
    }
    ael_message_t *pMsg = &pList->msgs[pList->n++];
    memset(pMsg, 0, sizeof(*pMsg));
    pMsg->origin = origin;
    pMsg->group_id = ORD_GID;
    pMsg->rank = rank;
    pMsg->from_ip = ip;
    pMsg->from_port = port;
    pMsg->event = event;
    pMsg->payload.id_version = id_version;
    pMsg->payload.size = size;
}

// Every datagram one launch sends: per AUL rank and per ARE connection
static void ord_add_launch(ord_list_t *pList, const ord_launch_t *pL) {
    for (uint64_t r = 0; r < ORD_RANKS; r++) {
        uint16_t aul = ORD_AUL_PORT(pL->launch, r);
        uint16_t are = ORD_ARE_PORT(pL->launch, r);

        // Connect and disconnect payloads: (group ID, group size)
        ord_add(pList, eAEL_ORIGIN_AUL, r, ORD_HOST_IP, aul,
                eAEL_EVENT_CLI_CONNECT, ORD_GID, ORD_RANKS);
        // Every ARE instance reports rank 0; the endpoint tells them apart
        ord_add(pList, eAEL_ORIGIN_ARE, 0, ORD_BF_IP, are,
                eAEL_EVENT_CLI_CONNECT, ORD_GID, ORD_RANKS);

        for (int64_t region = 0; region < ORD_N_REGIONS; region++) {
            ord_add(pList, eAEL_ORIGIN_AUL, r, ORD_HOST_IP, aul,
                    eAEL_EVENT_REGION_ADD, region, 0);
        }

        if (pL->restore >= 0) {
            ord_add(pList, eAEL_ORIGIN_AUL, r, ORD_HOST_IP, aul,
                    eAEL_EVENT_RESTORE_START, pL->restore, 0);
            ord_add(pList, eAEL_ORIGIN_AUL, r, ORD_HOST_IP, aul,
                    eAEL_EVENT_RESTORE_END, pL->restore, 0);
        }

        for (size_t c = 0; c < pL->n_ckpts; c++) {
            int64_t v = ord_versions[pL->first_ckpt + c];
            ord_add(pList, eAEL_ORIGIN_AUL, r, ORD_HOST_IP, aul,
                    eAEL_EVENT_CHECKPOINT_START, v, 0);
            ord_add(pList, eAEL_ORIGIN_AUL, r, ORD_HOST_IP, aul,
                    eAEL_EVENT_CHECKPOINT_END, v, 0);
            ord_add(pList, eAEL_ORIGIN_ARE, 0, ORD_BF_IP, are,
                    eAEL_EVENT_CHECKPOINT_START, v, 0);
            ord_add(pList, eAEL_ORIGIN_ARE, 0, ORD_BF_IP, are,
                    eAEL_EVENT_CHECKPOINT_END, v, 0);
        }

        if (pL->disconnect) {
            ord_add(pList, eAEL_ORIGIN_AUL, r, ORD_HOST_IP, aul,
                    eAEL_EVENT_CLI_DISCONNECT, ORD_GID, ORD_RANKS);
            ord_add(pList, eAEL_ORIGIN_ARE, 0, ORD_BF_IP, are,
                    eAEL_EVENT_CLI_DISCONNECT, ORD_GID, ORD_RANKS);
        }
    }
}

// The failure injection wrapper (fiw_injection_wait): connects before the job
// starts, then either reports the failure it injects or, when the watched
// event never arrives before its timeout, disconnects without crashing
static void ord_add_fiw(ord_list_t *pList, bool fired) {
    ord_add(pList, eAEL_ORIGIN_FAIL, 0, ORD_HOST_IP, ORD_FIW_PORT,
            eAEL_EVENT_CLI_CONNECT, ORD_GID, ORD_FIW_SIZE);
    if (fired) {
        ord_add(pList, eAEL_ORIGIN_FAIL, 0, ORD_HOST_IP, ORD_FIW_PORT,
                eAEL_EVENT_CLI_FAILURE, ORD_FIW_EXIT_CODE, ORD_FIW_SIZE);
    } else {
        ord_add(pList, eAEL_ORIGIN_FAIL, 0, ORD_HOST_IP, ORD_FIW_PORT,
                eAEL_EVENT_CLI_DISCONNECT, ORD_GID, ORD_FIW_SIZE);
    }
}

// xorshift64*: small, deterministic, identical on every platform
static uint64_t ord_rand(uint64_t *pState) {
    uint64_t x = *pState;
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    *pState = x;
    return x * 0x2545F4914F6CDD1DULL;
}

static uint64_t ord_seed(uint64_t perm) {
    return 0x9E3779B97F4A7C15ULL * (perm + 1);
}

// Fisher-Yates shuffle of pList->msgs[from, from + count)
static void ord_shuffle(ord_list_t *pList, size_t from, size_t count,
                        uint64_t *pState) {
    for (size_t i = count; i > 1; i--) {
        size_t j = (size_t) (ord_rand(pState) % i);
        ael_message_t tmp = pList->msgs[from + i - 1];
        pList->msgs[from + i - 1] = pList->msgs[from + j];
        pList->msgs[from + j] = tmp;
    }
}

// Append 0-2 extra copies of every datagram (UDP may duplicate)
static void ord_duplicate(ord_list_t *pList, uint64_t *pState) {
    size_t n = pList->n;
    for (size_t i = 0; i < n; i++) {
        uint64_t copies = ord_rand(pState) % 3;
        for (uint64_t c = 0; c < copies && pList->n < ORD_MAX_MSGS; c++) {
            pList->msgs[pList->n++] = pList->msgs[i];
        }
    }
}

static bool ord_same_sender(const ael_message_t *pA, const ael_message_t *pB) {
    return pA->origin == pB->origin && pA->from_ip == pB->from_ip &&
           pA->from_port == pB->from_port;
}

// Random interleaving of pList->msgs[from, from + count) that keeps each
// sender's own datagrams in the order they were sent (the usual behaviour of
// one socket over one LAN hop): pick a random pending datagram, then emit the
// earliest pending datagram of the same sender
static void ord_interleave(ord_list_t *pList, size_t from, size_t count,
                           uint64_t *pState) {
    static ael_message_t out[ORD_MAX_MSGS];
    static bool taken[ORD_MAX_MSGS];
    memset(taken, 0, sizeof(taken));
    for (size_t k = 0; k < count; k++) {
        size_t pick = (size_t) (ord_rand(pState) % (count - k));
        size_t i = 0;
        for (;; i++) {
            if (!taken[i] && pick-- == 0) {
                break;
            }
        }
        for (size_t j = 0; j < i; j++) {
            if (!taken[j] && ord_same_sender(&pList->msgs[from + j],
                                             &pList->msgs[from + i])) {
                i = j;
                break;
            }
        }
        taken[i] = true;
        out[k] = pList->msgs[from + i];
    }
    memcpy(&pList->msgs[from], out, count * sizeof(out[0]));
}

// How a randomized test reorders datagrams
typedef enum {
    ORD_SHUFFLE,    // any order, a sender's own datagrams included
    ORD_INTERLEAVE, // senders interleaved, each sender's order kept
} ord_mode_t;

static void ord_reorder(ord_list_t *pList, size_t from, size_t count,
                        ord_mode_t mode, uint64_t *pState) {
    if (mode == ORD_SHUFFLE) {
        ord_shuffle(pList, from, count, pState);
    } else {
        ord_interleave(pList, from, count, pState);
    }
}

static bool ord_process(alg_hndl *pHndl, ord_list_t *pList, char *why,
                        size_t why_len) {
    for (size_t i = 0; i < pList->n; i++) {
        eAEL_error err = alg_process_msg(pHndl, &pList->msgs[i]);
        if (err != eAEL_OK) {
            snprintf(why, why_len, "alg_process_msg(#%zu) returned %d", i,
                     (int) err);
            return false;
        }
    }
    return true;
}

/* ---------------------------------------------------------------------------
 * Expected state checks
 * ------------------------------------------------------------------------- */

static bool ord_expect(alg_hndl *pHndl, eAEL_origin origin, eAEL_event event,
                       int64_t id, size_t want, char *why, size_t why_len) {
    size_t got = alg_completed(pHndl, origin, ORD_GID, event, id);
    if (got != want) {
        snprintf(why, why_len,
                 "origin %d event %d id %lld: %zu members, expected %zu",
                 (int) origin, (int) event, (long long) id, got, want);
        return false;
    }
    return true;
}

// The state the harness relies on once every datagram of the given (last)
// launch has arrived
static bool ord_check_launch(alg_hndl *pHndl, const ord_launch_t *pL,
                             char *why, size_t why_len) {
    const size_t n = ORD_RANKS;

    if (alg_group_size(pHndl, eAEL_ORIGIN_AUL, ORD_GID) != n ||
        alg_group_size(pHndl, eAEL_ORIGIN_ARE, ORD_GID) != n) {
        snprintf(why, why_len, "group size AUL %zu ARE %zu, expected %zu",
                 alg_group_size(pHndl, eAEL_ORIGIN_AUL, ORD_GID),
                 alg_group_size(pHndl, eAEL_ORIGIN_ARE, ORD_GID), n);
        return false;
    }

    bool ok =
        ord_expect(pHndl, eAEL_ORIGIN_AUL, eAEL_EVENT_CLI_CONNECT, 0, n, why,
                   why_len) &&
        ord_expect(pHndl, eAEL_ORIGIN_ARE, eAEL_EVENT_CLI_CONNECT, 0, n, why,
                   why_len);

    for (int64_t region = 0; ok && region < ORD_N_REGIONS; region++) {
        ok = ord_expect(pHndl, eAEL_ORIGIN_AUL, eAEL_EVENT_REGION_ADD, region,
                        n, why, why_len);
    }

    if (ok && pL->restore >= 0) {
        ok = ord_expect(pHndl, eAEL_ORIGIN_AUL, eAEL_EVENT_RESTORE_START,
                        pL->restore, n, why, why_len) &&
             ord_expect(pHndl, eAEL_ORIGIN_AUL, eAEL_EVENT_RESTORE_END,
                        pL->restore, n, why, why_len);
    }

    for (size_t c = 0; ok && c < pL->n_ckpts; c++) {
        int64_t v = ord_versions[pL->first_ckpt + c];
        ok = ord_expect(pHndl, eAEL_ORIGIN_AUL, eAEL_EVENT_CHECKPOINT_START, v,
                        n, why, why_len) &&
             ord_expect(pHndl, eAEL_ORIGIN_AUL, eAEL_EVENT_CHECKPOINT_END, v,
                        n, why, why_len) &&
             ord_expect(pHndl, eAEL_ORIGIN_ARE, eAEL_EVENT_CHECKPOINT_END, v,
                        n, why, why_len);
    }

    // Negative payload_id resolves to the latest (largest) version
    if (ok && pL->n_ckpts > 0) {
        ok = ord_expect(pHndl, eAEL_ORIGIN_AUL, eAEL_EVENT_CHECKPOINT_END, -1,
                        n, why, why_len);
        if (ok && !alg_completed_all(pHndl, eAEL_ORIGIN_AUL, ORD_GID,
                                     eAEL_EVENT_CHECKPOINT_END, -1)) {
            snprintf(why, why_len, "completed_all(CHECKPOINT_END, latest) "
                                   "is false");
            ok = false;
        }
    }

    if (ok && pL->disconnect) {
        ok = ord_expect(pHndl, eAEL_ORIGIN_AUL, eAEL_EVENT_CLI_DISCONNECT, 0,
                        n, why, why_len) &&
             ord_expect(pHndl, eAEL_ORIGIN_ARE, eAEL_EVENT_CLI_DISCONNECT, 0,
                        n, why, why_len);
    }
    return ok;
}

/* ---------------------------------------------------------------------------
 * Randomized drivers
 * ------------------------------------------------------------------------- */

// One launch, delivered in ORD_N_PERMS random orders (optionally with
// duplicates); every order must reach the same state
static void ord_single_launch_perms(const ord_launch_t *pL, bool dups,
                                    ord_mode_t mode) {
    static ord_list_t list;
    size_t failures = 0;
    char first[256] = {0};

    for (uint64_t p = 0; p < ORD_N_PERMS; p++) {
        uint64_t state = ord_seed(p);
        list.n = 0;
        ord_add_launch(&list, pL);
        if (dups) {
            ord_duplicate(&list, &state);
        }
        ord_reorder(&list, 0, list.n, mode, &state);

        alg_hndl *h = alg_create_instance();
        CHECK_C(h != NULL);
        if (!h) {
            return;
        }
        char why[200] = {0};
        bool ok = ord_process(h, &list, why, sizeof(why)) &&
                  ord_check_launch(h, pL, why, sizeof(why));
        if (alg_n_groups(h) != 2) {
            snprintf(why, sizeof(why), "%zu groups, expected 2",
                     alg_n_groups(h));
            ok = false;
        }
        alg_destroy_instance(&h);

        if (!ok && failures++ == 0) {
            snprintf(first, sizeof(first), "perm %llu: %s",
                     (unsigned long long) p, why);
        }
    }

    char msg[400];
    snprintf(msg, sizeof(msg), "%zu of %d arrival orders failed; first %s",
             failures, ORD_N_PERMS, first);
    CHECK_EQUAL_C_ULONG_TEXT(0, failures, msg);
}

// The crash/relaunch job: launch 0 (with the FIW) checkpoints, then the node
// crashes; launch 1 restores and runs. The 2 min wait and the reboot keep
// the launches apart in time, so each launch is shuffled on its own and
// launch 0 arrives entirely before launch 1.
static void ord_relaunch_perms(const ord_launch_t *pFirst,
                               const ord_launch_t *pSecond, ord_mode_t mode) {
    static ord_list_t list;
    size_t failures = 0;
    char first[256] = {0};

    for (uint64_t p = 0; p < ORD_N_PERMS; p++) {
        uint64_t state = ord_seed(p);
        list.n = 0;
        ord_add_fiw(&list, true);
        ord_add_launch(&list, pFirst);
        size_t boundary = list.n;
        ord_add_launch(&list, pSecond);
        ord_reorder(&list, 0, boundary, mode, &state);
        ord_reorder(&list, boundary, list.n - boundary, mode, &state);

        alg_hndl *h = alg_create_instance();
        CHECK_C(h != NULL);
        if (!h) {
            return;
        }
        char why[200] = {0};
        bool ok = ord_process(h, &list, why, sizeof(why)) &&
                  ord_check_launch(h, pSecond, why, sizeof(why));
        if (ok && !alg_completed_all(h, eAEL_ORIGIN_FAIL, ORD_GID,
                                     eAEL_EVENT_CLI_FAILURE, 0)) {
            snprintf(why, sizeof(why), "FAIL CLI_FAILURE not complete");
            ok = false;
        }
        alg_destroy_instance(&h);

        if (!ok && failures++ == 0) {
            snprintf(first, sizeof(first), "perm %llu: %s",
                     (unsigned long long) p, why);
        }
    }

    char msg[400];
    snprintf(msg, sizeof(msg), "%zu of %d arrival orders failed; first %s",
             failures, ORD_N_PERMS, first);
    CHECK_EQUAL_C_ULONG_TEXT(0, failures, msg);
}

/* ---------------------------------------------------------------------------
 * Tests: one launch, no run boundary inside the shuffled window
 * ------------------------------------------------------------------------- */

// A launch that is still running (no disconnects): connects, regions and
// three checkpoints in any order give the same counts and latest version
TEST_C(ordering, single_run_permutations) {
    const ord_launch_t launch = {.launch = 0,
                                 .first_ckpt = 0,
                                 .n_ckpts = ORD_N_VERSIONS,
                                 .restore = -1,
                                 .disconnect = false};
    ord_single_launch_perms(&launch, false, ORD_SHUFFLE);
}

// Same, with every datagram duplicated 0-2 times: duplicates never count twice
TEST_C(ordering, single_run_duplicates) {
    const ord_launch_t launch = {.launch = 0,
                                 .first_ckpt = 0,
                                 .n_ckpts = ORD_N_VERSIONS,
                                 .restore = -1,
                                 .disconnect = false};
    ord_single_launch_perms(&launch, true, ORD_SHUFFLE);
}

// While a shuffled launch is delivered, no count ever goes down and no
// completed_all ever turns back to false: a harness wait that has been
// satisfied stays satisfied
TEST_C(ordering, progress_is_monotonic) {
    static ord_list_t list;
    const ord_launch_t launch = {.launch = 0,
                                 .first_ckpt = 0,
                                 .n_ckpts = ORD_N_VERSIONS,
                                 .restore = -1,
                                 .disconnect = false};

    // Watched (origin, event, id) triples
    ord_watch_t watch[2 + ORD_N_REGIONS + 3 * ORD_N_VERSIONS];
    size_t n_watch = 0;
    watch[n_watch++] = (ord_watch_t){eAEL_ORIGIN_AUL,
                                          eAEL_EVENT_CLI_CONNECT, 0};
    watch[n_watch++] = (ord_watch_t){eAEL_ORIGIN_ARE,
                                          eAEL_EVENT_CLI_CONNECT, 0};
    for (int64_t region = 0; region < ORD_N_REGIONS; region++) {
        watch[n_watch++] = (ord_watch_t){eAEL_ORIGIN_AUL,
                                              eAEL_EVENT_REGION_ADD, region};
    }
    for (size_t c = 0; c < ORD_N_VERSIONS; c++) {
        int64_t v = ord_versions[c];
        watch[n_watch++] = (ord_watch_t){eAEL_ORIGIN_AUL,
                                              eAEL_EVENT_CHECKPOINT_START, v};
        watch[n_watch++] = (ord_watch_t){eAEL_ORIGIN_AUL,
                                              eAEL_EVENT_CHECKPOINT_END, v};
        watch[n_watch++] = (ord_watch_t){eAEL_ORIGIN_ARE,
                                              eAEL_EVENT_CHECKPOINT_END, v};
    }

    size_t failures = 0;
    char first[256] = {0};
    for (uint64_t p = 0; p < ORD_N_PERMS; p++) {
        uint64_t state = ord_seed(p);
        list.n = 0;
        ord_add_launch(&list, &launch);
        ord_duplicate(&list, &state);
        ord_shuffle(&list, 0, list.n, &state);

        alg_hndl *h = alg_create_instance();
        CHECK_C(h != NULL);
        if (!h) {
            return;
        }
        size_t prev[sizeof(watch) / sizeof(watch[0])] = {0};
        bool prev_all[sizeof(watch) / sizeof(watch[0])] = {0};
        bool ok = true;
        char why[200] = {0};

        for (size_t i = 0; ok && i < list.n; i++) {
            ok = alg_process_msg(h, &list.msgs[i]) == eAEL_OK;
            for (size_t w = 0; ok && w < n_watch; w++) {
                size_t now = alg_completed(h, watch[w].origin, ORD_GID,
                                           watch[w].event, watch[w].id);
                bool all = alg_completed_all(h, watch[w].origin, ORD_GID,
                                             watch[w].event, watch[w].id);
                if (now < prev[w] || (prev_all[w] && !all)) {
                    snprintf(why, sizeof(why),
                             "after datagram %zu: origin %d event %d id %lld "
                             "went %zu -> %zu (all %d -> %d)",
                             i, (int) watch[w].origin, (int) watch[w].event,
                             (long long) watch[w].id, prev[w], now,
                             prev_all[w], all);
                    ok = false;
                }
                prev[w] = now;
                prev_all[w] = all;
            }
        }
        alg_destroy_instance(&h);

        if (!ok && failures++ == 0) {
            snprintf(first, sizeof(first), "perm %llu: %s",
                     (unsigned long long) p, why);
        }
    }

    char msg[400];
    snprintf(msg, sizeof(msg), "%zu of %d arrival orders failed; first %s",
             failures, ORD_N_PERMS, first);
    CHECK_EQUAL_C_ULONG_TEXT(0, failures, msg);
}

// Every rank's CHECKPOINT_END arrives before any connect, so the group size
// is not known yet: no completion until the first connect teaches the size,
// then the checkpoint is complete at once
TEST_C(ordering, events_before_size_known) {
    alg_hndl *h = alg_create_instance();
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }
    static ord_list_t list;
    list.n = 0;
    for (uint64_t r = 0; r < ORD_RANKS; r++) {
        ord_add(&list, eAEL_ORIGIN_AUL, r, ORD_HOST_IP, ORD_AUL_PORT(0, r),
                eAEL_EVENT_CHECKPOINT_END, 200, 0);
    }
    char why[200] = {0};
    CHECK_C(ord_process(h, &list, why, sizeof(why)));

    CHECK_EQUAL_C_ULONG(ORD_RANKS, alg_completed(h, eAEL_ORIGIN_AUL, ORD_GID,
                                                 eAEL_EVENT_CHECKPOINT_END,
                                                 200));
    CHECK_C(!alg_completed_all(h, eAEL_ORIGIN_AUL, ORD_GID,
                               eAEL_EVENT_CHECKPOINT_END, 200));

    list.n = 0;
    ord_add(&list, eAEL_ORIGIN_AUL, 2, ORD_HOST_IP, ORD_AUL_PORT(0, 2),
            eAEL_EVENT_CLI_CONNECT, ORD_GID, ORD_RANKS);
    CHECK_C(ord_process(h, &list, why, sizeof(why)));

    CHECK_EQUAL_C_ULONG(ORD_RANKS, alg_group_size(h, eAEL_ORIGIN_AUL, ORD_GID));
    CHECK_C(alg_completed_all(h, eAEL_ORIGIN_AUL, ORD_GID,
                              eAEL_EVENT_CHECKPOINT_END, 200));

    alg_destroy_instance(&h);
}

/* ---------------------------------------------------------------------------
 * Tests: run boundaries (disconnects, failures, relaunch)
 * ------------------------------------------------------------------------- */

// A whole launch, disconnects included, in random order. A disconnect can
// overtake another rank's connect; that connect is still part of the same
// run and must not clear it.
TEST_C(ordering, full_run_permutations) {
    const ord_launch_t launch = {.launch = 0,
                                 .first_ckpt = 0,
                                 .n_ckpts = ORD_N_VERSIONS,
                                 .restore = -1,
                                 .disconnect = true};
    ord_single_launch_perms(&launch, false, ORD_SHUFFLE);
}

// Smallest case of the above: rank 0 checkpoints and disconnects before
// rank 3's connect arrives. All four ranks belong to one run.
TEST_C(ordering, late_connect_after_disconnect) {
    alg_hndl *h = alg_create_instance();
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }
    static ord_list_t list;
    list.n = 0;
    for (uint64_t r = 0; r < 3; r++) {
        ord_add(&list, eAEL_ORIGIN_AUL, r, ORD_HOST_IP, ORD_AUL_PORT(0, r),
                eAEL_EVENT_CLI_CONNECT, ORD_GID, ORD_RANKS);
    }
    ord_add(&list, eAEL_ORIGIN_AUL, 0, ORD_HOST_IP, ORD_AUL_PORT(0, 0),
            eAEL_EVENT_CHECKPOINT_END, 200, 0);
    ord_add(&list, eAEL_ORIGIN_AUL, 0, ORD_HOST_IP, ORD_AUL_PORT(0, 0),
            eAEL_EVENT_CLI_DISCONNECT, ORD_GID, ORD_RANKS);
    ord_add(&list, eAEL_ORIGIN_AUL, 3, ORD_HOST_IP, ORD_AUL_PORT(0, 3),
            eAEL_EVENT_CLI_CONNECT, ORD_GID, ORD_RANKS);
    char why[200] = {0};
    CHECK_C(ord_process(h, &list, why, sizeof(why)));

    CHECK_EQUAL_C_ULONG_TEXT(4,
                             alg_completed(h, eAEL_ORIGIN_AUL, ORD_GID,
                                           eAEL_EVENT_CLI_CONNECT, 0),
                             "late connect started a new run");
    CHECK_EQUAL_C_ULONG_TEXT(1,
                             alg_completed(h, eAEL_ORIGIN_AUL, ORD_GID,
                                           eAEL_EVENT_CHECKPOINT_END, 200),
                             "rank 0's checkpoint was cleared");
    CHECK_EQUAL_C_ULONG_TEXT(1,
                             alg_completed(h, eAEL_ORIGIN_AUL, ORD_GID,
                                           eAEL_EVENT_CLI_DISCONNECT, 0),
                             "rank 0's disconnect was cleared");

    alg_destroy_instance(&h);
}

// Smallest relaunch case: after the crashed launch (every rank connected,
// checkpoint 200), one relaunched rank's RESTORE_END arrives before the
// relaunch's first connect. The restore belongs to the new run and must
// still be counted once the new run starts.
TEST_C(ordering, relaunch_event_before_connect) {
    alg_hndl *h = alg_create_instance();
    CHECK_C(h != NULL);
    if (!h) {
        return;
    }
    static ord_list_t list;
    list.n = 0;
    for (uint64_t r = 0; r < ORD_RANKS; r++) {
        ord_add(&list, eAEL_ORIGIN_AUL, r, ORD_HOST_IP, ORD_AUL_PORT(0, r),
                eAEL_EVENT_CLI_CONNECT, ORD_GID, ORD_RANKS);
        ord_add(&list, eAEL_ORIGIN_AUL, r, ORD_HOST_IP, ORD_AUL_PORT(0, r),
                eAEL_EVENT_CHECKPOINT_END, 200, 0);
    }
    // Relaunch: rank 1's restore overtakes every connect
    ord_add(&list, eAEL_ORIGIN_AUL, 1, ORD_HOST_IP, ORD_AUL_PORT(1, 1),
            eAEL_EVENT_RESTORE_END, 200, 0);
    for (uint64_t r = 0; r < ORD_RANKS; r++) {
        ord_add(&list, eAEL_ORIGIN_AUL, r, ORD_HOST_IP, ORD_AUL_PORT(1, r),
                eAEL_EVENT_CLI_CONNECT, ORD_GID, ORD_RANKS);
    }
    for (uint64_t r = 0; r < ORD_RANKS; r++) {
        if (r != 1) {
            ord_add(&list, eAEL_ORIGIN_AUL, r, ORD_HOST_IP, ORD_AUL_PORT(1, r),
                    eAEL_EVENT_RESTORE_END, 200, 0);
        }
    }
    char why[200] = {0};
    CHECK_C(ord_process(h, &list, why, sizeof(why)));

    CHECK_EQUAL_C_ULONG_TEXT(ORD_RANKS,
                             alg_completed(h, eAEL_ORIGIN_AUL, ORD_GID,
                                           eAEL_EVENT_RESTORE_END, 200),
                             "relaunched rank 1's RESTORE_END was cleared");
    CHECK_C_TEXT(alg_completed_all(h, eAEL_ORIGIN_AUL, ORD_GID,
                                   eAEL_EVENT_RESTORE_END, 200),
                 "restore never completes, a harness wait would hang");

    alg_destroy_instance(&h);
}

// The crash/relaunch job the harness runs, without the final disconnects:
// launch 0 checkpoints 200 and crashes (no disconnect), the FIW reports the
// failure, launch 1 restores 200 and checkpoints 400 and 600. Each launch is
// shuffled on its own.
TEST_C(ordering, relaunch_permutations) {
    const ord_launch_t crashed = {.launch = 0,
                                  .first_ckpt = 0,
                                  .n_ckpts = 1,
                                  .restore = -1,
                                  .disconnect = false};
    const ord_launch_t relaunch = {.launch = 1,
                                   .first_ckpt = 1,
                                   .n_ckpts = 2,
                                   .restore = 200,
                                   .disconnect = false};
    ord_relaunch_perms(&crashed, &relaunch, ORD_SHUFFLE);
}

// Same job, with the relaunch running to completion and disconnecting
TEST_C(ordering, relaunch_to_completion_permutations) {
    const ord_launch_t crashed = {.launch = 0,
                                  .first_ckpt = 0,
                                  .n_ckpts = 1,
                                  .restore = -1,
                                  .disconnect = false};
    const ord_launch_t relaunch = {.launch = 1,
                                   .first_ckpt = 1,
                                   .n_ckpts = 2,
                                   .restore = 200,
                                   .disconnect = true};
    ord_relaunch_perms(&crashed, &relaunch, ORD_SHUFFLE);
}

/* ---------------------------------------------------------------------------
 * Tests: each sender's own order kept, senders interleaved at random
 * ------------------------------------------------------------------------- */

// A whole launch with disconnects, each sender in order. A fast rank can
// still finish and disconnect before a slow rank's connect arrives.
TEST_C(ordering, full_run_interleaved) {
    const ord_launch_t launch = {.launch = 0,
                                 .first_ckpt = 0,
                                 .n_ckpts = ORD_N_VERSIONS,
                                 .restore = -1,
                                 .disconnect = true};
    ord_single_launch_perms(&launch, false, ORD_INTERLEAVE);
}

// The crash/relaunch job with each sender in order, up to the relaunch's
// last checkpoint (the waits the harness uses: restore and checkpoint
// completion). Every sender's first relaunch datagram is its connect, so the
// new run starts before any of its events arrive.
TEST_C(ordering, relaunch_interleaved) {
    const ord_launch_t crashed = {.launch = 0,
                                  .first_ckpt = 0,
                                  .n_ckpts = 1,
                                  .restore = -1,
                                  .disconnect = false};
    const ord_launch_t relaunch = {.launch = 1,
                                   .first_ckpt = 1,
                                   .n_ckpts = 2,
                                   .restore = 200,
                                   .disconnect = false};
    ord_relaunch_perms(&crashed, &relaunch, ORD_INTERLEAVE);
}

// Same, with the relaunch disconnecting. One ARE connection can send its
// whole relaunch (connect to disconnect) before another ARE connection's
// connect arrives.
TEST_C(ordering, relaunch_to_completion_interleaved) {
    const ord_launch_t crashed = {.launch = 0,
                                  .first_ckpt = 0,
                                  .n_ckpts = 1,
                                  .restore = -1,
                                  .disconnect = false};
    const ord_launch_t relaunch = {.launch = 1,
                                   .first_ckpt = 1,
                                   .n_ckpts = 2,
                                   .restore = 200,
                                   .disconnect = true};
    ord_relaunch_perms(&crashed, &relaunch, ORD_INTERLEAVE);
}

/* ---------------------------------------------------------------------------
 * Tests: the FIW gives up (timeout, no crash)
 * ------------------------------------------------------------------------- */

// A launch that never reaches the watched checkpoint, so the FIW times out:
// it sends connect then disconnect and no failure. The harness must see the
// FIW group end without a failure and record the run as no_crash, and the
// job's own groups must be unaffected.
static void ord_fiw_timeout_perms(ord_mode_t mode) {
    static ord_list_t list;
    const ord_launch_t launch = {.launch = 0,
                                 .first_ckpt = 0,
                                 .n_ckpts = 0,
                                 .restore = -1,
                                 .disconnect = false};
    size_t failures = 0;
    char first[256] = {0};

    for (uint64_t p = 0; p < ORD_N_PERMS; p++) {
        uint64_t state = ord_seed(p);
        list.n = 0;
        ord_add_fiw(&list, false);
        ord_add_launch(&list, &launch);
        ord_reorder(&list, 0, list.n, mode, &state);

        alg_hndl *h = alg_create_instance();
        CHECK_C(h != NULL);
        if (!h) {
            return;
        }
        char why[200] = {0};
        bool ok = ord_process(h, &list, why, sizeof(why)) &&
                  ord_check_launch(h, &launch, why, sizeof(why));
        if (ok && alg_group_size(h, eAEL_ORIGIN_FAIL, ORD_GID) !=
                      ORD_FIW_SIZE) {
            snprintf(why, sizeof(why), "FAIL group size %zu, expected %d",
                     alg_group_size(h, eAEL_ORIGIN_FAIL, ORD_GID),
                     ORD_FIW_SIZE);
            ok = false;
        }
        if (ok && !alg_completed_all(h, eAEL_ORIGIN_FAIL, ORD_GID,
                                     eAEL_EVENT_CLI_DISCONNECT, 0)) {
            snprintf(why, sizeof(why), "FAIL CLI_DISCONNECT not complete");
            ok = false;
        }
        if (ok && alg_completed_any(h, eAEL_ORIGIN_FAIL, ORD_GID,
                                    eAEL_EVENT_CLI_FAILURE, 0)) {
            snprintf(why, sizeof(why), "FAIL CLI_FAILURE seen on a timeout");
            ok = false;
        }
        if (ok && alg_n_groups(h) != 3) {
            snprintf(why, sizeof(why), "%zu groups, expected 3",
                     alg_n_groups(h));
            ok = false;
        }
        alg_destroy_instance(&h);

        if (!ok && failures++ == 0) {
            snprintf(first, sizeof(first), "perm %llu: %s",
                     (unsigned long long) p, why);
        }
    }

    char msg[400];
    snprintf(msg, sizeof(msg), "%zu of %d arrival orders failed; first %s",
             failures, ORD_N_PERMS, first);
    CHECK_EQUAL_C_ULONG_TEXT(0, failures, msg);
}

// Any order: the FIW's disconnect can overtake its own connect
TEST_C(ordering, fiw_timeout_permutations) {
    ord_fiw_timeout_perms(ORD_SHUFFLE);
}

// The FIW's connect always arrives before its own disconnect
TEST_C(ordering, fiw_timeout_interleaved) {
    ord_fiw_timeout_perms(ORD_INTERLEAVE);
}
