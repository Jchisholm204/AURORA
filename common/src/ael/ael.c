/**
 * @file ael.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author DeepSeek-V4.1-Flash OpenCode Free
 * @author qwen 3.5 9b
 * @author Qwen4-35B-A3B OpenCode Free
 * @author Qwen4-35B-A3B-GGUF OpenCode Free
 * @brief AURORA External Logger endpoint implementation.
 * @version 0.2
 * @date Created: 2026-10-26
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#define AEL_INTERNAL
#include "ael/ael.h"

#include "log.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

ael_hndl *ael_create_instance(eAEL_origin origin, uint64_t rank,
                              uint64_t group_id, uint64_t group_size,
                              uint16_t local_port, size_t max_recipients) {
    if ((unsigned) origin >= (unsigned) eAEL_N_ORIGIN) {
        log_error("AEL: invalid origin code %d", (int) origin);
        return NULL;
    }
    /* Reject a count whose peer calloc would overflow count*size: the
     * overflow is an ASan abort, and only glibc luck makes plain calloc
     * return NULL for it */
    if (max_recipients > SIZE_MAX / sizeof(struct sockaddr_in)) {
        log_error("AEL: max_recipients %zu too large", max_recipients);
        return NULL;
    }

    ael_hndl *pHndl = calloc(1, sizeof(ael_hndl));
    if (!pHndl) {
        log_error("Bad Alloc??");
        return NULL;
    }

    pHndl->rank = rank;
    pHndl->group_id = group_id;
    pHndl->group_size = group_size;
    pHndl->origin = origin;
    pHndl->n_send_peers = max_recipients;
    pHndl->recipient_count = 0;
    pHndl->socket.fd = -1;
    pHndl->socket.port = local_port;

    if (max_recipients > 0) {
        pHndl->send_peers = calloc(max_recipients, sizeof(struct sockaddr_in));
        if (!pHndl->send_peers) {
            log_error("Bad Alloc??");
            ael_destroy_instance(&pHndl);
            return NULL;
        }

        memset(pHndl->send_peers, 0,
               max_recipients * sizeof(struct sockaddr_in));
    }

    pHndl->socket.fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (pHndl->socket.fd < 0) {
        log_error("Failed to create AEL UDP socket: %s", strerror(errno));
        ael_destroy_instance(&pHndl);
        return NULL;
    }

    int opt = 1;
    if (setsockopt(pHndl->socket.fd, SOL_SOCKET, SO_REUSEADDR, &opt,
                   sizeof(int)) < 0) {
        log_warn("Failed to set SO_REUSEADDR: %s", strerror(errno));
    }

    struct sockaddr_in local = {
        .sin_family = AF_INET,
        .sin_port = htons(local_port),
        .sin_addr = {.s_addr = htonl(INADDR_ANY)},
    };
    if (bind(pHndl->socket.fd, (struct sockaddr *) &local,
             sizeof(struct sockaddr_in)) < 0) {
        log_error("Failed to bind AEL UDP port %u: %s", (unsigned) local_port,
                  strerror(errno));
        ael_destroy_instance(&pHndl);
        return NULL;
    }

    return pHndl;
}

eAEL_error ael_add_recipient(ael_hndl *pHndl,
                             const aoc_connection_t *pConnection) {
    if (!pHndl || !pConnection) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }

    uint16_t port = aoc_connection_get_port(pConnection);
    if (port == 0) {
        log_error("Invalid AEL peer port");
        return eAEL_ERR_IP | eAEL_ERR_FATAL;
    }

    const char *ip = aoc_connection_get_ip(pConnection);
    if (!ip) {
        log_error("Invalid AEL peer IP");
        return eAEL_ERR_IP | eAEL_ERR_FATAL;
    }

    if (pHndl->recipient_count >= pHndl->n_send_peers) {
        log_error("Max recipients limit reached");
        return eAEL_ERR_COUNT | eAEL_ERR_FATAL;
    }

    log_debug("Adding Peer %s:%d", ip, port);

    struct sockaddr_in addr = {.sin_family = AF_INET};
    int rc = inet_pton(AF_INET, ip, &addr.sin_addr);
    if (rc != 1) {
        log_error("Invalid AEL peer IP '%s'", ip);
        return eAEL_ERR_IP | eAEL_ERR_FATAL;
    }

    // Send peers should always be allocated if the recipient count is >= 0
    if (!pHndl->send_peers) {
        log_fatal("Bad Alloc??");
        return eAEL_ERR_FATAL;
    }

    addr.sin_port = htons(port);
    pHndl->send_peers[pHndl->recipient_count++] = addr;

    return eAEL_OK;
}

void ael_destroy_instance(ael_hndl **ppHndl) {
    if (!ppHndl) {
        log_error("NULL Parameter");
        return;
    }
    ael_hndl *pHndl = *ppHndl;
    if (!pHndl) {
        log_error("NULL Parameter");
        return;
    }

    if (pHndl->socket.fd >= 0) {
        if (close(pHndl->socket.fd) != 0) {
            log_error("Failed to close AEL UDP socket: %s", strerror(errno));
        }
        pHndl->socket.fd = -1;
    }
    if (pHndl->send_peers) {
        free(pHndl->send_peers);
        pHndl->send_peers = NULL;
    }

    free(pHndl);
    *ppHndl = NULL;
}
