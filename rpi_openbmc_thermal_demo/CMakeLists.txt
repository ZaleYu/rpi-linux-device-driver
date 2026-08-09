cmake_minimum_required(VERSION 3.16)
project(rpi_openbmc_thermal_demo VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(GNUInstallDirs)
include(CTest)
find_package(PkgConfig REQUIRED)
pkg_check_modules(SYSTEMD REQUIRED IMPORTED_TARGET libsystemd)

add_library(thermal_common INTERFACE)
target_include_directories(thermal_common INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)

add_executable(ky013_sensor_service sensor-service/ky013_sensor_service.cpp)
target_link_libraries(ky013_sensor_service PRIVATE thermal_common PkgConfig::SYSTEMD)
target_compile_options(ky013_sensor_service PRIVATE -Wall -Wextra -Wpedantic)

add_executable(thermal_led_policy thermal-policy/thermal_led_policy.cpp)
target_link_libraries(thermal_led_policy PRIVATE thermal_common PkgConfig::SYSTEMD)
target_compile_options(thermal_led_policy PRIVATE -Wall -Wextra -Wpedantic)

add_executable(thermal_test_ctl tools/thermal_test_ctl.cpp)
target_link_libraries(thermal_test_ctl PRIVATE thermal_common PkgConfig::SYSTEMD)
target_compile_options(thermal_test_ctl PRIVATE -Wall -Wextra -Wpedantic)

install(TARGETS ky013_sensor_service thermal_led_policy thermal_test_ctl
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES config/thermal-policy.conf
        DESTINATION /etc/rpi-openbmc-thermal-demo)
install(FILES systemd/rpi-ky013-sensor.service
              systemd/rpi-thermal-led-policy.service
        DESTINATION /etc/systemd/system)
install(FILES dbus/xyz.openbmc_project.RPi.KY013Sensor.conf
        DESTINATION /etc/dbus-1/system.d)

if(BUILD_TESTING)
    add_executable(test_threshold_logic tests/test_threshold_logic.cpp)
    target_link_libraries(test_threshold_logic PRIVATE thermal_common)
    target_compile_options(test_threshold_logic PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME threshold_logic COMMAND test_threshold_logic)
endif()
