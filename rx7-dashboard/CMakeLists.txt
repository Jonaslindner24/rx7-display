cmake_minimum_required(VERSION 3.16)
project(rx7-dashboard VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Standard: auf ARM = echte Hardware, sonst (Desktop) = Mock
if(NOT DEFINED MOCK_HARDWARE)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(arm|aarch64)")
    set(_mock_default OFF)
  else()
    set(_mock_default ON)
  endif()
  option(MOCK_HARDWARE "Ohne echte Hardware bauen (OLED->BMP/Terminal, GPS/Sensoren simuliert)" ${_mock_default})
endif()

find_package(Threads REQUIRED)

find_package(PkgConfig REQUIRED)
pkg_check_modules(SQLITE3 REQUIRED IMPORTED_TARGET sqlite3)

set(CORE_SOURCES
  src/hardware/framebuffer.cpp
  src/hardware/oled_driver.cpp
  src/hardware/gps_reader.cpp
  src/hardware/sensors.cpp
  src/hardware/battery.cpp
  src/hardware/buttons.cpp
  src/ui/wireframe_car.cpp
  src/ui/screens.cpp
  src/storage/logbook.cpp
  src/storage/places.cpp
  src/storage/uploader.cpp
  src/app.cpp
)

add_library(rx7core STATIC ${CORE_SOURCES})
target_include_directories(rx7core PUBLIC include src src/hardware src/ui src/storage third_party)
# Optional: eigene Bitmap-Animation (assets/frames.hpp, erzeugt mit frames2hpp)
target_include_directories(rx7core PRIVATE assets)
target_compile_options(rx7core PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(rx7core PUBLIC Threads::Threads PkgConfig::SQLITE3)

if(MOCK_HARDWARE)
  message(STATUS "rx7-dashboard: MOCK-Modus (keine echte Hardware)")
  target_compile_definitions(rx7core PUBLIC MOCK_HARDWARE=1)
else()
  message(STATUS "rx7-dashboard: ECHTE Hardware (libgpiod v2 erforderlich)")
  target_compile_definitions(rx7core PUBLIC MOCK_HARDWARE=0)
  pkg_check_modules(GPIOD REQUIRED IMPORTED_TARGET libgpiod>=2.0)
  target_link_libraries(rx7core PUBLIC PkgConfig::GPIOD)
endif()

add_executable(rx7-dashboard src/main.cpp)
target_compile_options(rx7-dashboard PRIVATE -Wall -Wextra -Wpedantic)
target_link_libraries(rx7-dashboard PRIVATE rx7core)

# Hilfsprogramme
add_executable(import_places tools/import_places.cpp)
target_link_libraries(import_places PRIVATE PkgConfig::SQLITE3)
add_executable(frames2hpp tools/frames2hpp.cpp)
add_executable(rx7-receiver tools/rx7_receiver.cpp)     # läuft auf dem Heim-Server
target_include_directories(rx7-receiver PRIVATE third_party)
target_link_libraries(rx7-receiver PRIVATE Threads::Threads)

# Tests (laufen ohne Hardware)
enable_testing()
add_executable(rx7-tests tests/test_core.cpp)
target_link_libraries(rx7-tests PRIVATE rx7core)
add_test(NAME core COMMAND rx7-tests)
add_executable(rx7-tests-app tests/test_app.cpp)
target_link_libraries(rx7-tests-app PRIVATE rx7core)
target_compile_definitions(rx7-tests-app PRIVATE RX7_TEST_DATA="${CMAKE_SOURCE_DIR}/tests/data")
add_dependencies(rx7-tests-app import_places rx7-receiver)
add_test(NAME app COMMAND rx7-tests-app WORKING_DIRECTORY ${CMAKE_BINARY_DIR})

install(TARGETS rx7-dashboard import_places RUNTIME DESTINATION /opt/rx7)
install(TARGETS rx7-receiver RUNTIME DESTINATION /opt/rx7)
