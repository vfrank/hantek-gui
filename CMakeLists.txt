cmake_minimum_required(VERSION 3.16)

project(hantek_gui VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)

pkg_check_modules(GTK4 REQUIRED
    IMPORTED_TARGET gtk4>=4.6
)

pkg_check_modules(CAIRO REQUIRED
    IMPORTED_TARGET cairo
)

add_executable(hantek-gui
    src/main.c
    src/controller.c
    src/channel_controls.c
    src/timebase_controls.c
    src/waveform_view.c
    src/waveform_data.c
    src/waveform_simulator.c
)

target_link_libraries(hantek-gui PRIVATE
    PkgConfig::GTK4
    PkgConfig::CAIRO
    m
)

target_compile_options(hantek-gui PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)
