cmake_minimum_required(VERSION 3.16)
project(camcast VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network Svg)

add_executable(camcast
    src/main.cpp
    src/servidor.cpp src/servidor.h
    src/janela.cpp src/janela.h
    src/bandeja.cpp src/bandeja.h
    resources/recursos.qrc)
target_link_libraries(camcast PRIVATE Qt6::Widgets Qt6::Network Qt6::Svg)
target_compile_definitions(camcast PRIVATE APP_VERSION="${PROJECT_VERSION}")

install(TARGETS camcast RUNTIME DESTINATION bin)
install(FILES camcast.desktop DESTINATION share/applications)
install(FILES resources/camcast.svg DESTINATION share/icons/hicolor/scalable/apps)
