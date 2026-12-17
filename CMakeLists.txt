cmake_minimum_required(VERSION 3.24)
project(LyricLinux VERSION 0.1.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(LYRIC_WAYLAND_OVERLAY "Build the Layer Shell desktop lyric backend on Linux" ON)
option(LYRIC_WITH_OPENCC "Use OpenCC for Traditional/Simplified Chinese conversion" ON)

if(MSVC)
    # Sources are UTF-8; without this MSVC decodes Chinese literals with the ANSI codepage.
    add_compile_options(/utf-8)
endif()

function(lyric_enable_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

# Locate the C++/WinRT projection headers shipped with the Windows SDK.
function(lyric_find_winrt)
    if(LYRIC_WINRT_INCLUDE_DIR)
        return()
    endif()
    set(candidates)
    foreach(root "$ENV{ProgramW6432}/Windows Kits/10/Include" "C:/Program Files (x86)/Windows Kits/10/Include")
        file(GLOB sdks "${root}/*/cppwinrt")
        list(APPEND candidates ${sdks})
    endforeach()
    list(SORT candidates COMPARE NATURAL ORDER DESCENDING)
    list(LENGTH candidates count)
    if(count EQUAL 0)
        message(FATAL_ERROR "C++/WinRT headers not found. Install the Windows 11 SDK or set LYRIC_WINRT_INCLUDE_DIR.")
    endif()
    list(GET candidates 0 LYRIC_WINRT_INCLUDE_DIR)
    set(LYRIC_WINRT_INCLUDE_DIR "${LYRIC_WINRT_INCLUDE_DIR}" CACHE PATH "C++/WinRT projection include directory")
endfunction()

set(LYRIC_QT_COMPONENTS Core Gui Quick QuickControls2 Network Sql Test Concurrent Svg)
if(NOT WIN32)
    list(APPEND LYRIC_QT_COMPONENTS DBus)
endif()
find_package(Qt6 6.8 REQUIRED COMPONENTS ${LYRIC_QT_COMPONENTS})
find_package(OpenSSL 3 REQUIRED)
find_package(ZLIB REQUIRED)

set(LYRIC_OVERLAY_LIBS)
if(WIN32)
    lyric_find_winrt()
    set(LYRIC_MEDIA_SOURCES src/media/smtc/smtcmediasession.h src/media/smtc/smtcmediasession.cpp)
    set(LYRIC_OVERLAY_SOURCES src/desktop/overlayplatform_win.cpp)
else()
    find_package(PkgConfig REQUIRED)
    set(LYRIC_MEDIA_SOURCES src/media/mpris/mprisclient.h src/media/mpris/mprisclient.cpp)
    if(LYRIC_WAYLAND_OVERLAY)
        find_package(LayerShellQt 6.6 REQUIRED)
        pkg_check_modules(WAYLAND REQUIRED IMPORTED_TARGET wayland-client)
        set(LYRIC_OVERLAY_SOURCES src/desktop/overlayplatform_wayland.cpp)
        set(LYRIC_OVERLAY_LIBS LayerShellQt::Interface PkgConfig::WAYLAND)
    else()
        set(LYRIC_OVERLAY_SOURCES src/desktop/overlayplatform_stub.cpp)
    endif()
endif()

set(LYRIC_OPENCC_LIBS)
if(LYRIC_WITH_OPENCC)
    if(WIN32)
        find_package(OpenCC CONFIG QUIET)
        if(NOT TARGET OpenCC::OpenCC)
            find_path(OPENCC_INCLUDE_DIR opencc/SimpleConverter.hpp REQUIRED)
            find_library(OPENCC_LIBRARY NAMES opencc REQUIRED)
            add_library(OpenCC::OpenCC UNKNOWN IMPORTED)
            set_target_properties(OpenCC::OpenCC PROPERTIES IMPORTED_LOCATION "${OPENCC_LIBRARY}"
                                                           INTERFACE_INCLUDE_DIRECTORIES "${OPENCC_INCLUDE_DIR}")
        endif()
        set(LYRIC_OPENCC_LIBS OpenCC::OpenCC)
    else()
        pkg_check_modules(OPENCC REQUIRED IMPORTED_TARGET opencc)
        set(LYRIC_OPENCC_LIBS PkgConfig::OPENCC)
    endif()
endif()

qt_standard_project_setup(REQUIRES 6.8)
include(CTest)

# Tests must find the Qt runtime without a deployed tree; Windows DLL resolution
# does not share the Linux rpath mechanism.
function(lyric_add_test)
    cmake_parse_arguments(ARG "" "NAME;COMMAND" "" ${ARGN})
    set(test_log "${CMAKE_CURRENT_BINARY_DIR}/test-${ARG_NAME}.log")
    add_test(NAME ${ARG_NAME}
        COMMAND ${CMAKE_COMMAND} "-DTEST_EXE=$<TARGET_FILE:${ARG_COMMAND}>" "-DOUT=${test_log}"
                -P "${CMAKE_SOURCE_DIR}/cmake/RunTest.cmake")
    if(WIN32)
        if(NOT DEFINED ENV{WINDIR})
            set(ENV{WINDIR} "C:/Windows")
        endif()
        set_tests_properties(${ARG_NAME} PROPERTIES
            ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_QPA_FONTDIR=$ENV{WINDIR}/Fonts"
            ENVIRONMENT_MODIFICATION "PATH=path_list_prepend:$<TARGET_FILE_DIR:Qt6::Core>")
    endif()
    set_tests_properties(${ARG_NAME} PROPERTIES TIMEOUT 300)
endfunction()

add_library(lyric_core STATIC
    src/domain/types.h src/domain/types.cpp src/domain/lyricsprovider.h src/domain/providerpolicy.h
    src/domain/matchingpolicy.h
    src/media/playbackclock.h src/media/playbackclock.cpp
    src/media/playerselector.h src/media/playerselector.cpp
    src/media/mediasessionbackend.h src/media/mediasessionfactory.cpp
    ${LYRIC_MEDIA_SOURCES}
    src/lyrics/lyricparser.h src/lyrics/lyricparser.cpp
    src/lyrics/matcher.h src/lyrics/matcher.cpp
    src/lyrics/textnormalizer.h src/lyrics/textnormalizer.cpp
)
target_include_directories(lyric_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(lyric_core PUBLIC Qt6::Core PRIVATE ${LYRIC_OPENCC_LIBS})
if(WIN32)
    target_include_directories(lyric_core PRIVATE ${LYRIC_WINRT_INCLUDE_DIR})
    target_compile_definitions(lyric_core PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(lyric_core PUBLIC windowsapp)
else()
    target_link_libraries(lyric_core PUBLIC Qt6::DBus)
endif()
if(LYRIC_WITH_OPENCC)
    target_compile_definitions(lyric_core PUBLIC LYRIC_WITH_OPENCC)
endif()
lyric_enable_warnings(lyric_core)

add_subdirectory(src/providers)
add_subdirectory(src/storage)
add_library(lyric_controller STATIC src/lyrics/lyricscontroller.h src/lyrics/lyricscontroller.cpp)
target_link_libraries(lyric_controller PUBLIC lyric_core lyric_storage Qt6::Concurrent)
lyric_enable_warnings(lyric_controller)

qt_add_executable(lyric-linux src/app/main.cpp src/desktop/overlaycontroller.h src/desktop/overlaycontroller.cpp
                              src/desktop/overlayplatform.h ${LYRIC_OVERLAY_SOURCES})
set(LYRIC_PRESENTATION_SOURCES
    src/app/appfacade.h src/app/appfacade.cpp src/app/lyricstyle.h src/app/lyricstyle.cpp src/app/artworkpalette.h
    src/app/artworkpalette.cpp)
file(GLOB LYRIC_QML_FILES CONFIGURE_DEPENDS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} qml/*.qml)
qt_add_qml_module(lyric-linux URI LyricLinux VERSION 1.0
    QML_FILES ${LYRIC_QML_FILES}
    SOURCES ${LYRIC_PRESENTATION_SOURCES}
)
target_link_libraries(lyric-linux PRIVATE lyric_controller lyric_providers Qt6::Gui Qt6::Quick Qt6::QuickControls2
                                           Qt6::Svg ${LYRIC_OVERLAY_LIBS})
if(WIN32)
    target_link_libraries(lyric-linux PRIVATE dwmapi shell32)
    set_target_properties(lyric-linux PROPERTIES OUTPUT_NAME lyric-windows WIN32_EXECUTABLE ON)
    set(LYRIC_ICON_PATH "${CMAKE_CURRENT_SOURCE_DIR}/resources/lyric-linux.ico")
    configure_file(resources/lyric-windows.rc.in "${CMAKE_CURRENT_BINARY_DIR}/lyric-windows.rc" @ONLY)
    target_sources(lyric-linux PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/lyric-windows.rc")
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/lyric-windows.rc" PROPERTIES OBJECT_DEPENDS "${LYRIC_ICON_PATH}")
endif()
target_include_directories(lyric-linux PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/app)
lyric_enable_warnings(lyric-linux)

if(WIN32)
    # Windows distribution is produced by scripts/build-windows-package.ps1 (windeployqt + zip + installer).
else()
    install(TARGETS lyric-linux RUNTIME DESTINATION bin)
    include(cmake/Install.cmake)
    include(cmake/Packaging.cmake)
endif()

if(BUILD_TESTING)
    qt_add_executable(test_core tests/unit/test_core.cpp)
    target_link_libraries(test_core PRIVATE lyric_controller lyric_providers Qt6::Test)
    lyric_add_test(NAME core COMMAND test_core)
    if(NOT WIN32)
        qt_add_executable(test_mpris tests/integration/test_mpris.cpp)
        target_link_libraries(test_mpris PRIVATE lyric_core Qt6::Test)
        lyric_add_test(NAME mpris COMMAND test_mpris)
    else()
        qt_add_executable(test_winmedia tests/unit/test_winmedia.cpp)
        target_link_libraries(test_winmedia PRIVATE lyric_core Qt6::Test)
        lyric_add_test(NAME winmedia COMMAND test_winmedia)
    endif()
    qt_add_executable(test_facade tests/unit/test_facade.cpp ${LYRIC_PRESENTATION_SOURCES}
        src/desktop/overlaycontroller.h src/desktop/overlaycontroller.cpp src/desktop/overlayplatform.h
        ${LYRIC_OVERLAY_SOURCES})
    target_link_libraries(test_facade PRIVATE lyric_controller Qt6::Test Qt6::Gui Qt6::Quick ${LYRIC_OVERLAY_LIBS})
    qt_add_resources(test_facade facade_qml PREFIX "/qt/qml/LyricLinux" FILES ${LYRIC_QML_FILES})
    lyric_add_test(NAME facade COMMAND test_facade)
    target_compile_definitions(test_facade PRIVATE APP_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
    qt_add_executable(test_appearance tests/unit/test_appearance.cpp src/app/lyricstyle.h src/app/lyricstyle.cpp
        src/app/artworkpalette.h src/app/artworkpalette.cpp)
    target_include_directories(test_appearance PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(test_appearance PRIVATE Qt6::Test Qt6::Gui Qt6::Qml)
    lyric_add_test(NAME appearance COMMAND test_appearance)
    qt_add_executable(test_windowpresentation tests/unit/test_windowpresentation.cpp ${LYRIC_PRESENTATION_SOURCES}
        src/desktop/overlaycontroller.h src/desktop/overlaycontroller.cpp src/desktop/overlayplatform.h
        ${LYRIC_OVERLAY_SOURCES})
    target_link_libraries(test_windowpresentation PRIVATE lyric_controller Qt6::Test Qt6::Gui Qt6::Quick
                                                          ${LYRIC_OVERLAY_LIBS})
    qt_add_resources(test_windowpresentation window_qml PREFIX "/qt/qml/LyricLinux" FILES ${LYRIC_QML_FILES})
    target_compile_definitions(test_windowpresentation PRIVATE APP_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
    lyric_add_test(NAME windowpresentation COMMAND test_windowpresentation)
    qt_add_executable(test_overlaypresentation tests/unit/test_overlaypresentation.cpp ${LYRIC_PRESENTATION_SOURCES}
        src/desktop/overlaycontroller.h src/desktop/overlaycontroller.cpp src/desktop/overlayplatform.h
        ${LYRIC_OVERLAY_SOURCES})
    target_link_libraries(test_overlaypresentation PRIVATE lyric_controller Qt6::Test Qt6::Gui Qt6::Quick
                                                           ${LYRIC_OVERLAY_LIBS})
    qt_add_resources(test_overlaypresentation overlay_qml PREFIX "/qt/qml/LyricLinux" FILES ${LYRIC_QML_FILES})
    target_compile_definitions(test_overlaypresentation PRIVATE APP_QML_DIR="${CMAKE_CURRENT_SOURCE_DIR}/qml")
    lyric_add_test(NAME overlaypresentation COMMAND test_overlaypresentation)
    qt_add_executable(test_controller_storage tests/integration/test_controller_storage.cpp)
    target_link_libraries(test_controller_storage PRIVATE lyric_controller Qt6::Test)
    lyric_add_test(NAME controller_storage COMMAND test_controller_storage)
    if(WIN32)
        # qt_add_executable defaults Windows targets to the GUI subsystem, which
        # detaches stdout/stderr; tests must write their results to CTest's pipes.
        foreach(test_target test_core test_winmedia test_facade test_appearance test_windowpresentation
                             test_overlaypresentation test_controller_storage test_provider test_storage)
            if(TARGET ${test_target})
                set_target_properties(${test_target} PROPERTIES WIN32_EXECUTABLE OFF)
            endif()
        endforeach()
    endif()
endif()
foreach(target lyric-linux test_facade test_windowpresentation test_overlaypresentation)
    if(TARGET ${target})
        qt_add_resources(${target} ${target}_icons PREFIX "/icons" BASE resources FILES resources/lock.svg
            resources/search.svg resources/settings.svg resources/previous.svg resources/play.svg
            resources/pause.svg resources/next.svg resources/lyric-linux.svg)
    endif()
endforeach()
# Packaged and in-build runs resolve the OpenCC dictionaries next to the executable.
if(WIN32 AND LYRIC_WITH_OPENCC AND DEFINED VCPKG_INSTALLED_DIR)
    set(LYRIC_OPENCC_DATA_DIR "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/share/opencc")
    if(EXISTS "${LYRIC_OPENCC_DATA_DIR}")
        foreach(target lyric-linux test_core)
            if(TARGET ${target})
                add_custom_command(TARGET ${target} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_directory "${LYRIC_OPENCC_DATA_DIR}"
                            "$<TARGET_FILE_DIR:${target}>/opencc"
                    COMMENT "Copying OpenCC conversion data")
            endif()
        endforeach()
    endif()
endif()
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
