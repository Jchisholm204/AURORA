/**
 * @file ael_message.h
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author DeepSeek-V4.1-Flash OpenCode Free
 * @author qwen 3.5 9b
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AEL message object: opaque event record and its build/unpack API.
 * @version 0.1
 * @date Created: 2026-12-12
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#ifndef _AEL_MESSAGE_H_
#define _AEL_MESSAGE_H_

#include "ael_packet.h"
#include "aoc/aoc_connection.h"

#include <stddef.h>
#include <stdint.h>

/* Opaque storage of ael_message_t: the wire layout (identical to the
 * internal ael_packet_t), receive-only metadata (from_ip, from_port), and
 * tail padding. Calculated from the message and payload definitions; must
 * stay at least as large as the internal layout visible under AEL_INTERNAL. */
#define AEL_MESSAGE_LEN                                                        \
    (5 * sizeof(uint64_t) + sizeof(ael_payload_t) + AEL_EVENT_MSG_LEN)

/**
 * @brief Public event message object.
 *
 * The first 128 bytes form the wire layout, identical to the internal packet
 * layout (ael_packet_t); this region is what ael_send_message transmits. The
 * remaining bytes are receive-only metadata (source of the datagram), filled
 * in by ael_recv_message and never transmitted.
 *
 * Members are internal: the struct is a union of the implementation fields
 * (visible only when AEL_INTERNAL is defined) and an opaque placeholder, so
 * external code can allocate the object on the stack or heap but must use
 * the ael_message_* API to fill and read it.
 *
 * The event code and payload are filled by the ael_message_init_* payload
 * functions; a message built with only ael_message_init has no valid payload.
 *
 * Heap messages returned by ael_message_create are released with free().
 */
struct aurora_external_logger_message {
    union {
#ifdef AEL_INTERNAL
        struct {
            uint64_t rank;
            uint64_t group_id;
            uint64_t timestamp_ns;
            // enum aurora_external_logger_event_e
            eAEL_event event;
            // enum aurora_external_logger_origin_e
            eAEL_origin origin;
            uint32_t crc;
            ael_payload_t payload;
            char event_message[AEL_EVENT_MSG_LEN];

            /* Receive-only: source of the datagram, never transmitted */
            uint32_t from_ip;
            uint16_t from_port;
        };
#endif
        char __reserved[AEL_MESSAGE_LEN];
    };
};

typedef struct aurora_external_logger_message ael_message_t;

#ifdef AEL_INTERNAL
_Static_assert(sizeof(ael_message_t) == AEL_MESSAGE_LEN,
               "message storage must match AEL_MESSAGE_LEN");
#endif

/**
 * @brief Create a heap message object with origin details and no payload.
 *
 * Allocates the message, then fills it with ael_message_init. Set the event
 * code and payload with one of the ael_message_init_* payload functions
 * before sending. Release with free().
 *
 * @param origin Origin type tagged on the message
 * @param rank Rank of the originating process
 * @param group_id Group identifier of the origin
 * @param event_message Optional message string copied into the message
 * @return Message object, or NULL on allocation or argument failure
 */
extern ael_message_t *ael_message_create(eAEL_origin origin, uint64_t rank,
                                         uint64_t group_id,
                                         const char *event_message);

/**
 * @brief Fill a message object with origin details.
 *
 * Zeroes the message, stamps the current time, and copies the origin fields
 * and event message. The event code and payload are set by the
 * ael_message_init_* payload functions.
 *
 * @param pMsg Message storage (stack or heap allocated)
 * @param origin Origin type tagged on the message
 * @param rank Rank of the originating process
 * @param group_id Group identifier of the origin
 * @param event_message Optional message string copied into the message
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_message_init(ael_message_t *pMsg, eAEL_origin origin,
                                   uint64_t rank, uint64_t group_id,
                                   const char *event_message);

/**
 * @brief Fill the CLI event payload (connect or disconnect).
 *
 * Both events store the message's group ID in the version field and
 * group_size in the size field.
 *
 * @param pMsg Message storage (stack or heap allocated)
 * @param event eAEL_EVENT_CLI_CONNECT or eAEL_EVENT_CLI_DISCONNECT
 * @param group_size Number of ranks in the group (caller requires at least 1
 *                   for connect)
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_message_init_cli(ael_message_t *pMsg, eAEL_event event,
                                       uint64_t group_size);

/**
 * @brief Fill the failure event payload. Always sets the failure event code.
 *
 * The exit code is stored in the version field, group_size in the size field,
 * and reason in the payload name.
 *
 * @param pMsg Message storage (stack or heap allocated)
 * @param exit_code Failure exit code
 * @param reason Optional failure reason copied into the payload
 * @param group_size Number of ranks within the failing group
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_message_init_failure(ael_message_t *pMsg,
                                           int64_t exit_code,
                                           const char *reason,
                                           int64_t group_size);

/**
 * @brief Fill the checkpoint or restore event payload.
 *
 * The version is stored in the version field, n_regions in the size field,
 * and name in the payload name.
 *
 * @param pMsg Message storage (stack or heap allocated)
 * @param event One of eAEL_EVENT_CHECKPOINT_START, eAEL_EVENT_CHECKPOINT_END,
 *              eAEL_EVENT_RESTORE_START, or eAEL_EVENT_RESTORE_END
 * @param version Checkpoint version
 * @param n_regions Number of regions in the checkpoint
 * @param name Optional checkpoint name copied into the payload
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_message_init_checkpoint(ael_message_t *pMsg,
                                              eAEL_event event, int64_t version,
                                              size_t n_regions,
                                              const char *name);

/**
 * @brief Fill the region event payload.
 *
 * The region ID is stored in the version field, size in the size field, and
 * name in the payload name.
 *
 * @param pMsg Message storage (stack or heap allocated)
 * @param event eAEL_EVENT_REGION_ADD or eAEL_EVENT_REGION_REMOVE
 * @param id Region identifier
 * @param size Region size in bytes
 * @param name Optional region name copied into the payload
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_message_init_region(ael_message_t *pMsg, eAEL_event event,
                                          int64_t id, size_t size,
                                          const char *name);

/**
 * @brief Compute and store the message CRC.
 *
 * Validates the event and origin codes, then applies the wire CRC over the
 * message. Idempotent: ael_send_message finalizes internally, so callers may
 * finalize or rely on the send to do it.
 *
 * @param pMsg Message storage (stack or heap allocated)
 * @return eAEL_OK, or an eAEL_error code if the message is malformed
 */
extern eAEL_error ael_message_finalize(ael_message_t *pMsg);

/**
 * @brief Unpack the origin details of a received message.
 *
 * Any output parameter may be NULL to skip it.
 *
 * @param pMsg Received message
 * @param origin Output: origin type, may be NULL
 * @param event_type Output: event code, may be NULL
 * @param rank Output: origin rank, may be NULL
 * @param group_id Output: origin group ID, may be NULL
 * @param pTimestamp Output: send timestamp in nanoseconds, may be NULL
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_message_unpack(ael_message_t *pMsg, eAEL_origin *origin,
                                     eAEL_event *event_type, uint64_t *rank,
                                     uint64_t *group_id, uint64_t *pTimestamp);

/**
 * @brief Unpack the datagram source of a received message as a connection.
 *
 * Creates an AOC connection from the receive metadata: an unset or loopback
 * source yields a "localhost" connection. The connection is heap allocated;
 * release it with aoc_connection_destroy. *ppConnection is NULL on failure.
 *
 * @param pMsg Received message
 * @param ppConnection Output: source connection, freed by the caller
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_message_unpack_origin(
    ael_message_t *pMsg, const aoc_connection_t **ppConnection);

/**
 * @brief Get the message string of a received message.
 *
 * @param pMsg Received message
 * @return Read-only pointer to the event message (do not free), or NULL if
 *         pMsg is NULL
 */
extern const char *ael_message_unpack_string(ael_message_t *pMsg);

/**
 * @brief Unpack the CLI event payload of a received message.
 *
 * Any output parameter may be NULL to skip it.
 *
 * @param pMsg Received message with a CLI event code
 * @param event Output: event code, may be NULL
 * @param group_size Output: group size from the size field, may be NULL
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_message_unpack_cli(ael_message_t *pMsg, eAEL_event *event,
                                         uint64_t *group_size);

/**
 * @brief Unpack the failure event payload of a received message.
 *
 * Any output parameter may be NULL to skip it.
 *
 * @param pMsg Received message with a failure event code
 * @param exit_code Output: failure exit code, may be NULL
 * @param reason Output: failure reason (do not free), may be NULL
 * @param group_size Output: ranks within the failing group, may be NULL
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_message_unpack_failure(ael_message_t *pMsg,
                                             int64_t *exit_code,
                                             const char **reason,
                                             int64_t *group_size);

/**
 * @brief Unpack the checkpoint or restore event payload of a received
 * message.
 *
 * Any output parameter may be NULL to skip it.
 *
 * @param pMsg Received message with a checkpoint/restore event code
 * @param event Output: event code, may be NULL
 * @param version Output: checkpoint version, may be NULL
 * @param n_regions Output: number of regions, may be NULL
 * @param name Output: checkpoint name (do not free), may be NULL
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_message_unpack_checkpoint(ael_message_t *pMsg,
                                                eAEL_event *event,
                                                int64_t *version,
                                                size_t *n_regions,
                                                const char **name);

/**
 * @brief Unpack the region event payload of a received message.
 *
 * Any output parameter may be NULL to skip it.
 *
 * @param pMsg Received message with a region event code
 * @param event Output: event code, may be NULL
 * @param id Output: region identifier, may be NULL
 * @param size Output: region size, may be NULL
 * @param name Output: region name (do not free), may be NULL
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_message_unpack_region(ael_message_t *pMsg,
                                            eAEL_event *event, int64_t *id,
                                            size_t *size, const char **name);

#endif
