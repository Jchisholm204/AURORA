/**
 * @file main.c
 * @author Connor Leung (https://github.com/connor-leung)
 * @author Claude Opus 5.5 (claude-opus-5-5) Claude Code
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AEL aggregate listener: logs AEL events to stdout and a CSV
 * @version 0.3
 * @date Created: 2026-11-03
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 *
 * Usage: ael_listener [PORT [LEVEL [CSV_LOCATION]]]
 */

#include "main.h"

#include "ael/ael.h"
#include "alg/alg.h"
#include "aoc/aoc_connection.h"
#include "listener_csv.h"
#include "listener_msg.h"
#include "listener_names.h"
#include "log.h"

#include <arpa/inet.h>
#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LISTENER_DEFAULT_PORT 8334
#define LISTENER_DEFAULT_LEVEL eLISTENER_LEVEL_GROUP_ALL

static volatile sig_atomic_t g_stop = 0;

static const struct {
    const char *name;
    eLISTENER_level level;
} g_levels[eLISTENER_LEVEL_COUNT] = {
    [eLISTENER_LEVEL_NONE] = {"none", eLISTENER_LEVEL_NONE},
    [eLISTENER_LEVEL_GROUP_LIGHT] = {"group-light",
                                     eLISTENER_LEVEL_GROUP_LIGHT},
    [eLISTENER_LEVEL_GROUP_ALL] = {"group-all", eLISTENER_LEVEL_GROUP_ALL},
    [eLISTENER_LEVEL_LIGHT] = {"light", eLISTENER_LEVEL_LIGHT},
    [eLISTENER_LEVEL_ALL] = {"all", eLISTENER_LEVEL_ALL},
};

struct listener_stats {
    uint64_t received;
    uint64_t discarded;
    uint64_t csv_rows;
};

static void _signal_handler(int signal) {
    (void) signal;
    g_stop = 1;
}

static void _print_usage(const char *prog) {
    fprintf(stderr, "Usage: %s [PORT [LEVEL [CSV_LOCATION]]]\n", prog);
    fprintf(stderr,
            "  PORT          UDP port to receive AEL messages on "
            "(1..65535, default: %d)\n",
            LISTENER_DEFAULT_PORT);
    fprintf(stderr, "  LEVEL         stdout logging level (default: %s):\n",
            g_levels[LISTENER_DEFAULT_LEVEL].name);
    fprintf(stderr, "                  none         internal listener events "
                    "only\n");
    fprintf(stderr,
            "                  group-light  group connect/disconnect\n");
    fprintf(stderr, "                  group-all    all group events\n");
    fprintf(stderr, "                  light        group-all + per-rank "
                    "connect/disconnect/failure\n");
    fprintf(stderr, "                  all          group-all + every "
                    "per-rank event\n");
    fprintf(stderr, "  CSV_LOCATION  Append every received message to this "
                    "CSV (optional; LEVEL does not filter it)\n");
}

static bool _parse_port(const char *str, uint16_t *pPort) {
    char *end = NULL;
    errno = 0;
    unsigned long val = strtoul(str, &end, 10);
    if (errno || end == str || *end != '\0' || val < 1 || val > UINT16_MAX) {
        log_error("Invalid PORT '%s' (must be 1..65535)", str);
        return false;
    }
    *pPort = (uint16_t) val;
    return true;
}

static bool _parse_level(const char *str, eLISTENER_level *pLevel) {
    for (size_t i = 0; i < eLISTENER_LEVEL_COUNT; i++) {
        if (strcmp(str, g_levels[i].name) == 0) {
            *pLevel = g_levels[i].level;
            return true;
        }
    }
    log_error("Invalid LEVEL '%s'", str);
    return false;
}

static bool _group_visible(eLISTENER_level level, eAEL_event event) {
    if (level >= eLISTENER_LEVEL_GROUP_ALL) {
        return true;
    }
    if (level == eLISTENER_LEVEL_GROUP_LIGHT) {
        return event == eAEL_EVENT_CLI_CONNECT ||
               event == eAEL_EVENT_CLI_DISCONNECT;
    }
    return false;
}

static bool _rank_visible(eLISTENER_level level, eAEL_event event) {
    if (level == eLISTENER_LEVEL_ALL) {
        return true;
    }
    if (level == eLISTENER_LEVEL_LIGHT) {
        return listener_event_is_lifecycle(event);
    }
    return false;
}

/**
 * @brief Log a group event's first and last member report
 *
 * `duplicate` and `completed_before` are the group state before the message
 * was processed: a duplicate member report is not logged, and "complete"
 * marks the report that completed the group event, not later ones.
 */
static void _log_group(alg_hndl *pHndl, ael_message_t *pMsg, bool duplicate,
                       bool completed_before) {
    assert(pHndl != NULL);
    assert(pMsg != NULL);
    if (duplicate) {
        return;
    }

    eAEL_origin origin;
    eAEL_event event;
    uint64_t rank;
    uint64_t group_id;
    if (ael_message_unpack(pMsg, &origin, &event, &rank, &group_id,
                           NULL) != eAEL_OK) {
        log_error("listener: cannot unpack message");
        return;
    }

    int64_t id_version = 0;
    (void) listener_msg_payload(pMsg, &id_version, NULL, NULL);

    size_t done = alg_completed(pHndl, origin, group_id, event, id_version);
    bool completed =
        alg_completed_all(pHndl, origin, group_id, event, id_version);

    const char *phase;
    if (completed && !completed_before) {
        phase = "complete";
    } else if (done == 1) {
        phase = "first";
    } else {
        return;
    }

    char id[32] = "";
    if (!listener_event_is_lifecycle(event)) {
        (void) snprintf(id, sizeof(id), " id=%" PRId64, id_version);
    }
    uint64_t group_size = alg_group_size(pHndl, origin, group_id);
    char size[24] = "?";
    if (group_size > 0) {
        (void) snprintf(size, sizeof(size), "%" PRIu64, group_size);
    }

    log_info("[group %s:%" PRIu64 "] %s%s %s (%zu/%s) rank=%" PRIu64,
             listener_origin_name(origin), group_id,
             listener_event_name(event), id, phase, done, size, rank);
}

/**
 * @brief Copy an untrusted string for terminal output, escaping quotes,
 *        backslashes, and non-printable bytes so one message stays one line
 *
 * @param dst Output buffer; 4 * src_len + 1 bytes always fits
 */
static void _escape(char *dst, size_t dst_len, const char *src,
                    size_t src_len) {
    assert(dst != NULL);
    assert(dst_len > 0);
    assert(src != NULL);
    size_t o = 0;
    for (size_t i = 0; i < src_len && src[i] != '\0'; i++) {
        unsigned char c = (unsigned char) src[i];
        int n;
        if (c == '"' || c == '\\') {
            n = snprintf(dst + o, dst_len - o, "\\%c", c);
        } else if (c == '\n') {
            n = snprintf(dst + o, dst_len - o, "\\n");
        } else if (c < 0x20 || c >= 0x7f) {
            n = snprintf(dst + o, dst_len - o, "\\x%02x", c);
        } else {
            n = snprintf(dst + o, dst_len - o, "%c", c);
        }
        if (n < 0 || (size_t) n >= dst_len - o) {
            break;
        }
        o += (size_t) n;
    }
    dst[o] = '\0';
}

static void _log_rank(ael_message_t *pMsg) {
    assert(pMsg != NULL);

    eAEL_origin origin;
    eAEL_event event;
    uint64_t rank;
    uint64_t group_id;
    uint64_t timestamp_ns;
    if (ael_message_unpack(pMsg, &origin, &event, &rank, &group_id,
                           &timestamp_ns) != eAEL_OK) {
        log_error("listener: cannot unpack message");
        return;
    }

    int64_t id_version = 0;
    uint64_t size = 0;
    const char *name = "";
    if (listener_msg_payload(pMsg, &id_version, &size, &name) != eAEL_OK) {
        log_error("listener: cannot unpack payload");
        return;
    }

    /* Source endpoint of the datagram; the IP string lives inside the
       connection, so copy it before destroying */
    char ip[AOC_IP_LEN] = "0.0.0.0";
    uint16_t port = 0;
    const aoc_connection_t *pSource = NULL;
    if (ael_message_unpack_origin(pMsg, &pSource) != eAEL_OK) {
        log_error("listener: cannot unpack origin");
        return;
    }
    const char *ip_str = aoc_connection_get_ip(pSource);
    if (ip_str) {
        (void) snprintf(ip, sizeof(ip), "%s", ip_str);
    }
    port = aoc_connection_get_port(pSource);
    aoc_connection_destroy(&pSource);

    char ts[32];
    char name_buf[4 * AEL_NAME_LEN + 1];
    char text_buf[4 * AEL_EVENT_MSG_LEN + 1];
    const char *event_message = ael_message_unpack_string(pMsg);
    (void) listener_format_time(timestamp_ns, ts, sizeof(ts));
    _escape(name_buf, sizeof(name_buf), name, strlen(name));
    _escape(text_buf, sizeof(text_buf), event_message, strlen(event_message));

    log_info("[rank %s:%" PRIu64 ":%" PRIu64 "] %s id_version=%" PRId64
             " size=%" PRIu64 " name=\"%s\" msg=\"%s\" from=%s:%u ts=%s",
             listener_origin_name(origin), group_id, rank,
             listener_event_name(event), id_version, size, name_buf, text_buf,
             ip, (unsigned) port, ts);
}

int main(int argc, char *argv[]) {
    if (argc > 1 &&
        (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0)) {
        _print_usage(argv[0]);
        return argc == 2 ? 0 : 1;
    }
    if (argc > 4) {
        _print_usage(argv[0]);
        return 1;
    }

    uint16_t port = LISTENER_DEFAULT_PORT;
    eLISTENER_level level = LISTENER_DEFAULT_LEVEL;
    const char *csv_path = argc > 3 ? argv[3] : NULL;
    if ((argc > 1 && !_parse_port(argv[1], &port)) ||
        (argc > 2 && !_parse_level(argv[2], &level))) {
        _print_usage(argv[0]);
        return 1;
    }

    /* Do not use SA_RESTART so poll wakes up on Ctrl+C */
    struct sigaction sa = {.sa_handler = _signal_handler};
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    (void) sigaction(SIGINT, &sa, NULL);
    (void) sigaction(SIGTERM, &sa, NULL);

    int ret = 1;
    FILE *csv = NULL;
    alg_hndl *pHndl = NULL;
    ael_hndl *pAEL = NULL;
    struct listener_stats stats = {0};

    if (csv_path) {
        csv = listener_csv_open(csv_path);
        if (!csv) {
            goto cleanup;
        }
    }

    pHndl = alg_create_instance();
    if (!pHndl) {
        goto cleanup;
    }

    /* Receive-only handle: SKED origin, no rank, group, or recipients */
    pAEL = ael_create_instance(eAEL_ORIGIN_SKED, 0, 0, 0, port, 0);
    if (!pAEL) {
        goto cleanup;
    }

    log_info("AEL listener on UDP port %u, level=%s, csv=%s (Ctrl+C to stop)",
             (unsigned) port, g_levels[level].name,
             csv_path ? csv_path : "(none)");

    while (!g_stop) {
        ael_message_t msg;
        eAEL_error status = ael_recv_wait(pAEL, -1);
        if (status == eAEL_OK) {
            status = ael_recv_message(pAEL, &msg);
        }

        if (status != eAEL_OK) {
            if (status & eAEL_ERR_FATAL) {
                log_error("AEL Error: %d", (int) status);
                goto cleanup;
            }
            if (status & (eAEL_ERR_SIZE | eAEL_ERR_CRC | eAEL_ERR_EVENT |
                          eAEL_ERR_ORIGIN)) {
                stats.discarded++;
            }
            continue;
        }
        stats.received++;

        /* Identity fields for the visibility filters and group tracking;
         * recv already validated them */
        eAEL_origin origin;
        eAEL_event event;
        uint64_t rank;
        uint64_t group_id;
        if (ael_message_unpack(&msg, &origin, &event, &rank, &group_id,
                               NULL) != eAEL_OK) {
            stats.discarded++;
            continue;
        }

        if (csv) {
            if (!listener_csv_write(csv, &msg)) {
                goto cleanup;
            }
            stats.csv_rows++;
        }

        /* Group tracking: check the duplicate before processing, because
         * processing adds the member. The identity matches ALG's: rank plus
         * the datagram source endpoint, ip as a host order number */
        int64_t id_version = 0;
        (void) listener_msg_payload(&msg, &id_version, NULL, NULL);
        uint32_t ip_u32 = 0;
        uint16_t src_port = 0;
        const aoc_connection_t *pSource = NULL;
        if (ael_message_unpack_origin(&msg, &pSource) == eAEL_OK && pSource) {
            src_port = aoc_connection_get_port(pSource);
            const char *ip_str = aoc_connection_get_ip(pSource);
            if (ip_str) {
                (void) inet_pton(AF_INET, ip_str, &ip_u32);
                ip_u32 = ntohl(ip_u32);
            }
            aoc_connection_destroy(&pSource);
        }
        bool duplicate = alg_has_member(pHndl, origin, group_id, event,
                                        id_version, rank, ip_u32, src_port);
        bool completed_before =
            alg_completed_all(pHndl, origin, group_id, event, id_version);

        eAEL_error rc = alg_process_msg(pHndl, &msg);
        if (rc & eAEL_ERR_FATAL) {
            log_error("ALG Error: %d", (int) rc);
            goto cleanup;
        }
        if (rc != eAEL_OK) {
            stats.discarded++;
            continue;
        }
        if (_rank_visible(level, event)) {
            _log_rank(&msg);
        }
        if (_group_visible(level, event)) {
            _log_group(pHndl, &msg, duplicate, completed_before);
        }
    }

    ret = 0;

cleanup:
    if (pAEL) {
        log_info("AEL listener stopped: received=%" PRIu64 " discarded=%" PRIu64
                 " csv_rows=%" PRIu64 " groups=%zu",
                 stats.received, stats.discarded, stats.csv_rows,
                 alg_n_groups(pHndl));
        ael_destroy_instance(&pAEL);
    }
    alg_destroy_instance(&pHndl);
    if (csv && fclose(csv) != 0) {
        log_error("Failed to close CSV '%s': %s", csv_path, strerror(errno));
        ret = 1;
    }
    return ret;
}
