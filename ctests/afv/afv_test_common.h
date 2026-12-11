/**
 * @file afv_test_common.h
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief Shared helpers for the AFV correctness tests (scratch dirs, memory
 *        patterns, file-name construction).
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#ifndef _AFV_TEST_COMMON_H_
#define _AFV_TEST_COMMON_H_

#include "afv/afv_metadata.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

// Arbitrary but deterministic region IDs and byte patterns, ported from the
// original AFV fill/verify helpers so old and new tests stay comparable.
#define RGN_ID(i) ((uint64_t) ((i) + 1) * 2)

#define MEM_PATTERN(i, seed)                                                    \
    ((uint8_t) ((((i)&0xC3) * ((size_t) (seed) + 2 * (size_t) (i))) & 0xFF))

// Fill `mem` with the deterministic pattern for `seed`.
static inline void afv_test_fillmem(void *mem, size_t size, size_t seed) {
    if (!mem) {
        return;
    }
    for (size_t i = 0; i < size; i++) {
        ((uint8_t *) mem)[i] = MEM_PATTERN(i, seed);
    }
}

// Zero `mem` (read-verification buffers start clean).
static inline void afv_test_cleanmem(void *mem, size_t size) {
    if (!mem) {
        return;
    }
    memset(mem, 0, size);
}

// Verify `mem` matches the pattern; returns the index of the first mismatch,
// or SIZE_MAX when everything matches. Tests CHECK this — no assert-only
// success paths (docs/agent/ctest.md rule 4).
static inline size_t afv_test_verify_pattern(const void *mem, size_t size,
                                             size_t seed) {
    const uint8_t *p = (const uint8_t *) mem;
    for (size_t i = 0; i < size; i++) {
        if (p[i] != MEM_PATTERN(i, seed)) {
            return i;
        }
    }
    return SIZE_MAX;
}

// Scratch directory for the running test. CTest sets AURORA_TEST_SCRATCH per
// test (see cpputest_discover.cmake); there is no fallback — a run without
// the variable is a user error and dies loudly. Otherwise the directory is
// expected to already exist (created at discovery time); mkdir() here covers
// manual pre-creation, and a path that cannot be made returns NULL.
static inline char *afv_test_scratch(void) {
    const char *env = getenv("AURORA_TEST_SCRATCH");
    if (!env || env[0] == '\0') {
        fprintf(stderr,
                "AURORA_TEST_SCRATCH is not set; run via ctest or set it "
                "manually\n");
        exit(1);
    }
    struct stat st;
    if (stat(env, &st) == 0 && S_ISDIR(st.st_mode)) {
        return (char *) env;
    }
    if (mkdir(env, 0755) == 0 || errno == EEXIST) {
        return (char *) env;
    }
    return NULL;
}

// Build "<scratch>/<name>-<version>-<rank>-<gid>.afvmeta" the way AFV does
// (afv.c uses %.*s with AFV_CKPT_NAME_LEN precision). Negative on truncation.
static inline int afv_test_meta_path(char *buf, size_t buflen,
                                     const char *scratch, const char *name,
                                     long version, unsigned long rank,
                                     long gid) {
    return snprintf(buf, buflen, "%s/%.*s-%ld-%lu-%ld.afvmeta", scratch,
                    AFV_CKPT_NAME_LEN, name, version, rank, gid);
}

// Build "<scratch>/<name>-<version>-<rank>-<gid>.afvdat" (data file).
static inline int afv_test_data_path(char *buf, size_t buflen,
                                     const char *scratch, const char *name,
                                     long version, unsigned long rank,
                                     long gid) {
    return snprintf(buf, buflen, "%s/%.*s-%ld-%lu-%ld.afvdat", scratch,
                    AFV_CKPT_NAME_LEN, name, version, rank, gid);
}

#endif // _AFV_TEST_COMMON_H_