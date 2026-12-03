# miniWeather (MPI atmospheric benchmark, C++ variant)
#
# Builds the baseline miniWeather driver from the vendored c/ source. The run
# size is read at run time (nx nz sim_time output_freq); the compile-time values
# below are only the defaults. Output is written with Parallel-NetCDF, so the
# build needs pnetcdf.h and libpnetcdf (set PNETCDF_HOME to its install prefix).

if(MPI_FOUND)
    find_path(MINIWEATHER_PNETCDF_INCLUDE_DIR NAMES pnetcdf.h
        HINTS $ENV{PNETCDF_HOME}
        PATH_SUFFIXES include
    )
    find_library(MINIWEATHER_PNETCDF_LIBRARY NAMES pnetcdf
        HINTS $ENV{PNETCDF_HOME}
        PATH_SUFFIXES lib lib64
    )

    if(MINIWEATHER_PNETCDF_INCLUDE_DIR AND MINIWEATHER_PNETCDF_LIBRARY)
        add_executable(miniWeather miniWeather/c/miniWeather_mpi.cpp)

        target_compile_definitions(miniWeather PRIVATE
            _NX=100
            _NZ=50
            _SIM_TIME=1000
            _OUT_FREQ=10
            _DATA_SPEC=DATA_SPEC_THERMAL
        )
        target_include_directories(miniWeather PRIVATE
            ${MINIWEATHER_PNETCDF_INCLUDE_DIR}
        )
        target_compile_options(miniWeather PRIVATE -O3)
        target_link_libraries(miniWeather PRIVATE
            ${CMAKE_PROJECT_NAME}::mpi
            ${MINIWEATHER_PNETCDF_LIBRARY}
            m
        )
    else()
        message(WARNING "pnetcdf Missing - Cannot Build miniWeather Benchmark")
    endif()
else()
    message(WARNING "MPI Missing - Cannot Build miniWeather Benchmark")
endif()
