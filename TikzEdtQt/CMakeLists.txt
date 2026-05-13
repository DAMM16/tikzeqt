cmake_minimum_required(VERSION 3.16)

project(TikzEqt VERSION 0.1 LANGUAGES CXX)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt5 REQUIRED COMPONENTS Core Gui Widgets Xml Svg)
find_package(PkgConfig REQUIRED)
pkg_check_modules(POPPLER_QT5 REQUIRED IMPORTED_TARGET poppler-qt5)

add_executable(TikzEqt
    main.cpp
    mainwindow.cpp
    mycodeeditor.cpp
    texhighlighter.cpp
    svgview.cpp
    texcompiler.cpp
    teglobals.cpp
    picturescene.cpp
    pdfimageprovider.cpp
    mainwindow.ui
    TEResources.qrc
)

target_include_directories(TikzEqt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(TikzEqt PRIVATE TIKZEDT_REPO_DIR="${CMAKE_CURRENT_SOURCE_DIR}/..")

add_custom_command(TARGET TikzEqt POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:TikzEqt>/Editor"
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:TikzEqt>/Snippets"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/../TikzEdt/Editor/TheSnippets.xml"
            "$<TARGET_FILE_DIR:TikzEqt>/Editor/TheSnippets.xml"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/images/snippets/img"
            "$<TARGET_FILE_DIR:TikzEqt>/Snippets/img"
)

target_link_libraries(TikzEqt
    PRIVATE
        Qt5::Core
        Qt5::Gui
        Qt5::Widgets
        Qt5::Xml
        Qt5::Svg
        PkgConfig::POPPLER_QT5
)

install(TARGETS TikzEqt RUNTIME DESTINATION bin)
