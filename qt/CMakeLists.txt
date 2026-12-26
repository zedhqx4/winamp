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
find_package(Threads REQUIRED)
find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets Multimedia)

# Prefer pkg-config on Linux/macOS. Fall back to ordinary CMake search paths
# so Windows/vcpkg and custom FFmpeg SDK installations do not require it.
find_package(PkgConfig QUIET)
if(PkgConfig_FOUND)
    pkg_check_modules(FFMPEG QUIET IMPORTED_TARGET
        libavformat
        libavcodec
        libavutil
        libswresample
    )
endif()

if(TARGET PkgConfig::FFMPEG)
    set(LINAMP_FFMPEG_TARGET PkgConfig::FFMPEG)
else()
    set(FFMPEG_ROOT "$ENV{FFMPEG_ROOT}" CACHE PATH "FFmpeg SDK root")

    find_path(FFMPEG_INCLUDE_DIR
        NAMES libavformat/avformat.h
        HINTS "${FFMPEG_ROOT}/include"
    )
    find_library(FFMPEG_AVFORMAT_LIBRARY
        NAMES avformat libavformat
        HINTS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/lib64"
    )
    find_library(FFMPEG_AVCODEC_LIBRARY
        NAMES avcodec libavcodec
        HINTS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/lib64"
    )
    find_library(FFMPEG_AVUTIL_LIBRARY
        NAMES avutil libavutil
        HINTS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/lib64"
    )
    find_library(FFMPEG_SWRESAMPLE_LIBRARY
        NAMES swresample libswresample
        HINTS "${FFMPEG_ROOT}/lib" "${FFMPEG_ROOT}/lib64"
    )

    if(NOT FFMPEG_INCLUDE_DIR
       OR NOT FFMPEG_AVFORMAT_LIBRARY
       OR NOT FFMPEG_AVCODEC_LIBRARY
       OR NOT FFMPEG_AVUTIL_LIBRARY
       OR NOT FFMPEG_SWRESAMPLE_LIBRARY)
        message(FATAL_ERROR
            "FFmpeg development files were not found. Install FFmpeg with pkg-config "
            "support or set FFMPEG_ROOT to an FFmpeg SDK prefix.")
    endif()

    add_library(linamp_ffmpeg INTERFACE)
    target_include_directories(linamp_ffmpeg INTERFACE "${FFMPEG_INCLUDE_DIR}")
    target_link_libraries(linamp_ffmpeg INTERFACE
        "${FFMPEG_AVFORMAT_LIBRARY}"
        "${FFMPEG_AVCODEC_LIBRARY}"
        "${FFMPEG_SWRESAMPLE_LIBRARY}"
        "${FFMPEG_AVUTIL_LIBRARY}"
    )
    set(LINAMP_FFMPEG_TARGET linamp_ffmpeg)
endif()

qt_add_executable(linamp
    src/main.cpp
    src/playbackbackend.h
    src/trackmetadata.h
    src/pcmequalizer.h
    src/pcmequalizer.cpp
    src/equalizerdialog.h
    src/equalizerdialog.cpp
    src/preferencesdialog.h
    src/preferencesdialog.cpp
    src/spectrumanalyzer.h
    src/spectrumanalyzer.cpp
    src/spectrumwidget.h
    src/spectrumwidget.cpp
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
    Threads::Threads
    ${LINAMP_FFMPEG_TARGET}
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


# Windows distributions can ship FFmpeg's runtime DLLs beside linamp.exe so
# end users do not need to install FFmpeg separately.
set(LINAMP_FFMPEG_RUNTIME_DIR "$ENV{FFMPEG_RUNTIME_DIR}" CACHE PATH
    "Directory containing FFmpeg runtime DLLs to bundle with the Windows app")
option(LINAMP_REQUIRE_BUNDLED_FFMPEG
    "Fail installation unless the FFmpeg runtime DLLs are bundled" OFF)
if(WIN32)
    if(LINAMP_FFMPEG_RUNTIME_DIR AND EXISTS "${LINAMP_FFMPEG_RUNTIME_DIR}")
        install(DIRECTORY "${LINAMP_FFMPEG_RUNTIME_DIR}/"
            DESTINATION ${CMAKE_INSTALL_BINDIR}
            FILES_MATCHING
                PATTERN "*.dll"
                PATTERN "LICENSE*" 
                PATTERN "COPYING*")
    elseif(LINAMP_REQUIRE_BUNDLED_FFMPEG)
        message(FATAL_ERROR
            "A portable Windows package requires LINAMP_FFMPEG_RUNTIME_DIR "
            "to point to the FFmpeg runtime DLL directory.")
    else()
        message(STATUS
            "FFmpeg runtime DLLs are not being bundled; provide them beside linamp.exe "
            "or set LINAMP_FFMPEG_RUNTIME_DIR for packaging.")
    endif()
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
        src/trackmetadata.h
        src/pcmequalizer.h
        src/pcmequalizer.cpp
        src/spectrumanalyzer.h
        src/spectrumanalyzer.cpp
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
        Threads::Threads
        ${LINAMP_FFMPEG_TARGET}
    )

    add_test(NAME audioengine COMMAND linamp_tests)

    qt_add_executable(linamp_preferences_tests
        tests/preferencesdialog_test.cpp
        src/playbackbackend.h
        src/trackmetadata.h
        src/pcmequalizer.h
        src/pcmequalizer.cpp
        src/preferencesdialog.h
        src/preferencesdialog.cpp
        src/mainwindow.h
        src/mainwindow.cpp
        src/equalizerdialog.h
        src/equalizerdialog.cpp
        src/spectrumwidget.h
        src/spectrumwidget.cpp
        src/spectrumanalyzer.h
        src/spectrumanalyzer.cpp
        src/audioengine.h
        src/audioengine.cpp
        src/ffmpegdecoder.h
        src/ffmpegdecoder.cpp
        src/ffmpegplaybackbackend.h
        src/ffmpegplaybackbackend.cpp
    )

    target_include_directories(linamp_preferences_tests PRIVATE src)
    target_link_libraries(linamp_preferences_tests PRIVATE
        Qt6::Test
        Qt6::Widgets
        Qt6::Multimedia
        Threads::Threads
        ${LINAMP_FFMPEG_TARGET}
    )
    add_test(NAME preferencesdialog COMMAND linamp_preferences_tests)
    set_tests_properties(preferencesdialog PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
