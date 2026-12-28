cmake_minimum_required(VERSION 3.25)
project(PKPort LANGUAGES C CXX RC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(PK_GENERATED "${CMAKE_SOURCE_DIR}/build/generated" CACHE PATH "Output of tools/scripts/recompile.py")

file(GLOB PK_CODE CONFIGURE_DEPENDS "${PK_GENERATED}/code_*.cpp")
if(NOT PK_CODE)
  message(FATAL_ERROR "No translated code in ${PK_GENERATED}. See docs/BUILD_INSTRUCTIONS.md")
endif()

add_library(pk_game STATIC ${PK_CODE} "${PK_GENERATED}/dispatch.cpp")
target_include_directories(pk_game PUBLIC engine/guest "${PK_GENERATED}")
# Console float rules: no contraction, no reordering, run-time rounding mode.
target_compile_options(pk_game PRIVATE -O1 -g0 -fno-strict-aliasing -fwrapv -ffp-contract=off
  -frounding-math -msse4.1 -Wno-unused-label -Wno-parentheses-equality -Wno-tautological-compare)

# Settings, mods, saves, installation: used by the game and by the launcher.
add_library(pk_core STATIC engine/core/base.cpp engine/core/mods.cpp engine/core/saves.cpp engine/core/install.cpp engine/core/image.cpp)
target_include_directories(pk_core PUBLIC engine/core)
target_link_libraries(pk_core PUBLIC shell32 bcrypt windowscodecs ole32 uuid)
target_compile_options(pk_core PRIVATE -O2 -Wall)

# RetroAchievements: the official library, and what the game and the launcher share around it.
set(PK_RC "${CMAKE_SOURCE_DIR}/third_party/rcheevos")
file(GLOB PK_RC_CODE "${PK_RC}/src/rc_client.c" "${PK_RC}/src/rc_compat.c" "${PK_RC}/src/rc_util.c" "${PK_RC}/src/rc_version.c"
  "${PK_RC}/src/rapi/*.c" "${PK_RC}/src/rcheevos/*.c" "${PK_RC}/src/rhash/*.c")
list(FILTER PK_RC_CODE EXCLUDE REGEX "hash_(encrypted|rom|zip)|aes")
add_library(rcheevos STATIC ${PK_RC_CODE})
target_include_directories(rcheevos PUBLIC "${PK_RC}/include")
target_compile_definitions(rcheevos PUBLIC RC_STATIC RC_HASH_NO_ENCRYPTED RC_HASH_NO_ROM RC_HASH_NO_ZIP)
target_compile_options(rcheevos PRIVATE -O2 -w)
add_library(pk_ra STATIC engine/achievements/ra.cpp engine/achievements/session.cpp engine/achievements/here.cpp)
target_include_directories(pk_ra PUBLIC engine/achievements)
target_link_libraries(pk_ra PUBLIC pk_core rcheevos winhttp crypt32 winpthread)
target_compile_options(pk_ra PRIVATE -O2 -Wall)
add_executable(mouse_test tests/mouse_test.cpp)
target_include_directories(mouse_test PRIVATE engine/app engine/guest)
target_compile_options(mouse_test PRIVATE -O1 -Wall -msse4.1)
target_link_options(mouse_test PRIVATE -static)
add_executable(ra_test tests/ra_test.cpp)
target_link_libraries(ra_test PRIVATE pk_ra)
target_compile_options(ra_test PRIVATE -O1 -Wall)
target_link_options(ra_test PRIVATE -static)

add_executable(core_test tests/core_test.cpp)
target_link_libraries(core_test PRIVATE pk_core)
target_compile_options(core_test PRIVATE -O1 -Wall)
target_link_options(core_test PRIVATE -static)

add_library(pk_runtime OBJECT engine/guest/runtime.cpp engine/guest/kernel.cpp engine/guest/services.cpp
  engine/guest/memcard.cpp engine/guest/mod_layer.cpp engine/guest/pad.cpp engine/guest/camera.cpp engine/guest/skip.cpp engine/guest/sound.cpp
  engine/gfx/frontend.cpp engine/gfx/scene.cpp engine/gfx/render_d3d11.cpp engine/media/mpeg2.cpp engine/media/player.cpp "${PK_GENERATED}/vu_programs.cpp")
target_include_directories(pk_runtime PUBLIC engine/gfx engine/media)
target_link_libraries(pk_runtime PUBLIC pk_game pk_core d3d11 dxgi d3dcompiler dxguid winmm)
target_compile_options(pk_runtime PRIVATE -O2 -Wall -msse4.1 -fno-strict-aliasing)

foreach(program boot_probe service_test video_test drawing_test)
  if(program STREQUAL "boot_probe")
    add_executable(boot_probe engine/guest/boot_probe.cpp)
  else()
    add_executable(${program} tests/${program}.cpp)
  endif()
  target_link_libraries(${program} PRIVATE pk_runtime)
  target_compile_options(${program} PRIVATE -O2 -Wall -msse4.1 -fno-strict-aliasing)
  target_link_options(${program} PRIVATE -static -Wl,--stack,67108864)
endforeach()
target_link_libraries(boot_probe PRIVATE pk_ra)

add_executable(guest_math_test tests/guest_math_test.cpp)
target_include_directories(guest_math_test PRIVATE engine/guest)
target_compile_options(guest_math_test PRIVATE -O1 -Wall -msse4.1 -fno-strict-aliasing)
target_link_options(guest_math_test PRIVATE -static)

# The game with window, input and sound.
set(PK_SDL "${CMAKE_SOURCE_DIR}/third_party/sdl3/SDL3-3.4.22/x86_64-w64-mingw32")
add_executable(pk_game_dev WIN32 engine/app/main.cpp engine/app/popups.cpp engine/app/prompts.cpp engine/app/pictures.cpp engine/ui/canvas.cpp)
target_include_directories(pk_game_dev PRIVATE engine/ui "${PK_SDL}/include")
target_link_libraries(pk_game_dev PRIVATE pk_runtime pk_ra d2d1 dwrite "${PK_SDL}/lib/libSDL3.dll.a")
target_compile_options(pk_game_dev PRIVATE -O2 -Wall -msse4.1 -fno-strict-aliasing)
target_link_options(pk_game_dev PRIVATE -static -Wl,--stack,67108864)
add_custom_command(TARGET pk_game_dev POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PK_SDL}/bin/SDL3.dll" "$<TARGET_FILE_DIR:pk_game_dev>")
# The launcher. The final PK Launcher.exe is only made after the last milestone.
add_executable(pk_launcher_dev WIN32 launcher/main.cpp launcher/app.cpp launcher/pages.cpp launcher/achievements.cpp launcher/art.cpp launcher/ui.cpp engine/ui/canvas.cpp)
target_include_directories(pk_launcher_dev PRIVATE launcher engine/ui "${PK_SDL}/include")
target_link_libraries(pk_launcher_dev PRIVATE pk_core pk_ra d2d1 dwrite shell32 "${PK_SDL}/lib/libSDL3.dll.a")
target_compile_options(pk_launcher_dev PRIVATE -O2 -Wall)
target_link_options(pk_launcher_dev PRIVATE -static)

# The programs that go to dist (tools/scripts/package.ps1): the same code, with names, icon and version, without symbols.
set(PK_ICON "${CMAKE_SOURCE_DIR}/build/pk.ico")        # from the player's disc, made by tools/scripts/build.ps1
if(NOT EXISTS "${PK_ICON}")
  set(PK_ICON "${CMAKE_SOURCE_DIR}/src/pk.ico")
endif()
foreach(pair "pk_game_dev|PKGame|PK: Out of the Shadows, native port" "pk_launcher_dev|PK Launcher|PK Launcher")
  string(REPLACE "|" ";" pair "${pair}")
  list(GET pair 0 from)
  list(GET pair 1 name)
  list(GET pair 2 text)
  string(REPLACE "_dev" "_release" target ${from})
  get_target_property(code ${from} SOURCES)
  get_target_property(folders ${from} INCLUDE_DIRECTORIES)
  get_target_property(libraries ${from} LINK_LIBRARIES)
  get_target_property(flags ${from} COMPILE_OPTIONS)
  get_target_property(links ${from} LINK_OPTIONS)
  configure_file(src/version.rc.in "${CMAKE_BINARY_DIR}/${target}.rc" @ONLY)
  set_source_files_properties("${CMAKE_BINARY_DIR}/${target}.rc" PROPERTIES OBJECT_DEPENDS "${PK_ICON}")
  add_executable(${target} WIN32 EXCLUDE_FROM_ALL ${code} "${CMAKE_BINARY_DIR}/${target}.rc")
  target_include_directories(${target} PRIVATE ${folders} src)
  target_link_libraries(${target} PRIVATE ${libraries})
  target_compile_options(${target} PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${flags}>)
  target_link_options(${target} PRIVATE ${links} -s)
  set_target_properties(${target} PROPERTIES OUTPUT_NAME "${name}" RUNTIME_OUTPUT_DIRECTORY "${CMAKE_SOURCE_DIR}/build/release")
endforeach()
add_custom_target(release DEPENDS pk_game_release pk_launcher_release
  COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PK_SDL}/bin/SDL3.dll" "${CMAKE_SOURCE_DIR}/build/release")
