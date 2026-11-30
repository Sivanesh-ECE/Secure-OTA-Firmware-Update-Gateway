cmake_minimum_required(VERSION 3.20.0)

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(secure_ota_gateway)

target_sources(app PRIVATE
    src/main.c
    src/wifi_manager.c
    src/manifest_verify.c
    src/firmware_client.c
    src/ble_ota_client.c
)
