cmake_minimum_required(VERSION 3.16)
project(sensei_engine CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Bit-exact flags per compiler. MSVC (Windows CI): /fp:precise does not contract a*b+c unless /fp:contract is given.
if(MSVC)
  set(SENSEI_FP /fp:precise)
  set(SENSEI_WARN /W3)
else()
  set(SENSEI_FP -ffp-contract=off -fno-fast-math)
  set(SENSEI_WARN -Wall -Wextra -Wno-unused-parameter)
endif()

# Bit-exact with the JS engine: no fused multiply-add (clang on arm64 contracts a*b+c by default), no fast-math.
add_library(sensei_engine STATIC
  src/dna.cpp src/fills.cpp src/engine.cpp src/midi.cpp src/canon.cpp generated/sensei_data.cpp)
target_include_directories(sensei_engine PUBLIC include PRIVATE src)
target_compile_options(sensei_engine PRIVATE ${SENSEI_FP} ${SENSEI_WARN})

add_executable(sensei_golden cli/golden_main.cpp cli/sha256.cpp)
target_link_libraries(sensei_golden PRIVATE sensei_engine)
target_compile_options(sensei_golden PRIVATE ${SENSEI_FP} ${SENSEI_WARN})

add_executable(sensei_selftest cli/selftest_main.cpp cli/sha256.cpp)
target_link_libraries(sensei_selftest PRIVATE sensei_engine)
target_compile_options(sensei_selftest PRIVATE ${SENSEI_FP} ${SENSEI_WARN})

# P1c-1: the sound system (kit / source selection, judge, level table), bit-exact with proto2/sounds/{judge,sourcefit,session}.js
add_library(sensei_sound STATIC sound/src/sound.cpp)
target_include_directories(sensei_sound PUBLIC sound/include)
target_compile_options(sensei_sound PRIVATE ${SENSEI_FP} ${SENSEI_WARN})
add_executable(sensei_sound_golden sound/cli/sound_golden_main.cpp cli/sha256.cpp)
target_link_libraries(sensei_sound_golden PRIVATE sensei_sound)
target_compile_options(sensei_sound_golden PRIVATE ${SENSEI_FP} ${SENSEI_WARN})
