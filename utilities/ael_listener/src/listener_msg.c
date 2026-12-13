/**
 * @file listener_msg.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief Public-API payload mapping of received AEL messages
 * @version 0.1
 * @date Created: 2026-12-12
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#include "listener_msg.h"

#include "log.h"

eAEL_error listener_msg_payload(ael_message_t *pMsg,
                                int64_t *pIdVersion, uint64_t *pSize,
                                const char **pName) {
    if (!pMsg) {
        log_error("NULL Parameter");
        return eAEL_ERR_NULL | eAEL_ERR_FATAL;
    }

    /* The event selects the family; CLI carries the group id from the
       message header */
    eAEL_origin origin;
    eAEL_event event;
    uint64_t rank;
    uint64_t group_id;
    uint64_t timestamp_ns;
    eAEL_error status =
        ael_message_unpack(pMsg, &origin, &event, &rank, &group_id,
                           &timestamp_ns);
    if (status != eAEL_OK) {
        return status;
    }

    if (pIdVersion) {
        *pIdVersion = 0;
    }
    if (pSize) {
        *pSize = 0;
    }
    if (pName) {
        *pName = "";
    }

    switch (event) {
    case eAEL_EVENT_CLI_CONNECT:
    case eAEL_EVENT_CLI_DISCONNECT: {
        uint64_t group_size = 0;
        status = ael_message_unpack_cli(pMsg, NULL, &group_size);
        if (status != eAEL_OK) {
            return status;
        }
        if (pIdVersion) {
            *pIdVersion = (int64_t) group_id;
        }
        if (pSize) {
            *pSize = group_size;
        }
        break;
    }
    case eAEL_EVENT_CLI_FAILURE: {
        int64_t exit_code = 0;
        int64_t group_size = 0;
        const char *reason = NULL;
        status =
            ael_message_unpack_failure(pMsg, &exit_code, &reason, &group_size);
        if (status != eAEL_OK) {
            return status;
        }
        if (pIdVersion) {
            *pIdVersion = exit_code;
        }
        if (pSize) {
            *pSize = (uint64_t) group_size;
        }
        if (pName) {
            *pName = reason ? reason : "";
        }
        break;
    }
    case eAEL_EVENT_CHECKPOINT_START:
    case eAEL_EVENT_CHECKPOINT_END:
    case eAEL_EVENT_RESTORE_START:
    case eAEL_EVENT_RESTORE_END: {
        int64_t version = 0;
        size_t n_regions = 0;
        const char *name = NULL;
        status =
            ael_message_unpack_checkpoint(pMsg, NULL, &version, &n_regions, &name);
        if (status != eAEL_OK) {
            return status;
        }
        if (pIdVersion) {
            *pIdVersion = version;
        }
        if (pSize) {
            *pSize = (uint64_t) n_regions;
        }
        if (pName) {
            *pName = name ? name : "";
        }
        break;
    }
    case eAEL_EVENT_REGION_ADD:
    case eAEL_EVENT_REGION_REMOVE: {
        int64_t id = 0;
        size_t size = 0;
        const char *name = NULL;
        status = ael_message_unpack_region(pMsg, NULL, &id, &size, &name);
        if (status != eAEL_OK) {
            return status;
        }
        if (pIdVersion) {
            *pIdVersion = id;
        }
        if (pSize) {
            *pSize = (uint64_t) size;
        }
        if (pName) {
            *pName = name ? name : "";
        }
        break;
    }
    default:
        /* ael_recv_message validates event codes; unreachable */
        log_error("listener: unknown event %d", (int) event);
        return eAEL_ERR_EVENT | eAEL_ERR_FATAL;
    }

    return eAEL_OK;
}