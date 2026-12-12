/**
 * @file ael_packet.h
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author DeepSeek-V4.1-Flash OpenCode Free
 * @author qwen 3.5 9b
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AEL packet layout, shared enums, and private construction helpers.
 * @version 0.2
 * @date Created: 2026-10-26
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#ifndef _AEL_PACKET_H_
#define _AEL_PACKET_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define AEL_NAME_LEN 16
#define AEL_EVENT_MSG_LEN 64

__extension__ enum aurora_external_logger_event_e : uint16_t {
    eAEL_EVENT_CLI_CONNECT,
    eAEL_EVENT_CLI_FAILURE,
    eAEL_EVENT_CLI_DISCONNECT,
    eAEL_EVENT_CHECKPOINT_START,
    eAEL_EVENT_CHECKPOINT_END,
    eAEL_EVENT_RESTORE_START,
    eAEL_EVENT_RESTORE_END,
    eAEL_EVENT_REGION_ADD,
    eAEL_EVENT_REGION_REMOVE,
    eAEL_N_EVENT
};

__extension__ enum aurora_external_logger_origin_e : uint16_t {
    eAEL_ORIGIN_ARE,
    eAEL_ORIGIN_AUL,
    eAEL_ORIGIN_SMARTNIC,
    eAEL_ORIGIN_HOST,
    eAEL_ORIGIN_PMI,
    eAEL_ORIGIN_SKED,
    eAEL_ORIGIN_FAIL,
    eAEL_N_ORIGIN
};

struct aurora_external_logger_payload {
    int64_t id_version;
    uint64_t size;
    char name[AEL_NAME_LEN];
};

typedef enum aurora_external_logger_event_e eAEL_event;
typedef enum aurora_external_logger_origin_e eAEL_origin;
typedef struct aurora_external_logger_payload ael_payload_t;

#ifndef BIT
#define BIT(x) ((1) << (x))
#endif

/* Shared by the handle API (ael.h) and the message API (ael_message.h) */
enum aurora_external_logger_error_e {
    eAEL_OK = 0,

    /* Transient: retry, or discard the datagram and continue */
    eAEL_ERR_INTR = BIT(0),
    eAEL_ERR_TIMEOUT = BIT(1),
    eAEL_ERR_SIZE = BIT(2),
    eAEL_ERR_CRC = BIT(3),
    eAEL_ERR_EVENT = BIT(4),
    eAEL_ERR_ORIGIN = BIT(5),
    eAEL_ERR_SEND = BIT(6),

    /* Caller errors: fatal, the handle itself remains valid */
    eAEL_ERR_NULL = BIT(7),
    eAEL_ERR_COUNT = BIT(8),
    eAEL_ERR_IP = BIT(9),

    /* Handle errors: fatal */
    eAEL_ERR_SOCKET = BIT(10),
    eAEL_ERR_RECV = BIT(11),

    /* Retrying the same call cannot succeed */
    eAEL_ERR_FATAL = BIT(12),
};

typedef enum aurora_external_logger_error_e eAEL_error;

_Static_assert(sizeof(eAEL_event) == 2, "unexpected eAEL_event size");
_Static_assert(sizeof(eAEL_origin) == 2, "unexpected eAEL_origin size");
_Static_assert(sizeof(ael_payload_t) == 32, "unexpected payload size");

#ifdef AEL_INTERNAL // BEGIN: AEL_INTERNAL

struct aurora_external_logger_packet {
    uint64_t rank;
    uint64_t group_id;
    uint64_t timestamp;
    // enum aurora_external_logger_event_e
    uint16_t event;
    // enum aurora_external_logger_origin_e
    uint16_t origin;
    uint32_t crc;
    struct aurora_external_logger_payload payload;
    char event_message[AEL_EVENT_MSG_LEN];
};

typedef struct aurora_external_logger_packet ael_packet_t;

_Static_assert(offsetof(ael_packet_t, group_id) == 8,
               "unexpected group_id offset");
_Static_assert(offsetof(ael_packet_t, timestamp) == 16,
               "unexpected timestamp offset");
_Static_assert(offsetof(ael_packet_t, event) == 24,
               "unexpected event offset");
_Static_assert(offsetof(ael_packet_t, origin) == 26,
               "unexpected origin offset");
_Static_assert(offsetof(ael_packet_t, crc) == 28, "unexpected crc offset");
_Static_assert(offsetof(ael_packet_t, payload) == 32,
               "unexpected payload offset");
_Static_assert(offsetof(ael_packet_t, event_message) == 64,
               "unexpected event_message offset");
_Static_assert(sizeof(ael_packet_t) == 128, "unexpected packet size");

extern uint32_t _ael_packet_crc(const ael_packet_t *pPacket);
extern void _ael_packet_finalize(ael_packet_t *pPacket);

/* The caller owned storage. */
extern void _ael_packet_init(ael_packet_t *pPacket, eAEL_event id,
                             eAEL_origin origin, uint64_t rank,
                             uint64_t group_id, const char *event_message);
extern void _ael_packet_set_payload(ael_payload_t *pPayload, int64_t id_version,
                                    uint64_t size, const char *name);
#endif // END: AEL_INTERNAL

#endif
