if (ENABLE_QT)
    add_subdirectory(launcher)
endif()

option(ENABLE_FUSION_HEADLESS "Build fusion_headless, which plays a game without a window for tests" ON)

if (ENABLE_FUSION_HEADLESS)
    add_executable(fusion_headless
        headless/headless_input.cpp
        headless/headless_input.h
        headless/main.cpp
    )
    create_target_directory_groups(fusion_headless)
    target_link_libraries(fusion_headless PRIVATE citra_common citra_core video_core audio_core
                                                  input_common network lodepng)
    target_link_libraries(fusion_headless PRIVATE ${PLATFORM_LIBRARIES} Threads::Threads)
endif()

find_program(CARGO cargo)
if (ENABLE_QT AND CARGO)
    set(FUSION_RECOMPILER_DEFAULT ON)
else()
    set(FUSION_RECOMPILER_DEFAULT OFF)
endif()
option(ENABLE_FUSION_RECOMPILER
       "Build the recompiler and put it next to the application (needs Rust)"
       ${FUSION_RECOMPILER_DEFAULT})

if (ENABLE_FUSION_RECOMPILER)
    if (NOT CARGO)
        message(FATAL_ERROR "ENABLE_FUSION_RECOMPILER needs Rust's cargo, see https://rustup.rs")
    endif()
    set(RECOMPILER_SOURCE ${PROJECT_SOURCE_DIR}/tools/recompiler)
    set(RECOMPILER_TARGET ${CMAKE_CURRENT_BINARY_DIR}/recompiler)
    set(RECOMPILER_NAME 3dsrecomp${CMAKE_EXECUTABLE_SUFFIX})
    # cargo knows by itself whether there is anything to do.
    add_custom_target(fusion_recompiler ALL
        COMMAND ${CARGO} build --release --locked --manifest-path ${RECOMPILER_SOURCE}/Cargo.toml
                --target-dir ${RECOMPILER_TARGET}
        COMMAND ${CMAKE_COMMAND} -E make_directory
                ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/recompiler
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                ${RECOMPILER_TARGET}/release/${RECOMPILER_NAME}
                ${CMAKE_RUNTIME_OUTPUT_DIRECTORY}/recompiler/${RECOMPILER_NAME}
        WORKING_DIRECTORY ${RECOMPILER_SOURCE}
        USES_TERMINAL
        VERBATIM)
endif()
