/**
 * @file ael_recv.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author DeepSeek-V4.1-Flash
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AURORA External Logger packet receive path.
 * @version 0.1
 * @date Created: 2026-10-27
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#define AEL_INTERNAL
#include "ael/ael.h"
#include "log.h"

#include <arpa/inet.h>
#include <assert.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>

/**
 * @brief Decode a validated wire packet into a caller-facing message
 *
 * Packet contents are untrusted: the source can be any host on the network and
 * the CRC only protects integrity, so the string fields are force terminated
 * before they are handed out.
 */
static void _ael_decode(const ael_packet_t *pPacket,
                        const struct sockaddr_in *pFrom, ael_message_t *pMsg) {
    assert(pPacket != NULL);
    assert(pFrom != NULL);
    assert(pMsg != NULL);

    memset(pMsg, 0, sizeof(ael_message_t));

    pMsg->rank = pPacket->rank;
    pMsg->group_id = pPacket->group_id;
    pMsg->origin = (eAEL_origin) pPacket->origin;
    pMsg->timestamp_ns = pPacket->timestamp;
    pMsg->event = pPacket->event;
    pMsg->crc = pPacket->crc;

    pMsg->from_ip = ntohl(pFrom->sin_addr.s_addr);
    pMsg->from_port = ntohs(pFrom->sin_port);

    pMsg->payload = pPacket->payload;
    memcpy(pMsg->event_message, pPacket->event_message, AEL_EVENT_MSG_LEN);
    pMsg->payload.name[AEL_NAME_LEN - 1] = '\0';
    pMsg->event_message[AEL_EVENT_MSG_LEN - 1] = '\0';
}

/**
 * @brief Wait for the socket to become readable.
 *
 * Shares the poll semantics of the receive path: timeout, interruption, and
 * socket errors are translated to eAEL_error codes.
 */
static eAEL_error _ael_poll_readable(ael_hndl *pHndl, int timeout_ms) {
    assert(pHndl != NULL);

    struct pollfd pfd = {
        .fd = pHndl->socket.fd,
        .events = POLLIN,
    };
    int poll_status = poll(&pfd, 1, timeout_ms);
    if (poll_status == 0) {
        return eAEL_ERR_TIMEOUT;
    }
    if (poll_status < 0) {
        if (errno == EINTR) {
            return eAEL_ERR_INTR;
        }
        log_error("AEL poll failed: %s", strerror(errno));
        return eAEL_ERR_RECV | eAEL_ERR_FATAL;
    }
    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
        log_error("AEL poll reported socket error 0x%x",
                  (unsigned) pfd.revents);
        return eAEL_ERR_RECV | eAEL_ERR_FATAL;
    }
    if (!(pfd.revents & POLLIN)) {
        log_info("AEL recv: no data available");
        return eAEL_ERR_TIMEOUT;
    }

    return eAEL_OK;
}

eAEL_error ael_recv_size(ael_hndl *pHndl, size_t *pAvailable_msgs) {
    if (!pHndl || !pAvailable_msgs) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }
    *pAvailable_msgs = 0;

    if (pHndl->socket.fd < 0) {
        log_error("AEL recv: closed socket");
        return eAEL_ERR_SOCKET | eAEL_ERR_FATAL;
    }

    int bytes = 0;
    if (ioctl(pHndl->socket.fd, FIONREAD, &bytes) < 0) {
        log_warn("AEL recv size: FIONREAD failed: %s", strerror(errno));
        return eAEL_ERR_RECV | eAEL_ERR_FATAL;
    }

    if (bytes > 0) {
        *pAvailable_msgs = (size_t) bytes / sizeof(ael_packet_t);
        /* Linux only reports the head datagram, so a pending partial or
         * single datagram still counts as one message. */
        if (*pAvailable_msgs == 0) {
            *pAvailable_msgs = 1;
        }
    }

    return eAEL_OK;
}

eAEL_error ael_recv_wait(ael_hndl *pHndl, int timeout_ms) {
    if (!pHndl) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }
    if (pHndl->socket.fd < 0) {
        log_error("AEL recv: closed socket");
        return eAEL_ERR_SOCKET | eAEL_ERR_FATAL;
    }

    return _ael_poll_readable(pHndl, timeout_ms);
}

eAEL_error ael_recv_message(ael_hndl *pHndl, ael_message_t *pMsg) {
    if (!pHndl || !pMsg) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }
    if (pHndl->socket.fd < 0) {
        log_error("AEL recv: closed socket");
        return eAEL_ERR_SOCKET | eAEL_ERR_FATAL;
    }

    /* Non-blocking check: only decode when a datagram is already pending.
     * MSG_DONTWAIT below: a concurrent receiver could drain the datagram
     * between poll and recv, and EAGAIN maps to TIMEOUT instead of blocking. */
    eAEL_error status = _ael_poll_readable(pHndl, 0);
    if (status != eAEL_OK) {
        return status;
    }

    ael_packet_t packet;
    struct sockaddr_in from;
    socklen_t from_len = sizeof(from);

    ssize_t rx_bytes = recvfrom(pHndl->socket.fd, &packet, sizeof(packet),
                                MSG_TRUNC | MSG_DONTWAIT,
                                (struct sockaddr *) &from, &from_len);
    if (rx_bytes < 0) {
        if (errno == EINTR) {
            log_debug("AEL recv: interrupted");
            return eAEL_ERR_INTR;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return eAEL_ERR_TIMEOUT;
        }
        log_error("AEL recvfrom failed: %s", strerror(errno));
        return eAEL_ERR_RECV | eAEL_ERR_FATAL;
    }
    if ((size_t) rx_bytes != sizeof(ael_packet_t)) {
        log_warn("Discarded AEL datagram with invalid size: %zd (expected %zu)",
                 rx_bytes, sizeof(ael_packet_t));
        return eAEL_ERR_SIZE;
    }
    /* Compute and compare CRC inline. */
    uint32_t computed = _ael_packet_crc(&packet);
    if (computed != packet.crc) {
        log_warn("Discarded AEL packet with invalid CRC (computed 0x%08x, "
                 "stored 0x%08x)",
                 computed, packet.crc);
        return eAEL_ERR_CRC;
    }
    if ((unsigned) packet.event >= (unsigned) eAEL_N_EVENT) {
        log_warn("Discarded AEL packet with invalid event code %d",
                 (int) packet.event);
        return eAEL_ERR_EVENT;
    }
    if ((unsigned) packet.origin >= (unsigned) eAEL_N_ORIGIN) {
        log_warn("Discarded AEL packet with invalid origin code %d",
                 (int) packet.origin);
        return eAEL_ERR_ORIGIN;
    }

    _ael_decode(&packet, &from, pMsg);

    return eAEL_OK;
}
