# HALTER Zephyr application (WBS 3.1).
# Board: promicro_nrf52840/nrf52840/uf2 (nice!nano-compatible, Adafruit UF2 bootloader).
cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(halter_fw LANGUAGES C)

# Portable HALTER library, shared with the host build.
set(HALTER_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
target_include_directories(app PRIVATE ${HALTER_ROOT}/include)
target_sources(app PRIVATE
    ${HALTER_ROOT}/src/common/halter_version.c
    ${HALTER_ROOT}/src/util/crc32.c
    ${HALTER_ROOT}/src/util/raw24.c
    ${HALTER_ROOT}/src/flash/nand_geometry.c
    ${HALTER_ROOT}/src/flash/page.c
    ${HALTER_ROOT}/src/flash/onfi.c
    ${HALTER_ROOT}/src/storage/storage.c
    ${HALTER_ROOT}/src/afe/ads1293.c
    ${HALTER_ROOT}/src/acq/acquisition.c
    ${HALTER_ROOT}/src/app/lifecycle.c
    ${HALTER_ROOT}/src/app/profile.c
    ${HALTER_ROOT}/src/app/config.c
    ${HALTER_ROOT}/src/ble/ble_proto.c
    ${HALTER_ROOT}/src/util/sha256.c
    ${HALTER_ROOT}/src/usb/usb_proto.c
    ${HALTER_ROOT}/src/usb/archive.c
    ${HALTER_ROOT}/src/usb/session_source.c
    ${HALTER_ROOT}/src/usb/export_server.c
    src/main.c
)
target_include_directories(app PRIVATE src)
target_sources(app PRIVATE src/drivers/spi_nand.c)
target_sources_ifdef(CONFIG_HALTER_NAND_PROBE app PRIVATE src/nand_probe.c)
# USB (console + export interface) is always built: it carries the console and the
# 1200-baud bootloader entry, so no build may lose it.
target_sources(app PRIVATE src/usb_halter.c)
target_sources_ifdef(CONFIG_HALTER_BLE app PRIVATE src/ble_service.c src/app.c src/kv_nvs.c)
target_sources_ifdef(CONFIG_HALTER_AFE_PROBE app PRIVATE src/afe_probe.c)
target_sources_ifdef(CONFIG_HALTER_AFE_BENCH app PRIVATE src/afe_bench.c)
target_sources_ifdef(CONFIG_HALTER_NAND_BENCH app PRIVATE src/nand_bench.c)
target_sources_ifdef(CONFIG_HALTER_STORAGE_BENCH app PRIVATE src/storage_bench.c)
if(CONFIG_HALTER_STORAGE_BENCH AND NOT CONFIG_HALTER_BLE)
  target_sources(app PRIVATE src/kv_nvs.c)
endif()
