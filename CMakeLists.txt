cmake_minimum_required(VERSION 3.21)
project(Klap VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.11 REQUIRED COMPONENTS Quick QuickControls2 Multimedia Widgets Network WaylandClient)
qt_standard_project_setup(REQUIRES 6.11)
find_package(PkgConfig REQUIRED)
find_package(Threads REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET libavcodec libavformat libavutil libswscale)
find_package(KPipeWire 6.7 REQUIRED)
find_package(LayerShellQt 6.7 REQUIRED)
find_package(KWayland 6.7 REQUIRED)

qt_add_library(klap_capture STATIC src/desktopcapture.cpp src/desktopcapture.h src/desktopcaptureframe_p.h
    src/windowlist.cpp src/windowlist.h)
target_include_directories(klap_capture PUBLIC src)
target_link_libraries(klap_capture PUBLIC Qt6::Multimedia PRIVATE Qt6::WaylandClient K::KPipeWire Plasma::KWaylandClient)
qt_generate_wayland_protocol_client_sources(klap_capture PRIVATE_CODE
    FILES ${CMAKE_CURRENT_SOURCE_DIR}/protocols/zkde-screencast-unstable-v1.xml
)
target_compile_options(klap_capture PRIVATE -Wall -Wextra -Wpedantic)

qt_add_library(klap_core STATIC
    src/capturewriter.cpp src/capturewriter.h src/captureconfig.h
    src/exportjob.cpp src/exportjob.h
    src/appsettings.cpp src/appsettings.h
)
target_include_directories(klap_core PUBLIC src)
target_link_libraries(klap_core PUBLIC Qt6::Multimedia PRIVATE PkgConfig::FFMPEG Threads::Threads)
target_compile_options(klap_core PRIVATE -Wall -Wextra -Wpedantic)

add_subdirectory(qml/Klap)
qt_add_executable(klap src/main.cpp src/desktoptray.cpp src/desktoptray.h)
qt_add_resources(klap "klap_desktop_icon"
    PREFIX "/klap"
    FILES packaging/com.archcorsair.klap.svg
)
target_link_libraries(klap PRIVATE klap_ui klap_uiplugin Qt6::Widgets Qt6::Network)
target_compile_options(klap PRIVATE -Wall -Wextra -Wpedantic)

configure_file(packaging/com.archcorsair.klap.desktop.in com.archcorsair.klap.desktop @ONLY)
install(TARGETS klap RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/com.archcorsair.klap.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES packaging/com.archcorsair.klap.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
