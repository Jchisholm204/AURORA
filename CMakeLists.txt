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
    # Optimization
    -O2
)

option(BUILD_TESTING "Enable Compilation of Test Files" OFF)
option(BUILD_UTILITIES "Enable Compilation of Utilities" ON)
# gcov instrumentation, currently scoped to common/src/afv only. Requires
# BUILD_TESTING; estimate coverage with scripts/afv-coverage.sh.
option(AURORA_COVERAGE "Build with gcov coverage instrumentation (AFV only)" OFF)
if(AURORA_COVERAGE)
    if(NOT BUILD_TESTING)
        message(WARNING
            "AURORA_COVERAGE=ON with BUILD_TESTING=OFF: common/src/afv is "
            "instrumented but no tests run, so no coverage data is produced")
    endif()
    # aroc carries gcov-instrumented AFV objects referencing __gcov_*; every
    # linked executable and shared library (server, libaul, tests) needs
    # libgcov, which --coverage adds at link time.
    string(APPEND CMAKE_EXE_LINKER_FLAGS " --coverage")
    string(APPEND CMAKE_SHARED_LINKER_FLAGS " --coverage")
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
