# Correctness test suites, registered with CTest.
# Each suite is a subproject with its own CMakeLists.txt.
# Rules for adding suites: docs/agent/ctest.md

# CppUTest — the single test framework for this suite. It is C++ but ships a
# first-class C harness (TestHarness_c.h: TEST_C / CHECK_C), so current C tests
# stay .c and future C++ code (e.g. aul) uses the same framework. Added as a
# subdirectory, so its own tests/examples default off (PROJECT_IS_TOP_LEVEL=OFF).
#
# Under AddressSanitizer (AURORA_ASAN), ASan/LSan owns all memory tracking.
# CppUTest's own leak detector (global operator new override + malloc
# interception) conflicts with ASan's interception and yields spurious leak
# failures, so disable it here. Normal builds keep CppUTest's detector; the
# afv suite separately opts its test TUs out of the malloc-interception macros.
# Forced both ways so a build dir reused from an ASAN=ON configure does not
# keep the detector disabled after toggling back to a normal build.
set(CPPUTEST_MEM_LEAK_DETECTION_DISABLED ${AURORA_ASAN} CACHE BOOL "" FORCE)
set(CPPUTEST_EXTENSIONS OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_SOURCE_DIR}/ctests/cpputest
                 ${CMAKE_BINARY_DIR}/ctests/cpputest)

# Root of the scratch area correctness tests write to (checkpoint files,
# logs); each suite hangs its own subdir off this. Override per machine at
# configure time: cmake -DSCRATCH_ROOT_DIR=/scratch/aurora-ctest ...
set(SCRATCH_ROOT_DIR "/tmp/aurora-ctest"
    CACHE PATH "Root directory for CTest scratch data")

add_subdirectory(afv)
add_subdirectory(aoc)
add_subdirectory(ael)
add_subdirectory(alg)
# The FIW suite links libfiw, which only exists when utilities are built
if(BUILD_UTILITIES)
    add_subdirectory(fiw)
endif()
