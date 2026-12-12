/**
 * @file test_aoc_connection.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AOC connection object correctness tests (aoc_connection.c): IPv4
 *        and hostname creation, input validation, getters, destruction
 *        guards.
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#include "aoc/aoc_connection.h"

#include <CppUTest/TestHarness_c.h>

#include <string.h>

TEST_GROUP_C_SETUP(connection) {}

TEST_GROUP_C_TEARDOWN(connection) {}

// IPv4 creation: a valid dotted-quad is stored verbatim with its port.
TEST_C(connection, create_ip_valid)
{
    char ip[] = "192.168.1.10";
    const aoc_connection_t *c = aoc_connection_create_ip(ip, 8080);
    CHECK_C(c != NULL);
    if (c) {
        CHECK_EQUAL_C_STRING("192.168.1.10", aoc_connection_get_ip(c));
        CHECK_EQUAL_C_UINT(8080, aoc_connection_get_port(c));
        aoc_connection_destroy(&c);
        CHECK_C(c == NULL);
    }
}

// Invalid input is rejected at the trust boundary: bad dotted-quads, NULL,
// and the empty string all return NULL, never crash.
TEST_C(connection, create_ip_invalid)
{
    char bad[] = "999.1.1.1";
    CHECK_C(aoc_connection_create_ip(bad, 1) == NULL);

    char notanip[] = "not-an-ip";
    CHECK_C(aoc_connection_create_ip(notanip, 1) == NULL);

    char empty[] = "";
    CHECK_C(aoc_connection_create_ip(empty, 1) == NULL);

    CHECK_C(aoc_connection_create_ip(NULL, 1) == NULL);
}

// Hostname creation resolves through the system lookup: "localhost" is
// 127.0.0.1 on every conforming system.
TEST_C(connection, create_hostname_localhost)
{
    char host[] = "localhost";
    const aoc_connection_t *c = aoc_connection_create_hostname(host, 9000);
    CHECK_C(c != NULL);
    if (c) {
        CHECK_EQUAL_C_STRING("localhost", aoc_connection_get_hostname(c));
        CHECK_EQUAL_C_STRING("127.0.0.1", aoc_connection_get_ip(c));
        CHECK_EQUAL_C_UINT(9000, aoc_connection_get_port(c));
        aoc_connection_destroy(&c);
    }
}

// An unresolvable hostname (RFC 2606 .invalid TLD) returns NULL. NULL and
// empty names are rejected outright.
TEST_C(connection, create_hostname_unknown)
{
    char unknown[] = "aurora-nonexistent-host.invalid";
    CHECK_C(aoc_connection_create_hostname(unknown, 1) == NULL);

    char empty[] = "";
    CHECK_C(aoc_connection_create_hostname(empty, 1) == NULL);

    CHECK_C(aoc_connection_create_hostname(NULL, 1) == NULL);
}

// Getters on a NULL connection report the absence of data instead of
// dereferencing.
TEST_C(connection, getters_null_safe)
{
    CHECK_C(aoc_connection_get_ip(NULL) == NULL);
    CHECK_C(aoc_connection_get_hostname(NULL) == NULL);
    CHECK_EQUAL_C_UINT(0, aoc_connection_get_port(NULL));
}

// Destruction guards: NULL pointer-to-pointer and NULL operands are no-ops.
TEST_C(connection, destroy_null_safe)
{
    aoc_connection_destroy(NULL);

    const aoc_connection_t *c = NULL;
    aoc_connection_destroy(&c);
    CHECK_C(c == NULL);
}