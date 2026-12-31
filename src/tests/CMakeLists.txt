add_executable(tests
    common/bit_field.cpp
    common/build_queue.cpp
    common/file_util.cpp
    common/logging.cpp
    common/param_package.cpp
    common/play_time_manager.cpp
    common/settings.cpp
    common/slot_vector.cpp
    core/arm/fastinterp_cache.cpp
    core/core_timing.cpp
    core/file_sys/ncch_container.cpp
    core/file_sys/patch.cpp
    core/file_sys/path_parser.cpp
    core/file_sys/state_paths.cpp
    core/hle/kernel/hle_ipc.cpp
    core/hle/kernel/new_3ds_speed.cpp
    core/memory/memory.cpp
    core/memory/vm_manager.cpp
    core/savestate.cpp
    core/test_console.h
    fusion/console_setup.cpp
    fusion/exact_check.cpp
    fusion/exact_position.cpp
    fusion/game_profile.cpp
    fusion/game_runs.cpp
    fusion/import_folder.cpp
    fusion/interpreted_share.cpp
    fusion/launcher_arrangement.cpp
    fusion/launcher_files.cpp
    fusion/mii.cpp
    fusion/mii_file.cpp
    fusion/news.cpp
    fusion/pack_files.cpp
    fusion/picture_bench.cpp
    fusion/picture_bench.h
    fusion/picture_bench_gl.cpp
    fusion/picture_bench_vk.cpp
    fusion/picture_bench_window.h
    fusion/presets.cpp
    fusion/processor_first.cpp
    fusion/random_program.h
    fusion/pieces.cpp
    fusion/pieces_drawing.cpp
    fusion/pipeline_queue.cpp
    fusion/screen_look.cpp
    fusion/screen_look_drawing.cpp
    fusion/slow_game.cpp
    fusion/small_screen.cpp
    fusion/small_screen_drawing.cpp
    fusion/standalone.cpp
    fusion/standalone_export.cpp
    fusion/sun.cpp
    fusion/picture_compare.h
    fusion/test_scene.cpp
    fusion/update.cpp
    ../fusion/headless/headless_input.cpp
    ../fusion/headless/headless_input.h
    ../fusion/launcher/arrangement.cpp
    ../fusion/launcher/arrangement.h
    ../fusion/launcher/sound.h
    ../fusion/launcher/theme_file.cpp
    ../fusion/launcher/theme_file.h
    ../fusion/launcher/wave_file.cpp
    ../fusion/launcher/wave_file.h
    ../fusion/news/entries.cpp
    ../fusion/news/entries.h
    ../fusion/news/news.cpp
    ../fusion/news/news.h
    ../fusion/presets/presets.cpp
    ../fusion/presets/presets.h
    ../android/app/src/main/jni/game_loop.cpp
    ../android/app/src/main/jni/game_loop.h
    ../android/app/src/main/jni/game_runs.h
    precompiled_headers.h
    audio_core/hle/hle.cpp
    audio_core/hle/source.cpp
    audio_core/lle/lle.cpp
    audio_core/audio_fixures.h
    audio_core/decoder_tests.cpp
    audio_core/fast_forward.cpp
    video_core/custom_textures.cpp
    video_core/opengl_es.cpp
    video_core/pack_life.cpp
    video_core/pica_types.cpp
    video_core/readbacks.cpp
    video_core/shader.cpp
    audio_core/merryhime_3ds_audio/merry_audio/merry_audio.cpp
    audio_core/merryhime_3ds_audio/merry_audio/merry_audio.h
    audio_core/merryhime_3ds_audio/merry_audio/service_fixture.cpp
    audio_core/merryhime_3ds_audio/merry_audio/service_fixture.h
    audio_core/merryhime_3ds_audio/audio_test_biquad_filter.cpp
)

# The scene of our own that the tests play
set_source_files_properties(fusion/processor_first.cpp fusion/test_scene.cpp PROPERTIES
    COMPILE_DEFINITIONS
    "FUSION3DS_TEST_SCENE=\"${PROJECT_SOURCE_DIR}/tools/lantern-isle/lantern-isle.3dsx\""
)

if (WIN32)
    target_sources(tests PRIVATE
        fusion/picture_bench_gl_win.cpp
        fusion/picture_bench_vk_win.cpp
        fusion/picture_bench_win.h
    )
    target_link_libraries(tests PRIVATE opengl32)
endif()

# Fusion3DS: compares the interpreter with the JIT, so it needs both
if ("x86_64" IN_LIST ARCHITECTURE OR "arm64" IN_LIST ARCHITECTURE)
    target_sources(tests PRIVATE
        core/arm/arm11_instructions.inc
        core/arm/fastinterp.cpp
        core/arm/random_code.h
        fusion/host_float.cpp
        fusion/recomp_store.cpp
        fusion/recompiled_code.cpp
    )
    target_link_libraries(tests PRIVATE dynarmic)
endif()

create_target_directory_groups(tests)

if (BSD STREQUAL "NetBSD")
    include(DisablePaxMprotect)
    disable_pax_mprotect(tests)
endif()

target_link_libraries(tests PRIVATE citra_common citra_core video_core audio_core fusion_import
                                    fusion_standalone fusion_update)
target_link_libraries(tests PRIVATE ${PLATFORM_LIBRARIES} catch2 cryptopp json-headers inih lodepng nihstro-headers Threads::Threads)
target_include_directories(tests PRIVATE $<TARGET_PROPERTY:video_core,BINARY_DIR>/host_shaders/include)
# The parts of the Android app that know nothing about Android
target_include_directories(tests PRIVATE ../android/app/src/main)

if (ENABLE_VULKAN)
    target_link_libraries(tests PRIVATE glslang glslang-default-resource-limits vulkan-headers vma)
endif()

if (ENABLE_OPENGL)
    target_link_libraries(tests PRIVATE glad)
endif()

if (ENABLE_OPENGL)
    target_link_libraries(tests PRIVATE glad)
endif()

if (ENABLE_VULKAN)
    target_link_libraries(tests PRIVATE vulkan-headers vma tsl::robin_map)
endif()

if (ENABLE_LIBRETRO)
    target_link_libraries(tests PRIVATE $<TARGET_OBJECTS:citra_libretro_common>)
endif()

if (ENABLE_SDL2)
    target_sources(tests PRIVATE
        fusion/controller_setup.cpp
        fusion/virtual_controller.h
        ../fusion/launcher/controller_setup.cpp
        ../fusion/launcher/controller_setup.h
    )
    target_link_libraries(tests PRIVATE input_common SDL2::SDL2)
endif()

add_test(NAME tests COMMAND tests)
if(NOT ANDROID AND (CMAKE_SYSTEM_NAME STREQUAL CMAKE_HOST_SYSTEM_NAME))
    catch_discover_tests(tests)
endif()


if (CITRA_USE_PRECOMPILED_HEADERS)
    target_precompile_headers(tests PRIVATE precompiled_headers.h)
endif()

# Bundle in-place on MSVC so dependencies can be resolved by builds.
if (MSVC)
    include(BundleTarget)
    bundle_target_in_place(tests)
endif()
