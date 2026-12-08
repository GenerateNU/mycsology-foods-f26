
cmake_minimum_required(VERSION 3.20)

set(SNIPPET cdc-acm-console)

# custom boards live in app/boards/ (e.g. mycsology_main)
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

# for global installs
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

# populated the $PROJECT_NAME var and this is what the output files are named 
project(mycology_foods)

# app is a predesignated target that zephyr uses
target_sources(app PRIVATE 
    src/main.c
    src/UI/seven_seg.c
    src/UI/buzzer.c
    src/UI/buttons.c
    src/UI/dial.c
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
    )

target_include_directories(app PRIVATE 
    inc
    inc/UI
    inc/control
    inc/sensors
    )
