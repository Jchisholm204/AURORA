# Failure Injection Wrapper (FIW): the shared wrapper library (libfiw.a)
# plus the crash_this_node_* executables. Kept out of libaroc.a: executables
# link fiw + aroc. Subproject added from the root CMakeLists under
# BUILD_UTILITIES.

set(FIW_LIB_TARG fiw)

add_library(${FIW_LIB_TARG} STATIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src/fiw.c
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

# Only the nofail wrapper exists so far; future wrappers (sigstop, sysrq,
# hwpoison, mce) are one add_executable each on the same library
set(NOFAIL_TARG crash_this_node_nofail)

add_executable(${NOFAIL_TARG}
    ${CMAKE_CURRENT_SOURCE_DIR}/src/crash_this_node_nofail.c
)

target_compile_options(${NOFAIL_TARG} PRIVATE ${GENERIC_COMPILE_OPTIONS})

target_link_libraries(${NOFAIL_TARG} PRIVATE ${FIW_LIB_TARG})

set_target_properties(${NOFAIL_TARG} PROPERTIES
    INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}"
)

install(TARGETS ${FIW_LIB_TARG} ${NOFAIL_TARG}
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)

install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/include/fiw/fiw.h
    DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/fiw
)