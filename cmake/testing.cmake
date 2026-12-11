# testing.cmake
# Central configuration for the CTest correctness pipeline.
# Included from the root CMakeLists.txt when BUILD_TESTING is ON.

# Root of the scratch area correctness tests write to (checkpoint files,
# logs). Test suites hang their own subdirectory off this (e.g. <dir>/afv).
# Override per machine at configure time:
#   cmake -DAURORA_CTEST_DIR=/scratch/aurora-ctest ...
set(AURORA_CTEST_DIR "/tmp/aurora-ctest"
    CACHE PATH "Root directory for CTest scratch data")
