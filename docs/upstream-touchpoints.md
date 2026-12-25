# Where Fusion3DS changes Azahar

Fusion3DS started from Azahar `2127.1.1` (`5f885223e336d9059835cc37255a3999f7dcb042`), brought in as
a snapshot without its history, because the history holds a console key file that must not be here.
New code goes in `src/fusion` and `tools`. Everything changed outside them is listed here, so that a
new Azahar release can be merged by going through this list.

| File | Change | Why |
| --- | --- | --- |
| `CMakeLists.txt` | `ENABLE_BUILTIN_KEYBLOB` is off by default | No console keys are shipped |
| `src/core/hw/default_keys.h` | Removed | Same. Never bring it back in a merge |
| `src/CMakeLists.txt` | Adds `src/fusion` | |
| `src/core/CMakeLists.txt` | Builds `src/fusion/cpu` into the core. FastInterp is also built with clang-cl | The hybrid CPU needs both |
| `src/core/core.cpp` | `System::Init` uses `ARM_Recomp` when the title has a recompiled library that matches its code | |
| `src/citra_qt/game_list.{h,cpp}`, `src/citra_qt/citra_qt.{h,cpp}`, `src/citra_qt/recompile_dialog.{h,cpp}` (new) | Recompiling a game from its menu, and what runs it in the status bar | |
| `src/core/arm/fastinterp/fastinterp.{h,cpp}` | `RunBlock` and `RunSingleBlock` | The hybrid CPU returns to recompiled code after any block |
| `src/core/arm/fastinterp/fastinterp_cache.h` | Skips invalidations of pages without decoded code | Loading modules in Pokémon Ultra Sun stalled for up to half a second |
| `src/common/common_paths.h` | User folder and log are named after Fusion3DS | An installed Azahar stays untouched |
| `src/common/settings.cpp`, `src/citra_qt/{citra_qt,game_list,user_data_migration}.cpp`, other texts in `src/citra_qt` and `dist/languages`, `src/citra_meta/CMakeLists.txt` | Name | |
| `src/input_common/sdl/sdl_impl.cpp` | DirectInput is off unless the environment turns it on | It held up the start for 40 s on a PC with a USB device that does not answer |
| `src/core/hle/service/cfg/cfg_defaults.cpp` | The default user name | |
| `src/core/core.cpp`, `src/core/perf_stats.{h,cpp}` | Measures the time spent in the application's code | Comparing CPUs |
| `src/video_core/renderer_software/sw_framebuffer.h` | Addresses start at zero | Bug: a new framebuffer could keep a freed one's pointers, which crashed after loading a state |
| `src/video_core/renderer_software/sw_rasterizer.h` | `skip_drawing` | Measuring the CPU without waiting for pictures |
| `src/core/memory.{h,cpp}` | `GetPhysMemRegionInfo` keeps no last result | Bug: the software renderer's threads shared it without a lock, which crashed Bravely Default and Monster Hunter 4 Ultimate |
| `src/video_core/gpu.{h,cpp}`, `src/video_core/gpu_impl.h`, `src/video_core/pica/pica_core.{h,cpp}`, `src/video_core/CMakeLists.txt` | Tells a scene recorder about every draw, fill and transfer, and can do them again. Builds `src/fusion/gfx` | Making pictures between two of the game's |
| `src/video_core/rasterizer_interface.h`, `src/video_core/rasterizer_cache/rasterizer_cache{,_base}.h`, `src/video_core/renderer_{opengl,vulkan}/*_rasterizer.{h,cpp}` | `KeepPicture` and `ShowPicture`: copies of pictures to show in place of the game's | Smooth Motion |
| `src/common/settings.{h,cpp}`, `CMakeModules/GenerateSettingKeys.cmake`, `src/citra_qt/configuration/{config,configure_enhancements}.*` | The `smooth_motion` setting | |
| `src/core/hle/service/hid/hid.cpp` | The touch position is 0, 0 while nothing touches the screen | Bug: a touch device that keeps its last position made Tomodachi Life miss that the stylus went up |
| `src/core/hle/service/fs/fs_user.{h,cpp}` | `IsCardSaveOnSD`: a game on a card finds no save data of its own on the SD card | Bug: Tomodachi Life took its own save for that of its demo, and asked about it |
| `src/core/hle/service/ptm/ptm.cpp` | `AddMiiIfNone` puts one Mii into the console's list when there is none | Super Mario Maker does not start without a Mii |
| `src/video_core/renderer_vulkan/vk_texture_runtime.cpp` | A depth view also of formats without a stencil | Bug: ambient occlusion and rim light ended the program in games with such a depth buffer (Tomodachi Life, Professor Layton and the Azran Legacy) |
| `src/common/dynamic_library.cpp` | Opens a library by its path in UTF-16 on Windows | Bug: recompiled code was not used when a folder name in its path had a letter such as ó |
| `src/audio_core/cubeb_input.cpp` | Starts COM on the thread that opens the microphone | Bug: nintendogs + cats ended the program on Windows |
| `src/citra_qt/{citra_qt,update_checker}.cpp`, `src/common/{settings,tar_file,file_derived}.cpp`, `src/audio_core/cubeb_sink.cpp`, `src/citra_room/citra_room.cpp` | Names and links are those of Fusion3DS. The update check asks its own repository, and takes a git tag as the version | A separate project |
| `CMakeModules/GenerateBuildInfo.cmake` | `FUSION3DS_VERSION` sets the version | Releases are built before their tag is made |
| `dist/azahar.*`, `dist/apple/azahar.icns`, `dist/qt_themes/default/icons*/256x256/azahar.png` | Own icon under the old names | Fewer conflicts |
| `src/input_common/main.cpp` | `GetSystemBatteryState` works before `Init` | `fusion_headless` does not call `Init` |
| `CMakeLists.txt` | SSE4.2 flags for clang-cl. Does not install a commit hook | |
| `externals/CMakeLists.txt`, `externals/cryptopp-clang-cl` | Crypto++ and SoundTouch build with clang-cl. Crypto++ without its assembly for now | |
| `src/citra_room/CMakeLists.txt` | No DLL bundling for a static library | Fails with clang-cl |
| `src/common/file_derived.cpp` | Includes `<mutex>` | clang-cl |
| `src/video_core/pica_types.h` | No `_Float16` on Windows | clang-cl does not link its conversion |
| `.gitignore` | Leaves out game and console files | |
| `.github`, `AI-POLICY.md` | Removed | They are about running the Azahar project |
| `src/video_core/shader/generator/{glsl_shader_gen.cpp,shader_uniforms.h}`, `src/video_core/{rasterizer_interface.h,rasterizer_accelerated.*,gpu.cpp}`, `src/video_core/pica/pica_core.*`, `src/core/frontend/framebuffer_layout.cpp`, `src/common/settings.*` | A scale for each draw, a way to run the vertex shader for a few vertices, and the top screen's width from `GetTopScreenWidth` | Widescreen |
| `src/core/arm/arm_interface.h` | `SetTimer` | Bug: after loading a state, the interpreter of the hybrid CPU counted with the old timer, so a slice could go on for ever |
| `src/citra_qt/citra_qt.*`, `src/core/core.{h,cpp}` | Saves and loads of states wait in a queue (`QueueSaveStateRequest`, `IsSignalPending`); a request left at shutdown is dropped; a load while paused draws the picture | Bug: what was pressed during a load was lost, a request could carry over to the next game, and a load while paused seemed to do nothing |
| `src/citra_qt/configuration/config.cpp` | `WriteGlobalSetting` writes the global value also while a game with its own runs | Bug: closing the app during such a game made its settings the global ones |
| `src/citra_qt/bootmanager.cpp` | The render window is created together with its parent | Bug: on Windows it was placed as if it had a frame, so a part of the picture was cut off |
| `src/core/frontend/{framebuffer_layout.*,emu_window.cpp}`, `src/common/settings.h`, `src/citra_qt/{citra_qt.cpp,main.ui}`, `src/citra_qt/configuration/{config.cpp,configure_layout*}` | `LayoutOption::Overlay` with `hide_overlay` and its hotkey | A layout for one big screen |
| `src/video_core/shader/generator/{glsl_shader_gen.cpp,shader_uniforms.h}`, `src/video_core/{rasterizer_interface.h,rasterizer_accelerated.*}`, `src/video_core/pica/pica_core.cpp`, `src/video_core/pica/pica_core.h`, `src/video_core/renderer_{opengl/gl,vulkan/vk}_{blit_helper,rasterizer,stream_buffer}.*`, `src/video_core/renderer_opengl/gl_shader_manager.*`, `src/video_core/renderer_vulkan/{vk_pipeline_cache.h,vk_shader_disk_cache.cpp}`, `src/video_core/rasterizer_cache/{rasterizer_cache,rasterizer_cache_base}.h`, `src/video_core/host_shaders`, `src/common/settings.*`, `src/citra_qt/configuration/{config.cpp,configure_enhancements.*}` | `BeginShadows`, `SetShadowCaster`, `DrawShadows` and `DropShadows`: draws can be kept and go into a shadow map later | Sun shadows |
| `src/video_core/{gpu.cpp,rasterizer_interface.h,rasterizer_accelerated.*}`, `src/video_core/pica/pica_core.{h,cpp}`, `src/video_core/CMakeLists.txt`, `src/video_core/renderer_{opengl/gl,vulkan/vk}_rasterizer.{h,cpp}`, `src/common/settings.{h,cpp}`, `CMakeModules/GenerateSettingKeys.cmake`, `src/citra_qt/configuration/{config.cpp,configure_enhancements.*}` | `DrawArrays` can hand a draw to `Fusion::Rounder`, which gives its triangles to the new `DrawMesh` of the rasterizer, with indices. Such draws throw sun shadows too. `Indices` and `HashVertexState` tell what a draw is made of. A call at each refresh of the screen. The `smooth_models` setting | Smooth models |
| `src/video_core/shader/shader_jit_x64_compiler.cpp` | `RCP` and `RSQ` divide exactly, not with a 12-bit estimate, which left thin gaps between the parts of a model when the vertex shader ran on the processor | Smooth models, software shaders |
| `src/video_core/{gpu.cpp,rasterizer_interface.h}`, `src/video_core/pica/pica_core.*`, `src/video_core/renderer_{opengl/gl,vulkan/vk}_{blit_helper,rasterizer,texture_runtime}.*`, `src/video_core/host_shaders`, `src/common/settings.*`, `src/citra_qt/configuration/{config.cpp,configure_enhancements.*}` | `DrawOcclusion`, and calls before draws, copies and clears | Ambient occlusion and rim light |
| `src/citra_qt/game_list_worker.{h,cpp}`, `src/citra_qt/game_list{.h,.cpp,_p.h}` | The worker has its own copy of the folders. What a cancelled worker still sends is dropped, and rows are removed only after it was told to stop | Bug: changing the folders while the list was read could crash or mix up the folders |
| `src/audio_core/cubeb_sink.cpp` | A log function that is already set is only a warning | Bug: a second sink in the program stayed silent, although cubeb was fine |
| `src/citra_qt/recompile_dialog.{h,cpp}` | `Recompiled` | The launcher shows when a game is recompiled |
| `src/citra_qt/game_list.{h,cpp}`, `src/citra_qt/game_list_p.h`, `src/citra_qt/game_list_home.cpp` (new) | `GameList` can show the home screen of `src/fusion/launcher` in place of its list, and its items also keep the big icon and the publisher | The launcher |
| `src/citra_qt/citra_qt.{h,cpp}`, `src/citra_qt/main.ui` | View > Home Screen. Without a game, the home screen has the window for itself: menu and status bar are hidden (`UpdateHomeChrome`) and the menus open from its own button. When the window closes, the home screen lets go of controllers first, and `~GMainWindow` waits for the threads that use it. `LaunchQtFrontend` returns if the window was closed before `exec()` | The launcher. Closing at the wrong moment left the program running without a window |
| `src/citra_qt/uisettings.h`, `src/citra_qt/configuration/config.cpp`, `CMakeModules/GenerateSettingKeys.cmake`, `src/citra_qt/CMakeLists.txt` | The settings `home_screen` and `launcher_*`, and the new files | The launcher |
| `src/tests/CMakeLists.txt`, `src/tests/fusion` (new) | Builds the tests of the launcher's file readers together with `theme_file.cpp` and `wave_file.cpp`, and links lodepng | The launcher |
| `src/input_common/sdl/sdl_impl.cpp` | A controller's joystick is opened a second time, because `SDLJoystick` closes both | Unplugging a controller that the launcher uses too left it with a joystick that was freed |
| `src/citra_qt/citra_qt.{h,cpp}` | `physical_devices` is a `QFuture`, which `BootGame` waits for | Creating a Vulkan instance took over a second, and the new window stayed blank for that time |
| `src/input_common/gcadapter/gc_adapter.cpp` | Forgets the context when libusb cannot start | Crash at the end of the program where there is no USB |

Nothing from here is to be submitted to Azahar. Its policy does not accept larger contributions
written with AI, and parts of Fusion3DS are.
