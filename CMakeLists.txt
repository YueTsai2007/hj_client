cmake_minimum_required(VERSION 3.16)
project(HJ_Client LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTORCC ON)
option(HJ_ENABLE_SANITIZERS "Enable Address/Undefined sanitizers" OFF)
option(HJ_BUILD_TESTS "Build lightweight unit tests" ON)
find_package(Qt5 5.15 REQUIRED COMPONENTS Widgets)
add_subdirectory(RM2027-CustomTerminal-CommunicationBackend rm2027_backend)
if(NOT TARGET rm2027_api_client)
    message(FATAL_ERROR "Backend client unavailable: install Paho MQTT C++ development libraries")
endif()
add_executable(HJ_Client
    client/main.cpp
    client/window.cpp
    client/window_ui.cpp
    client/window_layout.cpp
    client/window_hud.cpp
    client/window_hud_status.cpp
    client/window_hud_robot.cpp
    client/window_panels.cpp
    client/window_network.cpp
    client/window_events.cpp
    client/window_video.cpp
    client/window_status.cpp
    client/window_details.cpp
    client/video_view.cpp
    client/map.cpp
    client/brand.cpp
    client/combat_view.cpp
    client/combat_indicators.cpp
    client/combat_bars.cpp
    client/combat_overlays.cpp
    client/floating_panel.cpp
    client/resources.qrc
)
target_link_libraries(HJ_Client PRIVATE Qt5::Widgets rm2027_api_client rm2027_video)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(HJ_Client PRIVATE -Wall -Wextra)
endif()
if(HJ_ENABLE_SANITIZERS AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(HJ_Client PRIVATE -fsanitize=address,undefined -fno-omit-frame-pointer)
    target_link_options(HJ_Client PRIVATE -fsanitize=address,undefined)
endif()
if(HJ_BUILD_TESTS)
    enable_testing()
    add_executable(hj_logic_tests tests/test_logic.cpp)
    target_include_directories(hj_logic_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/client)
    add_test(NAME hj_logic_tests COMMAND hj_logic_tests)
    add_executable(hj_topic_tests tests/test_topics.cpp)
    target_include_directories(hj_topic_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/client)
    target_link_libraries(hj_topic_tests PRIVATE rm2027_api)
    add_test(NAME hj_topic_tests COMMAND hj_topic_tests)
    add_executable(hj_match_tests tests/test_match_rules.cpp)
    target_include_directories(hj_match_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/client)
    target_link_libraries(hj_match_tests PRIVATE Qt5::Core)
    add_test(NAME hj_match_tests COMMAND hj_match_tests)
    add_executable(hj_map_tests tests/test_map.cpp client/map.cpp client/brand.cpp)
    target_include_directories(hj_map_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/client)
    target_link_libraries(hj_map_tests PRIVATE Qt5::Widgets)
    add_test(NAME hj_map_tests COMMAND hj_map_tests -platform offscreen)
endif()
