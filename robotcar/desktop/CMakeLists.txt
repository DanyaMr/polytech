set(SOURCES
    main.cpp
    comm/CommClients.cpp
    ui/MainWindow.cpp
    ui/RecordingTab.cpp
    ui/BatchTab.cpp
    ../common/Protocol.cpp
)

set(HEADERS
    comm/CommClients.h
    ui/MainWindow.h
    ui/RecordingTab.h
    ui/BatchTab.h
    ../common/Types.h
    ../common/Interfaces.h
    ../common/Protocol.h
)

add_executable(robotcar_desktop ${SOURCES} ${HEADERS})
target_include_directories(robotcar_desktop PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/..
)
target_link_libraries(robotcar_desktop PRIVATE
    ${QT_CORE_LIB}
    ${QT_WIDGETS_LIB}
    ${QT_NETWORK_LIB}
    ${QT_CONCURRENT_LIB}
)
set_target_properties(robotcar_desktop PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    MACOSX_BUNDLE TRUE
)
