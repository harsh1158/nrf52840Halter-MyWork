# HALTER portable logic: host build (no Zephyr dependency).
cmake_minimum_required(VERSION 3.20)
project(halter_host VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(HALTER_WERROR   "Treat warnings as errors" ON)
option(HALTER_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
option(HALTER_FUZZ     "Build libFuzzer targets (requires clang)" OFF)

set(HALTER_WARNINGS -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
    -Wcast-align -Wstrict-prototypes -Wmissing-prototypes -Wundef)
if(HALTER_WERROR)
    list(APPEND HALTER_WARNINGS -Werror)
endif()

if(HALTER_SANITIZE)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all)
    add_link_options(-fsanitize=address,undefined)
endif()

add_library(halter_core STATIC
    src/halter_version.c
)
target_include_directories(halter_core PUBLIC include)
target_compile_options(halter_core PRIVATE ${HALTER_WARNINGS})

enable_testing()

add_executable(test_smoke tests/host/test_smoke.c)
target_link_libraries(test_smoke PRIVATE halter_core)
target_include_directories(test_smoke PRIVATE tests/host)
target_compile_options(test_smoke PRIVATE ${HALTER_WARNINGS})
add_test(NAME smoke COMMAND test_smoke)

if(HALTER_FUZZ)
    if(NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
        message(FATAL_ERROR "HALTER_FUZZ requires clang (CC=clang)")
    endif()
    add_executable(fuzz_smoke tests/fuzz/fuzz_smoke.c src/halter_version.c)
    target_include_directories(fuzz_smoke PRIVATE include)
    target_compile_options(fuzz_smoke PRIVATE -fsanitize=fuzzer,address,undefined ${HALTER_WARNINGS})
    target_link_options(fuzz_smoke PRIVATE -fsanitize=fuzzer,address,undefined)
endif()
