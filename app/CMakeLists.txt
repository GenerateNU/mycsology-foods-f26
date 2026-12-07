
cmake_minimum_required(VERSION 3.20)

set(SNIPPET cdc-acm-console)

# Custom board: Myscology_Foods/boards/mycology_foods_controller
list(APPEND BOARD_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)

# for global installs
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})

# populated the $PROJECT_NAME var and this is what the output files are named 
project(mycology_foods)

# Sensor + SD logger (all boards). UI/actuators are Feather-only for now —
# other firmware owns them on the PCB, and those DT nodes are not on this board.
target_sources(app PRIVATE
    src/main.c
    src/sensors/sht30.c
    src/sensors/sht30_history.c
    src/sensors/ds18b20.c
    )

target_include_directories(app PRIVATE
    inc
    inc/sensors
    )

if(CONFIG_BOARD_ADAFRUIT_FEATHER_STM32F405)
    target_sources(app PRIVATE
        src/UI/seven_seg.c
        src/UI/buzzer.c
        src/UI/buttons.c
        src/UI/dial.c
        src/UI/ui.c
        src/control/fan.c
        src/control/heater.c
        src/control/motor.c
        )
    target_include_directories(app PRIVATE
        inc/UI
        inc/control
        )
endif()
