cmake_minimum_required(VERSION 3.19)
project(lameboy LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_library(liblameboy
    src/cartridge.cpp
    src/cpu.cpp
    src/decoder.cpp
    src/ppu.cpp
    src/timer.cpp
    src/joypad.cpp
    src/bus.cpp
    src/system.cpp
)
target_include_directories(liblameboy PUBLIC src)
target_compile_options(liblameboy PUBLIC -O1 -Wall -std=c++20)

add_executable(lameboy src/main.cpp)
target_link_libraries(lameboy PRIVATE liblameboy)

include(CTest)
add_executable(test-cpu test/test_cpu.cpp)
target_link_libraries(test-cpu PRIVATE liblameboy)
target_compile_options(test-cpu PRIVATE -O1 -Wall -std=c++20)
add_test(NAME cpu COMMAND test-cpu)

add_executable(test-cartridge test/test_cartridge.cpp)
target_link_libraries(test-cartridge PRIVATE liblameboy)
target_compile_options(test-cartridge PRIVATE -O1 -Wall -std=c++20)
add_test(NAME cartridge COMMAND test-cartridge)

add_executable(test-ppu test/test_ppu.cpp)
target_link_libraries(test-ppu PRIVATE liblameboy)
target_compile_options(test-ppu PRIVATE -O1 -Wall -std=c++20)
add_test(NAME ppu COMMAND test-ppu)

add_executable(test-timer-joypad test/test_timer_joypad.cpp)
target_link_libraries(test-timer-joypad PRIVATE liblameboy)
target_compile_options(test-timer-joypad PRIVATE -O1 -Wall -std=c++20)
add_test(NAME timer-joypad COMMAND test-timer-joypad)

add_executable(test-mts test/test_mts.cpp)
target_link_libraries(test-mts PRIVATE liblameboy)
target_compile_options(test-mts PRIVATE -O1 -Wall -std=c++20)
