cmake_minimum_required(VERSION 3.22)
project(jdrummer VERSION 1.0.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Emit compile_commands.json for editors / clangd
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Copy built plugins to the per-user plugin directories after each build.
# Set to OFF when producing system packages.
option(COPY_PLUGIN_AFTER_BUILD "Copy JUCE Plugins after build" ON)

# When ON, skip the per-user/build-tree asset copy steps and instead
# install assets into the system prefix (e.g. /usr/share/the-drummer) so
# the build can be packaged for distribution. Linux-only.
option(LINUX_INSTALL_SYSTEM "Install assets to system prefix on Linux" OFF)

# Fetch JUCE via CPM (vendored cmake/CPM.cmake, upstream cpm-cmake v0.42.0)
include(cmake/CPM.cmake)
CPMAddPackage("gh:juce-framework/JUCE#8.0.11")

# Define the plugin/standalone target
# The Drummer: a fork of jdrummer by Justin Ehrlichman (GPL-3.0). New codes, so
# both can be installed side by side.
juce_add_plugin(jdrummer
    COMPANY_NAME "odd-git"
    BUNDLE_ID "io.github.odd-git.thedrummer"
    PLUGIN_MANUFACTURER_CODE OddG
    PLUGIN_CODE TDrm
    FORMATS AU VST3 Standalone
    PRODUCT_NAME "The Drummer"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT TRUE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD ${COPY_PLUGIN_AFTER_BUILD}
)

# Source files
target_sources(jdrummer
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/SoundFontManager.cpp
        Source/DrummerStyle.cpp
        Source/PerformanceEngine.cpp
        Source/Arrangement.cpp
        Source/Follow.cpp
        Source/SoundCraftLink.cpp
        Source/Components/KitSelector.cpp
        Source/Components/DrumPad.cpp
        Source/Components/DrumPadGrid.cpp
        Source/Components/PadControls.cpp
        Source/UI/SectionLane.cpp
        Source/UI/SectionEditor.cpp
        Source/UI/Library.cpp
        Source/UI/KitView.cpp
)

# Include directories
target_include_directories(jdrummer
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Source
        ${CMAKE_CURRENT_SOURCE_DIR}/libs/TinySoundFont
        ${CMAKE_CURRENT_BINARY_DIR}/juce_binarydata_jdrummer/JuceLibraryCode
)

# Compile definitions
target_compile_definitions(jdrummer
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        # Enable audio format support
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_USE_FLAC=1
        JUCE_USE_OGGVORBIS=1
)

# Link JUCE modules
target_link_libraries(jdrummer
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_processors
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

if(NOT LINUX_INSTALL_SYSTEM)
    # Copy soundfonts to build directory for standalone
    add_custom_command(TARGET jdrummer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/soundfonts
            $<TARGET_FILE_DIR:jdrummer>/soundfonts
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/Drummers
            $<TARGET_FILE_DIR:jdrummer>/Drummers
        COMMENT "Copying soundfonts and drummers to standalone build directory"
    )


    get_target_property(vst3_bundle jdrummer_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
    # Copy soundfonts to VST3 bundle Resources folder (after build)
    add_custom_command(TARGET jdrummer_VST3 POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "${vst3_bundle}/Contents/Resources/soundfonts"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/soundfonts"
            "${vst3_bundle}/Contents/Resources/soundfonts"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/Drummers"
            "${vst3_bundle}/Contents/Resources/Drummers"
        COMMENT "Copying soundfonts and drummers to VST3 bundle"
    )

endif()

if(APPLE)
    get_target_property(au_bundle jdrummer_AU JUCE_PLUGIN_ARTEFACT_FILE)
    # Copy soundfonts to AU bundle Resources folder (after build)
    add_custom_command(TARGET jdrummer_AU POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "${au_bundle}/Contents/Resources/soundfonts"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/soundfonts"
            "${au_bundle}/Contents/Resources/soundfonts"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/Drummers"
            "${au_bundle}/Contents/Resources/Drummers"
        COMMENT "Copying soundfonts and drummers to AU bundle"
    )


    add_custom_command(TARGET jdrummer_AU POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${au_bundle}"
            "$ENV{HOME}/Library/Audio/Plug-Ins/Components/The Drummer.component"
        COMMENT "Re-installing AU bundle with embedded assets"
    )
endif()

if(NOT LINUX_INSTALL_SYSTEM)
    # Installation targets for distribution
    # Determine platform-specific install location
    if(APPLE)
        set(SOUNDFONTS_INSTALL_DIR "$ENV{HOME}/Library/Application Support/the-drummer/soundfonts")
    elseif(WIN32)
        set(SOUNDFONTS_INSTALL_DIR "$ENV{APPDATA}/the-drummer/soundfonts")
    else()
        set(SOUNDFONTS_INSTALL_DIR "$ENV{HOME}/.local/share/the-drummer/soundfonts")
    endif()

    # Custom target to install soundfonts to user directory
    add_custom_target(install_soundfonts
        COMMAND ${CMAKE_COMMAND} -E make_directory "${SOUNDFONTS_INSTALL_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/soundfonts
            "${SOUNDFONTS_INSTALL_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_CURRENT_SOURCE_DIR}/Drummers
            "${SOUNDFONTS_INSTALL_DIR}/../Drummers"
        COMMENT "Installing soundfonts and drummers next to ${SOUNDFONTS_INSTALL_DIR}"
    )


    # Combined install target
    add_custom_target(install_assets DEPENDS install_soundfonts)

    message(STATUS "Soundfonts will be installed to: ${SOUNDFONTS_INSTALL_DIR}")
endif()

# Linux system-wide install targets (used by distro packaging).
# Configure with -DLINUX_INSTALL_SYSTEM=ON and then run
# `cmake --install build --prefix /usr` (or DESTDIR-based packaging).
if(UNIX AND NOT APPLE)
    include(GNUInstallDirs)

    if(TARGET ${PROJECT_NAME}_Standalone)
        install(TARGETS ${PROJECT_NAME}_Standalone
                DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()

    if(TARGET ${PROJECT_NAME}_VST3)
        get_target_property(vst3_output ${PROJECT_NAME}_VST3 JUCE_PLUGIN_ARTEFACT_FILE)
        install(DIRECTORY ${vst3_output}
                DESTINATION ${CMAKE_INSTALL_LIBDIR}/vst3)
    endif()

    if(LINUX_INSTALL_SYSTEM)
        message(STATUS "Installing assets to ${CMAKE_INSTALL_FULL_DATADIR}/the-drummer")
        install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/soundfonts ${CMAKE_CURRENT_SOURCE_DIR}/Drummers
                DESTINATION ${CMAKE_INSTALL_DATADIR}/the-drummer)
    endif()
endif()


# Offline host: build/jdrummer_render --check  (self-checks)  |  [seconds] [bpm] [out.wav]
juce_add_console_app(jdrummer_render PRODUCT_NAME "jdrummer_render")
target_sources(jdrummer_render PRIVATE tools/render.cpp)
target_include_directories(jdrummer_render PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/Source)
target_link_libraries(jdrummer_render PRIVATE jdrummer juce::juce_audio_formats)
set_target_properties(jdrummer_render PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
