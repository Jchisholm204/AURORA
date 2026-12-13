# Failure Injection Wrapper (FIW): the shared wrapper library (libfiw.a)
# plus the crash_this_node* executables. Kept out of libaroc.a: executables
# link fiw + aroc. Subproject added from the root CMakeLists under
# BUILD_UTILITIES.

set(FIW_LIB_TARG fiw)

add_library(${FIW_LIB_TARG} STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fiw/fiw.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fiw/fiw_config.c
)

target_include_directories(${FIW_LIB_TARG} PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
)

target_compile_options(${FIW_LIB_TARG} PRIVATE ${GENERIC_COMPILE_OPTIONS})

# fiw.h exposes AEL/AOC types in the config struct, so aroc is a public
# dependency of the library and of every wrapper executable
target_link_libraries(${FIW_LIB_TARG} PUBLIC
    ${CMAKE_PROJECT_NAME}::aroc
)

# Wrappers that exist so far; future ones (sigstop, sysrq, hwpoison, mce)
# are one entry each in this list. Target name matches its source stem.
set(FIW_WRAPPERS crash_this_node crash_this_node_nofail
                 crash_this_node_sigfault)

# Install list collected from the same wrapper list, so a new wrapper can
# never be built but silently skipped by install()
set(FIW_INSTALL_TARGETS ${FIW_LIB_TARG})

foreach(targ ${FIW_WRAPPERS})
    add_executable(${targ}
        ${CMAKE_CURRENT_SOURCE_DIR}/src/${targ}.c
    )

    target_compile_options(${targ} PRIVATE ${GENERIC_COMPILE_OPTIONS})

    target_link_libraries(${targ} PRIVATE ${FIW_LIB_TARG})

    set_target_properties(${targ} PROPERTIES
        INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}"
    )

    list(APPEND FIW_INSTALL_TARGETS ${targ})
endforeach()

install(TARGETS ${FIW_INSTALL_TARGETS}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/include/fiw/fiw.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/fiw
)