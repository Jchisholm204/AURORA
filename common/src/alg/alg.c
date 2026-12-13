/**
 * @file alg.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Connor Leung (https://github.com/connor-leung)
 * @author Claude Opus 5.5 (claude-opus-5-5) Claude Code
 * @author Claude Fable 5.2 (claude-fable-5-2) Claude Code
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief AURORA Log Grouper public API: instance, queries, and message
 *        processing
 * @version 0.6
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#define ALG_INTERNAL
#include "alg/alg.h"

#include "aoc/aoc_connection.h"
#include "log.h"

#include <arpa/inet.h>
#include <assert.h>
#include <stdlib.h>

/**
 * @brief The member endpoint numbers a connection stores
 *
 * The ip string is converted to a host order number, the form the member
 * records use; a connection without an ip yields 0.
 */
static void _alg_endpoint(const aoc_connection_t *pConnection, uint32_t *pIp,
                          uint16_t *pPort) {
    assert(pConnection != NULL);
    *pIp = 0;
    *pPort = aoc_connection_get_port(pConnection);
    const char *ip_str = aoc_connection_get_ip(pConnection);
    if (ip_str) {
        (void) inet_pton(AF_INET, ip_str, pIp);
        *pIp = ntohl(*pIp);
    }
}

/**
 * @brief Resolve a query payload_id to a tracker key
 *
 * Lifecycle events always key on 0 and ignore the payload_id. A negative
 * payload_id resolves to the largest id_version recorded for the event.
 * Returns false when there is no key to resolve to (negative payload_id but
 * the event has never been seen).
 */
static bool _alg_resolve_key(const struct alg_group *pGroup, eAEL_event event,
                             int64_t payload_id, int64_t *pKey) {
    assert(pGroup != NULL);
    assert(pKey != NULL);

    if (ALG_EVENT_IS_LIFECYCLE(event)) {
        *pKey = 0;
        return true;
    }
    if (payload_id >= 0) {
        *pKey = payload_id;
        return true;
    }

    bool found = false;
    int64_t latest = 0;
    for (size_t t = 0; t < pGroup->n_trackers; t++) {
        const struct alg_tracker *pTracker = &pGroup->trackers[t];
        if (pTracker->event == event && (!found || pTracker->key > latest)) {
            latest = pTracker->key;
            found = true;
        }
    }
    if (!found) {
        return false;
    }
    *pKey = latest;
    return true;
}

/**
 * @brief Distinct member count of a resolved group event; 0 when the event
 *        has not been seen
 */
static size_t _alg_count_members(const struct alg_group *pGroup,
                                 eAEL_event event, int64_t payload_id) {
    assert(pGroup != NULL);

    int64_t key;
    if (!_alg_resolve_key(pGroup, event, payload_id, &key)) {
        return 0;
    }
    const struct alg_tracker *pTracker =
        _alg_lookup_tracker(pGroup, event, key);
    return pTracker ? pTracker->n_members : 0;
}

alg_hndl *alg_create_instance(void) {
    alg_hndl *pHndl = calloc(1, sizeof(alg_hndl));
    if (!pHndl) {
        log_error("Bad Alloc??");
    }
    return pHndl;
}

void alg_destroy_instance(alg_hndl **ppHndl) {
    if (!ppHndl || !*ppHndl) {
        return;
    }
    alg_hndl *pHndl = *ppHndl;
    for (size_t g = 0; g < pHndl->n_groups; g++) {
        struct alg_group *pGroup = &pHndl->groups[g];
        for (size_t t = 0; t < pGroup->n_trackers; t++) {
            free(pGroup->trackers[t].members);
        }
        free(pGroup->trackers);
    }
    free(pHndl->groups);
    free(pHndl);
    *ppHndl = NULL;
}

size_t alg_n_groups(alg_hndl *pHndl) {
    if (!pHndl) {
        log_error("NULL Parameter");
        return 0;
    }
    return pHndl->n_groups;
}

size_t alg_group_size(alg_hndl *pHndl, eAEL_origin origin, uint64_t group_id) {
    if (!pHndl) {
        log_error("NULL Parameter");
        return 0;
    }

    const struct alg_group *pGroup = _alg_lookup_group(pHndl, origin, group_id);
    return pGroup ? pGroup->size : 0;
}

size_t alg_completed(alg_hndl *pHndl, eAEL_origin origin, uint64_t group_id,
                     eAEL_event event_type, int64_t payload_id) {
    if (!pHndl) {
        log_error("NULL Parameter");
        return 0;
    }

    const struct alg_group *pGroup = _alg_lookup_group(pHndl, origin, group_id);
    if (!pGroup) {
        return 0;
    }
    return _alg_count_members(pGroup, event_type, payload_id);
}

bool alg_completed_all(alg_hndl *pHndl, eAEL_origin origin, uint64_t group_id,
                       eAEL_event event_type, int64_t payload_id) {
    if (!pHndl) {
        log_error("NULL Parameter");
        return false;
    }

    const struct alg_group *pGroup = _alg_lookup_group(pHndl, origin, group_id);
    if (!pGroup || pGroup->size == 0) {
        return false;
    }
    return _alg_count_members(pGroup, event_type, payload_id) >= pGroup->size;
}

bool alg_completed_any(alg_hndl *pHndl, eAEL_origin origin, uint64_t group_id,
                       eAEL_event event_type, int64_t payload_id) {
    if (!pHndl) {
        log_error("NULL Parameter");
        return false;
    }

    const struct alg_group *pGroup = _alg_lookup_group(pHndl, origin, group_id);
    if (!pGroup) {
        return false;
    }
    return _alg_count_members(pGroup, event_type, payload_id) > 0;
}

bool alg_has_member(alg_hndl *pHndl, eAEL_origin origin, uint64_t group_id,
                    eAEL_event event_type, int64_t payload_id, uint64_t rank,
                    const aoc_connection_t *pMember) {
    if (!pHndl || !pMember) {
        log_error("NULL Parameter");
        return false;
    }

    const struct alg_group *pGroup = _alg_lookup_group(pHndl, origin, group_id);
    if (!pGroup) {
        return false;
    }

    int64_t key;
    if (!_alg_resolve_key(pGroup, event_type, payload_id, &key)) {
        return false;
    }
    const struct alg_tracker *pTracker =
        _alg_lookup_tracker(pGroup, event_type, key);

    uint32_t ip;
    uint16_t port;
    _alg_endpoint(pMember, &ip, &port);
    return _alg_has_member(pTracker, rank, ip, port);
}

ssize_t alg_process_all(alg_hndl *pHndl, ael_hndl *pAEL) {
    if (!pHndl || !pAEL) {
        log_error("NULL Parameter");
        return (ssize_t) (-eAEL_ERR_NULL);
    }

    size_t count = 0;
    for (;;) {
        ael_message_t msg;
        eAEL_error status = ael_recv_message(pAEL, &msg);
        if (status == eAEL_OK) {
            eAEL_error rc = alg_process_msg(pHndl, &msg);
            if (rc != eAEL_OK) {
                // Negated into the ssize_t result so it stays distinct
                // from a processed-message count
                return -(ssize_t) rc;
            }
            count++;
            continue;
        }
        if (status == eAEL_ERR_TIMEOUT) {
            return (ssize_t) count;
        }
        if (status == eAEL_ERR_INTR) {
            continue;
        }
        if (status &
            (eAEL_ERR_SIZE | eAEL_ERR_CRC | eAEL_ERR_EVENT | eAEL_ERR_ORIGIN)) {
            continue;
        }
        log_error("AEL Error: %d", (int) status);
        return -(ssize_t) status;
    }
}

eAEL_error alg_process_msg(alg_hndl *pHndl, ael_message_t *pMessage) {
    if (!pHndl || !pMessage) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL;
    }

    eAEL_origin origin;
    eAEL_event event;
    uint64_t rank;
    uint64_t group_id;
    if (ael_message_unpack(pMessage, &origin, &event, &rank, &group_id, NULL) !=
        eAEL_OK) {
        return eAEL_ERR_NULL;
    }

    /* Pull the two payload fields ALG tracks out of the event-specific
     * payload: the group size of connect and failure, the checkpoint
     * version or region id of keyed events */
    uint64_t group_size = 0;
    int64_t payload_id = 0;
    switch (event) {
    case eAEL_EVENT_CLI_CONNECT:
    case eAEL_EVENT_CLI_DISCONNECT:
        (void) ael_message_unpack_cli(pMessage, NULL, &group_size);
        break;
    case eAEL_EVENT_CLI_FAILURE: {
        int64_t size = 0;
        (void) ael_message_unpack_failure(pMessage, NULL, NULL, &size);
        group_size = (uint64_t) size;
        break;
    }
    case eAEL_EVENT_CHECKPOINT_START:
    case eAEL_EVENT_CHECKPOINT_END:
    case eAEL_EVENT_RESTORE_START:
    case eAEL_EVENT_RESTORE_END:
        (void) ael_message_unpack_checkpoint(pMessage, NULL, &payload_id, NULL,
                                             NULL);
        break;
    case eAEL_EVENT_REGION_ADD:
    case eAEL_EVENT_REGION_REMOVE:
        (void) ael_message_unpack_region(pMessage, NULL, &payload_id, NULL,
                                         NULL);
        break;
    default:
        log_error("AEL unknown event %d", (int) event);
        return eAEL_ERR_EVENT;
    }

    /* Member identity is the datagram source endpoint (rank alone is not
     * unique); keep the ip as a host order number, as stored. An origin
     * failure is fatal: a zeroed endpoint would conflate senders and could
     * fake a completed group */
    uint32_t src_ip = 0;
    uint16_t src_port = 0;
    const aoc_connection_t *pSource = NULL;
    eAEL_error origin_rc = ael_message_unpack_origin(pMessage, &pSource);
    if (origin_rc != eAEL_OK) {
        return origin_rc;
    }
    _alg_endpoint(pSource, &src_ip, &src_port);
    aoc_connection_destroy(&pSource);

    return _alg_process(pHndl, origin, rank, group_id, event, payload_id,
                        group_size, src_ip, src_port);
}