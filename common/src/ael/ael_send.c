/**
 * @file ael_send.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author DeepSeek-V4.1-Flash OpenCode Free
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AURORA External Logger packet send path.
 * @version 0.1
 * @date Created: 2026-10-27
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#define AEL_INTERNAL
#include "ael/ael.h"
#include "log.h"

#include <assert.h>
#include <errno.h>
#include <string.h>
#include <sys/socket.h>

static eAEL_error _ael_send(ael_hndl *pHndl, ael_packet_t *pPacket) {
    assert(pHndl != NULL);
    assert(pPacket != NULL);

    if (pHndl->socket.fd < 0) {
        log_debug("AEL send: closed socket");
        return eAEL_ERR_SOCKET | eAEL_ERR_FATAL;
    }
    if (pHndl->recipient_count == 0 || !pHndl->send_peers) {
        log_debug("AEL send: no send peers configured");
        return eAEL_ERR_SEND | eAEL_ERR_FATAL;
    }

    _ael_packet_finalize(pPacket);

    eAEL_error status = eAEL_OK;
    for (size_t i = 0; i < pHndl->recipient_count; i++) {
        const struct sockaddr_in *pPeer = &pHndl->send_peers[i];
        ssize_t tx_bytes =
            sendto(pHndl->socket.fd, pPacket, sizeof(ael_packet_t), 0,
                   (const struct sockaddr *) pPeer, sizeof(struct sockaddr_in));

        if (tx_bytes < 0) {
            log_warn("AEL sendto peer %zu failed: %s", i, strerror(errno));
            if (status == eAEL_OK) {
                status = eAEL_ERR_SEND;
            }
            continue;
        }
        if ((size_t) tx_bytes != sizeof(ael_packet_t)) {
            log_warn("AEL short send to peer %zu: %zd of %zu bytes", i,
                      tx_bytes, sizeof(ael_packet_t));
            if (status == eAEL_OK) {
                status = eAEL_ERR_SIZE;
            }
        }
    }

    return status;
}

eAEL_error ael_send_message(ael_hndl *pHndl, ael_message_t *pMsg) {
    if (!pHndl || !pMsg) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }

    eAEL_error status = ael_message_finalize(pMsg);
    if (status != eAEL_OK) {
        return status;
    }

    /* The wire region is the first 128 bytes of the message; the internal
     * packet layout is identical, so copy it out for transmission. */
    ael_packet_t packet;
    memcpy(&packet, pMsg, sizeof(ael_packet_t));

    return _ael_send(pHndl, &packet);
}

eAEL_error ael_send_connect(ael_hndl *pHndl, const char *event_message) {
    if (!pHndl) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }

    ael_message_t msg;
    eAEL_error status = ael_message_init(&msg, pHndl->origin, pHndl->rank,
                                         pHndl->group_id, event_message);
    if (status != eAEL_OK) {
        return status;
    }
    status =
        ael_message_init_cli(&msg, eAEL_EVENT_CLI_CONNECT, pHndl->group_size);
    if (status != eAEL_OK) {
        return status;
    }

    return ael_send_message(pHndl, &msg);
}

eAEL_error ael_send_failure(ael_hndl *pHndl, int64_t exit_code,
                            const char *reason, const char *event_message) {
    if (!pHndl) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }

    ael_message_t msg;
    eAEL_error status = ael_message_init(&msg, pHndl->origin, pHndl->rank,
                                         pHndl->group_id, event_message);
    if (status != eAEL_OK) {
        return status;
    }
    status = ael_message_init_failure(&msg, exit_code, reason,
                                      (int64_t) pHndl->group_size);
    if (status != eAEL_OK) {
        return status;
    }

    return ael_send_message(pHndl, &msg);
}

eAEL_error ael_send_disconnect(ael_hndl *pHndl, const char *event_message) {
    if (!pHndl) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }

    ael_message_t msg;
    eAEL_error status = ael_message_init(&msg, pHndl->origin, pHndl->rank,
                                         pHndl->group_id, event_message);
    if (status != eAEL_OK) {
        return status;
    }
    status = ael_message_init_cli(&msg, eAEL_EVENT_CLI_DISCONNECT,
                                  pHndl->group_size);
    if (status != eAEL_OK) {
        return status;
    }

    return ael_send_message(pHndl, &msg);
}

eAEL_error ael_send_checkpoint(ael_hndl *pHndl, eAEL_event id, int64_t version,
                               uint64_t n_regions, const char *name,
                               const char *event_message) {
    if (!pHndl) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }

    ael_message_t msg;
    eAEL_error status = ael_message_init(&msg, pHndl->origin, pHndl->rank,
                                         pHndl->group_id, event_message);
    if (status != eAEL_OK) {
        return status;
    }
    status = ael_message_init_checkpoint(&msg, id, version,
                                         (size_t) n_regions, name);
    if (status != eAEL_OK) {
        return status;
    }

    return ael_send_message(pHndl, &msg);
}

eAEL_error ael_send_region(ael_hndl *pHndl, eAEL_event id, int64_t region_id,
                           uint64_t size, const char *name,
                           const char *event_message) {
    if (!pHndl) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }

    ael_message_t msg;
    eAEL_error status = ael_message_init(&msg, pHndl->origin, pHndl->rank,
                                         pHndl->group_id, event_message);
    if (status != eAEL_OK) {
        return status;
    }
    status =
        ael_message_init_region(&msg, id, region_id, (size_t) size, name);
    if (status != eAEL_OK) {
        return status;
    }

    return ael_send_message(pHndl, &msg);
}
