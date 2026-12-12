/**
 * @file aoc_connection.h
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AOC connection object: an IPv4/hostname/port endpoint pair
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#ifndef _AOC_CONNECTION_H_
#define _AOC_CONNECTION_H_

#include <limits.h>
#include <stdint.h>

// String size of an IPv4 address (including null terminator)
#define AOC_IP_LEN (sizeof("xxx.xxx.xxx.xxx"))
// String size of a hostname (including null terminator)
#ifdef HOST_NAME_MAX
#define AOC_HOSTNAME_LEN (HOST_NAME_MAX + 1)
#else
#define AOC_HOSTNAME_LEN 65
#endif

/**
 * @brief A network endpoint: an IPv4 address (required), an optional
 * hostname, and a port.
 *
 * Connection objects must be contiguous in memory and are always produced by
 * one of the create functions below; the returned pointer is the memory block
 * head. An IPv4 address must be known at creation.
 */
struct aoc_connection
#ifdef AOC_INTERNAL
{
    char ip[AOC_IP_LEN];
    char hostname[AOC_HOSTNAME_LEN];
    uint16_t port;
}
#endif
;
typedef struct aoc_connection aoc_connection_t;

/**
 * @brief Create a connection from a hostname, resolving its IPv4 address via
 * the system resolver (NSS).
 *
 * @param hostname Hostname to resolve
 * @param port Port for the connection
 * @return Configured connection, or NULL on IPv4 lookup or malloc failure
 */
extern const aoc_connection_t *aoc_connection_create_hostname(
    const char *hostname, uint16_t port);

/**
 * @brief Create a connection from an IPv4 address. A best-effort reverse
 * hostname lookup (system resolver) fills the hostname field; failure to find
 * one is not fatal.
 *
 * @param ip Dotted-quad IPv4 address
 * @param port Port for the connection
 * @return Configured connection, or NULL on malloc failure
 */
extern const aoc_connection_t *aoc_connection_create_ip(const char *ip,
                                                        uint16_t port);

/**
 * @brief Free a standalone connection object and NULL the caller's pointer.
 *
 * @param ppConnection Pointer to the connection pointer
 */
extern void aoc_connection_destroy(const aoc_connection_t **ppConnection);

/**
 * @brief Get the IPv4 address of the connection.
 *
 * @return IPv4 string, or NULL if unset/not found. Not a new pointer; freed
 * by destroying the connection.
 */
extern const char *aoc_connection_get_ip(const aoc_connection_t *pConnection);

/**
 * @brief Get the hostname of the connection.
 *
 * @return Hostname string, or NULL if unset/not found. Not a new pointer;
 * freed by destroying the connection.
 */
extern const char *
aoc_connection_get_hostname(const aoc_connection_t *pConnection);

/**
 * @brief Get the port of the connection.
 *
 * The port may be 0, signifying no port or a default port; context is
 * dependent on higher level usage.
 */
extern uint16_t aoc_connection_get_port(const aoc_connection_t *pConnection);

#endif // _AOC_CONNECTION_H_