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

set(HALTER_CORE_SOURCES
    src/common/halter_version.c
    src/util/crc32.c
    src/util/raw24.c
    src/util/sha256.c
    src/flash/nand_geometry.c
    src/flash/page.c
    src/flash/onfi.c
    src/storage/storage.c
    src/afe/ads1293.c
    src/acq/acquisition.c
    src/app/lifecycle.c
    src/app/profile.c
    src/app/config.c
    src/ble/ble_proto.c
    src/usb/usb_proto.c
    src/usb/archive.c
    src/usb/session_source.c
    src/usb/export_server.c
)
add_library(halter_core STATIC ${HALTER_CORE_SOURCES})
target_include_directories(halter_core PUBLIC include)
target_compile_options(halter_core PRIVATE ${HALTER_WARNINGS})

# Host-only simulation models; never part of firmware.
add_library(halter_sim STATIC src/sim/nand_sim.c src/sim/kv_sim.c src/sim/ads1293_sim.c)
target_link_libraries(halter_sim PUBLIC halter_core m)
target_compile_options(halter_sim PRIVATE ${HALTER_WARNINGS})

enable_testing()

function(halter_host_test name)
    add_executable(${name} tests/host/${name}.c)
    target_link_libraries(${name} PRIVATE halter_core halter_sim)
    target_include_directories(${name} PRIVATE tests/host)
    target_compile_options(${name} PRIVATE ${HALTER_WARNINGS})
    target_compile_definitions(${name} PRIVATE
        HALTER_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/host/golden"
        HALTER_TEST_OUT_DIR="${CMAKE_CURRENT_BINARY_DIR}")
    add_test(NAME ${name} COMMAND ${name})
endfunction()

halter_host_test(test_smoke)
halter_host_test(test_crc32_raw24)
halter_host_test(test_page)
halter_host_test(test_nand_sim)
halter_host_test(test_storage)
halter_host_test(test_power_fail)
halter_host_test(test_onfi)
halter_host_test(test_ads1293)
halter_host_test(test_acquisition)
halter_host_test(test_lifecycle)
halter_host_test(test_ble_proto)
halter_host_test(test_sha256)
halter_host_test(test_usb_proto)
halter_host_test(test_archive)
halter_host_test(test_export_server)
halter_host_test(test_profile)
halter_host_test(test_config)

# Independent check of the archive written by test_archive (Python parser, same SHA-256).
find_package(Python3 COMPONENTS Interpreter)
if(Python3_FOUND)
    add_test(NAME archive_python_verify
        COMMAND sh -c "${Python3_EXECUTABLE} -I ${CMAKE_CURRENT_SOURCE_DIR}/tools/halter_archive.py ${CMAKE_CURRENT_BINARY_DIR}/archive_session7.bin --expect-sha $(cat ${CMAKE_CURRENT_BINARY_DIR}/archive_session7.sha)")
    set_tests_properties(archive_python_verify PROPERTIES DEPENDS test_archive)
endif()

if(HALTER_FUZZ)
    if(NOT CMAKE_C_COMPILER_ID STREQUAL "Clang")
        message(FATAL_ERROR "HALTER_FUZZ requires clang (CC=clang)")
    endif()
    foreach(fuzz fuzz_smoke fuzz_page_decode)
        add_executable(${fuzz} tests/fuzz/${fuzz}.c ${HALTER_CORE_SOURCES})
        target_include_directories(${fuzz} PRIVATE include)
        target_compile_options(${fuzz} PRIVATE -fsanitize=fuzzer,address,undefined ${HALTER_WARNINGS})
        target_link_options(${fuzz} PRIVATE -fsanitize=fuzzer,address,undefined)
    endforeach()
endif()
