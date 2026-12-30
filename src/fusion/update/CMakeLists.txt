# Updates the program with a release from GitHub. No Qt in here, so that src/tests can use it.
add_library(fusion_update STATIC EXCLUDE_FROM_ALL
    install.cpp
    network.cpp
    parts.h
    place.cpp
    replace.cpp
    replace.h
    roots.h
    update.cpp
    update.h
    zip.cpp
    zip.h
)
create_target_directory_groups(fusion_update)
target_link_libraries(fusion_update PRIVATE citra_common cryptopp fusion_import httplib json-headers)
