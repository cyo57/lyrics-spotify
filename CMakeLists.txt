cmake_minimum_required(VERSION 3.24)
project(LyricLinux VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Quick QuickControls2 DBus Network Sql Test Concurrent)
find_package(LayerShellQt 6.6 REQUIRED)
find_package(OpenSSL 3 REQUIRED)
find_package(ZLIB REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(WAYLAND REQUIRED IMPORTED_TARGET wayland-client)
pkg_check_modules(OPENCC REQUIRED IMPORTED_TARGET opencc)
qt_standard_project_setup(REQUIRES 6.8)
include(CTest)

add_library(lyric_core STATIC
    src/domain/types.h src/domain/types.cpp src/domain/lyricsprovider.h src/domain/providerpolicy.h src/domain/matchingpolicy.h
    src/media/playbackclock.h src/media/playbackclock.cpp
    src/media/playerselector.h src/media/playerselector.cpp
    src/media/mprisclient.h src/media/mprisclient.cpp
    src/lyrics/lyricparser.h src/lyrics/lyricparser.cpp
    src/lyrics/matcher.h src/lyrics/matcher.cpp
    src/lyrics/textnormalizer.h src/lyrics/textnormalizer.cpp
)
target_include_directories(lyric_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(lyric_core PUBLIC Qt6::Core Qt6::DBus PRIVATE PkgConfig::OPENCC)
target_compile_options(lyric_core PRIVATE -Wall -Wextra -Wpedantic)

add_subdirectory(src/providers)
add_subdirectory(src/storage)
add_library(lyric_controller STATIC src/lyrics/lyricscontroller.h src/lyrics/lyricscontroller.cpp)
target_link_libraries(lyric_controller PUBLIC lyric_core lyric_storage)
target_compile_options(lyric_controller PRIVATE -Wall -Wextra -Wpedantic)
qt_add_executable(lyric-linux src/app/main.cpp src/desktop/overlaycontroller.h src/desktop/overlaycontroller.cpp)
set(LYRIC_PRESENTATION_SOURCES src/app/appfacade.h src/app/appfacade.cpp
    src/app/lyricstyle.h src/app/lyricstyle.cpp src/app/artworkpalette.h src/app/artworkpalette.cpp)
file(GLOB LYRIC_QML_FILES CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} qml/*.qml)
qt_add_qml_module(lyric-linux URI LyricLinux VERSION 1.0
    QML_FILES ${LYRIC_QML_FILES}
    SOURCES ${LYRIC_PRESENTATION_SOURCES}
)
target_link_libraries(lyric-linux PRIVATE lyric_controller lyric_providers Qt6::Gui Qt6::Quick Qt6::QuickControls2 LayerShellQt::Interface PkgConfig::WAYLAND)
target_include_directories(lyric-linux PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/app)
target_compile_options(lyric-linux PRIVATE -Wall -Wextra -Wpedantic)
install(TARGETS lyric-linux RUNTIME DESTINATION bin)
include(cmake/Install.cmake)

if(BUILD_TESTING)
    qt_add_executable(test_core tests/unit/test_core.cpp)
    target_link_libraries(test_core PRIVATE lyric_controller lyric_providers Qt6::Test)
    add_test(NAME core COMMAND test_core)
    qt_add_executable(test_mpris tests/integration/test_mpris.cpp)
    target_link_libraries(test_mpris PRIVATE lyric_core Qt6::Test)
    add_test(NAME mpris COMMAND test_mpris)
    qt_add_executable(test_facade tests/unit/test_facade.cpp ${LYRIC_PRESENTATION_SOURCES}
        src/desktop/overlaycontroller.h src/desktop/overlaycontroller.cpp)
    target_link_libraries(test_facade PRIVATE lyric_controller Qt6::Test Qt6::Gui Qt6::Quick LayerShellQt::Interface PkgConfig::WAYLAND)
    qt_add_resources(test_facade facade_qml PREFIX "/qt/qml/LyricLinux" FILES ${LYRIC_QML_FILES})
    add_test(NAME facade COMMAND test_facade)
    target_compile_definitions(test_facade PRIVATE APP_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
    qt_add_executable(test_appearance tests/unit/test_appearance.cpp src/app/lyricstyle.h src/app/lyricstyle.cpp
        src/app/artworkpalette.h src/app/artworkpalette.cpp)
    target_include_directories(test_appearance PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(test_appearance PRIVATE Qt6::Test Qt6::Gui Qt6::Qml)
    add_test(NAME appearance COMMAND test_appearance)
    qt_add_executable(test_windowpresentation tests/unit/test_windowpresentation.cpp ${LYRIC_PRESENTATION_SOURCES}
        src/desktop/overlaycontroller.h src/desktop/overlaycontroller.cpp)
    target_link_libraries(test_windowpresentation PRIVATE lyric_controller Qt6::Test Qt6::Gui Qt6::Quick LayerShellQt::Interface PkgConfig::WAYLAND)
    qt_add_resources(test_windowpresentation window_qml PREFIX "/qt/qml/LyricLinux" FILES ${LYRIC_QML_FILES})
    target_compile_definitions(test_windowpresentation PRIVATE APP_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
    add_test(NAME windowpresentation COMMAND test_windowpresentation)
    qt_add_executable(test_overlaypresentation tests/unit/test_overlaypresentation.cpp ${LYRIC_PRESENTATION_SOURCES}
        src/desktop/overlaycontroller.h src/desktop/overlaycontroller.cpp)
    target_link_libraries(test_overlaypresentation PRIVATE lyric_controller Qt6::Test Qt6::Gui Qt6::Quick LayerShellQt::Interface PkgConfig::WAYLAND)
    qt_add_resources(test_overlaypresentation overlay_qml PREFIX "/qt/qml/LyricLinux" FILES ${LYRIC_QML_FILES})
    target_compile_definitions(test_overlaypresentation PRIVATE APP_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
    add_test(NAME overlaypresentation COMMAND test_overlaypresentation)
    qt_add_executable(test_controller_storage tests/integration/test_controller_storage.cpp)
    target_link_libraries(test_controller_storage PRIVATE lyric_controller Qt6::Test)
    add_test(NAME controller_storage COMMAND test_controller_storage)
endif()
foreach(target lyric-linux test_facade test_windowpresentation test_overlaypresentation)
    if(TARGET ${target})
        qt_add_resources(${target} ${target}_icons PREFIX "/icons" BASE resources FILES resources/lock.svg
            resources/search.svg resources/settings.svg resources/previous.svg resources/play.svg resources/pause.svg resources/next.svg)
    endif()
endforeach()
file(GLOB_RECURSE FORMAT_SOURCES CONFIGURE_DEPENDS src/*.h src/*.cpp tests/*.h tests/*.cpp)
find_program(CLANG_FORMAT clang-format)
if(CLANG_FORMAT)
    add_custom_target(format-check COMMAND ${CLANG_FORMAT} --dry-run --Werror ${FORMAT_SOURCES} VERBATIM)
endif()
find_program(QMLFORMAT qmlformat HINTS /usr/lib/qt6/bin)
if(QMLFORMAT)
    set(LYRIC_QML_FORMAT_FILES ${LYRIC_QML_FILES})
    list(TRANSFORM LYRIC_QML_FORMAT_FILES PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
    add_custom_target(qml-format-check
        COMMAND ${CMAKE_COMMAND} "-DQMLFORMAT=${QMLFORMAT}"
            "-DSOURCES=${LYRIC_QML_FORMAT_FILES}"
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckQmlFormat.cmake VERBATIM)
    if(TARGET format-check)
        add_dependencies(format-check qml-format-check)
    endif()
endif()
