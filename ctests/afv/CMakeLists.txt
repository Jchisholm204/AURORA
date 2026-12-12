# AFV correctness suite: instance lifecycle, in-memory metadata, metadata
# persistence, and checkpoint I/O. One binary per surface; every CppUTest
# test is registered as its own CTest test with an exact-match filter.
# Subproject added via add_subdirectory() from ctests/CMakeLists.txt.
#
# This file is the template for new CppUTest suites: copy the suite dir,
# rename afv→<suite> here and in the test file names, and adjust the shared
# paths below only if needed.
#
# Test discovery is build-time and binary-driven (the standard
# discover-tests pattern, like gtest_discover_tests): each binary's
# POST_BUILD runs `afv_test_<surface> -ll`, the shared ctests/cpputest_discover.cmake
# turns the listing into a CTest include file, and TEST_INCLUDE_FILES makes
# ctest read it. The binary is the single source of truth, so there is no
# list to drift and no reconfigure when tests are added. Known gap (documented
# in docs/agent/ctest.md): a TEST_C body whose TEST_C_WRAPPER is missing from
# the _reg.cpp is not in the binary, so it is silently not registered.

# Surfaces are the test body files themselves: one test_afv_<surface>.c per
# surface, so adding a file is all it takes — the next build picks it up.
# CONFIGURE_DEPENDS re-globs for added/removed files; body contents are
# never read at configure time, so no CMAKE_CONFIGURE_DEPENDS is needed.
file(GLOB afv_body_files CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/test_afv_*.c")
list(SORT afv_body_files)
if(NOT afv_body_files)
    message(FATAL_ERROR
        "No test_afv_*.c body files found in ${CMAKE_CURRENT_SOURCE_DIR}")
endif()

foreach(_body IN LISTS afv_body_files)
    get_filename_component(_name "${_body}" NAME_WE)
    string(REGEX REPLACE "^test_afv_" "" surface "${_name}")

    # Target is afv_test_<surface>, not test_afv_<surface>: the latter collides
    # with the legacy tests/afv/ executables (CMake target names are global).
    add_executable(afv_test_${surface}
        ${CMAKE_CURRENT_SOURCE_DIR}/../cpputest_main.cpp
        test_afv_${surface}_reg.cpp
        test_afv_${surface}.c
    )
    target_link_libraries(afv_test_${surface} PRIVATE
        ${COMMON_LIBRARIES}
        ${CMAKE_PROJECT_NAME}::ucx
        ${CMAKE_PROJECT_NAME}::aroc
        CppUTest::CppUTest
    )
    # Test code frees arrays AFV allocated (afv_checkpoint_regions). aroc is
    # built with the plain allocator, but CppUTest force-includes its
    # malloc-interception macros into anything linking CppUTest; an
    # intercepted free() of an untracked pointer fails the test AND skips
    # the free. Opt the test TUs out so test and library share one allocator.
    target_compile_definitions(afv_test_${surface} PRIVATE
        CPPUTEST_USE_MALLOC_MACROS
    )
    # Coverage: no per-target flags — the root AURORA_COVERAGE block adds
    # --coverage to the global exe/shared linker flags, which is what makes
    # the instrumented aroc objects linkable. Test TUs stay uninstrumented;
    # the root `coverage` target (gcovr) filters the report to first-party
    # sources.

    # Discovery: after each build, run the binary's -ll listing and write it
    # out as one add_test() per test (exact -st filter, per-test scratch dir
    # pre-created by the helper under SCRATCH_ROOT_DIR). Red (bug ledger)
    # tests need no CMake annotation — their "why" lives in the in-source
    # "Bug ledger (RED)" banner blocks.
    set(_include "${CMAKE_CURRENT_BINARY_DIR}/${surface}_tests.cmake")
    add_custom_command(TARGET afv_test_${surface} POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            -DSUITE=afv
            -DBINARY=$<TARGET_FILE:afv_test_${surface}>
            -DSURFACE=${surface}
            -DOUTPUT=${_include}
            -DSCRATCH_ROOT_DIR=${SCRATCH_ROOT_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/../cpputest_discover.cmake
    )
    set_property(DIRECTORY APPEND PROPERTY TEST_INCLUDE_FILES "${_include}")
endforeach()