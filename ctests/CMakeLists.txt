# Correctness test suites, registered with CTest.
# Each suite is a subproject with its own CMakeLists.txt.
# Rules for adding suites: docs/agent/ctest.md

# CppUTest — the single test framework for this suite. It is C++ but ships a
# first-class C harness (TestHarness_c.h: TEST_C / CHECK_C), so current C tests
# stay .c and future C++ code (e.g. aul) uses the same framework. Added as a
# subdirectory, so its own tests/examples default off (PROJECT_IS_TOP_LEVEL=OFF).
set(CPPUTEST_EXTENSIONS OFF CACHE BOOL "" FORCE)
add_subdirectory(${CMAKE_SOURCE_DIR}/ctests/cpputest
                 ${CMAKE_BINARY_DIR}/ctests/cpputest)

add_subdirectory(afv)