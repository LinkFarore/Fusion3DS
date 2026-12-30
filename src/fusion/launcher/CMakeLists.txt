# The home screen of the Qt application. src/tests also compiles some of these files by itself.
add_library(fusion_launcher STATIC EXCLUDE_FROM_ALL
    arrangement.cpp
    arrangement.h
    audio.cpp
    audio.h
    choice_picture.cpp
    choice_picture.h
    controller_setup.cpp
    controller_setup.h
    draw.cpp
    draw.h
    gamepad.cpp
    gamepad.h
    guide.cpp
    guide.h
    home_arrange.cpp
    home_paint.cpp
    home_screen.cpp
    home_screen.h
    look.cpp
    look.h
    mii_faces.cpp
    mii_faces.h
    mii_grid.cpp
    mii_grid.h
    popups.cpp
    popups.h
    sheet.cpp
    sheet.h
    sound.h
    style.cpp
    style.h
    style_icons.cpp
    style_icons.h
    style_motion.cpp
    style_motion.h
    style_paint.cpp
    style_parts.cpp
    style_parts.h
    synth.cpp
    synth.h
    theme.cpp
    theme.h
    theme_file.cpp
    theme_file.h
    wave_file.cpp
    wave_file.h
)

set(LAUNCHER_ART ${PROJECT_SOURCE_DIR}/dist/launcher_themes)
target_sources(fusion_launcher PRIVATE
    ${LAUNCHER_ART}/fonts/launcher_fonts.qrc
    ${LAUNCHER_ART}/colours/launcher_colours.qrc
    ${LAUNCHER_ART}/aero/launcher_aero.qrc
    ${LAUNCHER_ART}/vaporwave/launcher_vaporwave.qrc
    ${LAUNCHER_ART}/wood/launcher_wood.qrc
    ${LAUNCHER_ART}/stone/launcher_stone.qrc
    ${LAUNCHER_ART}/cybercore/launcher_cybercore.qrc
    ${LAUNCHER_ART}/metalheart/launcher_metalheart.qrc
    ${PROJECT_SOURCE_DIR}/dist/choice/launcher_choice.qrc
)
set_target_properties(fusion_launcher PROPERTIES AUTOMOC ON AUTORCC ON)
create_target_directory_groups(fusion_launcher)

target_link_libraries(fusion_launcher PUBLIC Qt6::Widgets)
target_link_libraries(fusion_launcher PRIVATE audio_core citra_common citra_core input_common
                                              json-headers lodepng Qt6::Concurrent Threads::Threads)
if (ENABLE_SDL2)
    target_link_libraries(fusion_launcher PRIVATE SDL2::SDL2)
    target_compile_definitions(fusion_launcher PRIVATE HAVE_SDL2)
endif()
target_compile_definitions(fusion_launcher PRIVATE
    -DQT_NO_CAST_FROM_ASCII
    -DQT_NO_CAST_TO_ASCII
    -DQT_NO_NARROWING_CONVERSIONS_IN_CONNECT
    -DQT_NO_URL_CAST_FROM_STRING
)

option(ENABLE_LAUNCHER_PREVIEW
       "Build fusion_launcher_preview and fusion_look_preview, which draw windows into files" OFF)
if (ENABLE_LAUNCHER_PREVIEW)
    set(PREVIEW ${PROJECT_SOURCE_DIR}/tools/launcher-preview)
    add_executable(fusion_launcher_preview ${PREVIEW}/controls.cpp ${PREVIEW}/controls.h ${PREVIEW}/main.cpp)
    target_link_libraries(fusion_launcher_preview PRIVATE fusion_launcher citra_common citra_core
                                                          Qt6::Widgets ${PLATFORM_LIBRARIES}
                                                          Threads::Threads)
endif()
