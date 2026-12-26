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

add_executable(boot_probe engine/guest/runtime.cpp engine/guest/kernel.cpp engine/guest/services.cpp)
target_link_libraries(boot_probe PRIVATE pk_game)
target_compile_options(boot_probe PRIVATE -O2 -Wall -msse4.1 -fno-strict-aliasing)
target_link_options(boot_probe PRIVATE -static -Wl,--stack,67108864)

add_executable(guest_math_test tests/guest_math_test.cpp)
target_include_directories(guest_math_test PRIVATE engine/guest)
target_compile_options(guest_math_test PRIVATE -O1 -Wall -msse4.1 -fno-strict-aliasing)
target_link_options(guest_math_test PRIVATE -static)
