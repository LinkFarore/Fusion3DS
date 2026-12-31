add_library(citra-android SHARED
    android_common/android_common.cpp
    android_common/android_common.h
    applets/mii_selector.cpp
    applets/mii_selector.h
    applets/swkbd.cpp
    applets/swkbd.h
    input_manager.cpp
    input_manager.h
    camera/ndk_camera.cpp
    camera/ndk_camera.h
    camera/still_image_camera.cpp
    camera/still_image_camera.h
    cheats/cheat.cpp
    cheats/cheat.h
    cheats/cheat_engine.cpp
    config.cpp
    config.h
    default_ini.h
    emu_window/emu_window.cpp
    emu_window/emu_window.h
    fusion_pieces.cpp
    fusion_profile.cpp
    fusion_recompiler.cpp
    fusion_screen_look.cpp
    fusion_settings.cpp
    fusion_slow_game.cpp
    fusion_themes.cpp
    game_info.cpp
    game_loop.cpp
    game_loop.h
    game_runs.h
    id_cache.cpp
    id_cache.h
    jni_setting_keys.cpp
    multiplayer.cpp
    multiplayer.h
    native.cpp
    ndk_motion.cpp
    ndk_motion.h
    performance_hint.cpp
    performance_hint.h
    system_save_game.cpp
    native_log.cpp
)

# Fusion3DS: the parts of the home screen that need no Qt
set(LAUNCHER ${PROJECT_SOURCE_DIR}/src/fusion/launcher)
target_sources(citra-android PRIVATE
    ${LAUNCHER}/audio.cpp
    ${LAUNCHER}/synth.cpp
    ${LAUNCHER}/theme_file.cpp
    ${LAUNCHER}/wave_file.cpp
)
target_link_libraries(citra-android PRIVATE lodepng)

target_link_libraries(citra-android PRIVATE audio_core citra_common citra_core input_common network)
target_link_libraries(citra-android PRIVATE android camera2ndk inih jnigraphics log mediandk yuv)

if (ENABLE_OPENGL)
    target_sources(citra-android PRIVATE
        emu_window/emu_window_gl.cpp
        emu_window/emu_window_gl.h
    )
    target_link_libraries(citra-android PRIVATE EGL glad)
endif()
if (ENABLE_VULKAN)
    target_sources(citra-android PRIVATE
        emu_window/emu_window_vk.cpp
        emu_window/emu_window_vk.h
    )
    if ("arm64" IN_LIST ARCHITECTURE)
        target_link_libraries(citra-android PRIVATE adrenotools)
        # Fusion3DS: loaded by name while a game starts, so nothing else makes Gradle build them.
        add_dependencies(citra-android hook_impl main_hook file_redirect_hook gsl_alloc_hook)
    endif()
endif()

set(CPACK_PACKAGE_EXECUTABLES ${CPACK_PACKAGE_EXECUTABLES} citra-android)
