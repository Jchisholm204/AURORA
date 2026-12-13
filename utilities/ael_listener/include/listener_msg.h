/**
 * @file listener_msg.h
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief Payload mapping of received AEL messages for the listener loggers
 * @version 0.1
 * @date Created: 2026-12-12
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#ifndef _LISTENER_MSG_H_
#define _LISTENER_MSG_H_

#include "ael/ael.h"

#include <stdint.h>

/**
 * @brief Map a received message's payload onto the loggers' id_version,
 *        size, and name triple
 *
 * Every field is extracted through the public AEL API, so the listener
 * never reads message internals. Each event family maps its payload: CLI
 * events carry the group id and size, failure the exit code, reason and
 * group size, checkpoint/restore the version, region count and name,
 * region the id, size and name. Any output pointer may be NULL.
 *
 * @param pMsg Received message
 * @param pIdVersion Output group id, exit code, checkpoint version or
 *        region ID; optional
 * @param pSize Output group size, region count or byte size; optional
 * @param pName Output name pointer into the message (reason, checkpoint or
 *        region name), empty for CLI events; optional
 * @return eAEL_OK, or the failing unpack's error
 */
extern eAEL_error listener_msg_payload(ael_message_t *pMsg,
                                       int64_t *pIdVersion, uint64_t *pSize,
                                       const char **pName);

#endif