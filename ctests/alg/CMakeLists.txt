# ALG correctness suite: in-memory group tracking and the UDP loopback
# surface. One binary per surface; every CppUTest test is registered as its
# own CTest test with an exact-match filter.
# Subproject added via add_subdirectory() from ctests/CMakeLists.txt.
#
# Follows the ctests/aoc template: build-time, binary-driven test discovery
# via the shared ctests/cpputest_discover.cmake (see docs/agent/ctest.md).
# The binary is the single source of truth — no hand-written test list to
# drift, no reconfigure when tests are added.

# Surfaces are the test body files themselves: one test_alg_<surface>.c per
# surface, so adding a file is all it takes — the next build picks it up.
file(GLOB alg_body_files CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/test_alg_*.c")
list(SORT alg_body_files)
if(NOT alg_body_files)
    message(FATAL_ERROR
        "No test_alg_*.c body files found in ${CMAKE_CURRENT_SOURCE_DIR}")
endif()

foreach(_body IN LISTS alg_body_files)
    get_filename_component(_name "${_body}" NAME_WE)
    string(REGEX REPLACE "^test_alg_" "" surface "${_name}")

    add_executable(alg_test_${surface}
        ${CMAKE_CURRENT_SOURCE_DIR}/../cpputest_main.cpp
        test_alg_${surface}_reg.cpp
        test_alg_${surface}.c
    )
    target_link_libraries(alg_test_${surface} PRIVATE
        ${COMMON_LIBRARIES}
        ${CMAKE_PROJECT_NAME}::aroc
        CppUTest::CppUTest
    )
    # ALG instances are allocated with the plain allocator inside aroc;
    # CppUTest force-includes its malloc-interception macros into anything
    # linking CppUTest. Opt the test TUs out so test and library share one
    # allocator (same reasoning as ctests/afv).
    target_compile_definitions(alg_test_${surface} PRIVATE
        CPPUTEST_USE_MALLOC_MACROS
    )
    # The tracking surface synthesizes received messages in memory (the
    # source endpoint has no public setter), so it builds with the AEL
    # internal layout visible, and with ALG_INTERNAL to see the compile-time
    # tracker cap the test exercises — the same first-party allowance the
    # ael_listener build makes. The ordering surface also synthesizes
    # received messages, so it needs AEL_INTERNAL only. The loopback surface
    # receives over real sockets and stays on the public API only.
    if("${surface}" STREQUAL "tracking")
        target_compile_definitions(alg_test_${surface}
            PRIVATE AEL_INTERNAL ALG_INTERNAL)
    elseif("${surface}" STREQUAL "ordering")
        target_compile_definitions(alg_test_${surface}
            PRIVATE AEL_INTERNAL)
    endif()

    # Discovery: after each build, run the binary's -ll listing and write it
    # out as one add_test() per test (exact -st filter, per-test scratch dir
    # pre-created by the helper under SCRATCH_ROOT_DIR).
    set(_include "${CMAKE_CURRENT_BINARY_DIR}/${surface}_tests.cmake")
    add_custom_command(TARGET alg_test_${surface} POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -DSUITE=alg
            -DBINARY=$<TARGET_FILE:alg_test_${surface}>
            -DSURFACE=${surface}
            -DOUTPUT=${_include}
            -DSCRATCH_ROOT_DIR=${SCRATCH_ROOT_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/../cpputest_discover.cmake
    )
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES "${_include}")
endforeach()