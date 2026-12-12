cmake_minimum_required(VERSION 3.21)

project(AURORA VERSION 0.0.3)

# Install Configuration
include(GNUInstallDirs REQUIRED)
include(CMakePackageConfigHelpers REQUIRED)

# Language Options
enable_language(C)
set(CMAKE_C_STANDARD 11)
# Ensure ISO C
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

# C++ is required by the CppUTest test framework (ctests/cpputest) and is
# kept enabled for future C++ code (e.g. in aul). No first-party .cpp exists yet.
enable_language(CXX)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Add additional include directories for standard libraries
include_directories(SYSTEM ${CMAKE_C_COMPILER_INCLUDE_DIRS})

# Set additional compiler flags (e.g., include paths for standard libraries)
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -isystem ${CMAKE_C_COMPILER_INCLUDE_DIRS}")

# Enable export of compile_commands.json
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(GENERIC_COMPILE_OPTIONS
    -Wall
    -Wextra
    -Wpedantic
    -pedantic
    # Include Debug Symbols
    -g
    # Color Logs
    -DLOG_USE_COLOR
    # Optimization level is appended with the AURORA_COVERAGE block below:
    # -O0 keeps gcov line attribution honest, -O2 otherwise.
)

option(BUILD_TESTING "Enable Compilation of Test Files" OFF)
option(BUILD_UTILITIES "Enable Compilation of Utilities" ON)
# gcov instrumentation for the first-party targets — it rides
# GENERIC_COMPILE_OPTIONS (consumed by aroc, aul, server, ael_listener), so
# no per-target flags. Requires BUILD_TESTING; report with the coverage
# target (gcovr), see docs/agent/ctest.md.
option(AURORA_COVERAGE "Build with gcov coverage instrumentation" OFF)
if(AURORA_COVERAGE)
    if(NOT BUILD_TESTING)
        message(WARNING
            "AURORA_COVERAGE=ON with BUILD_TESTING=OFF: first-party code is "
            "instrumented but no tests run, so no coverage data is produced")
    endif()
    # --coverage rides GENERIC_COMPILE_OPTIONS so every first-party target
    # consuming it (aroc, aul, server, ael_listener) is instrumented — no
    # per-target flags. -O0 keeps gcov line attribution honest; the -O2
    # default would merge and misattribute lines.
    list(APPEND GENERIC_COMPILE_OPTIONS -O0 --coverage)
    # The instrumented targets reference __gcov_*; every linked executable
    # and shared library (server, libaul, tests) needs libgcov, which
    # --coverage adds at link time.
    string(APPEND CMAKE_EXE_LINKER_FLAGS " --coverage")
    string(APPEND CMAKE_SHARED_LINKER_FLAGS " --coverage")

    # `coverage` is aggregate-only: it reads the .gcda a prior test run left
    # behind and never reruns tests.
    # shortcut: gcov counters merge across runs in one build dir — measure
    # from a fresh dir (or wiped .gcda); a CI job running ctest once per
    # job gets this for free.
    # gcovr matches --filter (re.match) against paths relative to its CWD,
    # not --root, so WORKING_DIRECTORY must be the source dir for the
    # source-relative filters below to anchor.
    find_program(GCOVR_EXECUTABLE gcovr)
    if(GCOVR_EXECUTABLE)
        add_custom_target(coverage
            COMMAND ${GCOVR_EXECUTABLE}
                --root ${PROJECT_SOURCE_DIR}
                --filter common/src/ --filter lib/src/ --filter server/src/
                ${PROJECT_BINARY_DIR}
            WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
            COMMENT "gcov line coverage of first-party sources (run ctest first)"
            VERBATIM)
    else()
        message(WARNING
            "AURORA_COVERAGE=ON but gcovr not found — 'coverage' target not "
            "added (pip install gcovr)")
    endif()
else()
    # Default optimization for non-coverage builds (was hardcoded in
    # GENERIC_COMPILE_OPTIONS; moved here so coverage can use -O0).
    list(APPEND GENERIC_COMPILE_OPTIONS -O2)
endif()

# AddressSanitizer + LeakSanitizer memory checking for the first-party
# targets. Like coverage, it rides GENERIC_COMPILE_OPTIONS (consumed by aroc,
# aul, server, ael_listener) so there are no per-target flags; the ASan
# runtime is linked into every executable/shared library via the linker flags
# below. This turns `ctest` into an automatic memory gate: any definite leak
# (LeakSanitizer) or heap error (AddressSanitizer) in any test fails that
# test, with the sanitizer report in the ctest output. Requires BUILD_TESTING;
# CppUTest's own leak detector is disabled under this mode because it
# conflicts with ASan's interception (see ctests/CMakeLists.txt).
# Usage: cmake -DAURORA_ASAN=ON ... && ctest. See docs/agent/ctest.md.
option(AURORA_ASAN "Build with AddressSanitizer/LeakSanitizer memory checking" OFF)
if(AURORA_ASAN)
    if(NOT BUILD_TESTING)
        message(WARNING
            "AURORA_ASAN=ON with BUILD_TESTING=OFF: first-party code is "
            "instrumented but no tests run, so no leak checks occur")
    endif()
    # -fsanitize=address rides GENERIC_COMPILE_OPTIONS so every first-party
    # target consuming it (aroc, aul, server, ael_listener) is instrumented.
    # -fno-omit-frame-pointer keeps sanitizer stacks symbolizable.
    list(APPEND GENERIC_COMPILE_OPTIONS -fsanitize=address -fno-omit-frame-pointer)
    # The instrumented code references ASan runtime symbols (__asan_*); every
    # linked executable and shared library needs libasan, which
    # -fsanitize=address adds at link time.
    string(APPEND CMAKE_EXE_LINKER_FLAGS " -fsanitize=address")
    string(APPEND CMAKE_SHARED_LINKER_FLAGS " -fsanitize=address")
endif()

# Libraries
include(${CMAKE_SOURCE_DIR}/cmake/FindUCX.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/FindMPI.cmake)
include(${CMAKE_SOURCE_DIR}/cmake/FindThreads.cmake)
# Requires - Threads, MPI
include(${CMAKE_SOURCE_DIR}/cmake/FindVeLOC.cmake)


set(COMMON_LIBRARIES
    m
    pthread
)

# Add All Subprojects
add_subdirectory(common)
add_subdirectory(server)
add_subdirectory(lib)
if(BUILD_TESTING)
    # Central CTest configuration (scratch directory etc.)
    include(${CMAKE_SOURCE_DIR}/cmake/testing.cmake)
    # Register tests for CTest (ctest --test-dir <build>)
    enable_testing()
    # Adds all test Subprojects
    add_subdirectory(tests)
    # Correctness suites run under CTest
    add_subdirectory(ctests)
endif()

if(BUILD_UTILITIES)
    # Loop in the utilities
    add_subdirectory(utilities/ael_listener)
endif()

# Install

write_basic_package_version_file(
    "${CMAKE_BINARY_DIR}/${CMAKE_PROJECT_NAME}ConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)

configure_package_config_file(
    "${CMAKE_SOURCE_DIR}/cmake/${CMAKE_PROJECT_NAME}Config.cmake.in"
    "${CMAKE_BINARY_DIR}/${CMAKE_PROJECT_NAME}Config.cmake"
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/${CMAKE_PROJECT_NAME}
)

install(FILES
    "${CMAKE_BINARY_DIR}/AURORAConfig.cmake"
    "${CMAKE_BINARY_DIR}/AURORAConfigVersion.cmake"
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/AURORA
)
