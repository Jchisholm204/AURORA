/**
 * @file ael_error.h
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AEL error codes shared by the handle and message APIs.
 * @version 0.1
 * @date Created: 2026-12-12
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#ifndef _AEL_ERROR_H_
#define _AEL_ERROR_H_

#ifndef BIT
#define BIT(x) ((1) << (x))
#endif

enum aurora_external_logger_error_e {
    eAEL_OK = 0,

    eAEL_ERR_INTR = BIT(0),
    eAEL_ERR_TIMEOUT = BIT(1),
    eAEL_ERR_SIZE = BIT(2),
    eAEL_ERR_CRC = BIT(3),
    eAEL_ERR_EVENT = BIT(4),
    eAEL_ERR_ORIGIN = BIT(5),
    eAEL_ERR_SEND = BIT(6),

    eAEL_ERR_NULL = BIT(7),
    eAEL_ERR_COUNT = BIT(8),
    eAEL_ERR_IP = BIT(9),

    eAEL_ERR_SOCKET = BIT(10),
    eAEL_ERR_RECV = BIT(11),

    // Fatal Errors - AEL Cannot Continue in this state, do not retry call
    eAEL_ERR_FATAL = BIT(12),
};

typedef enum aurora_external_logger_error_e eAEL_error;

#endif // _AEL_ERROR_H_
