/**
 * @file alg.h
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Connor Leung (https://github.com/connor-leung)
 * @author Claude Opus 5.5 (claude-opus-5-5) Claude Code
 * @author Claude Fable 5.2 (claude-fable-5-2) Claude Code
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief AURORA Log Grouper interface
 * @version 0.6
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 *
 * ALG aggregates AEL messages by group for progress checking. A group is
 * identified by (origin, group_id). A group event is identified by event code
 * plus, for checkpoint, restore, and region events, the payload id_version
 * (checkpoint version or region ID); lifecycle events (connect, failure,
 * disconnect) use one event per group.
 *
 * Each member is counted once per group event, so duplicate datagrams do not
 * advance the count. A member is identified by its rank and sending endpoint
 * (IP and port): the rank alone is not unique, because every ARE instance of a
 * group reports rank 0.
 *
 * A group can run more than once. A connect from a new member starts a new
 * run, and clears the group's events, once the previous run has ended: a
 * member disconnected or failed, or every member had connected.
 *
 * The group size is learned from the payload size field of connect and failure
 * events; a size of 0 there is a sender fault and is logged and ignored. Until
 * a valid size is received, a group can report its first member but never
 * completes.
 *
 * A group keeps at most ALG_MAX_TRACKERS event trackers (a compile-time cap,
 * default 4096); a distinct event past the cap is dropped with a warning
 * instead of growing the group without bound.
 *
 * Errors: ALG is tightly coupled to AEL and has no error enum of its own.
 * An alg_process_msg failure on a message whose origin cannot be unpacked
 * propagates that fatal error instead of tracking a zeroed member identity.
 * alg_process_msg returns the failing eAEL_error code directly;
 * alg_process_all negates one into its ssize_t result so it stays distinct
 * from a processed-message count.
 */

#ifndef _ALG_H_
#define _ALG_H_

#include "ael/ael.h"
#include "aoc/aoc_connection.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

// Maximum number of group trackers active at any time (malloc cap)
#ifndef ALG_MAX_TRACKERS
#define ALG_MAX_TRACKERS 4096
#endif

// True for client lifecycle events (connect, failure, disconnect). ALG
// tracks these unkeyed, one per group; consumers can filter on the same set.
#define ALG_EVENT_IS_LIFECYCLE(event)                                          \
    ((event) == eAEL_EVENT_CLI_CONNECT || (event) == eAEL_EVENT_CLI_FAILURE || \
     (event) == eAEL_EVENT_CLI_DISCONNECT)

#ifdef ALG_INTERNAL

/* One sender of a group event. The rank alone is not unique (every ARE
 * instance reports rank 0), so the sending endpoint is part of the identity */
struct alg_member {
    uint64_t rank;
    uint32_t ip;
    uint16_t port;
};

/* One group level event: (event, key) and the distinct members that sent it */
struct alg_tracker {
    eAEL_event event;
    int64_t key;
    size_t n_members;
    size_t cap_members;
    struct alg_member *members;
};

struct alg_group {
    eAEL_origin origin;
    uint64_t group_id;
    uint64_t size;
    size_t n_trackers;
    size_t cap_trackers;
    struct alg_tracker *trackers;
};

#endif /* ALG_INTERNAL */

struct aurora_log_grouper_hndl
#ifdef ALG_INTERNAL
{
    size_t n_groups;
    size_t cap_groups;
    struct alg_group *groups;
}
#endif
;

typedef struct aurora_log_grouper_hndl alg_hndl;

/**
 * @brief Allocate a zeroed ALG instance.
 *
 * @return Handle, or NULL on allocation failure
 */
extern alg_hndl *alg_create_instance(void);

/**
 * @brief Free an ALG instance; sets the caller's pointer to NULL.
 *
 * Safe to call with a NULL pointer-to-pointer or a NULL handle.
 *
 * @param ppHndl Handle pointer to destroy
 */
extern void alg_destroy_instance(alg_hndl **ppHndl);

/**
 * @brief Number of distinct (origin, group_id) groups tracked.
 *
 * @param pHndl ALG handle
 * @return Group count, or 0 if the handle was NULL
 */
extern size_t alg_n_groups(alg_hndl *pHndl);

/**
 * @brief Number of members of a group.
 *
 * The size is learned from the payload size field of connect and failure
 * events; it is 0 until a valid size has been received.
 *
 * @param pHndl ALG handle
 * @param origin Group origin
 * @param group_id Group ID
 * @return Group size, or 0 if the handle was NULL or the group does not exist
 */
extern size_t alg_group_size(alg_hndl *pHndl, eAEL_origin origin,
                             uint64_t group_id);

/**
 * @brief Number of distinct members of a group that reported a group event.
 *
 * A negative payload_id resolves to the latest (largest) payload id_version
 * recorded for this (group, event_type); it returns 0 when no payload has been
 * recorded for that event. Lifecycle events ignore payload_id.
 *
 * @param pHndl ALG handle
 * @param origin Group origin
 * @param group_id Group ID
 * @param event_type Event code
 * @param payload_id Payload id_version, or negative for the latest recorded
 * @return Distinct member count, or 0 if the handle was NULL, the group does
 *         not exist, or the event has not been seen
 */
extern size_t alg_completed(alg_hndl *pHndl, eAEL_origin origin,
                            uint64_t group_id, eAEL_event event_type,
                            int64_t payload_id);

/**
 * @brief Whether every member of a group completed a group event.
 *
 * False until a valid group size has been learned.
 *
 * @param pHndl ALG handle
 * @param origin Group origin
 * @param group_id Group ID
 * @param event_type Event code
 * @param payload_id Payload id_version, or negative for the latest recorded
 * @return true when all members completed, false on NULL handle, unknown
 *         group, unknown size, or missing event
 */
extern bool alg_completed_all(alg_hndl *pHndl, eAEL_origin origin,
                              uint64_t group_id, eAEL_event event_type,
                              int64_t payload_id);

/**
 * @brief Whether any member of a group completed a group event.
 *
 * @param pHndl ALG handle
 * @param origin Group origin
 * @param group_id Group ID
 * @param event_type Event code
 * @param payload_id Payload id_version, or negative for the latest recorded
 * @return true when at least one member completed, false on NULL handle,
 *         unknown group, or missing event
 */
extern bool alg_completed_any(alg_hndl *pHndl, eAEL_origin origin,
                              uint64_t group_id, eAEL_event event_type,
                              int64_t payload_id);

/**
 * @brief Whether a specific member already completed a group event.
 *
 * A member is identified by rank and sending connection, the same identity
 * the counters use. Lifecycle events ignore payload_id; a negative
 * payload_id resolves to the latest recorded payload id_version.
 *
 * @param pHndl ALG handle
 * @param origin Group origin
 * @param group_id Group ID
 * @param event_type Event code
 * @param payload_id Payload id_version, or negative for the latest recorded
 * @param rank Member rank
 * @param pMember Member sending connection
 * @return true when the member is recorded for the event, false on NULL
 *         handle or member, unknown group, or missing event
 */
extern bool alg_has_member(alg_hndl *pHndl, eAEL_origin origin,
                           uint64_t group_id, eAEL_event event_type,
                           int64_t payload_id, uint64_t rank,
                           const aoc_connection_t *pMember);

/**
 * @brief Process every pending AEL message, updating group counters.
 *
 * Drains the AEL socket with non-blocking receives and processes each decoded
 * message with alg_process_msg. Invalid datagrams (bad size, CRC, event, or
 * origin) are skipped. Does not return until no message is pending.
 *
 * @param pHndl ALG handle
 * @param pAEL AEL handle to drain
 * @return Number of messages processed, or a negated eAEL_error on a fatal
 *         AEL failure
 */
extern ssize_t alg_process_all(alg_hndl *pHndl, ael_hndl *pAEL);

/**
 * @brief Attribute one received message to its group event.
 *
 * The message is read through the public AEL unpack API; only received
 * messages (with source metadata) carry a usable member identity.
 *
 * @param pHndl ALG handle
 * @param pMessage Received message
 * @return eAEL_OK on success, or the failing eAEL_error code on failure
 */
extern eAEL_error alg_process_msg(alg_hndl *pHndl, ael_message_t *pMessage);

#ifdef ALG_INTERNAL

/* Internal helpers shared by the ALG sources (alg.c, alg_track.c) */
struct alg_group *_alg_lookup_group(const alg_hndl *pHndl, eAEL_origin origin,
                                    uint64_t group_id);
struct alg_tracker *_alg_lookup_tracker(const struct alg_group *pGroup,
                                        eAEL_event event, int64_t key);
bool _alg_has_member(const struct alg_tracker *pTracker, uint64_t rank,
                     uint32_t ip, uint16_t port);
eAEL_error _alg_process(alg_hndl *pHndl, eAEL_origin origin, uint64_t rank,
                        uint64_t group_id, eAEL_event event, int64_t payload_id,
                        uint64_t group_size, uint32_t src_ip,
                        uint16_t src_port);

#endif /* ALG_INTERNAL */

#endif /* _ALG_H_ */
