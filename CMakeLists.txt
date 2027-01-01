cmake_minimum_required(VERSION 3.16)

project(hantek_gui VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

find_package(PkgConfig REQUIRED)

pkg_check_modules(GLIB REQUIRED
    IMPORTED_TARGET glib-2.0)

pkg_check_modules(GTK4 REQUIRED
    IMPORTED_TARGET gtk4>=4.6
)

pkg_check_modules(CAIRO REQUIRED
    IMPORTED_TARGET cairo
)

option(HANTEK_GUI_WITH_HANTEK
    "Build support for Hantek USB oscilloscopes" ON)

if(HANTEK_GUI_WITH_HANTEK)
    pkg_check_modules(
        LIBUSB REQUIRED
        IMPORTED_TARGET libusb-1.0
    )

    set(
        HANTEK_ROOT
        "${CMAKE_CURRENT_SOURCE_DIR}/../libhantek"
        CACHE PATH
        "Path to libhantek project"
    )

    set(
        HANTEK_LIBRARY
        "${HANTEK_ROOT}/build/libhantek.a"
        CACHE FILEPATH
        "Path to libhantek static library"
    )

    if(NOT EXISTS "${HANTEK_LIBRARY}")
        message(FATAL_ERROR
            "libhantek not found: ${HANTEK_LIBRARY}")
    endif()

    add_library(hantek STATIC IMPORTED)

    set_target_properties(
        hantek PROPERTIES

        IMPORTED_LOCATION
            "${HANTEK_LIBRARY}"

        INTERFACE_INCLUDE_DIRECTORIES
            "${HANTEK_ROOT}/include"
    )

    target_link_libraries(
        hantek INTERFACE
        PkgConfig::LIBUSB
        m
    )
endif()

add_executable(hantek-gui
    src/main.c
    src/controller.c
    src/channel_controls.c
    src/timebase_controls.c
    src/waveform_view.c
    src/waveform_math.c
    src/math_controls.c
    src/waveform_xy.c
    src/xy_view.c
    src/waveform_data.c
    src/waveform_measurements.c
    src/waveform_cursors.c
    src/waveform_zoom.c
    src/waveform_spectrum.c
    src/spectrum_model.c
    src/spectrum_hold.c
    src/spectrum_average.c
    src/spectrum_axes.c
    src/spectrum_markers.c
    src/waveform_harmonics.c
    src/harmonics_model.c
    src/harmonics_panel.c
    src/spectrum_view.c
    src/app_settings.c
    src/measurement_panel.c
    src/measurement_format.c
    src/waveform_simulator.c
    src/waveform_mailbox.c
    src/acquisition_worker.c
    src/acquisition_config.c
    src/source_simulator.c
    src/trigger_controls.c
    src/calibration_dialog.c
)

target_link_libraries(
    hantek-gui PRIVATE

    PkgConfig::GTK4
    PkgConfig::CAIRO
    PkgConfig::GLIB

    m
)

if(HANTEK_GUI_WITH_HANTEK)
    target_sources(hantek-gui PRIVATE src/source_hantek.c)
    target_link_libraries(hantek-gui PRIVATE hantek)
endif()

target_compile_definitions(hantek-gui PRIVATE
    HANTEK_GUI_WITH_HANTEK=$<BOOL:${HANTEK_GUI_WITH_HANTEK}>
)

target_compile_options(hantek-gui PRIVATE
    -Wall
    -Wextra
    -Wpedantic
)

enable_testing()

add_executable(test_waveform_mailbox
    tests/test_waveform_mailbox.c
    src/waveform_mailbox.c
    src/waveform_data.c
)

target_include_directories(
    test_waveform_mailbox
    PRIVATE src
)

target_link_libraries(
    test_waveform_mailbox
    PRIVATE PkgConfig::GLIB
)

target_compile_options(
    test_waveform_mailbox
    PRIVATE -Wall -Wextra -Wpedantic
)

add_test(
    NAME waveform_mailbox
    COMMAND test_waveform_mailbox
)

add_executable(test_acquisition_worker
    tests/test_acquisition_worker.c
    src/acquisition_worker.c
    src/acquisition_config.c
    src/waveform_mailbox.c
    src/waveform_data.c
    src/waveform_simulator.c
    src/source_simulator.c
)

target_include_directories(
    test_acquisition_worker
    PRIVATE src
)

target_link_libraries(
    test_acquisition_worker
    PRIVATE
        PkgConfig::GLIB
        m
)

target_compile_options(
    test_acquisition_worker
    PRIVATE -Wall -Wextra -Wpedantic
)

add_test(
    NAME acquisition_worker
    COMMAND test_acquisition_worker
)

set_tests_properties(
    acquisition_worker
    PROPERTIES TIMEOUT 30
)

add_executable(test_acquisition_source
    tests/test_acquisition_source.c
    tests/source_mock.c
    src/acquisition_worker.c
    src/acquisition_config.c
    src/waveform_mailbox.c
    src/waveform_data.c
)

target_include_directories(
    test_acquisition_source
    PRIVATE
        src
        tests
)

target_link_libraries(
    test_acquisition_source
    PRIVATE
        PkgConfig::GLIB
        m
)

target_compile_options(
    test_acquisition_source
    PRIVATE -Wall -Wextra -Wpedantic
)

add_test(
    NAME acquisition_source
    COMMAND test_acquisition_source
)

set_tests_properties(
    acquisition_source
    PROPERTIES TIMEOUT 30
)

target_sources(test_acquisition_worker
    PRIVATE tests/source_mock.c
)

add_executable(test_waveform_measurements
    tests/test_waveform_measurements.c
    src/waveform_measurements.c
    src/waveform_data.c
)

target_include_directories(
    test_waveform_measurements
    PRIVATE src
)

target_link_libraries(
    test_waveform_measurements
    PRIVATE m
)

target_compile_options(
    test_waveform_measurements
    PRIVATE -Wall -Wextra -Wpedantic
)

add_test(
    NAME waveform_measurements
    COMMAND test_waveform_measurements
)


add_executable(test_waveform_cursors
    tests/test_waveform_cursors.c
    src/measurement_format.c
    src/waveform_cursors.c
    src/waveform_data.c
)

target_include_directories(
    test_waveform_cursors
    PRIVATE src
)

target_link_libraries(
    test_waveform_cursors
    PRIVATE m
)

target_compile_options(
    test_waveform_cursors
    PRIVATE -Wall -Wextra -Wpedantic
)

add_test(
    NAME waveform_cursors
    COMMAND test_waveform_cursors
)


add_executable(test_waveform_zoom
    tests/test_waveform_zoom.c
    src/waveform_zoom.c
    src/waveform_cursors.c
    src/waveform_data.c
)

target_include_directories(test_waveform_zoom PRIVATE src)
target_link_libraries(test_waveform_zoom PRIVATE m)
target_compile_options(test_waveform_zoom PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME waveform_zoom COMMAND test_waveform_zoom)


add_executable(test_app_settings
    tests/test_app_settings.c
    src/app_settings.c
    src/waveform_cursors.c
    src/waveform_data.c
)

target_include_directories(test_app_settings PRIVATE src)
target_link_libraries(test_app_settings PRIVATE PkgConfig::GLIB m)
target_compile_options(test_app_settings PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME app_settings COMMAND test_app_settings)

add_executable(test_waveform_spectrum
    tests/test_waveform_spectrum.c
    src/waveform_spectrum.c
)
target_include_directories(test_waveform_spectrum PRIVATE src)
target_link_libraries(test_waveform_spectrum PRIVATE m)
target_compile_options(test_waveform_spectrum PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME waveform_spectrum COMMAND test_waveform_spectrum)

add_executable(test_spectrum_model
    tests/test_spectrum_model.c
    src/spectrum_model.c
    src/spectrum_hold.c
    src/spectrum_average.c
    src/spectrum_axes.c
    src/waveform_spectrum.c
    src/waveform_data.c
)
target_include_directories(test_spectrum_model PRIVATE src)
target_link_libraries(test_spectrum_model PRIVATE m)
target_compile_options(test_spectrum_model PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME spectrum_model COMMAND test_spectrum_model)

add_executable(test_spectrum_axes
    tests/test_spectrum_axes.c
    src/spectrum_axes.c
)
target_include_directories(test_spectrum_axes PRIVATE src)
target_link_libraries(test_spectrum_axes PRIVATE m)
target_compile_options(test_spectrum_axes PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME spectrum_axes COMMAND test_spectrum_axes)

add_executable(test_spectrum_markers
    tests/test_spectrum_markers.c
    src/spectrum_markers.c
    src/spectrum_axes.c
    src/waveform_spectrum.c
)
target_include_directories(test_spectrum_markers PRIVATE src)
target_link_libraries(test_spectrum_markers PRIVATE m)
target_compile_options(test_spectrum_markers PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME spectrum_markers COMMAND test_spectrum_markers)

add_executable(test_waveform_harmonics
    tests/test_waveform_harmonics.c
    src/waveform_harmonics.c
    src/spectrum_markers.c
    src/spectrum_axes.c
    src/waveform_spectrum.c
)
target_include_directories(test_waveform_harmonics PRIVATE src)
target_link_libraries(test_waveform_harmonics PRIVATE m)
target_compile_options(test_waveform_harmonics PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME waveform_harmonics COMMAND test_waveform_harmonics)

add_executable(test_harmonics_model
    tests/test_harmonics_model.c
    src/harmonics_model.c
    src/waveform_harmonics.c
    src/spectrum_model.c
    src/spectrum_hold.c
    src/spectrum_average.c
    src/spectrum_markers.c
    src/spectrum_axes.c
    src/waveform_spectrum.c
    src/waveform_data.c
)
target_include_directories(test_harmonics_model PRIVATE src)
target_link_libraries(test_harmonics_model PRIVATE m)
target_compile_options(test_harmonics_model PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME harmonics_model COMMAND test_harmonics_model)

add_executable(test_spectrum_average
    tests/test_spectrum_average.c
    src/spectrum_average.c
)
target_include_directories(test_spectrum_average PRIVATE src)
target_link_libraries(test_spectrum_average PRIVATE m)
target_compile_options(test_spectrum_average PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME spectrum_average COMMAND test_spectrum_average)

add_executable(test_spectrum_hold
    tests/test_spectrum_hold.c
    src/spectrum_hold.c
)
target_include_directories(test_spectrum_hold PRIVATE src)
target_link_libraries(test_spectrum_hold PRIVATE m)
target_compile_options(test_spectrum_hold PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME spectrum_hold COMMAND test_spectrum_hold)

add_executable(test_waveform_math
    tests/test_waveform_math.c
    src/waveform_math.c
    src/waveform_data.c
)
target_include_directories(test_waveform_math PRIVATE src)
target_link_libraries(test_waveform_math PRIVATE m)
target_compile_options(test_waveform_math PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME waveform_math COMMAND test_waveform_math)

add_executable(test_waveform_xy
    tests/test_waveform_xy.c
    src/waveform_xy.c
    src/waveform_data.c
)
target_include_directories(test_waveform_xy PRIVATE src)
target_link_libraries(test_waveform_xy PRIVATE m)
target_compile_options(test_waveform_xy PRIVATE -Wall -Wextra -Wpedantic)
add_test(NAME waveform_xy COMMAND test_waveform_xy)
