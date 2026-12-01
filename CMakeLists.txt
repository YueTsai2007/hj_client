cmake_minimum_required(VERSION 3.16)
project(HJ_Client LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTORCC ON)
find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets)
add_subdirectory(RM2027-CustomTerminal-CommunicationBackend rm2027_backend)
if(NOT TARGET rm2027_api_client)
    message(FATAL_ERROR "Backend client unavailable: install Paho MQTT C++ development libraries")
endif()
add_executable(HJ_Client
    client/main.cpp
    client/window.cpp
    client/window_network.cpp
    client/window_status.cpp
    client/window_details.cpp
    client/video_view.cpp
    client/map.cpp
    client/brand.cpp
    client/combat_view.cpp
    client/floating_panel.cpp
    client/keyboard_control.cpp
    client/x11_pointer_capture.cpp
    client/resources.qrc
)
target_link_libraries(HJ_Client PRIVATE Qt5::Widgets rm2027_api_client rm2027_video)

if(UNIX AND NOT APPLE)
    find_package(Qt5X11Extras QUIET)
    find_package(X11 QUIET)
    if(TARGET Qt5::X11Extras AND TARGET X11::Xi)
        target_compile_definitions(HJ_Client PRIVATE HJ_HAS_XINPUT2)
        target_link_libraries(HJ_Client PRIVATE Qt5::X11Extras X11::X11 X11::Xi)
    else()
        message(STATUS "X11 键鼠采集需要 Qt5 X11 Extras 和 XInput2 开发包")
    endif()
endif()
