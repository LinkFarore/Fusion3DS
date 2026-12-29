# Brings saves and settings over from Azahar. No Qt in here, so that src/tests can use it.
add_library(fusion_import STATIC EXCLUDE_FROM_ALL
    import_files.cpp
    import_files.h
    import_folder.cpp
    import_folder.h
    import_run.cpp
    import_settings.cpp
    import_settings.h
    running.cpp
    running.h
    ../mii/mii_file.cpp
    ../mii/mii_file.h
)
create_target_directory_groups(fusion_import)
target_link_libraries(fusion_import PRIVATE citra_common)
