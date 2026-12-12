/**
 * @file aoc_test_common.h
 * @author Jacob Chisholm (https://Jchisholm204.github.io)
 * @author Qwen4-35B-A3B OpenCode Free
 * @brief Shared helpers for the AOC correctness tests (scratch dirs).
 * @version 0.1
 * @date Created: 2026-12-11
 * @modified Last Modified: 2026-12-11
 *
 * @copyright Copyright (c) 2026
 */

#ifndef _AOC_TEST_COMMON_H_
#define _AOC_TEST_COMMON_H_

#include <errno.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

// Scratch directory for the running test. CTest sets AURORA_TEST_SCRATCH per
// test (see CMakeLists.txt); fall back to a mkdtemp under /tmp for manual
// runs. The CTest path is pre-created at configure time; the mkdtemp
// fallback creates its own.
static inline char *aoc_test_scratch(void) {
    const char *env = getenv("AURORA_TEST_SCRATCH");
    if (env && env[0] != '\0') {
        struct stat st;
        if (stat(env, &st) == 0 && S_ISDIR(st.st_mode)) {
            return (char *) env;
        }
        if (mkdir(env, 0755) == 0 || errno == EEXIST) {
            return (char *) env;
        }
        return NULL;
    }
    char tmpl[] = "/tmp/aurora-aoc-test-XXXXXX";
    return mkdtemp(tmpl);
}

#endif // _AOC_TEST_COMMON_H_