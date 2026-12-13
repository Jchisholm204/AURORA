/**
 * @file alg_track.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Connor Leung (https://github.com/connor-leung)
 * @author Claude Opus 5.5 (claude-opus-5-5) Claude Code
 * @author Claude Fable 5.2 (claude-fable-5-2) Claude Code
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief AURORA Log Grouper group and event tracking internals
 * @version 0.2
 * @date Created: 2026-12-12
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#define ALG_INTERNAL
#include "alg/alg.h"

#include "log.h"

#include <assert.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

/**
 * @brief Whether an event is a client lifecycle event
 *        (connect, failure, or disconnect); these are unkeyed per group
 */
bool _alg_event_is_lifecycle(eAEL_event event) {
    return event == eAEL_EVENT_CLI_CONNECT || event == eAEL_EVENT_CLI_FAILURE ||
           event == eAEL_EVENT_CLI_DISCONNECT;
}

/**
 * @brief Tracker key for an event: lifecycle events use one key per group,
 *        all others are counted per payload id_version
 */
static int64_t _alg_event_key(eAEL_event event, int64_t id_version) {
    return _alg_event_is_lifecycle(event) ? 0 : id_version;
}

/**
 * @brief Ensure room for one more element in a growable array
 */
static bool _alg_grow(void **ppArr, size_t *pCap, size_t count, size_t elem) {
    assert(ppArr != NULL);
    assert(pCap != NULL);

    if (count < *pCap) {
        return true;
    }
    size_t cap = *pCap ? *pCap * 2 : 8;
    void *pNew = realloc(*ppArr, cap * elem);
    if (!pNew) {
        log_error("Bad Alloc??");
        return false;
    }
    *ppArr = pNew;
    *pCap = cap;
    return true;
}

struct alg_group *_alg_lookup_group(const alg_hndl *pHndl, eAEL_origin origin,
                                    uint64_t group_id) {
    assert(pHndl != NULL);
    assert(pHndl->n_groups == 0 || pHndl->groups != NULL);

    for (size_t g = 0; g < pHndl->n_groups; g++) {
        struct alg_group *pGroup = &pHndl->groups[g];
        if (pGroup->origin == origin && pGroup->group_id == group_id) {
            return pGroup;
        }
    }
    return NULL;
}

struct alg_tracker *_alg_lookup_tracker(const struct alg_group *pGroup,
                                        eAEL_event event, int64_t key) {
    assert(pGroup != NULL);
    assert(pGroup->n_trackers == 0 || pGroup->trackers != NULL);

    for (size_t t = 0; t < pGroup->n_trackers; t++) {
        struct alg_tracker *pTracker = &pGroup->trackers[t];
        if (pTracker->event == event && pTracker->key == key) {
            return pTracker;
        }
    }
    return NULL;
}

/**
 * @brief Find a group, appending an empty one if it does not exist
 */
static struct alg_group *_alg_find_group(alg_hndl *pHndl, eAEL_origin origin,
                                         uint64_t group_id) {
    assert(pHndl != NULL);

    struct alg_group *pGroup = _alg_lookup_group(pHndl, origin, group_id);
    if (pGroup) {
        return pGroup;
    }

    if (!_alg_grow((void **) &pHndl->groups, &pHndl->cap_groups,
                   pHndl->n_groups, sizeof(*pHndl->groups))) {
        return NULL;
    }
    assert(pHndl->groups != NULL);
    pGroup = &pHndl->groups[pHndl->n_groups++];
    memset(pGroup, 0, sizeof(*pGroup));
    pGroup->origin = origin;
    pGroup->group_id = group_id;
    return pGroup;
}

/**
 * @brief Find a group event tracker, appending an empty one if it does not
 *        exist
 */
static struct alg_tracker *_alg_find_tracker(struct alg_group *pGroup,
                                             eAEL_event event, int64_t key) {
    assert(pGroup != NULL);

    struct alg_tracker *pTracker = _alg_lookup_tracker(pGroup, event, key);
    if (pTracker) {
        return pTracker;
    }

    /* Cap reached: the caller tells this from an alloc failure by
     * n_trackers and drops the event */
    if (pGroup->n_trackers >= ALG_MAX_TRACKERS) {
        return NULL;
    }

    if (!_alg_grow((void **) &pGroup->trackers, &pGroup->cap_trackers,
                   pGroup->n_trackers, sizeof(*pGroup->trackers))) {
        return NULL;
    }
    assert(pGroup->trackers != NULL);
    pTracker = &pGroup->trackers[pGroup->n_trackers++];
    memset(pTracker, 0, sizeof(*pTracker));
    pTracker->event = event;
    pTracker->key = key;
    return pTracker;
}

bool _alg_has_member(const struct alg_tracker *pTracker, uint64_t rank,
                     uint32_t ip, uint16_t port) {
    if (!pTracker) {
        return false;
    }
    assert(pTracker->n_members == 0 || pTracker->members != NULL);

    for (size_t m = 0; m < pTracker->n_members; m++) {
        const struct alg_member *pMember = &pTracker->members[m];
        if (pMember->rank == rank && pMember->ip == ip &&
            pMember->port == port) {
            return true;
        }
    }
    return false;
}

/**
 * @brief Whether a connect event starts a new run of its group
 *
 * True when the sender is new to the current run and that run has already
 * ended: a member disconnected or failed, or every member had connected.
 */
static bool _alg_starts_new_run(const struct alg_group *pGroup,
                                eAEL_event event, uint64_t rank, uint32_t ip,
                                uint16_t port) {
    assert(pGroup != NULL);

    if (event != eAEL_EVENT_CLI_CONNECT) {
        return false;
    }

    const struct alg_tracker *pConnect =
        _alg_lookup_tracker(pGroup, eAEL_EVENT_CLI_CONNECT, 0);
    if (_alg_has_member(pConnect, rank, ip, port)) {
        return false;
    }
    if (pConnect && pGroup->size > 0 &&
        pConnect->n_members >= pGroup->size) {
        return true;
    }

    const struct alg_tracker *pEnd =
        _alg_lookup_tracker(pGroup, eAEL_EVENT_CLI_DISCONNECT, 0);
    if (pEnd && pEnd->n_members > 0) {
        return true;
    }
    pEnd = _alg_lookup_tracker(pGroup, eAEL_EVENT_CLI_FAILURE, 0);
    return pEnd && pEnd->n_members > 0;
}

/**
 * @brief Drop every group event of a group so a new run counts from zero;
 *        the group identity and size are kept
 */
static void _alg_reset_group(struct alg_group *pGroup) {
    assert(pGroup != NULL);
    assert(pGroup->n_trackers == 0 || pGroup->trackers != NULL);

    for (size_t t = 0; t < pGroup->n_trackers; t++) {
        free(pGroup->trackers[t].members);
        pGroup->trackers[t].members = NULL;
    }
    pGroup->n_trackers = 0;
}

/**
 * @brief Attribute one group event to its group; the shared core of
 *        alg_process_msg and alg_process_all
 */
eAEL_error _alg_process(alg_hndl *pHndl, eAEL_origin origin, uint64_t rank,
                        uint64_t group_id, eAEL_event event,
                        int64_t payload_id, uint64_t group_size,
                        uint32_t src_ip, uint16_t src_port) {
    assert(pHndl != NULL);

    struct alg_group *pGroup = _alg_find_group(pHndl, origin, group_id);
    if (!pGroup) {
        return eAEL_ERR_FATAL;
    }

    if (_alg_starts_new_run(pGroup, event, rank, src_ip, src_port)) {
        log_debug("Group origin %d id %" PRIu64 " new run (rank %" PRIu64 ")",
                  (int) pGroup->origin, pGroup->group_id, rank);
        _alg_reset_group(pGroup);
    }

    /* Connect and failure payloads carry the group size; 0 is a sender fault */
    if (event == eAEL_EVENT_CLI_CONNECT ||
        event == eAEL_EVENT_CLI_FAILURE) {
        if (group_size == 0) {
            log_warn("Group origin %d id %" PRIu64 " event %d with size 0 "
                     "(rank %" PRIu64 ")",
                     (int) pGroup->origin, pGroup->group_id, (int) event,
                     rank);
        } else if (group_size != pGroup->size) {
            if (pGroup->size != 0) {
                log_warn("Group origin %d id %" PRIu64 " size changed %" PRIu64
                         " -> %" PRIu64 " (rank %" PRIu64 ")",
                         (int) pGroup->origin, pGroup->group_id, pGroup->size,
                         group_size, rank);
            }
            pGroup->size = group_size;
        }
    }

    int64_t key = _alg_event_key(event, payload_id);

    struct alg_tracker *pTracker = _alg_find_tracker(pGroup, event, key);
    if (!pTracker) {
        if (pGroup->n_trackers >= ALG_MAX_TRACKERS) {
            log_warn("Group origin %d id %" PRIu64 " at tracker cap %d, "
                     "dropped event %d key %" PRId64 " (rank %" PRIu64 ")",
                     (int) pGroup->origin, pGroup->group_id, ALG_MAX_TRACKERS,
                     (int) event, key, rank);
            return eAEL_OK;
        }
        return eAEL_ERR_FATAL;
    }

    if (_alg_has_member(pTracker, rank, src_ip, src_port)) {
        return eAEL_OK;
    }

    if (!_alg_grow((void **) &pTracker->members, &pTracker->cap_members,
                   pTracker->n_members, sizeof(*pTracker->members))) {
        return eAEL_ERR_FATAL;
    }
    assert(pTracker->members != NULL);
    pTracker->members[pTracker->n_members++] = (struct alg_member){
        .rank = rank,
        .ip = src_ip,
        .port = src_port,
    };
    return eAEL_OK;
}