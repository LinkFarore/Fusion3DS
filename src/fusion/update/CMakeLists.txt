# Updates the program with a release from GitHub. No Qt in here, so that src/tests can use it.
add_library(fusion_update STATIC EXCLUDE_FROM_ALL
    update.cpp
    update.h
)
create_target_directory_groups(fusion_update)
target_link_libraries(fusion_update PRIVATE citra_common)
