cmake_minimum_required(VERSION 3.20)

# Console is SEGGER RTT via ST-Link (see prj.conf + rtt.sh). No CDC snippet.
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

# custom boards live in app/boards/ (e.g. mycsology_main)
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

# for global installs
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

project(mycology_foods)

# Sensor + SD logger for PCB bring-up (UI/control live on main / other firmware).
target_sources(app PRIVATE
    src/main.c
    src/UI/seven_seg.c
    src/UI/buzzer.c
    src/UI/buttons.c
    src/UI/dial.c
    src/UI/sd.c
    src/UI/logger.c
    src/sensors/sht30.c
    src/sensors/sht30_history.c
    src/sensors/ds18b20.c
    src/sensors/sensors.c
    src/control/fan.c
    src/control/heater.c
    src/control/motor.c
    src/UI/ui.c
    src/sensors/hall_effect.c
    src/control/control.c
    src/control/pid.c
    src/sensors/ds18b20_history.c
    )

target_include_directories(app PRIVATE
    inc
    inc/UI
    inc/control
    inc/sensors
    )
