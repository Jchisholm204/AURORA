# AEL correctness suite: message object API, loopback send/recv wire
# behavior, and hostile-datagram validation. One binary per surface; every
# CppUTest test is registered as its own CTest test with an exact-match
# filter. Subproject added via add_subdirectory() from ctests/CMakeLists.txt.
#
# Follows the ctests/aoc template: build-time, binary-driven test discovery
# via the shared ctests/cpputest_discover.cmake (see docs/agent/ctest.md).
# The binary is the single source of truth — no hand-written test list to
# drift, no reconfigure when tests are added.

# Surfaces are the test body files themselves: one test_ael_<surface>.c per
# surface, so adding a file is all it takes — the next build picks it up.
file(GLOB ael_body_files CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/test_ael_*.c")
list(SORT ael_body_files)
if(NOT ael_body_files)
    message(FATAL_ERROR
        "No test_ael_*.c body files found in ${CMAKE_CURRENT_SOURCE_DIR}")
endif()

foreach(_body IN LISTS ael_body_files)
    get_filename_component(_name "${_body}" NAME_WE)
    string(REGEX REPLACE "^test_ael_" "" surface "${_name}")

    add_executable(ael_test_${surface}
        ${CMAKE_CURRENT_SOURCE_DIR}/../cpputest_main.cpp
        test_ael_${surface}_reg.cpp
        test_ael_${surface}.c
    )
    target_link_libraries(ael_test_${surface} PRIVATE
        ${COMMON_LIBRARIES}
        ${CMAKE_PROJECT_NAME}::aroc
        CppUTest::CppUTest
    )
    # AEL handles and heap messages are allocated with the plain allocator
    # inside aroc; CppUTest force-includes its malloc-interception macros into
    # anything linking CppUTest. Opt the test TUs out so test and library
    # share one allocator (same reasoning as ctests/aoc).
    target_compile_definitions(ael_test_${surface} PRIVATE
        CPPUTEST_USE_MALLOC_MACROS
    )

    # Discovery: after each build, run the binary's -ll listing and write it
    # out as one add_test() per test (exact -st filter, per-test scratch dir
    # pre-created by the helper under SCRATCH_ROOT_DIR).
    set(_include "${CMAKE_CURRENT_BINARY_DIR}/${surface}_tests.cmake")
    add_custom_command(TARGET ael_test_${surface} POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -DSUITE=ael
            -DBINARY=$<TARGET_FILE:ael_test_${surface}>
            -DSURFACE=${surface}
            -DOUTPUT=${_include}
            -DSCRATCH_ROOT_DIR=${SCRATCH_ROOT_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/../cpputest_discover.cmake
    )
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES "${_include}")
endforeach()