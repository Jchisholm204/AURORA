set(TARG ael_listener)

file(GLOB_RECURSE AEL_LISTENER_SOURCES FOLLOW_SYMLINKS 
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.c
    ${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp
)

add_executable(${TARG} 
    ${AEL_LISTENER_SOURCES}
)

target_include_directories(${TARG} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)

target_compile_options(${TARG} PRIVATE ${GENERIC_COMPILE_OPTIONS})

# The listener reads message fields (source IP/port, timestamp) that have no
# public accessors yet; it is first-party code, same as the ctests
target_compile_definitions(${TARG} PRIVATE AEL_INTERNAL)

set_target_properties(${TARG} PROPERTIES
    INSTALL_RPATH "$ORIGIN/../${CMAKE_INSTALL_LIBDIR}"
)

target_link_libraries(${TARG} PRIVATE
    ${COMMON_LIBRARIES}
    ${CMAKE_PROJECT_NAME}::aroc
)

install(TARGETS ${TARG}
    EXPORT ${TARG}Targets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}
)


