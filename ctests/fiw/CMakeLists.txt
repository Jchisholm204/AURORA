# FIW correctness suite: launch configuration parsing, the injection wait
# loop, and the pre-injection condition check. One binary per surface; every
# CppUTest test is registered
# as its own CTest test with an exact-match filter. Subproject added via
# add_subdirectory() from ctests/CMakeLists.txt (guarded on BUILD_UTILITIES
# there, since the suite links libfiw).
#
# Follows the ctests/ael template: build-time, binary-driven test discovery
# via the shared ctests/cpputest_discover.cmake (see docs/agent/ctest.md).

file(GLOB fiw_body_files CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/test_fiw_*.c")
list(SORT fiw_body_files)
if(NOT fiw_body_files)
    message(FATAL_ERROR
        "No test_fiw_*.c body files found in ${CMAKE_CURRENT_SOURCE_DIR}")
endif()

foreach(_body IN LISTS fiw_body_files)
    get_filename_component(_name "${_body}" NAME_WE)
    string(REGEX REPLACE "^test_fiw_" "" surface "${_name}")

    add_executable(fiw_test_${surface}
        ${CMAKE_CURRENT_SOURCE_DIR}/../cpputest_main.cpp
        test_fiw_${surface}_reg.cpp
        test_fiw_${surface}.c
    )
    target_link_libraries(fiw_test_${surface} PRIVATE
        ${COMMON_LIBRARIES}
        fiw
        CppUTest::CppUTest
    )
    # libfiw and aroc allocate with the plain allocator; CppUTest
    # force-includes its malloc-interception macros into anything linking
    # CppUTest. Opt the test TUs out so test and library share one
    # allocator (same reasoning as ctests/ael).
    target_compile_definitions(fiw_test_${surface} PRIVATE
        CPPUTEST_USE_MALLOC_MACROS
    )

    # Discovery: after each build, run the binary's -ll listing and write it
    # out as one add_test() per test (exact -st filter, per-test scratch dir
    # pre-created by the helper under SCRATCH_ROOT_DIR).
    set(_include "${CMAKE_CURRENT_BINARY_DIR}/${surface}_tests.cmake")
    add_custom_command(TARGET fiw_test_${surface} POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -DSUITE=fiw
            -DBINARY=$<TARGET_FILE:fiw_test_${surface}>
            -DSURFACE=${surface}
            -DOUTPUT=${_include}
            -DSCRATCH_ROOT_DIR=${SCRATCH_ROOT_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/../cpputest_discover.cmake
    )
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES "${_include}")
endforeach()