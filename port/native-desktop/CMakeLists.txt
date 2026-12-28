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
if(APPLE)
    # Keep the macOS application and its native shared libraries together.
    set(CMAKE_INSTALL_LIBDIR "Winamp.app/Contents/Frameworks" CACHE STRING "macOS bundle framework directory" FORCE)
endif()
include(CTest)

get_filename_component(WINAMP_SOURCE_ROOT "${CMAKE_CURRENT_LIST_DIR}/../.." ABSOLUTE)

# Native implementations of the original nsutil audio, FFT, window and image APIs.
# ReplayGainAnalysis itself remains a separate library using these primitives.
add_library(winamp_native_core SHARED
    "${CMAKE_CURRENT_LIST_DIR}/native/nsutil_pcm.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/native/nsutil_fft.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/native/nsutil_window.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/native/nsutil_iir.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/native/nsutil_image.cpp"
)
target_include_directories(winamp_native_core
    PUBLIC
        "${CMAKE_CURRENT_LIST_DIR}/platform"
        "${WINAMP_SOURCE_ROOT}/Src/nsutil"
        "${WINAMP_SOURCE_ROOT}/Src/Wasabi"
        "${WINAMP_SOURCE_ROOT}/Src/replicant"
)
target_compile_definitions(winamp_native_core PRIVATE NSUTIL_EXPORTS)
if(NOT APPLE)
    target_link_libraries(winamp_native_core PRIVATE m)
endif()
set_target_properties(winamp_native_core PROPERTIES
    OUTPUT_NAME winamp_native_core
    VERSION 1.0.0
    SOVERSION 1
)

# Keep the original ReplayGain algorithm as a separate library; only its
# platform primitives are provided by winamp_native_core.
add_library(winamp_replaygain SHARED
    "${WINAMP_SOURCE_ROOT}/Src/ReplayGainAnalysis/gain_analysis.c"
)
target_include_directories(winamp_replaygain
    PUBLIC
        "${WINAMP_SOURCE_ROOT}/Src/ReplayGainAnalysis"
        "${WINAMP_SOURCE_ROOT}/Src/Wasabi"
)
target_link_libraries(winamp_replaygain PRIVATE winamp_native_core)
if(APPLE)
    set_target_properties(winamp_replaygain PROPERTIES INSTALL_RPATH "@loader_path")
else()
    set_target_properties(winamp_replaygain PROPERTIES INSTALL_RPATH "$ORIGIN")
endif()
set_target_properties(winamp_replaygain PROPERTIES
    OUTPUT_NAME ReplayGainAnalysis
    VERSION 1.0.0
    SOVERSION 1
)

option(WINAMP_BUILD_SDL3_OUTPUT "Build the native SDL3 Winamp output plugin when SDL3 is available" ON)
if(WINAMP_BUILD_SDL3_OUTPUT)
    find_package(SDL3 3.2 CONFIG QUIET)
    if(SDL3_FOUND)
        add_library(out_sdl3 MODULE
            plugins/out_sdl3.cpp
        )
        target_include_directories(out_sdl3 PRIVATE
            "${WINAMP_SOURCE_ROOT}/Src/Winamp"
            "${WINAMP_SOURCE_ROOT}/Src/nsutil"
            "${WINAMP_SOURCE_ROOT}/Src/Wasabi"
        )
        target_link_libraries(out_sdl3 PRIVATE SDL3::SDL3 winamp_native_core)
        set_target_properties(out_sdl3 PROPERTIES
            PREFIX ""
            OUTPUT_NAME "out_sdl3"
        )
        if(APPLE)
            set_target_properties(out_sdl3 PROPERTIES INSTALL_RPATH "@loader_path/../..")
        else()
            set_target_properties(out_sdl3 PROPERTIES INSTALL_RPATH "$ORIGIN/../..")
        endif()
        install(TARGETS out_sdl3
            LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/winamp/plugins"
            RUNTIME DESTINATION "${CMAKE_INSTALL_LIBDIR}/winamp/plugins"
        )
    else()
        message(STATUS "SDL3 >= 3.2 not found; skipping the native SDL3 output plugin")
    endif()
endif()
find_package(Threads REQUIRED)
option(WINAMP_BUILD_SNDFILE_INPUT "Build the native libsndfile Winamp input plugin when libsndfile is available" ON)
if(WINAMP_BUILD_SNDFILE_INPUT)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(SNDFILE QUIET IMPORTED_TARGET sndfile)
    endif()
    if(SNDFILE_FOUND)
        add_library(in_sndfile MODULE
            plugins/in_sndfile.cpp
        )
        target_include_directories(in_sndfile PRIVATE
            "${WINAMP_SOURCE_ROOT}/Src/Winamp"
            "${CMAKE_CURRENT_LIST_DIR}/platform"
        )
        target_link_libraries(in_sndfile PRIVATE PkgConfig::SNDFILE Threads::Threads)
        set_target_properties(in_sndfile PROPERTIES
            PREFIX ""
            OUTPUT_NAME "in_sndfile"
        )
        if(APPLE)
            set_target_properties(in_sndfile PROPERTIES INSTALL_RPATH "@loader_path")
        else()
            set_target_properties(in_sndfile PROPERTIES INSTALL_RPATH "$ORIGIN")
        endif()
        install(TARGETS in_sndfile
            LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}/winamp/plugins"
            RUNTIME DESTINATION "${CMAKE_INSTALL_LIBDIR}/winamp/plugins"
        )
    else()
        message(STATUS "libsndfile not found; skipping the native libsndfile input plugin")
    endif()
endif()
add_library(winamp_native_module STATIC
    platform/native_module.cpp
)
target_include_directories(winamp_native_module PUBLIC
    "${CMAKE_CURRENT_LIST_DIR}/platform"
)
if(CMAKE_DL_LIBS)
    target_link_libraries(winamp_native_module PUBLIC ${CMAKE_DL_LIBS})
endif()
option(WINAMP_BUILD_NATIVE_PLAYER "Build the native Winamp player host when Qt6 is available" ON)
if(WINAMP_BUILD_NATIVE_PLAYER)
    find_package(Qt6 6.6 QUIET COMPONENTS Core Gui Widgets Quick Qml)
    if(Qt6_FOUND AND TARGET in_sndfile AND TARGET out_sdl3)
        find_package(LibArchive REQUIRED)
        add_library(winamp_native_media_library STATIC
            player/native_media_library.cpp
            player/native_media_library.h
        )
        target_compile_features(winamp_native_media_library PUBLIC cxx_std_20)
        target_include_directories(winamp_native_media_library PUBLIC "${CMAKE_CURRENT_LIST_DIR}/player")
        target_link_libraries(winamp_native_media_library PUBLIC Qt6::Core Threads::Threads)
        include(FetchContent)
        set(QTWASABI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
        set(QTWASABI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(QTWASABI_BUILD_PLUGINS OFF CACHE BOOL "" FORCE)
        set(WASABI_SRC_DIR "${WINAMP_SOURCE_ROOT}/Src" CACHE PATH "User-supplied original Winamp Wasabi source" FORCE)
        FetchContent_Declare(qtWasabi
            GIT_REPOSITORY https://github.com/qtWasabi/qtWasabi.git
            GIT_TAG 117eeb26a3dab049c3aa5c543a19c3f16d1c3fcf
            GIT_SHALLOW FALSE
        )
        FetchContent_MakeAvailable(qtWasabi)

        add_executable(winamp_native_player
            player/main.cpp
            player/native_visualization.cpp
            player/native_visualization.h
            player/native_dsp_plugin.cpp
            player/native_dsp_plugin.h
            player/native_general_plugin.cpp
            player/native_general_plugin.h
            player/native_vis_plugin.cpp
            player/native_vis_plugin.h
            player/classic_skin_view.cpp
            player/classic_skin_view.h
            player/classic_auxiliary_views.cpp
            player/classic_auxiliary_views.h
        )
        target_include_directories(winamp_native_player PRIVATE
            "${CMAKE_CURRENT_LIST_DIR}/platform"
            "${WINAMP_SOURCE_ROOT}/Src/Winamp"
        )
        target_link_libraries(winamp_native_player PRIVATE
            qtWasabi::qtWasabi
            winamp_native_module
            winamp_native_media_library
            Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Quick Qt6::Qml
            LibArchive::LibArchive
        )
        target_compile_features(winamp_native_player PRIVATE cxx_std_20)
        set(_winamp_classic_assets
            MAIN.BMP titlebar.bmp CBUTTONS.BMP MONOSTER.BMP PLAYPAUS.BMP
            SHUFREP.BMP numbers.bmp volume.bmp BALANCE.BMP text.bmp POSBAR.BMP
            Eqmain.bmp Eqmain_ISO.bmp eq_ex.bmp Pledit.bmp
        )
        set(_winamp_classic_source_dir "${WINAMP_SOURCE_ROOT}/Src/Winamp/resource")
        set(_winamp_classic_build_dir "${CMAKE_CURRENT_BINARY_DIR}/classic-default")
        file(MAKE_DIRECTORY "${_winamp_classic_build_dir}")
        foreach(_asset IN LISTS _winamp_classic_assets)
            configure_file("${_winamp_classic_source_dir}/${_asset}"
                           "${_winamp_classic_build_dir}/${_asset}" COPYONLY)
            install(FILES "${_winamp_classic_source_dir}/${_asset}"
                    DESTINATION "${CMAKE_INSTALL_DATADIR}/winamp/classic")
            if(APPLE)
                install(FILES "${_winamp_classic_source_dir}/${_asset}"
                        DESTINATION "Winamp.app/Contents/Resources/classic")
            endif()
        endforeach()
        target_compile_definitions(winamp_native_player PRIVATE
            WINAMP_CLASSIC_DEFAULT_SKIN_DIR="${_winamp_classic_build_dir}"
        )
        if(APPLE)
            set_target_properties(winamp_native_player PROPERTIES
                INSTALL_RPATH "@executable_path/../Frameworks"
                MACOSX_BUNDLE TRUE
                OUTPUT_NAME "Winamp"
                MACOSX_BUNDLE_BUNDLE_NAME "Winamp"
                MACOSX_BUNDLE_GUI_IDENTIFIER "org.nullsoft.winamp"
            )
            # The headless player tests and installed app resolve native modules
            # relative to Contents/MacOS and Contents/Frameworks respectively.
            set_target_properties(in_sndfile out_sdl3 PROPERTIES
                LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/Winamp.app/Contents/Frameworks/winamp/plugins"
            )
        endif()
        add_dependencies(winamp_native_player in_sndfile out_sdl3)
        install(TARGETS winamp_native_player
            RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
            BUNDLE DESTINATION "."
        )
    else()
        message(STATUS "Qt6 >= 6.6 and native libsndfile/SDL3 plugins are required; skipping native player host")
    endif()
endif()
if(BUILD_TESTING)
    if(TARGET winamp_native_media_library)
        add_executable(winamp_native_media_library_test
            tests/native_media_library_test.cpp
        )
        target_link_libraries(winamp_native_media_library_test PRIVATE winamp_native_media_library Qt6::Core)
        add_test(NAME native_media_library_scan COMMAND winamp_native_media_library_test)
    endif()
    if(TARGET winamp_native_player)
        add_executable(winamp_native_player_smoke
            tests/native_player_smoke.cpp
        )
        target_link_libraries(winamp_native_player_smoke PRIVATE Qt6::Core)
        add_test(NAME native_player_classic_skin_playback
            COMMAND winamp_native_player_smoke $<TARGET_FILE:winamp_native_player>
        )
        add_test(NAME native_player_modern_skin_playback
            COMMAND winamp_native_player_smoke $<TARGET_FILE:winamp_native_player> --skin
                    "${WINAMP_SOURCE_ROOT}/Src/resources/skins/Nokia/Nokia_3250.wal"
        )
        set_tests_properties(native_player_classic_skin_playback native_player_modern_skin_playback
            PROPERTIES TIMEOUT 35
        )
    endif()
    add_library(winamp_native_test_vis MODULE
        tests/native_vis_fixture.cpp
    )
    target_include_directories(winamp_native_test_vis PRIVATE
        "${WINAMP_SOURCE_ROOT}/Src/Winamp"
    )
    set_target_properties(winamp_native_test_vis PROPERTIES PREFIX "" OUTPUT_NAME "winamp_native_test_vis")

    add_executable(winamp_native_vis_plugin_test
        tests/native_vis_plugin_test.cpp
        player/native_vis_plugin.cpp
        player/native_visualization.cpp
    )
    target_include_directories(winamp_native_vis_plugin_test PRIVATE
        "${CMAKE_CURRENT_LIST_DIR}/player"
        "${CMAKE_CURRENT_LIST_DIR}/platform"
        "${WINAMP_SOURCE_ROOT}/Src/Winamp"
    )
    target_link_libraries(winamp_native_vis_plugin_test PRIVATE winamp_native_module)
    add_test(NAME native_vis_plugin_abi
        COMMAND winamp_native_vis_plugin_test $<TARGET_FILE:winamp_native_test_vis>
    )

    if(TARGET winamp_native_player AND TARGET winamp_native_player_smoke)
        add_dependencies(winamp_native_player_smoke winamp_native_test_vis)
        add_test(NAME native_player_vis_plugin_playback
            COMMAND winamp_native_player_smoke $<TARGET_FILE:winamp_native_player>
                    --vis-plugin $<TARGET_FILE:winamp_native_test_vis> --vis-module 0
        )
        set_tests_properties(native_player_vis_plugin_playback PROPERTIES TIMEOUT 35)
    endif()
    add_executable(winamp_native_visualization_test
        tests/native_visualization_test.cpp
        player/native_visualization.cpp
    )
    target_include_directories(winamp_native_visualization_test PRIVATE
        "${CMAKE_CURRENT_LIST_DIR}/player"
    )
    add_test(NAME native_visualization_fft_vu COMMAND winamp_native_visualization_test)
    add_executable(winamp_native_plugin_headers_smoke
        tests/plugin_headers_smoke.c
    )
    target_include_directories(winamp_native_plugin_headers_smoke PRIVATE
        "${WINAMP_SOURCE_ROOT}/Src/Winamp"
    )
    add_test(NAME native_plugin_header_abi COMMAND winamp_native_plugin_headers_smoke)

    add_executable(winamp_native_types_smoke
        tests/portable_types_smoke.c
    )
    target_include_directories(winamp_native_types_smoke PRIVATE
        "${WINAMP_SOURCE_ROOT}/Src/replicant"
    )
    add_test(NAME native_foundation_types COMMAND winamp_native_types_smoke)

    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(winamp_native_platform_types_smoke
            tests/portable_platform_types_smoke.cpp
        )
        target_include_directories(winamp_native_platform_types_smoke PRIVATE
            "${WINAMP_SOURCE_ROOT}/Src/replicant"
            "${WINAMP_SOURCE_ROOT}/Src/Wasabi"
        )
        target_compile_definitions(winamp_native_platform_types_smoke PRIVATE LINUX _GNU_SOURCE)
        add_test(NAME native_bfc_platform_types COMMAND winamp_native_platform_types_smoke)
    endif()
    add_executable(winamp_native_core_tests
        tests/native_core_test.c
    )
    target_include_directories(winamp_native_core_tests PRIVATE
        "${WINAMP_SOURCE_ROOT}/Src/nsutil"
    )
    target_link_libraries(winamp_native_core_tests PRIVATE winamp_replaygain winamp_native_core)
    set_target_properties(winamp_native_core_tests PROPERTIES LINKER_LANGUAGE CXX)
    add_test(NAME native_audio_primitives COMMAND winamp_native_core_tests)

    add_executable(winamp_native_image_tests
        tests/native_image_test.c
    )
    target_include_directories(winamp_native_image_tests PRIVATE
        "${CMAKE_CURRENT_LIST_DIR}/platform"
        "${WINAMP_SOURCE_ROOT}/Src/Wasabi"
    )
    target_link_libraries(winamp_native_image_tests PRIVATE winamp_native_core)
    set_target_properties(winamp_native_image_tests PROPERTIES LINKER_LANGUAGE CXX)
    add_test(NAME native_image_alpha COMMAND winamp_native_image_tests)

    # A native fixture exercises the original Winamp Out_Module ABI across a
    # real dlopen/dlsym boundary on Linux and macOS.
    add_library(winamp_native_test_output MODULE
        tests/native_output_fixture.cpp
    )
    target_include_directories(winamp_native_test_output PRIVATE
        "${WINAMP_SOURCE_ROOT}/Src/Winamp"
    )
    set_target_properties(winamp_native_test_output PROPERTIES
        PREFIX ""
        OUTPUT_NAME "winamp_native_test_output"
    )

    add_executable(winamp_native_plugin_loader_test
        tests/native_plugin_loader_test.cpp
    )
    target_include_directories(winamp_native_plugin_loader_test PRIVATE
        "${WINAMP_SOURCE_ROOT}/Src/Winamp"
    )
    target_link_libraries(winamp_native_plugin_loader_test PRIVATE winamp_native_module)
    add_test(NAME native_output_plugin_abi
        COMMAND winamp_native_plugin_loader_test $<TARGET_FILE:winamp_native_test_output>
    )

    add_library(winamp_native_test_input MODULE
        tests/native_input_fixture.cpp
    )
    target_include_directories(winamp_native_test_input PRIVATE
        "${WINAMP_SOURCE_ROOT}/Src/Winamp"
    )
    set_target_properties(winamp_native_test_input PROPERTIES
        PREFIX ""
        OUTPUT_NAME "winamp_native_test_input"
    )

    add_executable(winamp_native_input_loader_test
        tests/native_input_loader_test.cpp
    )
    target_include_directories(winamp_native_input_loader_test PRIVATE
        "${WINAMP_SOURCE_ROOT}/Src/Winamp"
    )
    target_link_libraries(winamp_native_input_loader_test PRIVATE winamp_native_module)
    add_test(NAME native_input_plugin_abi
        COMMAND winamp_native_input_loader_test $<TARGET_FILE:winamp_native_test_input>
    )

    if(TARGET in_sndfile AND TARGET out_sdl3)
        add_executable(winamp_native_sndfile_input_test
            tests/native_sndfile_input_test.cpp
        )
        target_include_directories(winamp_native_sndfile_input_test PRIVATE
            "${CMAKE_CURRENT_LIST_DIR}/platform"
            "${WINAMP_SOURCE_ROOT}/Src/Winamp"
        )
        target_link_libraries(winamp_native_sndfile_input_test PRIVATE
            winamp_native_module PkgConfig::SNDFILE SDL3::SDL3 Threads::Threads
        )
        add_test(NAME native_sndfile_to_sdl3_playback
            COMMAND winamp_native_sndfile_input_test $<TARGET_FILE:in_sndfile> $<TARGET_FILE:out_sdl3>
        )
    endif()
    if(TARGET out_sdl3)
        add_executable(winamp_native_sdl3_output_probe
            tests/native_sdl3_output_probe.cpp
        )
        target_include_directories(winamp_native_sdl3_output_probe PRIVATE
            "${CMAKE_CURRENT_LIST_DIR}/platform"
            "${WINAMP_SOURCE_ROOT}/Src/Winamp"
        )
        target_link_libraries(winamp_native_sdl3_output_probe PRIVATE winamp_native_module SDL3::SDL3)
        add_test(NAME native_sdl3_output_descriptor
            COMMAND winamp_native_sdl3_output_probe $<TARGET_FILE:out_sdl3>
        )
    endif()

    add_library(winamp_native_test_dsp MODULE
        tests/native_dsp_fixture.cpp
    )
    target_include_directories(winamp_native_test_dsp PRIVATE
        "${WINAMP_SOURCE_ROOT}/Src/Winamp"
    )
    set_target_properties(winamp_native_test_dsp PROPERTIES PREFIX "" OUTPUT_NAME "winamp_native_test_dsp")

    add_executable(winamp_native_dsp_plugin_test
        tests/native_dsp_plugin_test.cpp
        player/native_dsp_plugin.cpp
    )
    target_include_directories(winamp_native_dsp_plugin_test PRIVATE
        "${CMAKE_CURRENT_LIST_DIR}/player"
        "${CMAKE_CURRENT_LIST_DIR}/platform"
        "${WINAMP_SOURCE_ROOT}/Src/Winamp"
    )
    target_link_libraries(winamp_native_dsp_plugin_test PRIVATE winamp_native_module)
    add_test(NAME native_dsp_plugin_abi
        COMMAND winamp_native_dsp_plugin_test $<TARGET_FILE:winamp_native_test_dsp>
    )

    add_library(winamp_native_test_general MODULE
        tests/native_general_fixture.cpp
    )
    target_include_directories(winamp_native_test_general PRIVATE
        "${WINAMP_SOURCE_ROOT}/Src/Winamp"
    )
    set_target_properties(winamp_native_test_general PROPERTIES PREFIX "" OUTPUT_NAME "winamp_native_test_general")

    add_executable(winamp_native_general_plugin_test
        tests/native_general_plugin_test.cpp
        player/native_general_plugin.cpp
    )
    target_include_directories(winamp_native_general_plugin_test PRIVATE
        "${CMAKE_CURRENT_LIST_DIR}/player"
        "${CMAKE_CURRENT_LIST_DIR}/platform"
        "${WINAMP_SOURCE_ROOT}/Src/Winamp"
    )
    target_link_libraries(winamp_native_general_plugin_test PRIVATE winamp_native_module)
    add_test(NAME native_general_plugin_abi
        COMMAND winamp_native_general_plugin_test $<TARGET_FILE:winamp_native_test_general>
    )
    if(TARGET winamp_native_player AND TARGET winamp_native_player_smoke)
        add_dependencies(winamp_native_player_smoke winamp_native_test_dsp)
        add_test(NAME native_player_dsp_plugin_playback
            COMMAND winamp_native_player_smoke $<TARGET_FILE:winamp_native_player>
                    --dsp-plugin $<TARGET_FILE:winamp_native_test_dsp> --dsp-module 0
        )
        set_tests_properties(native_player_dsp_plugin_playback PROPERTIES TIMEOUT 35)
    endif()
endif()

install(TARGETS winamp_native_core winamp_replaygain winamp_native_module
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
)
install(FILES
    "${WINAMP_SOURCE_ROOT}/Src/ReplayGainAnalysis/gain_analysis.h"
    "${WINAMP_SOURCE_ROOT}/Src/nsutil/iir.h"
    "${WINAMP_SOURCE_ROOT}/Src/nsutil/pcm.h"
    "${WINAMP_SOURCE_ROOT}/Src/nsutil/fft.h"
    "${WINAMP_SOURCE_ROOT}/Src/nsutil/image.h"
    "${WINAMP_SOURCE_ROOT}/Src/nsutil/alpha.h"
    "${WINAMP_SOURCE_ROOT}/Src/nsutil/window.h"
    "${WINAMP_SOURCE_ROOT}/Src/nsutil/stats.h"
    "${WINAMP_SOURCE_ROOT}/Src/Winamp/OUT.H"
    "${WINAMP_SOURCE_ROOT}/Src/Winamp/IN2.H"
    "${WINAMP_SOURCE_ROOT}/Src/Winamp/DSP.H"
    "${WINAMP_SOURCE_ROOT}/Src/Winamp/GEN.H"
    "${CMAKE_CURRENT_LIST_DIR}/player/native_dsp_plugin.h"
    "${CMAKE_CURRENT_LIST_DIR}/player/native_general_plugin.h"
    "${WINAMP_SOURCE_ROOT}/Src/Winamp/VIS.H"
    "${CMAKE_CURRENT_LIST_DIR}/player/native_vis_plugin.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/winamp"
)
install(FILES
    "${CMAKE_CURRENT_LIST_DIR}/platform/native_module.h"
    "${CMAKE_CURRENT_LIST_DIR}/platform/native_image.h"
    "${CMAKE_CURRENT_LIST_DIR}/platform/native_plugin_host.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/winamp"
)

install(FILES
    "${WINAMP_SOURCE_ROOT}/Src/replicant/foundation/types.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/winamp/foundation"
)
install(FILES
    "${WINAMP_SOURCE_ROOT}/Src/replicant/foundation/linux-amd64/types.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/winamp/foundation/linux-amd64"
)
install(FILES
    "${WINAMP_SOURCE_ROOT}/Src/replicant/foundation/linux-arm64/types.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/winamp/foundation/linux-arm64"
)
install(FILES
    "${WINAMP_SOURCE_ROOT}/Src/replicant/foundation/osx-amd64/types.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/winamp/foundation/osx-amd64"
)
install(FILES
    "${WINAMP_SOURCE_ROOT}/Src/replicant/foundation/osx-x86/types.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/winamp/foundation/osx-x86"
)
install(FILES "${WINAMP_SOURCE_ROOT}/Src/Wasabi/bfc/platform/export.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/winamp/bfc/platform"
)
