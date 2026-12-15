# Product executable is installed in the root CMakeLists.txt.
include(GNUInstallDirs)
install(FILES "${PROJECT_SOURCE_DIR}/resources/lyric-linux.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES "${PROJECT_SOURCE_DIR}/resources/lyric-linux.svg"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps")
install(FILES "${PROJECT_SOURCE_DIR}/LICENSE" "${PROJECT_SOURCE_DIR}/THIRD_PARTY.md"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/lyric-linux")
install(FILES
    "${PROJECT_SOURCE_DIR}/src/providers/NOTICE.md"
    "${PROJECT_SOURCE_DIR}/src/providers/LYRICIFY-LICENSE.txt"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/lyric-linux/src/providers")
install(DIRECTORY "${PROJECT_SOURCE_DIR}/licenses/"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/lyric-linux/licenses"
    FILES_MATCHING PATTERN "*.txt")
