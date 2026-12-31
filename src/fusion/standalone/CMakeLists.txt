# One recompiled game that runs by itself. No Qt in here, so that src/tests can use it.
add_library(fusion_standalone STATIC EXCLUDE_FROM_ALL
    export.cpp
    export.h
    program_icon.cpp
    program_icon.h
    standalone.cpp
    standalone.h
)
create_target_directory_groups(fusion_standalone)
target_link_libraries(fusion_standalone PRIVATE citra_common fusion_import json-headers)
