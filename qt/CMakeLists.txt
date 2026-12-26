cmake_minimum_required(VERSION 3.21)

project(LinampQt VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

include(GNUInstallDirs)
include(CTest)
find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets Multimedia)

find_package(PkgConfig REQUIRED)
pkg_check_modules(FFMPEG REQUIRED IMPORTED_TARGET
    libavformat
    libavcodec
    libavutil
    libswresample
)

qt_add_executable(linamp
    src/main.cpp
    src/playbackbackend.h
    src/ffmpegdecoder.h
    src/ffmpegdecoder.cpp
    src/ffmpegplaybackbackend.h
    src/ffmpegplaybackbackend.cpp
    src/audioengine.h
    src/audioengine.cpp
    src/mainwindow.h
    src/mainwindow.cpp
)

target_link_libraries(linamp PRIVATE
    Qt6::Widgets
    Qt6::Multimedia
    PkgConfig::FFMPEG
)

target_compile_definitions(linamp PRIVATE
    QT_NO_CAST_FROM_ASCII
    QT_NO_CAST_TO_ASCII
)

if(WIN32)
    set_target_properties(linamp PROPERTIES WIN32_EXECUTABLE TRUE)
endif()

if(APPLE)
    set_target_properties(linamp PROPERTIES
        MACOSX_BUNDLE TRUE
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.linamp.player"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    )
endif()

install(TARGETS linamp
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(UNIX AND NOT APPLE)
    install(FILES resources/linamp.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
endif()

if(BUILD_TESTING)
    find_package(Qt6 6.4 REQUIRED COMPONENTS Test)

    qt_add_executable(linamp_tests
        tests/audioengine_test.cpp
        src/playbackbackend.h
        src/audioengine.h
        src/audioengine.cpp
        src/ffmpegdecoder.h
        src/ffmpegdecoder.cpp
        src/ffmpegplaybackbackend.h
        src/ffmpegplaybackbackend.cpp
    )

    target_include_directories(linamp_tests PRIVATE src)

    target_link_libraries(linamp_tests PRIVATE
        Qt6::Test
        Qt6::Multimedia
        PkgConfig::FFMPEG
    )

    add_test(NAME audioengine COMMAND linamp_tests)
endif()
