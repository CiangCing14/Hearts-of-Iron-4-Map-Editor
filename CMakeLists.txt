cmake_minimum_required(VERSION 3.16)
project(Hoi4MapEditor VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

find_package(Qt5 5.9 REQUIRED COMPONENTS Widgets)

add_executable(hoi4-map-editor
    src/main.cpp
    src/bmp.cpp
    src/mapdata.cpp
    src/mapview.cpp
    src/dialogs.cpp
    src/buildingsgen.cpp
    src/stateeditor.cpp
    src/buildingeditor.cpp
    src/seaeditor.cpp
    src/mainwindow.cpp
)

target_link_libraries(hoi4-map-editor PRIVATE Qt5::Widgets)
target_compile_options(hoi4-map-editor PRIVATE -Wall -Wextra)

install(TARGETS hoi4-map-editor RUNTIME DESTINATION bin)
