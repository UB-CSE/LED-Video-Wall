# Builds led-wall-server as a macOS app bundle laid out the way CEF requires:
#
#   led-wall-server.app/
#   └── Contents/
#       ├── Info.plist
#       ├── MacOS/
#       │   └── led-wall-server
#       └── Frameworks/
#           ├── Chromium Embedded Framework.framework/
#           ├── led-wall-server Helper.app/
#           ├── led-wall-server Helper (Alerts).app/
#           ├── led-wall-server Helper (GPU).app/
#           ├── led-wall-server Helper (Plugin).app/
#           └── led-wall-server Helper (Renderer).app/
#
# See https://chromiumembedded.github.io/cef/general_usage#macos

set(SERVER_TARGET led-wall-server)
set(SERVER_BUNDLE_ID "edu.buffalo.cse.led-wall-server")
set(SERVER_APP "${CMAKE_CURRENT_BINARY_DIR}/${SERVER_TARGET}.app")
set(HELPERS_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/cef-helpers")
set(CEF_MIN_MACOS_VERSION "12.0")

### Main executable ###

add_executable(${SERVER_TARGET} MACOSX_BUNDLE src/main.cpp)
target_link_libraries(${SERVER_TARGET} ${PROJECT_NAME})
set_target_properties(${SERVER_TARGET} PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/mac/Info.plist.in"
        MACOSX_BUNDLE_GUI_IDENTIFIER "${SERVER_BUNDLE_ID}"
        MACOSX_BUNDLE_BUNDLE_NAME "${SERVER_TARGET}"
        MACOSX_BUNDLE_BUNDLE_VERSION "${CEF_MIN_MACOS_VERSION}"
)

### Helper apps ###

# CEF runs its sub-processes (renderer, GPU, ...) from separate helper app bundles. Each entry is
# "<name suffix>:<target suffix>:<bundle id suffix>". This mirrors CEF_HELPER_APP_SUFFIXES from CEF's
# cmake/cef_variables.cmake, which is only defined within CEF's own directory scope.
set(CEF_HELPER_APP_SUFFIXES
        "::"
        " (Alerts):_alerts:.alerts"
        " (GPU):_gpu:.gpu"
        " (Plugin):_plugin:.plugin"
        " (Renderer):_renderer:.renderer"
)
foreach(_suffixes ${CEF_HELPER_APP_SUFFIXES})
    string(REPLACE ":" ";" _suffixes "${_suffixes}")
    list(GET _suffixes 0 _name_suffix)
    list(GET _suffixes 1 _target_suffix)
    list(GET _suffixes 2 _bundle_id_suffix)

    set(_helper_target "${SERVER_TARGET}-helper${_target_suffix}")
    set(_helper_name "${SERVER_TARGET} Helper${_name_suffix}")

    add_executable(${_helper_target} MACOSX_BUNDLE mac/process-helper.cpp)
    target_link_libraries(${_helper_target} libcef_dll_wrapper "-framework AppKit")
    target_include_directories(${_helper_target} SYSTEM PRIVATE ${CEF_DIR})
    target_compile_options(${_helper_target} PRIVATE -Wall -Wextra -Werror)
    set_target_properties(${_helper_target} PROPERTIES
            OUTPUT_NAME "${_helper_name}"
            RUNTIME_OUTPUT_DIRECTORY "${HELPERS_OUTPUT_DIR}"
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/mac/helper-Info.plist.in"
            MACOSX_BUNDLE_GUI_IDENTIFIER "${SERVER_BUNDLE_ID}.helper${_bundle_id_suffix}"
            MACOSX_BUNDLE_BUNDLE_NAME "${_helper_name}"
    )

    add_dependencies(${SERVER_TARGET} ${_helper_target})
    add_custom_command(TARGET ${SERVER_TARGET} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
                    "${HELPERS_OUTPUT_DIR}/${_helper_name}.app"
                    "${SERVER_APP}/Contents/Frameworks/${_helper_name}.app"
            VERBATIM
    )
endforeach()

### CEF framework ###

# Copy the framework into the bundle using the standard versioned framework layout:
#   Chromium Embedded Framework.framework/
#   ├── Chromium Embedded Framework -> Versions/A/Chromium Embedded Framework
#   ├── Libraries -> Versions/A/Libraries
#   ├── Resources -> Versions/A/Resources
#   └── Versions/
#       ├── A/
#       └── Current -> A
set(_framework_dir "${SERVER_APP}/Contents/Frameworks/Chromium Embedded Framework.framework")
add_custom_command(TARGET ${SERVER_TARGET} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory_if_different
                "${CEF_RELEASE_DIR}/Chromium Embedded Framework.framework"
                "${_framework_dir}/Versions/A"
        COMMAND ${CMAKE_COMMAND} -E create_symlink "A" "${_framework_dir}/Versions/Current"
        COMMAND ${CMAKE_COMMAND} -E create_symlink "Versions/A/Chromium Embedded Framework"
                "${_framework_dir}/Chromium Embedded Framework"
        COMMAND ${CMAKE_COMMAND} -E create_symlink "Versions/A/Libraries" "${_framework_dir}/Libraries"
        COMMAND ${CMAKE_COMMAND} -E create_symlink "Versions/A/Resources" "${_framework_dir}/Resources"
        VERBATIM
)

# Convenience launcher so the server can still be started with ./build/led-wall-server. This can't be a symlink because
# CEF locates its framework relative to the unresolved executable path.
file(CONFIGURE
        OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/${SERVER_TARGET}"
        CONTENT "#!/bin/sh\nexec \"$(dirname \"$0\")/${SERVER_TARGET}.app/Contents/MacOS/${SERVER_TARGET}\" \"$@\"\n"
        @ONLY
)
file(CHMOD "${CMAKE_CURRENT_BINARY_DIR}/${SERVER_TARGET}"
        PERMISSIONS OWNER_READ OWNER_WRITE OWNER_EXECUTE GROUP_READ GROUP_EXECUTE WORLD_READ WORLD_EXECUTE)
