/**
 * @file aoc_block.c
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief AOC block wire format: block allocation, receive-side pointer
 *        reconstruction (aoc_ptr_init), and serialized size
 *        (aoc_instance_size)
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-12
 *
 * @copyright Copyright (c) 2026
 */

#define AOC_INTERNAL

#include "aoc/aoc.h"

#include "log.h"

#include <malloc.h>
#include <string.h>

// Block layout (single contiguous allocation, safe to send over the network):
//   [aoc_hndl struct][log_clients array][persistent_path string]
//   [log_file_dir string]

aoc_hndl *_aoc_alloc(size_t n_log_clients, size_t persistent_len,
                     size_t log_file_dir_len) {
    const size_t clients_size = n_log_clients * sizeof(aoc_connection_t);
    const size_t total =
        sizeof(aoc_hndl) + clients_size + persistent_len + log_file_dir_len;

    uint8_t *block = calloc(1, total);
    if (!block) {
        return NULL;
    }

    aoc_hndl *pConfig = (aoc_hndl *) block;
    char *base = (char *) block;

    if (n_log_clients > 0) {
        pConfig->log_clients = (aoc_connection_t *) (base + sizeof(aoc_hndl));
    }

    pConfig->persistent_path_offset =
        (uint32_t) (sizeof(aoc_hndl) + clients_size);
    pConfig->persistent_path = base + pConfig->persistent_path_offset;

    if (log_file_dir_len > 0) {
        pConfig->log_file_dir_offset =
            (uint32_t) (pConfig->persistent_path_offset + persistent_len);
        pConfig->log_file_dir = base + pConfig->log_file_dir_offset;
    }

    return pConfig;
}

aoc_hndl *aoc_ptr_init(void *ptr, size_t size) {
    if (!ptr || size < sizeof(aoc_hndl)) {
        log_error("NULL Parameter");
        return NULL;
    }

    aoc_hndl *pConfig = (aoc_hndl *) ptr;
    if (pConfig->n_log_clients > AOC_MAX_CLIENTS) {
        log_error("Too many log clients");
        return NULL;
    }

    char *base = (char *) ptr;
    if (size < sizeof(aoc_hndl) +
                    pConfig->n_log_clients * sizeof(aoc_connection_t)) {
        log_error("Truncated AOC block");
        return NULL;
    }

    pConfig->log_clients = pConfig->n_log_clients > 0
                               ? (aoc_connection_t *) (base + sizeof(aoc_hndl))
                               : NULL;

    // Strings: offsets must point past the struct+client array and fit in the
    // block; each string must be NUL-terminated inside it, without overlap
    const size_t strings_start =
        sizeof(aoc_hndl) +
        (size_t) pConfig->n_log_clients * sizeof(aoc_connection_t);
    if (pConfig->persistent_path_offset < strings_start ||
        pConfig->persistent_path_offset >= size) {
        log_error("Truncated AOC block");
        return NULL;
    }
    pConfig->persistent_path = base + pConfig->persistent_path_offset;
    const size_t pp_len =
        strnlen(pConfig->persistent_path, size - pConfig->persistent_path_offset);
    if (pp_len == size - pConfig->persistent_path_offset) {
        log_error("Truncated AOC block");
        return NULL;
    }

    if (pConfig->log_file_dir_offset > 0) {
        if (pConfig->log_file_dir_offset <=
                pConfig->persistent_path_offset + pp_len ||
            pConfig->log_file_dir_offset >= size) {
            // Overlaps the persistent string (or its NUL) or runs off the end
            log_error("Truncated AOC block");
            return NULL;
        }
        pConfig->log_file_dir = base + pConfig->log_file_dir_offset;
        if (strnlen(pConfig->log_file_dir,
                    size - pConfig->log_file_dir_offset) ==
            size - pConfig->log_file_dir_offset) {
            log_error("Truncated AOC block");
            return NULL;
        }
    } else {
        pConfig->log_file_dir = NULL;
    }

    return pConfig;
}

size_t aoc_instance_size(aoc_hndl *pHndl) {
    if (!pHndl) {
        log_error("NULL Parameter");
        return 0;
    }

    size_t n_clients = pHndl->n_log_clients;
    if (n_clients > AOC_MAX_CLIENTS) {
        log_error("Overflow");
        n_clients = AOC_MAX_CLIENTS;
    }

    size_t size = sizeof(aoc_hndl) + n_clients * sizeof(aoc_connection_t);
    if (pHndl->log_file_dir_offset > 0 && pHndl->log_file_dir) {
        size = pHndl->log_file_dir_offset + strlen(pHndl->log_file_dir) + 1;
    } else if (pHndl->persistent_path_offset > 0 && pHndl->persistent_path) {
        size =
            pHndl->persistent_path_offset + strlen(pHndl->persistent_path) + 1;
    }
    return size;
}
