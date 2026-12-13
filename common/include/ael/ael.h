/**
 * @file ael.h
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author DeepSeek-V4.1-Flash OpenCode Free
 * @author qwen 3.5 9b
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AURORA External Logger interface
 * @version 0.2
 * @date Created: 2026-10-26
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#ifndef _AEL_AEL_H_
#define _AEL_AEL_H_

#include "ael_message.h"
#include "ael_packet.h"

#include "aoc/aoc_connection.h"

#include <stddef.h>
#include <stdint.h>

#ifdef AEL_INTERNAL
#include <arpa/inet.h>
#include <netinet/in.h>
#endif

#ifndef BIT
#define BIT(x) ((1) << (x))
#endif

struct aurora_external_logger_hndl
#ifdef AEL_INTERNAL
{
    uint64_t rank;
    uint64_t group_id;
    uint64_t group_size;
    eAEL_origin origin;

    size_t n_send_peers;
    size_t recipient_count;
    struct sockaddr_in *send_peers;

    struct aurora_external_logger_socket {
        int fd;
        uint16_t port;
    } socket;
}
#endif
;

typedef struct aurora_external_logger_hndl ael_hndl;

/**
 * @brief Allocate an AEL handle, open its UDP socket, and bind it locally.
 *
 * @param origin Tagged on all packets, set to caller location
 * @param rank Rank of the local process
 * @param group_id Group identifier (use 0 for server-only implementations)
 * @param group_size Number of members in the group (use 0 for server-only)
 * @param local_port Local UDP port in host byte order
 * @param max_recipients Maximum number of recipients that can be added
 * @return Handle, or NULL on allocation or socket setup failure
 */
extern ael_hndl *ael_create_instance(eAEL_origin origin, uint64_t rank,
                                     uint64_t group_id, uint64_t group_size,
                                     uint16_t local_port,
                                     size_t max_recipients);

/**
 * @brief Close the socket and free the handle.
 *
 * @param ppHndl Handle pointer to destroy; set to NULL
 */
extern void ael_destroy_instance(ael_hndl **ppHndl);

/**
 * @brief Add a recipient peer for outbound packet delivery.
 *
 * Recipients cannot be removed and duplicates are not checked.
 *
 * @param pHndl AEL handle
 * @param pConnection Recipient endpoint (IP and port from the connection)
 * @return eAEL_OK on success, or an eAEL_error code on failure
 */
extern eAEL_error ael_add_recipient(ael_hndl *pHndl,
                                    const aoc_connection_t *pConnection);

/**
 * @brief Send a caller-built message object to all configured recipients.
 *
 * The message is finalized (CRC applied) before transmission.
 *
 * @param pHndl AEL handle
 * @param pMsg Message object, built with ael_message_create/ael_message_init
 *             plus a payload initializer
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_send_message(ael_hndl *pHndl, ael_message_t *pMsg);

/**
 * @brief Send a client connect event.
 *
 * The payload contains the group ID in the version field and the group size
 * in the size field (from handle initialization).
 *
 * @param pHndl AEL handle
 * @param event_message Optional message copied into the packet
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_send_connect(ael_hndl *pHndl, const char *event_message);

/**
 * @brief Send a client failure event.
 *
 * The payload contains the exit code in the version field, group size
 * (from handle initialization) in the size field, and an optional reason
 * string.
 *
 * @param pHndl AEL handle
 * @param exit_code Failure exit code to store in payload
 * @param reason Optional failure reason copied into the payload
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_send_failure(ael_hndl *pHndl, int64_t exit_code,
                                   const char *reason,
                                   const char *event_message);

/**
 * @brief Send a client disconnect event.
 *
 * The payload contains the group ID in the version field and the group size
 * in the size field (from handle initialization), matching connect.
 *
 * @param pHndl AEL handle
 * @param event_message Optional message copied into the packet
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_send_disconnect(ael_hndl *pHndl,
                                      const char *event_message);

/**
 * @brief Send a checkpoint or restore event.
 *
 * @param pHndl AEL handle
 * @param id Event code; one of eAEL_EVENT_CHECKPOINT_START,
 *           eAEL_EVENT_CHECKPOINT_END, eAEL_EVENT_RESTORE_START, or
 *           eAEL_EVENT_RESTORE_END
 * @param version Checkpoint version
 * @param n_regions Number of regions in the checkpoint
 * @param name Optional checkpoint name copied into the payload
 * @param event_message Optional message copied into the packet
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_send_checkpoint(ael_hndl *pHndl, eAEL_event id,
                                      int64_t version, uint64_t n_regions,
                                      const char *name,
                                      const char *event_message);

/**
 * @brief Send a region event.
 *
 * @param pHndl AEL handle
 * @param id Event code; one of eAEL_EVENT_REGION_ADD or
 *           eAEL_EVENT_REGION_REMOVE
 * @param region_id Region identifier
 * @param size Region size in bytes
 * @param name Optional region name copied into the payload
 * @param event_message Optional message copied into the packet
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_send_region(ael_hndl *pHndl, eAEL_event id,
                                  int64_t region_id, uint64_t size,
                                  const char *name, const char *event_message);

/**
 * @brief Report how many datagrams are queued on the socket.
 *
 * Backed by the socket pending-byte count (FIONREAD), which on Linux reflects
 * only the head datagram. This is not a perfect mechanism: treat the result
 * as a rough underestimate, usable for batch event processing. Re-check after
 * each receive to drain the queue.
 *
 * @param pHndl AEL handle
 * @param pAvailable_msgs Output: number of pending messages
 * @return eAEL_OK, or an eAEL_error code
 */
extern eAEL_error ael_recv_size(ael_hndl *pHndl, size_t *pAvailable_msgs);

/**
 * @brief Wait for a datagram to arrive.
 *
 * @param pHndl AEL handle
 * @param timeout_ms Timeout in milliseconds: negative blocks indefinitely,
 *                    zero polls without blocking,
 *                    positive waits up to the given time
 * @return eAEL_OK when a datagram is pending, eAEL_ERR_TIMEOUT when the
 *         timeout expires first, or an eAEL_error code
 */
extern eAEL_error ael_recv_wait(ael_hndl *pHndl, int timeout_ms);

/**
 * @brief Receive and decode one pending AEL message from any sender.
 *
 * The datagram size, CRC, and event code are validated before the record is
 * decoded. *pMsg is only written when eAEL_OK is returned; on any other return
 * it is left untouched.
 *
 * @param pHndl AEL handle
 * @param pMsg Decoded message output
 * @return eAEL_OK, eAEL_ERR_TIMEOUT if no datagram is pending, or an
 *         eAEL_error code
 */
extern eAEL_error ael_recv_message(ael_hndl *pHndl, ael_message_t *pMsg);

#endif