/**
 * @file aoc_connection.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AOC connection object implementation: hostname/IPv4 creation,
 *        destruction, and data retrieval
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#define AOC_INTERNAL

#include "aoc/aoc_connection.h"

#include "log.h"

#include <arpa/inet.h>
#include <malloc.h>
#include <netdb.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>

const aoc_connection_t *aoc_connection_create_hostname(const char *hostname,
                                                       uint16_t port) {
    if (!hostname || hostname[0] == '\0') {
        log_error("NULL Parameter");
        return NULL;
    }

    if (strlen(hostname) >= AOC_HOSTNAME_LEN) {
        // The store below truncates; DNS names (RFC 1035) never reach this
        log_warn("Hostname exceeds %d characters, truncating",
                 AOC_HOSTNAME_LEN - 1);
    }

    // getaddrinfo is the thread-safe replacement for gethostbyname; IPv4
    // only, matching the stored address family
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    struct addrinfo *res = NULL;
    int err = getaddrinfo(hostname, NULL, &hints, &res);
    if (err != 0 || !res || !res->ai_addr) {
        log_warn("Hostname %s not found: %s", hostname, gai_strerror(err));
        if (res) {
            freeaddrinfo(res);
        }
        return NULL;
    }

    aoc_connection_t *pConnection = calloc(1, sizeof(*pConnection));
    if (!pConnection) {
        // ERROR: Bad Alloc??
        log_error("Bad Alloc??");
        freeaddrinfo(res);
        return NULL;
    }

    (void) inet_ntop(AF_INET, &((struct sockaddr_in *) res->ai_addr)->sin_addr,
                     pConnection->ip, sizeof(pConnection->ip));
    (void) snprintf(pConnection->hostname, sizeof(pConnection->hostname), "%s",
                    hostname);
    pConnection->port = port;

    freeaddrinfo(res);
    return pConnection;
}

const aoc_connection_t *aoc_connection_create_ip(const char *ip,
                                                 uint16_t port) {
    if (!ip || ip[0] == '\0') {
        log_error("NULL Parameter");
        return NULL;
    }

    struct in_addr in_addr;
    if (inet_pton(AF_INET, ip, &in_addr) != 1) {
        log_warn("Invalid IPv4 address: %s", ip);
        return NULL;
    }

    aoc_connection_t *pConnection = calloc(1, sizeof(*pConnection));
    if (!pConnection) {
        // ERROR: Bad Alloc??
        log_error("Bad Alloc??");
        return NULL;
    }

    (void) snprintf(pConnection->ip, sizeof(pConnection->ip), "%s", ip);
    // Best-effort reverse lookup; getnameinfo is the thread-safe form of
    // gethostbyaddr. An unfound hostname is not a failure
    struct sockaddr_in sa;
    memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_addr = in_addr;
    // Sized to the field: DNS names (RFC 1035) never exceed it; an
    // EAI_OVERFLOW result simply leaves the hostname empty
    char host[AOC_HOSTNAME_LEN];
    if (getnameinfo((struct sockaddr *) &sa, sizeof(sa), host, sizeof(host),
                    NULL, 0, NI_NAMEREQD) == 0) {
        (void) snprintf(pConnection->hostname, sizeof(pConnection->hostname),
                        "%s", host);
    }
    pConnection->port = port;

    return pConnection;
}

void aoc_connection_destroy(const aoc_connection_t **ppConnection) {
    if (!ppConnection || !*ppConnection) {
        return;
    }
    // The object was heap allocated by a create function despite the const
    // qualifier
    free((void *) *ppConnection);
    *ppConnection = NULL;
}

const char *aoc_connection_get_ip(const aoc_connection_t *pConnection) {
    if (!pConnection || pConnection->ip[0] == '\0') {
        return NULL;
    }
    return pConnection->ip;
}

const char *aoc_connection_get_hostname(const aoc_connection_t *pConnection) {
    if (!pConnection || pConnection->hostname[0] == '\0') {
        return NULL;
    }
    return pConnection->hostname;
}

uint16_t aoc_connection_get_port(const aoc_connection_t *pConnection) {
    if (!pConnection) {
        log_error("NULL Parameter");
        return 0;
    }
    return pConnection->port;
}