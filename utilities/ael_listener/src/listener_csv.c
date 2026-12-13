/**
 * @file listener_csv.c
 * @author Connor Leung (https://github.com/connor-leung)
 * @author Claude Opus 5.5 (claude-opus-5-5) Claude Code
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief CSV sink for received AEL messages
 * @version 0.1
 * @date Created: 2026-11-06
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#include "listener_csv.h"

#include "listener_msg.h"
#include "listener_names.h"
#include "log.h"

#include <assert.h>
#include <errno.h>
#include <inttypes.h>
#include <string.h>
#include <time.h>

#define CSV_HEADER                                                             \
    "origin,event_id,gid,rank,timestamp,id_version,size,name,from_ip,"         \
    "from_port,event_message\n"

FILE *listener_csv_open(const char *path) {
    if (!path) {
        log_error("NULL Parameter");
        return NULL;
    }

    FILE *fp = fopen(path, "a");
    if (!fp) {
        log_error("Failed to open CSV '%s': %s", path, strerror(errno));
        return NULL;
    }

    /* Append mode: the position after seeking to the end is the file size */
    if (fseek(fp, 0, SEEK_END) != 0) {
        log_error("Failed to seek CSV '%s': %s", path, strerror(errno));
        goto fail;
    }
    long size = ftell(fp);
    if (size < 0) {
        log_error("Failed to size CSV '%s': %s", path, strerror(errno));
        goto fail;
    }
    if (size == 0) {
        if (fputs(CSV_HEADER, fp) == EOF || fflush(fp) != 0) {
            log_error("Failed to write CSV header to '%s': %s", path,
                      strerror(errno));
            goto fail;
        }
    }

    return fp;

fail:
    (void) fclose(fp);
    return NULL;
}

/**
 * @brief Write a string field, quoting it when it holds CSV metacharacters
 *
 * Message strings come off the network and are untrusted, so any comma,
 * quote, or line break must not be able to break the row structure.
 */
static int _csv_write_string(FILE *fp, const char *str, size_t max_len) {
    assert(fp != NULL);
    assert(str != NULL);

    size_t len = strnlen(str, max_len);
    bool quote = strcspn(str, ",\"\r\n") < len;

    if (!quote) {
        return fwrite(str, 1, len, fp) == len ? 0 : EOF;
    }

    if (fputc('"', fp) == EOF) {
        return EOF;
    }
    for (size_t i = 0; i < len; i++) {
        if (str[i] == '"' && fputc('"', fp) == EOF) {
            return EOF;
        }
        if (fputc(str[i], fp) == EOF) {
            return EOF;
        }
    }
    return fputc('"', fp) == EOF ? EOF : 0;
}

bool listener_csv_write(FILE *fp, ael_message_t *pMsg) {
    if (!fp || !pMsg) {
        log_error("NULL Parameter");
        return false;
    }

    eAEL_origin origin;
    eAEL_event event;
    uint64_t group_id;
    uint64_t rank;
    uint64_t timestamp_ns;
    if (ael_message_unpack(pMsg, &origin, &event, &rank, &group_id,
                           &timestamp_ns) != eAEL_OK) {
        log_error("CSV: cannot unpack message");
        return false;
    }

    int64_t id_version = 0;
    uint64_t size = 0;
    const char *name = "";
    if (listener_msg_payload(pMsg, &id_version, &size, &name) != eAEL_OK) {
        log_error("CSV: cannot unpack payload");
        return false;
    }

    /* Source endpoint of the datagram; the IP string lives inside the
       connection, so copy it before destroying */
    char ip[AOC_IP_LEN] = "0.0.0.0";
    uint16_t port = 0;
    const aoc_connection_t *pSource = NULL;
    if (ael_message_unpack_origin(pMsg, &pSource) != eAEL_OK) {
        log_error("CSV: cannot unpack origin");
        return false;
    }
    const char *ip_str = aoc_connection_get_ip(pSource);
    if (ip_str) {
        (void) snprintf(ip, sizeof(ip), "%s", ip_str);
    }
    port = aoc_connection_get_port(pSource);
    aoc_connection_destroy(&pSource);

    char ts[32];
    (void) listener_format_time(timestamp_ns, ts, sizeof(ts));

    int status =
        fprintf(fp, "%s,%s,%" PRIu64 ",%" PRIu64 ",%s,%" PRId64 ",%" PRIu64 ",",
                listener_origin_name(origin), listener_event_name(event),
                group_id, rank, ts, id_version, size);
    if (status < 0 ||
        _csv_write_string(fp, name, AEL_NAME_LEN) == EOF ||
        fprintf(fp, ",%s,%u,", ip, (unsigned) port) < 0 ||
        _csv_write_string(fp, ael_message_unpack_string(pMsg),
                          AEL_EVENT_MSG_LEN) == EOF ||
        fputc('\n', fp) == EOF || fflush(fp) != 0) {
        log_error("Failed to write CSV row: %s", strerror(errno));
        return false;
    }
    return true;
}

char *listener_format_time(uint64_t timestamp_ns, char *buf, size_t len) {
    assert(buf != NULL);
    assert(len > 0);

    time_t secs = (time_t) (timestamp_ns / 1000000000ull);
    unsigned ms = (unsigned) ((timestamp_ns % 1000000000ull) / 1000000ull);
    struct tm tm;

    if (!gmtime_r(&secs, &tm)) {
        (void) snprintf(buf, len, "%" PRIu64, timestamp_ns);
        return buf;
    }

    size_t n = strftime(buf, len, "%Y-%m-%dT%H:%M:%S", &tm);
    if (n == 0) {
        (void) snprintf(buf, len, "%" PRIu64, timestamp_ns);
        return buf;
    }
    (void) snprintf(buf + n, len - n, ".%03uZ", ms);
    return buf;
}
