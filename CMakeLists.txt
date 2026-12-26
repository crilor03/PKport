cmake_minimum_required(VERSION 3.25)
project(PKPort LANGUAGES CXX)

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

add_library(pk_runtime OBJECT engine/guest/runtime.cpp engine/guest/kernel.cpp engine/guest/services.cpp
  engine/guest/memcard.cpp engine/guest/pad.cpp engine/guest/sound.cpp
  engine/gfx/frontend.cpp engine/gfx/scene.cpp engine/gfx/render_d3d11.cpp engine/media/mpeg2.cpp engine/media/player.cpp "${PK_GENERATED}/vu_programs.cpp")
target_include_directories(pk_runtime PUBLIC engine/gfx engine/media)
target_link_libraries(pk_runtime PUBLIC pk_game d3d11 dxgi d3dcompiler dxguid winmm)
target_compile_options(pk_runtime PRIVATE -O2 -Wall -msse4.1 -fno-strict-aliasing)

foreach(program boot_probe service_test video_test)
  if(program STREQUAL "boot_probe")
    add_executable(boot_probe engine/guest/boot_probe.cpp)
  else()
    add_executable(${program} tests/${program}.cpp)
  endif()
  target_link_libraries(${program} PRIVATE pk_runtime)
  target_compile_options(${program} PRIVATE -O2 -Wall -msse4.1 -fno-strict-aliasing)
  target_link_options(${program} PRIVATE -static -Wl,--stack,67108864)
endforeach()

add_executable(guest_math_test tests/guest_math_test.cpp)
target_include_directories(guest_math_test PRIVATE engine/guest)
target_compile_options(guest_math_test PRIVATE -O1 -Wall -msse4.1 -fno-strict-aliasing)
target_link_options(guest_math_test PRIVATE -static)

# The game with window, input and sound.
set(PK_SDL "${CMAKE_SOURCE_DIR}/third_party/sdl3/SDL3-3.4.22/x86_64-w64-mingw32")
add_executable(pk_game_dev WIN32 engine/app/main.cpp)
target_include_directories(pk_game_dev PRIVATE "${PK_SDL}/include")
target_link_libraries(pk_game_dev PRIVATE pk_runtime "${PK_SDL}/lib/libSDL3.dll.a")
target_compile_options(pk_game_dev PRIVATE -O2 -Wall -msse4.1 -fno-strict-aliasing)
target_link_options(pk_game_dev PRIVATE -static -Wl,--stack,67108864)
add_custom_command(TARGET pk_game_dev POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PK_SDL}/bin/SDL3.dll" "$<TARGET_FILE_DIR:pk_game_dev>")