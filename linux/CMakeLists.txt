cmake_minimum_required(VERSION 3.16)
project(miccast VERSION 1.6.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network Svg)
find_package(PkgConfig REQUIRED)
pkg_check_modules(OPUS REQUIRED IMPORTED_TARGET opus ogg)

add_executable(miccast
    src/main.cpp
    src/servidor.cpp src/servidor.h
    src/janela.cpp src/janela.h
    src/bandeja.cpp src/bandeja.h
    src/dsp.cpp src/dsp.h
    src/gravador.cpp src/gravador.h
    src/oggopus.cpp src/oggopus.h
    resources/recursos.qrc)
target_link_libraries(miccast PRIVATE Qt6::Widgets Qt6::Network Qt6::Svg PkgConfig::OPUS)
target_compile_definitions(miccast PRIVATE APP_VERSION="${PROJECT_VERSION}")

install(TARGETS miccast RUNTIME DESTINATION bin)
install(FILES miccast.desktop DESTINATION share/applications)
install(FILES resources/miccast.svg DESTINATION share/icons/hicolor/scalable/apps)
