# Test Discovery (build.cmake):
# Compiles a sample program to verify lib-server connection and proper runtime

add_executable(test_afv_metadata ${CMAKE_CURRENT_SOURCE_DIR}/afv/test_afv_metadata.c)
add_executable(test_afv_checkpoint ${CMAKE_CURRENT_SOURCE_DIR}/afv/test_afv_checkpoint.c)
add_executable(test_afv_restore ${CMAKE_CURRENT_SOURCE_DIR}/afv/test_afv_restore.c)

target_link_libraries(test_afv_metadata PRIVATE 
    ${COMMON_LIBRARIES}
    ${CMAKE_PROJECT_NAME}::ucx
    ${CMAKE_PROJECT_NAME}::aroc
)

target_link_libraries(test_afv_checkpoint PRIVATE 
    ${COMMON_LIBRARIES}
    ${CMAKE_PROJECT_NAME}::ucx
    ${CMAKE_PROJECT_NAME}::aroc
)

target_link_libraries(test_afv_restore PRIVATE 
    ${COMMON_LIBRARIES}
    ${CMAKE_PROJECT_NAME}::ucx
    ${CMAKE_PROJECT_NAME}::aroc
)

# CTest correctness tests. Scratch data lives under AURORA_CTEST_DIR (see
# cmake/testing.cmake) so the source and build trees stay clean. AFV fails
# fatally when its test directory does not exist and never creates it, so
# each test sets its scratch dir up first.
set(afv_ctest_scratch "${AURORA_CTEST_DIR}/afv")

# 4 regions of 1 MB each: fast, and a multiple of the default 512 KB write block
add_test(NAME afv.metadata
         COMMAND sh -c "rm -rf '${afv_ctest_scratch}/metadata' && mkdir -p '${afv_ctest_scratch}/metadata' && exec $<TARGET_FILE:test_afv_metadata> '${afv_ctest_scratch}/metadata' 4 1")

add_test(NAME afv.checkpoint
         COMMAND sh -c "rm -rf '${afv_ctest_scratch}/checkpoint' && mkdir -p '${afv_ctest_scratch}/checkpoint' && exec $<TARGET_FILE:test_afv_checkpoint> '${afv_ctest_scratch}/checkpoint' 4 1")

# Restores the checkpoint written by afv.checkpoint, so it shares that scratch
# dir and must run afterwards with identical region layout
add_test(NAME afv.restore
         COMMAND sh -c "exec $<TARGET_FILE:test_afv_restore> '${afv_ctest_scratch}/checkpoint' 4 1")

set_tests_properties(afv.metadata afv.checkpoint afv.restore PROPERTIES
    LABELS afv
    TIMEOUT 60)
set_tests_properties(afv.restore PROPERTIES DEPENDS afv.checkpoint)

