add_library(inih
    inih/ini.c
    inih/ini.h
    inih/cpp/INIReader.cpp
    inih/cpp/INIReader.h
)

create_target_directory_groups(inih)
target_include_directories(inih INTERFACE ./inih/cpp)

# Fusion3DS: without these, everything after the 199th character of a line is lost without a word,
# and the pages of a screen layout are longer. The largest game profile is 64 KB.
target_compile_definitions(inih PRIVATE
    INI_USE_STACK=0
    INI_ALLOW_REALLOC=1
    INI_MAX_LINE=65536
)
