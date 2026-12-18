set(SOURCES
    main.cpp
    Config.cpp
    hardware/PigpioMotorController.cpp
    hardware/HcSr04Sensor.cpp
    hardware/CameraServoController.cpp
    hardware/LedMatrixController.cpp
    camera/CameraService.cpp
    camera/RecordingStore.cpp
    comm/CommServer.cpp
    core/Logger.cpp
    core/RobotCore.cpp
    ../common/Protocol.cpp
)

set(HEADERS
    Config.h
    hardware/PigpioMotorController.h
    hardware/HcSr04Sensor.h
    hardware/CameraServoController.h
    hardware/LedMatrixController.h
    camera/CameraService.h
    camera/RecordingStore.h
    comm/CommServer.h
    core/Logger.h
    core/RobotCore.h
    ../common/Types.h
    ../common/Interfaces.h
    ../common/Protocol.h
)

add_executable(robotcar ${SOURCES} ${HEADERS})
target_include_directories(robotcar PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
    ${PIGPIO_INCLUDE_DIRS}
)
target_link_directories(robotcar PRIVATE ${PIGPIO_LIBRARY_DIRS})
target_link_libraries(robotcar PRIVATE
    ${QT_CORE_LIB}
    ${QT_NETWORK_LIB}
    ${OpenCV_LIBS}
    ${PIGPIO_LIBRARIES}
)
if(UNIX AND NOT APPLE)
    target_link_libraries(robotcar PRIVATE rt)
endif()
set_target_properties(robotcar PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)
