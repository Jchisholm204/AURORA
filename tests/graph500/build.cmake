# Graph500 Benchmark (MPI reference BFS)
#
# Builds the baseline graph500 driver from the vendored reference implementation
# (no checkpoint backend). Usage: graph500 SCALE [edgefactor].

if(MPI_FOUND)
    set(GRAPH500_WORKING_DIR graph500)
    set(GRAPH500_SOURCES
        ${GRAPH500_WORKING_DIR}/src/main.c
        ${GRAPH500_WORKING_DIR}/src/utils.c
        ${GRAPH500_WORKING_DIR}/src/validate.c
        ${GRAPH500_WORKING_DIR}/src/bfs_reference.c
        ${GRAPH500_WORKING_DIR}/src/csr_reference.c
        ${GRAPH500_WORKING_DIR}/aml/aml.c
        ${GRAPH500_WORKING_DIR}/generator/graph_generator.c
        ${GRAPH500_WORKING_DIR}/generator/make_graph.c
        ${GRAPH500_WORKING_DIR}/generator/splittable_mrg.c
        ${GRAPH500_WORKING_DIR}/generator/utils.c
    )

    add_executable(graph500 ${GRAPH500_SOURCES})

    target_compile_definitions(graph500 PRIVATE
        GRAPH_GENERATOR_MPI
        REUSE_CSR_FOR_VALIDATION
        restrict=__restrict__
    )
    target_include_directories(graph500 PRIVATE
        ${GRAPH500_WORKING_DIR}/aml
    )
    # Tentative definitions shared across translation units (column in
    # bfs_reference.c and csr_reference.c) need -fcommon on GCC 10 and newer
    target_compile_options(graph500 PRIVATE -O3 -fcommon)
    target_link_libraries(graph500 PRIVATE
        ${CMAKE_PROJECT_NAME}::mpi
        pthread
        m
    )
else()
    message(WARNING "MPI Missing - Cannot Build Graph500 Benchmark")
endif()
