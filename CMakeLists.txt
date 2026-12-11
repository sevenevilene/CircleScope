cmake_minimum_required(VERSION 3.22)

set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary")

project(CircleScope VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)

# The cluster nodes (Raspberry Pi) only need the node app, which does not
# use any audio device, so they can skip the plugin and its dependencies:
#   cmake -B build -DCIRCLESCOPE_NODE_ONLY=ON
option(CIRCLESCOPE_NODE_ONLY "Build only the cluster node app" OFF)

add_subdirectory(external/JUCE)

set(CIRCLESCOPE_DEFINITIONS
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0)

# macOS asks the user before an app may talk to the local network.
set(CIRCLESCOPE_PLIST "<plist version=\"1.0\"><dict><key>NSLocalNetworkUsageDescription</key><string>CircleScope sends its drawing and settings to its display nodes on the local network.</string></dict></plist>")

#===============================================================================
# Cluster node: clean full-screen scope fed over the network.
juce_add_gui_app(CircleScopeNode
    PRODUCT_NAME "CircleScopeNode"
    COMPANY_NAME "CircleScope"
    BUNDLE_ID "com.circlescope.node"
    PLIST_TO_MERGE "${CIRCLESCOPE_PLIST}")

target_sources(CircleScopeNode PRIVATE
    Source/Node/NodeMain.cpp
    Source/ScopeComponent.cpp
    Source/CurveAnalyser.cpp)

target_compile_definitions(CircleScopeNode PRIVATE ${CIRCLESCOPE_DEFINITIONS})

target_link_libraries(CircleScopeNode
    PRIVATE
        juce::juce_gui_basics
        juce::juce_dsp
        juce::juce_opengl
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if(CIRCLESCOPE_NODE_ONLY)
    return()
endif()

#===============================================================================
# Wall: one window divided into a grid of scopes, for working on one computer
# without a cluster. Fed over the network like a node, and by recipes.
juce_add_gui_app(CircleScopeWall
    PRODUCT_NAME "CircleScope Wall"
    COMPANY_NAME "CircleScope"
    BUNDLE_ID "com.circlescope.wall"
    PLIST_TO_MERGE "${CIRCLESCOPE_PLIST}")

# Recipes loaded into its cells are drawn by the plugin's own engine.
target_sources(CircleScopeWall PRIVATE
    Source/Wall/WallMain.cpp
    Source/Recipe.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/ScopeComponent.cpp
    Source/CurveAnalyser.cpp)

target_compile_definitions(CircleScopeWall PRIVATE
    ${CIRCLESCOPE_DEFINITIONS}
    JucePlugin_Name="CircleScope")

target_link_libraries(CircleScopeWall
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_opengl
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

#===============================================================================
# Control center: live grid of every node's outputs.
juce_add_gui_app(CircleScopeControl
    PRODUCT_NAME "CircleScope Control"
    COMPANY_NAME "CircleScope"
    BUNDLE_ID "com.circlescope.control"
    PLIST_TO_MERGE "${CIRCLESCOPE_PLIST}")

target_sources(CircleScopeControl PRIVATE Source/Control/ControlMain.cpp)
target_compile_definitions(CircleScopeControl PRIVATE ${CIRCLESCOPE_DEFINITIONS})

target_link_libraries(CircleScopeControl
    PRIVATE
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

#===============================================================================
# Viewer: opens a recipe (a drawing's sound and settings, Source/Recipe.h)
# and draws it again live, with the plugin's own editor and no audio in.
#
# It declares the recipe's type (com.circlescope.recipe, .circlescope) and
# opens it; its Quick Look extension (below) gives recipes their drawing as
# their icon in the Finder.
set(CIRCLESCOPE_VIEWER_PLIST "<plist version=\"1.0\"><dict>
<key>NSLocalNetworkUsageDescription</key><string>CircleScope sends its drawing and settings to its display nodes on the local network.</string>
<key>UTExportedTypeDeclarations</key><array><dict>
  <key>UTTypeIdentifier</key><string>com.circlescope.recipe</string>
  <key>UTTypeDescription</key><string>CircleScope recipe</string>
  <key>UTTypeConformsTo</key><array><string>public.data</string><string>public.content</string></array>
  <key>UTTypeTagSpecification</key><dict><key>public.filename-extension</key><array><string>circlescope</string></array></dict>
</dict></array>
<key>CFBundleDocumentTypes</key><array><dict>
  <key>CFBundleTypeName</key><string>CircleScope recipe</string>
  <key>CFBundleTypeRole</key><string>Editor</string>
  <key>LSHandlerRank</key><string>Owner</string>
  <key>LSItemContentTypes</key><array><string>com.circlescope.recipe</string></array>
</dict></array>
</dict></plist>")

juce_add_gui_app(CircleScopeViewer
    PRODUCT_NAME "CircleScope Viewer"
    COMPANY_NAME "CircleScope"
    BUNDLE_ID "com.circlescope.viewer"
    PLIST_TO_MERGE "${CIRCLESCOPE_VIEWER_PLIST}")

target_sources(CircleScopeViewer PRIVATE
    Source/Viewer/ViewerMain.cpp
    Source/Recipe.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/ScopeComponent.cpp
    Source/CurveAnalyser.cpp)

target_compile_definitions(CircleScopeViewer PRIVATE
    ${CIRCLESCOPE_DEFINITIONS}
    JucePlugin_Name="CircleScope")

target_link_libraries(CircleScopeViewer
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_opengl
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# The Quick Look extension (Source/QuickLook): draws the thumbnail a recipe
# carries as its icon and preview. Built on its own, then put in the Viewer's
# PlugIns folder, so the Finder finds it once the Viewer has been opened (or
# registered). An extension must be sandboxed, so it is signed with that.
if(APPLE)
    enable_language(OBJC)
    add_executable(CircleScopeQuickLook MACOSX_BUNDLE Source/QuickLook/ThumbnailProvider.m)
    set_target_properties(CircleScopeQuickLook PROPERTIES
        OUTPUT_NAME "CircleScopeThumbnails"
        BUNDLE_EXTENSION appex
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/Source/QuickLook/Info.plist.in"
        MACOSX_BUNDLE_GUI_IDENTIFIER "com.circlescope.viewer.thumbnails"
        MACOSX_BUNDLE_BUNDLE_NAME "CircleScopeThumbnails"
        MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
        XCODE_PRODUCT_TYPE "com.apple.product-type.app-extension")
    target_compile_options(CircleScopeQuickLook PRIVATE -fobjc-arc -fapplication-extension)
    target_link_options(CircleScopeQuickLook PRIVATE -fapplication-extension -e _NSExtensionMain)
    target_link_libraries(CircleScopeQuickLook PRIVATE
        "-framework Foundation" "-framework AppKit" "-framework QuickLookThumbnailing" z)
    add_custom_command(TARGET CircleScopeQuickLook POST_BUILD
        COMMAND xattr -cr "$<TARGET_BUNDLE_DIR:CircleScopeQuickLook>"   # codesign refuses Finder info, which a synced folder adds
        COMMAND codesign --force --sign - --entitlements "${CMAKE_CURRENT_SOURCE_DIR}/Source/QuickLook/QuickLook.entitlements"
                "$<TARGET_BUNDLE_DIR:CircleScopeQuickLook>"
        VERBATIM)

    add_dependencies(CircleScopeViewer CircleScopeQuickLook)
    add_custom_command(TARGET CircleScopeViewer POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E rm -rf "$<TARGET_BUNDLE_DIR:CircleScopeViewer>/Contents/PlugIns/CircleScopeThumbnails.appex"
        COMMAND ${CMAKE_COMMAND} -E copy_directory "$<TARGET_BUNDLE_DIR:CircleScopeQuickLook>"
                "$<TARGET_BUNDLE_DIR:CircleScopeViewer>/Contents/PlugIns/CircleScopeThumbnails.appex"
        COMMAND xattr -cr "$<TARGET_BUNDLE_DIR:CircleScopeViewer>"
        COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:CircleScopeViewer>"
        VERBATIM)
endif()

#===============================================================================
# The plugin. AU only exists on macOS.
if(APPLE)
    set(CIRCLESCOPE_FORMATS AU VST3 Standalone)
else()
    set(CIRCLESCOPE_FORMATS VST3 Standalone)
endif()

juce_add_plugin(CircleScope
    COMPANY_NAME "CircleScope"
    BUNDLE_ID "com.circlescope.plugin"
    PLUGIN_MANUFACTURER_CODE Cscp
    PLUGIN_CODE Crc1
    FORMATS ${CIRCLESCOPE_FORMATS}
    PRODUCT_NAME "CircleScope"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    AU_MAIN_TYPE kAudioUnitType_Effect
    MICROPHONE_PERMISSION_ENABLED TRUE
    PLIST_TO_MERGE "${CIRCLESCOPE_PLIST}"
    COPY_PLUGIN_AFTER_BUILD TRUE)

target_sources(CircleScope PRIVATE
    Source/Recipe.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/ScopeComponent.cpp
    Source/CurveAnalyser.cpp)

target_compile_definitions(CircleScope PUBLIC
    ${CIRCLESCOPE_DEFINITIONS}
    JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(CircleScope
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_opengl
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
