cmake_minimum_required(VERSION 3.20)

# Console is SEGGER RTT via ST-Link (see prj.conf + rtt.sh). No CDC snippet.
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(mycology_foods)

# Sensor + SD logger for PCB bring-up (UI/control live on main / other firmware).
target_sources(app PRIVATE
    src/main.c
    src/UI/sd.c
    src/UI/logger.c
    src/sensors/sht30.c
    src/sensors/sht30_history.c
    src/sensors/ds18b20.c
    src/sensors/ds18b20_history.c
    )

target_include_directories(app PRIVATE
    inc
    inc/sensors
    )
