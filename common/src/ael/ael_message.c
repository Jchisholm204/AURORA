/**
 * @file ael_message.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AURORA External Logger message object API.
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#define AEL_INTERNAL
#include "ael/ael.h"

#include "log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

ael_message_t *ael_message_create(eAEL_origin origin, uint64_t rank,
                                  uint64_t group_id,
                                  const char *event_message) {
    ael_message_t *pMsg = calloc(1, sizeof(ael_message_t));
    if (!pMsg) {
        log_error("Bad Alloc??");
        return NULL;
    }

    eAEL_error status =
        ael_message_init(pMsg, origin, rank, group_id, event_message);
    if (status != eAEL_OK) {
        free(pMsg);
        return NULL;
    }

    return pMsg;
}

eAEL_error ael_message_init(ael_message_t *pMsg, eAEL_origin origin,
                            uint64_t rank, uint64_t group_id,
                            const char *event_message) {
    if (!pMsg) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }
    if ((unsigned) origin >= (unsigned) eAEL_N_ORIGIN) {
        log_error("AEL: invalid origin code %d", (int) origin);
        return eAEL_ERR_ORIGIN | eAEL_ERR_FATAL;
    }

    /* The event code and payload are left to the payload initializers. */
    memset(pMsg, 0, sizeof(*pMsg));

    uint64_t timestamp = 0;
    struct timespec ts;
    if (clock_gettime(CLOCK_REALTIME, &ts) == 0) {
        timestamp =
            (uint64_t) ts.tv_sec * 1000000000ULL + (uint64_t) ts.tv_nsec;
    }

    pMsg->rank = rank;
    pMsg->group_id = group_id;
    pMsg->timestamp_ns = timestamp;
    pMsg->origin = origin;

    if (event_message) {
        (void) snprintf(pMsg->event_message, AEL_EVENT_MSG_LEN, "%s",
                        event_message);
    }

    return eAEL_OK;
}

eAEL_error ael_message_init_cli(ael_message_t *pMsg, eAEL_event event,
                                uint64_t group_size) {
    if (!pMsg) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }
    if (event != eAEL_EVENT_CLI_CONNECT &&
        event != eAEL_EVENT_CLI_DISCONNECT) {
        log_error("AEL: invalid CLI event %d", (int) event);
        return eAEL_ERR_EVENT | eAEL_ERR_FATAL;
    }

    pMsg->event = event;

    if (event == eAEL_EVENT_CLI_CONNECT) {
        /* Zero first: set_payload skips a NULL name, and a reused message
           must not keep a stale payload.name. */
        memset(&pMsg->payload, 0, sizeof(pMsg->payload));
        _ael_packet_set_payload(&pMsg->payload, (int64_t) pMsg->group_id,
                                group_size, NULL);
    } else {
        /* Disconnect keeps the zeroed payload, matching the wire history. */
        memset(&pMsg->payload, 0, sizeof(pMsg->payload));
    }

    return eAEL_OK;
}

eAEL_error ael_message_init_failure(ael_message_t *pMsg, int64_t exit_code,
                                    const char *reason,
                                    int64_t group_size) {
    if (!pMsg) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }

    pMsg->event = eAEL_EVENT_CLI_FAILURE;
    /* Zero first: set_payload skips a NULL name, and a reused message
       must not keep a stale payload.name. */
    memset(&pMsg->payload, 0, sizeof(pMsg->payload));
    _ael_packet_set_payload(&pMsg->payload, exit_code, (uint64_t) group_size,
                            reason);

    return eAEL_OK;
}

eAEL_error ael_message_init_checkpoint(ael_message_t *pMsg, eAEL_event event,
                                       int64_t version, size_t n_regions,
                                       const char *name) {
    if (!pMsg) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }
    if (event != eAEL_EVENT_CHECKPOINT_START &&
        event != eAEL_EVENT_CHECKPOINT_END &&
        event != eAEL_EVENT_RESTORE_START &&
        event != eAEL_EVENT_RESTORE_END) {
        log_error("AEL: invalid checkpoint event %d", (int) event);
        return eAEL_ERR_EVENT | eAEL_ERR_FATAL;
    }

    pMsg->event = event;
    /* Zero first: set_payload skips a NULL name, and a reused message
       must not keep a stale payload.name. */
    memset(&pMsg->payload, 0, sizeof(pMsg->payload));
    _ael_packet_set_payload(&pMsg->payload, version, (uint64_t) n_regions,
                            name);

    return eAEL_OK;
}

eAEL_error ael_message_init_region(ael_message_t *pMsg, eAEL_event event,
                                   int64_t id, size_t size,
                                   const char *name) {
    if (!pMsg) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }
    if (event != eAEL_EVENT_REGION_ADD && event != eAEL_EVENT_REGION_REMOVE) {
        log_error("AEL: invalid region event %d", (int) event);
        return eAEL_ERR_EVENT | eAEL_ERR_FATAL;
    }

    pMsg->event = event;
    /* Zero first: set_payload skips a NULL name, and a reused message
       must not keep a stale payload.name. */
    memset(&pMsg->payload, 0, sizeof(pMsg->payload));
    _ael_packet_set_payload(&pMsg->payload, id, (uint64_t) size, name);

    return eAEL_OK;
}

eAEL_error ael_message_finalize(ael_message_t *pMsg) {
    if (!pMsg) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }
    if ((unsigned) pMsg->event >= (unsigned) eAEL_N_EVENT) {
        log_error("AEL: invalid event code %d", (int) pMsg->event);
        return eAEL_ERR_EVENT | eAEL_ERR_FATAL;
    }
    if ((unsigned) pMsg->origin >= (unsigned) eAEL_N_ORIGIN) {
        log_error("AEL: invalid origin code %d", (int) pMsg->origin);
        return eAEL_ERR_ORIGIN | eAEL_ERR_FATAL;
    }

    /* The first 128 bytes of the message are the wire layout. */
    pMsg->crc = _ael_packet_crc((const ael_packet_t *) pMsg);

    return eAEL_OK;
}

eAEL_error ael_message_unpack(ael_message_t *pMsg, eAEL_origin *origin,
                              eAEL_event *event_type, uint64_t *rank,
                              uint64_t *group_id) {
    if (!pMsg) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }

    if (origin) {
        *origin = pMsg->origin;
    }
    if (event_type) {
        *event_type = pMsg->event;
    }
    if (rank) {
        *rank = pMsg->rank;
    }
    if (group_id) {
        *group_id = pMsg->group_id;
    }

    return eAEL_OK;
}

const char *ael_message_unpack_string(ael_message_t *pMsg) {
    if (!pMsg) {
        log_error("NULL Parameter");
        return NULL;
    }

    return pMsg->event_message;
}

eAEL_error ael_message_unpack_cli(ael_message_t *pMsg, eAEL_event *event,
                                  uint64_t *group_size) {
    if (!pMsg) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }
    if (pMsg->event != eAEL_EVENT_CLI_CONNECT &&
        pMsg->event != eAEL_EVENT_CLI_DISCONNECT) {
        log_error("AEL unpack: event %d is not a CLI event",
                  (int) pMsg->event);
        return eAEL_ERR_EVENT;
    }

    if (event) {
        *event = pMsg->event;
    }
    if (group_size) {
        *group_size = pMsg->payload.size;
    }

    return eAEL_OK;
}

eAEL_error ael_message_unpack_failure(ael_message_t *pMsg,
                                      int64_t *exit_code,
                                      const char **reason,
                                      int64_t *group_size) {
    if (!pMsg) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }
    if (pMsg->event != eAEL_EVENT_CLI_FAILURE) {
        log_error("AEL unpack: event %d is not a failure event",
                  (int) pMsg->event);
        return eAEL_ERR_EVENT;
    }

    if (exit_code) {
        *exit_code = pMsg->payload.id_version;
    }
    if (reason) {
        *reason = pMsg->payload.name;
    }
    if (group_size) {
        *group_size = (int64_t) pMsg->payload.size;
    }

    return eAEL_OK;
}

eAEL_error ael_message_unpack_checkpoint(ael_message_t *pMsg,
                                         eAEL_event *event,
                                         int64_t *version,
                                         size_t *n_regions,
                                         const char **name) {
    if (!pMsg) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }
    if (pMsg->event != eAEL_EVENT_CHECKPOINT_START &&
        pMsg->event != eAEL_EVENT_CHECKPOINT_END &&
        pMsg->event != eAEL_EVENT_RESTORE_START &&
        pMsg->event != eAEL_EVENT_RESTORE_END) {
        log_error("AEL unpack: event %d is not a checkpoint event",
                  (int) pMsg->event);
        return eAEL_ERR_EVENT;
    }

    if (event) {
        *event = pMsg->event;
    }
    if (version) {
        *version = pMsg->payload.id_version;
    }
    if (n_regions) {
        *n_regions = pMsg->payload.size;
    }
    if (name) {
        *name = pMsg->payload.name;
    }

    return eAEL_OK;
}

eAEL_error ael_message_unpack_region(ael_message_t *pMsg, eAEL_event *event,
                                     int64_t *id, size_t *size,
                                     const char **name) {
    if (!pMsg) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }
    if (pMsg->event != eAEL_EVENT_REGION_ADD &&
        pMsg->event != eAEL_EVENT_REGION_REMOVE) {
        log_error("AEL unpack: event %d is not a region event",
                  (int) pMsg->event);
        return eAEL_ERR_EVENT;
    }

    if (event) {
        *event = pMsg->event;
    }
    if (id) {
        *id = pMsg->payload.id_version;
    }
    if (size) {
        *size = pMsg->payload.size;
    }
    if (name) {
        *name = pMsg->payload.name;
    }

    return eAEL_OK;
}