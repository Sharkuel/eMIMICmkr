cmake_minimum_required(VERSION 3.22)
project(eMIMICmkr VERSION 1.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The .mci writer must round floats exactly as tools/mci/mci.py does (loudness envelopes,
# choke samples), so a compiler may not fuse a * b + c into one multiply-add there.
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set_source_files_properties(Source/Core/Mci.cpp Source/Core/WavToMci.cpp
        PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
endif()

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.10
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)
set(JUCE_DIR "${juce_SOURCE_DIR}")
include(cmake/PatchJuce.cmake)   # see the file: stops a crash with some plugins through yabridge

juce_add_gui_app(eMIMICmkr
    PRODUCT_NAME "eMIMICmkr"
    COMPANY_NAME "eMIMICmkr"
    ICON_BIG assets/logo.png)

# The logo for the window icon (macOS and Windows also take it from ICON_BIG), and the start-up banner.
juce_add_binary_data(eMIMICmkr_assets SOURCES assets/logo.png assets/banner.png assets/kit-editor-icon.png assets/build-kit-icon.png assets/camera-icon.png assets/cell-editor-icon.png)

target_sources(eMIMICmkr PRIVATE
    Source/App/Main.cpp
    Source/App/InstrumentPlayer.cpp
    Source/App/KitEditor.cpp
    Source/App/MainComponent.cpp
    Source/App/MockupExport.cpp
    Source/App/PieceDefaultsEditor.cpp
    Source/App/InstrumentEditor.cpp
    Source/App/FileSettings.cpp
    Source/App/SettingsWindow.cpp
    Source/App/Theme.cpp
    Source/App/ThemeSettings.cpp
    Source/App/PluginScanner.cpp
    Source/App/ScreenTools.cpp
    Source/App/WindowCapture.cpp
    Source/Core/KitMap.cpp
    Source/Core/HitRenderer.cpp
    Source/Core/BatchRecorder.cpp
    Source/Core/RecordQueue.cpp
    Source/Core/Mci.cpp
    Source/Core/MimicKit.cpp
    Source/Core/MciPlayer.cpp
    Source/Core/InstrumentEdit.cpp
    Source/Core/WavToMci.cpp
    Source/Core/SoundPrint.cpp
    Source/Core/MimicImage.cpp
    Source/Core/MimicDrive.cpp
    Source/Core/PieceDefaults.cpp
    Source/Core/NameStyle.cpp
    Source/Core/LibraryRename.cpp)

if(APPLE)
    # The plugin window's picture (Capture from plugin), on macOS 14 and newer.
    target_sources(eMIMICmkr PRIVATE Source/App/WindowCapture_mac.mm)
    target_link_libraries(eMIMICmkr PRIVATE "-weak_framework ScreenCaptureKit")
endif()

target_compile_definitions(eMIMICmkr PRIVATE
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=1
    JUCE_PLUGINHOST_LV2=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:eMIMICmkr,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:eMIMICmkr,JUCE_VERSION>")

target_link_libraries(eMIMICmkr PRIVATE
    eMIMICmkr_assets
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_audio_processors
    juce::juce_cryptography
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Link-time optimisation makes a smaller, faster app, but GCC 16 crashes doing it on JUCE's
# HarfBuzz ("internal compiler error ... cfgcleanup.cc"), so it is off there by default.
# cmake -B build -DEMIMICMKR_LTO=OFF turns it off anywhere else a compiler trips on it.
set(lto_default ON)
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 16)
    set(lto_default OFF)
endif()
option(EMIMICMKR_LTO "Build the app with link-time optimisation" ${lto_default})
if(EMIMICMKR_LTO)
    target_link_libraries(eMIMICmkr PRIVATE juce::juce_recommended_lto_flags)
endif()

# A console check of the batch recorder against a stand-in plugin (tests/test_batch_recording.py runs it).
juce_add_console_app(eMIMICmkr_tests PRODUCT_NAME "eMIMICmkr_tests")
target_sources(eMIMICmkr_tests PRIVATE
    tests/cpp/BatchRecorderTest.cpp
    Source/Core/KitMap.cpp
    Source/Core/HitRenderer.cpp
    Source/Core/BatchRecorder.cpp
    Source/Core/RecordQueue.cpp
    Source/Core/Mci.cpp
    Source/Core/MimicKit.cpp
    Source/Core/WavToMci.cpp
    Source/Core/SoundPrint.cpp
    Source/Core/MimicImage.cpp
    Source/Core/MimicDrive.cpp
    Source/Core/PieceDefaults.cpp
    Source/Core/NameStyle.cpp
    Source/App/FileSettings.cpp
    Source/App/Theme.cpp
    Source/App/ScreenTools.cpp)
target_compile_definitions(eMIMICmkr_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(eMIMICmkr_tests PRIVATE
    juce::juce_audio_devices
    juce::juce_dsp
    juce::juce_audio_processors
    juce::juce_audio_formats
    juce::juce_cryptography
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Checks of the .mci writer and WAV converter, and the converter's command line:
#   eMIMICmkr_mci_tests --convert INPUT [--out DIR] [--no-choke] [--hat-as-ride]
# (tests/test_cpp_converter.py compares it with tools/mci/wav2mci.py).
juce_add_console_app(eMIMICmkr_mci_tests PRODUCT_NAME "eMIMICmkr_mci_tests")
target_sources(eMIMICmkr_mci_tests PRIVATE
    tests/cpp/MciTest.cpp
    Source/Core/Mci.cpp
    Source/Core/MciPlayer.cpp
    Source/Core/InstrumentEdit.cpp
    Source/Core/MimicKit.cpp
    Source/Core/WavToMci.cpp
    Source/Core/PieceDefaults.cpp
    Source/Core/NameStyle.cpp
    Source/Core/LibraryRename.cpp)
target_compile_definitions(eMIMICmkr_mci_tests PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(eMIMICmkr_mci_tests PRIVATE
    juce::juce_audio_basics
    juce::juce_audio_formats
    juce::juce_data_structures
    juce::juce_cryptography
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)

# Linux install and packages: `cmake --install build --component eMIMICmkr` (JUCE adds its own
# install rules, which the packages leave out), and `cpack` in the build folder for .deb and .rpm.
if(UNIX AND NOT APPLE)
    include(GNUInstallDirs)
    install(TARGETS eMIMICmkr RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} COMPONENT eMIMICmkr)
    install(FILES packaging/linux/eMIMICmkr.desktop
            DESTINATION ${CMAKE_INSTALL_DATADIR}/applications COMPONENT eMIMICmkr)
    install(FILES assets/logo.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/512x512/apps
            RENAME eMIMICmkr.png COMPONENT eMIMICmkr)

    set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};eMIMICmkr;eMIMICmkr;/")
    set(CPACK_GENERATOR "DEB;RPM")
    set(CPACK_PACKAGE_NAME emimicmkr)
    set(CPACK_PACKAGE_VENDOR "eMIMICmkr")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Record drum plugin kits and build Pearl Mimic instruments")
    set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/Sharkuel/eMIMICmkr")
    set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
    set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Sharkuel <https://github.com/Sharkuel/eMIMICmkr>")
    set(CPACK_DEBIAN_PACKAGE_SECTION sound)
    set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
    # JUCE opens the X11 libraries at run time, so no tool finds them in the binary.
    set(CPACK_DEBIAN_PACKAGE_DEPENDS "libx11-6, libxext6, libxrandr2, libxinerama1, libxcursor1")
    set(CPACK_DEBIAN_PACKAGE_SUGGESTS "tesseract-ocr, grim, wl-clipboard, xclip")
    set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
    set(CPACK_RPM_FILE_NAME RPM-DEFAULT)
    set(CPACK_RPM_PACKAGE_LICENSE "AGPL-3.0-only")
    set(CPACK_RPM_PACKAGE_GROUP "Applications/Multimedia")
    set(CPACK_RPM_PACKAGE_REQUIRES "libX11, libXext, libXrandr, libXinerama, libXcursor")
    set(CPACK_RPM_PACKAGE_SUGGESTS "tesseract, grim, wl-clipboard, xclip")
    set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
        /usr/share/applications /usr/share/icons /usr/share/icons/hicolor
        /usr/share/icons/hicolor/512x512 /usr/share/icons/hicolor/512x512/apps)
    include(CPack)
endif()
