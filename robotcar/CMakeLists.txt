cmake_minimum_required(VERSION 3.16)
project(RobotCar LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

option(BUILD_ROBOT   "Build Raspberry Pi robot side"  OFF)
option(BUILD_DESKTOP "Build Mac/PC Qt desktop side"   OFF)

if(NOT BUILD_ROBOT AND NOT BUILD_DESKTOP)
    message(FATAL_ERROR "Enable at least one of BUILD_ROBOT / BUILD_DESKTOP")
endif()

# Автовыбор Qt6 (Mac) или Qt5 (RPi) — что доступно.
# Опционально можно форсировать: -DFORCE_QT_VERSION=5  или  =6
if(FORCE_QT_VERSION)
    find_package(Qt${FORCE_QT_VERSION} REQUIRED COMPONENTS Core Network)
    set(QT_VER ${FORCE_QT_VERSION})
else()
    find_package(Qt6 QUIET COMPONENTS Core Network)
    if(Qt6_FOUND)
        set(QT_VER 6)
    else()
        find_package(Qt5 REQUIRED COMPONENTS Core Network)
        set(QT_VER 5)
    endif()
endif()
message(STATUS "Using Qt${QT_VER}")

set(QT_CORE_LIB   Qt${QT_VER}::Core)
set(QT_NETWORK_LIB Qt${QT_VER}::Network)

if(BUILD_ROBOT)
    find_package(OpenCV REQUIRED)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(PIGPIO REQUIRED pigpio)
    add_subdirectory(robot)
endif()

if(BUILD_DESKTOP)
    find_package(Qt${QT_VER} REQUIRED COMPONENTS Widgets Concurrent)
    set(QT_WIDGETS_LIB Qt${QT_VER}::Widgets)
    set(QT_CONCURRENT_LIB Qt${QT_VER}::Concurrent)
    find_package(OpenCV REQUIRED COMPONENTS core imgcodecs)
    add_subdirectory(desktop)
endif()
