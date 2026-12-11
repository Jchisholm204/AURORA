# AFV correctness suite: instance lifecycle, in-memory metadata, metadata
# persistence, and checkpoint I/O. One binary per surface; every CppUTest
# test is registered as its own CTest test with an exact-match filter.
# Subproject added via add_subdirectory() from ctests/CMakeLists.txt.

set(afv_surfaces instance metadata persist checkpoint)

# The CppUTest test list per surface. These names MUST match the TEST_C
# names in test_afv_<surface>.c exactly; afv_test_inventory.sh enforces it
# (a filter that matches nothing fails, but an unregistered test would
# silently never run).
set(afv_instance_TESTS
    create_destroy
    create_null_path
    create_missing_dir
    get_rank
    destroy_null_safe
    # RED (bug ledger): fails until the AFV bug is fixed
    destroy_with_open_checkpoint_keeps_handle
)
set(afv_metadata_TESTS
    create_fields
    size_consistency
    set_version
    set_name
    add_region_ok
    add_region_invalid
    add_region_capacity
    add_region_duplicate
    get_region_lookup
    verify_rejects
    check_match
    # RED (bug ledger): fails until the AFV bug is fixed
    set_name_overlength_rejected
)
set(afv_persist_TESTS
    write_read_roundtrip
    read_latest
    read_missing
    write_invalid
    filename_layout
    rank_isolation
    corrupt_metadata
    group_wildcard_read
    # RED (bug ledger): fails until the AFV bug is fixed
    read_latest_dashed_name
)
set(afv_checkpoint_TESTS
    create_write_close_read
    create_invalid
    close_unfilled_refused
    write_overflow_clamps
    read_overflow_clamps
    head_tracking
    regions_lists
    find_index_errors
    accessors_null_safe
    multi_version
    zero_region_checkpoint
    # RED (bug ledger): fail until the AFV bugs are fixed
    create_overlength_name_rejected
    ec_flag_roundtrip
    negative_group_id_roundtrip
)

foreach(surface IN LISTS afv_surfaces)
    add_executable(test_afv_${surface}
        afv_test_main.cpp
        test_afv_${surface}_reg.cpp
        test_afv_${surface}.c
    )
    target_link_libraries(test_afv_${surface} PRIVATE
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
    target_compile_definitions(test_afv_${surface} PRIVATE
        CPPUTEST_USE_MALLOC_MACROS
    )
    # afv_checkpoint_create declares its name parameter as char[16], so GCC
    # warns (-Wstringop-overread) about every shorter string literal passed
    # to it. False positive: the implementation formats with %s / %.*s,
    # which stop at the NUL. (The misleading array parameter is a separate
    # API-hygiene note; changing the header is out of scope here.)
    target_compile_options(test_afv_${surface} PRIVATE -Wno-stringop-overread)
    # Coverage: no per-target flags — the root AURORA_COVERAGE block adds
    # --coverage to the global exe/shared linker flags, which is what makes
    # the instrumented aroc objects linkable. Test TUs stay uninstrumented
    # (scripts/afv-coverage.sh estimates common/src/afv only).

    # Per-test scratch under ${AURORA_CTEST_DIR} (cmake/testing.cmake), so
    # the source and build trees stay clean. AFV never creates directories,
    # so they are pre-created here at configure time.
    foreach(t IN LISTS afv_${surface}_TESTS)
        set(scratch_dir "${AURORA_CTEST_DIR}/afv/${surface}/${t}")
        file(MAKE_DIRECTORY "${scratch_dir}")
        add_test(NAME "afv.${surface}.${t}"
                 COMMAND test_afv_${surface} -st "${surface}.${t}")
        set_tests_properties("afv.${surface}.${t}" PROPERTIES
            LABELS "afv;${surface}"
            TIMEOUT 60
            WORKING_DIRECTORY "${scratch_dir}"
            ENVIRONMENT "AURORA_TEST_SCRATCH=${scratch_dir}"
        )
    endforeach()
endforeach()

# Inventory drift guard: diff each binary's own test list against the
# registration lists above.
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/afv_expected_tests.txt" "")
foreach(surface IN LISTS afv_surfaces)
    foreach(t IN LISTS afv_${surface}_TESTS)
        file(APPEND "${CMAKE_CURRENT_BINARY_DIR}/afv_expected_tests.txt"
             "${surface}.${t}\n")
    endforeach()
endforeach()

set(afv_inventory_bins "")
foreach(surface IN LISTS afv_surfaces)
    list(APPEND afv_inventory_bins $<TARGET_FILE:test_afv_${surface}>)
endforeach()

add_test(NAME afv.inventory
         COMMAND sh ${CMAKE_CURRENT_SOURCE_DIR}/afv_test_inventory.sh
                 "${CMAKE_CURRENT_BINARY_DIR}/afv_expected_tests.txt"
                 ${afv_inventory_bins})
set_tests_properties(afv.inventory PROPERTIES
    LABELS afv
    TIMEOUT 60
    WORKING_DIRECTORY "${AURORA_CTEST_DIR}/afv"
)