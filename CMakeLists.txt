cmake_minimum_required(VERSION 3.20)
project(lameboy LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_compile_options(-O3 -Wall -Wextra -Wpedantic)

add_library(liblameboy
    src/bootrom.cpp
    src/cartridge.cpp
    src/cpu.cpp
    src/decoder.cpp
    src/ppu.cpp
    src/timer.cpp
    src/joypad.cpp
    src/apu.cpp
    src/bus.cpp
    src/system.cpp
    src/state.cpp
)
target_include_directories(liblameboy PUBLIC src)

add_executable(lameboy src/main.cpp src/terminal.cpp src/keymap.cpp)
target_link_libraries(lameboy PRIVATE liblameboy)

add_executable(test-keymap test/test_keymap.cpp src/keymap.cpp)
target_include_directories(test-keymap PRIVATE src)
add_test(NAME keymap COMMAND test-keymap)

include(CTest)
add_executable(test-cpu test/test_cpu.cpp)
target_link_libraries(test-cpu PRIVATE liblameboy)
add_test(NAME cpu COMMAND test-cpu)

add_executable(test-cartridge test/test_cartridge.cpp)
target_link_libraries(test-cartridge PRIVATE liblameboy)
add_test(NAME cartridge COMMAND test-cartridge)

add_executable(test-ppu test/test_ppu.cpp)
target_link_libraries(test-ppu PRIVATE liblameboy)
add_test(NAME ppu COMMAND test-ppu)

add_executable(test-timer-joypad test/test_timer_joypad.cpp)
target_link_libraries(test-timer-joypad PRIVATE liblameboy)
add_test(NAME timer-joypad COMMAND test-timer-joypad)

add_executable(test-bus test/test_bus.cpp)
target_link_libraries(test-bus PRIVATE liblameboy)
add_test(NAME bus COMMAND test-bus)

add_executable(test-integration test/test_integration.cpp)
target_link_libraries(test-integration PRIVATE liblameboy)
add_test(NAME integration COMMAND test-integration WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

add_executable(test-bootrom test/test_bootrom.cpp)
target_link_libraries(test-bootrom PRIVATE liblameboy)
add_test(NAME bootrom COMMAND test-bootrom)

add_executable(test-apu test/test_apu.cpp)
target_link_libraries(test-apu PRIVATE liblameboy)
add_test(NAME apu COMMAND test-apu WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

add_executable(test-mts test/test_mts.cpp)
target_link_libraries(test-mts PRIVATE liblameboy)

add_executable(test-golden test/test_golden.cpp)
target_link_libraries(test-golden PRIVATE liblameboy)
add_test(NAME golden COMMAND test-golden WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

add_executable(test-state test/test_state.cpp)
target_link_libraries(test-state PRIVATE liblameboy)
add_test(NAME state COMMAND test-state WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})

option(LAMEBOY_BUILD_FUZZERS "Build libFuzzer fuzzing targets (requires Clang)" OFF)
if(LAMEBOY_BUILD_FUZZERS)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "LAMEBOY_BUILD_FUZZERS requires Clang for libFuzzer")
    endif()

    target_compile_options(
        liblameboy
        PUBLIC
            -fsanitize=fuzzer-no-link,address,undefined
            -fno-omit-frame-pointer
            -g
    )
    target_link_options(liblameboy PUBLIC -fsanitize=address,undefined)

    add_executable(fuzz-lameboy fuzz/fuzz_lameboy.cpp)
    target_link_libraries(fuzz-lameboy PRIVATE liblameboy)
    target_compile_options(
        fuzz-lameboy
        PRIVATE
            -fsanitize=fuzzer,address,undefined
            -fno-omit-frame-pointer
            -g
    )
    target_link_options(fuzz-lameboy PRIVATE -fsanitize=fuzzer,address,undefined)
endif()
