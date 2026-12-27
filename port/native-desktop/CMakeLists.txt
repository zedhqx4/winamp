cmake_minimum_required(VERSION 3.21)

project(WinampNativeDesktopCore VERSION 0.1.0 LANGUAGES C CXX)

if(NOT (CMAKE_SYSTEM_NAME STREQUAL "Linux" OR APPLE))
    message(FATAL_ERROR "The native desktop port currently targets Linux and macOS.")
endif()

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

include(GNUInstallDirs)
include(CTest)

get_filename_component(WINAMP_SOURCE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)

# This is the original Winamp ReplayGainAnalysis C implementation.
# Intel IPP is replaced only for the IIR and RMS primitives it consumes.
add_library(winamp_replaygain SHARED
    "${WINAMP_SOURCE_ROOT}/Src/ReplayGainAnalysis/gain_analysis.c"
    "${CMAKE_CURRENT_LIST_DIR}/native/nsutil_pcm.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/native/nsutil_iir.cpp"
)

target_include_directories(winamp_replaygain
    PUBLIC
        "${WINAMP_SOURCE_ROOT}/Src/ReplayGainAnalysis"
        "${WINAMP_SOURCE_ROOT}/Src/Wasabi"
    PRIVATE
        "${WINAMP_SOURCE_ROOT}/Src/nsutil"
)
target_compile_definitions(winamp_replaygain PRIVATE NSUTIL_EXPORTS)
target_link_libraries(winamp_replaygain PRIVATE m)
set_target_properties(winamp_replaygain PROPERTIES
    OUTPUT_NAME ReplayGainAnalysis
    VERSION 1.0.0
    SOVERSION 1
)

if(BUILD_TESTING)
    add_executable(winamp_native_core_tests
        tests/native_core_test.c
    )
    target_include_directories(winamp_native_core_tests PRIVATE
        "${WINAMP_SOURCE_ROOT}/Src/nsutil"
    )
    target_link_libraries(winamp_native_core_tests PRIVATE winamp_replaygain m)
    add_test(NAME native_audio_primitives COMMAND winamp_native_core_tests)
endif()

install(TARGETS winamp_replaygain
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
)
install(FILES
    "${WINAMP_SOURCE_ROOT}/Src/ReplayGainAnalysis/gain_analysis.h"
    "${WINAMP_SOURCE_ROOT}/Src/nsutil/iir.h"
    "${WINAMP_SOURCE_ROOT}/Src/nsutil/pcm.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/winamp"
)
install(FILES "${WINAMP_SOURCE_ROOT}/Src/Wasabi/bfc/platform/export.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/winamp/bfc/platform"
)
