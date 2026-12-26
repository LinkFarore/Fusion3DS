set(CMAKE_MODULE_PATH ${CMAKE_MODULE_PATH} ${PROJECT_SOURCE_DIR}/CMakeModules)

add_library(citra_room STATIC EXCLUDE_FROM_ALL
    precompiled_headers.h
    citra_room.cpp
    citra_room.h
    citra_room.rc
)

# Ninja does not know which files a resource script takes in, and would keep an old icon
set_source_files_properties(citra_room.rc PROPERTIES OBJECT_DEPENDS
    "${PROJECT_SOURCE_DIR}/dist/azahar.ico;${PROJECT_SOURCE_DIR}/dist/azahar.manifest"
)

create_target_directory_groups(citra_room)

target_link_libraries(citra_room PRIVATE citra_common network)
if (ENABLE_WEB_SERVICE)
    target_link_libraries(citra_room PRIVATE web_service)
endif()

target_link_libraries(citra_room PRIVATE cryptopp)
if (MSVC)
    target_link_libraries(citra_room PRIVATE getopt)
endif()
target_link_libraries(citra_room PRIVATE ${PLATFORM_LIBRARIES} Threads::Threads)

if(UNIX AND NOT APPLE)
    install(TARGETS citra_room RUNTIME DESTINATION "${CMAKE_INSTALL_PREFIX}/bin")
endif()

if (CITRA_USE_PRECOMPILED_HEADERS)
    target_precompile_headers(citra_room PRIVATE precompiled_headers.h)
endif()
