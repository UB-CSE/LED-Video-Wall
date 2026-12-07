cmake_minimum_required(VERSION 3.26)

if ("${CMAKE_SOURCE_DIR}" STREQUAL "${CMAKE_BINARY_DIR}")
    message(FATAL_ERROR "In-source builds are not allowed.")
endif ()

enable_testing()

### Options ###

option(BUILD_TESTS "Build unit tests" ON)
option(BUILD_CMD_TESTER "Build command tester program" ON)

### Build type ###

# Default to debug build
if (NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Debug")
endif ()

message(STATUS "Build type: ${CMAKE_BUILD_TYPE}")

### Languages ###

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

### Project ###

project(LEDWallServer)

add_library(${PROJECT_NAME})

# compile_commands.json for IDEs
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

### Platform ###

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(BUILD_PLATFORM "linux")
    set(TARGET_ARCH "${CMAKE_SYSTEM_PROCESSOR}")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    set(BUILD_PLATFORM "macos")

    if(NOT CMAKE_OSX_ARCHITECTURES)
        set(CMAKE_OSX_ARCHITECTURES "${CMAKE_HOST_SYSTEM_PROCESSOR}")
    endif()
    list(LENGTH CMAKE_OSX_ARCHITECTURES OSX_ARCH_COUNT)
    if(OSX_ARCH_COUNT GREATER 1)
        message(FATAL_ERROR "Universal builds are not supported, set CMAKE_OSX_ARCHITECTURES to a single architecture")
    endif()
    set(TARGET_ARCH "${CMAKE_OSX_ARCHITECTURES}")
else()
    message(FATAL_ERROR "Unsupported platform ${CMAKE_SYSTEM_NAME}")
endif()

message(STATUS "Target: ${BUILD_PLATFORM} ${TARGET_ARCH}")

### Sources ###

file(GLOB_RECURSE SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/../protocol/src/*.cpp")
list(REMOVE_ITEM SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/main.cpp")
target_sources(${PROJECT_NAME} PRIVATE ${SOURCES})
target_include_directories(${PROJECT_NAME} PUBLIC inc inc_dummy ../protocol/src)

### Libraries ###

include(FetchContent)
find_package(PkgConfig REQUIRED)

# opencv4
pkg_search_module(OpenCV REQUIRED opencv4 opencv5)
target_include_directories(${PROJECT_NAME} SYSTEM PUBLIC ${OpenCV_INCLUDE_DIRS})
target_link_directories(${PROJECT_NAME} PUBLIC ${OpenCV_LIBRARY_DIRS})
target_link_libraries(${PROJECT_NAME} ${OpenCV_LIBRARIES})
target_compile_definitions(${PROJECT_NAME} PUBLIC ${OpenCV_DEFINITIONS})

# nlohmann-json
FetchContent_Declare(
        json
        GIT_REPOSITORY https://github.com/nlohmann/json.git
        GIT_TAG v3.12.0
)
FetchContent_MakeAvailable(json)
target_link_libraries(${PROJECT_NAME} nlohmann_json::nlohmann_json)

# yaml-cpp
FetchContent_Declare(
        yaml-cpp
        GIT_REPOSITORY https://github.com/jbeder/yaml-cpp.git
        GIT_TAG yaml-cpp-0.9.0
)
FetchContent_MakeAvailable(yaml-cpp)
target_link_libraries(${PROJECT_NAME} yaml-cpp::yaml-cpp)

# Command-line option parser
FetchContent_Declare(
        CppOptionParser
        GIT_REPOSITORY https://github.com/petelilley/CppOptionParser.git
        GIT_TAG        main
)
FetchContent_MakeAvailable(CppOptionParser)

target_link_libraries(${PROJECT_NAME} OptionParser)

# freetype2
pkg_check_modules(FREETYPE2 REQUIRED freetype2)
target_include_directories(${PROJECT_NAME} PUBLIC ${FREETYPE2_INCLUDE_DIRS})
target_link_directories(${PROJECT_NAME} PUBLIC ${FREETYPE2_LIBRARY_DIRS})
target_link_libraries(${PROJECT_NAME} ${FREETYPE2_LIBRARIES})
target_compile_definitions(${PROJECT_NAME} PUBLIC ${FREETYPE2_DEFINITIONS})

# librtmp
pkg_check_modules(LIBRTMP REQUIRED librtmp)
target_include_directories(${PROJECT_NAME} PUBLIC ${LIBRTMP_INCLUDE_DIRS})
target_link_directories(${PROJECT_NAME} PUBLIC ${LIBRTMP_LIBRARY_DIRS})
target_link_libraries(${PROJECT_NAME} ${LIBRTMP_LIBRARIES})
target_compile_definitions(${PROJECT_NAME} PUBLIC ${LIBRTMP_DEFINITIONS})

# ffmpeg libraries
pkg_check_modules(FFMPEG REQUIRED libavcodec libavutil libswscale)
target_include_directories(${PROJECT_NAME} PUBLIC ${FFMPEG_INCLUDE_DIRS})
target_link_directories(${PROJECT_NAME} PUBLIC ${FFMPEG_LIBRARY_DIRS})
target_link_libraries(${PROJECT_NAME} ${FFMPEG_LIBRARIES})
target_compile_definitions(${PROJECT_NAME} PUBLIC ${FFMPEG_DEFINITIONS})

# GNU readline
pkg_check_modules(READLINE REQUIRED readline)
target_include_directories(${PROJECT_NAME} PUBLIC ${READLINE_INCLUDE_DIRS})
target_link_directories(${PROJECT_NAME} PUBLIC ${READLINE_LIBRARY_DIRS})
target_link_libraries(${PROJECT_NAME} ${READLINE_LIBRARIES})
target_compile_definitions(${PROJECT_NAME} PUBLIC ${READLINE_DEFINITIONS})

# spdlog
FetchContent_Declare(
        spdlog
        GIT_REPOSITORY https://github.com/gabime/spdlog.git
        GIT_TAG v1.17.0
)
set(SPDLOG_USE_STD_FORMAT ON)
set(SPDLOG_ENABLE_PCH ON)
FetchContent_MakeAvailable(spdlog)
target_link_libraries(${PROJECT_NAME} spdlog::spdlog)

# CEF

set(CEF_VERSION "146.0.9+g3ca6a87+chromium-146.0.7680.165")

set(CEF_DOWNLOAD_PLATFORM ${BUILD_PLATFORM})

if(TARGET_ARCH MATCHES "^(arm64|aarch64|ARM64)$")
    set(PROJECT_ARCH "arm64") # PROJECT_ARCH is read by CEF's CMake. CEF has a bug where it improperly sets PROJECT_ARCH on arm, so set it correctly beforehand here.
    set(CEF_DOWNLOAD_ARCH "arm64")
    if(BUILD_PLATFORM STREQUAL "linux")
        set(CEF_DOWNLOAD_MD5_HASH "c4f5d1f90ba5292fa7208b87344f3912")
    else()
        set(CEF_DOWNLOAD_MD5_HASH "44cefcfbb095cbc6ee00395f96bdfa0b")
    endif()
elseif(TARGET_ARCH MATCHES "^(x86_64|AMD64|amd64)$")
    set(PROJECT_ARCH "x86_64")
    if(BUILD_PLATFORM STREQUAL "linux")
        set(CEF_DOWNLOAD_ARCH "64")
        set(CEF_DOWNLOAD_MD5_HASH "7b64fb91de6a5645a6dff00308a64b5b")
    else()
        set(CEF_DOWNLOAD_ARCH "x64")
        set(CEF_DOWNLOAD_MD5_HASH "c2b13feb0866c4effbb9f0e1b81dbadd")
    endif()
else()
    message(FATAL_ERROR "Unsupported architecture ${TARGET_ARCH}")
endif()

set(CEF_BUILD_NAME "cef_binary_${CEF_VERSION}_${CEF_DOWNLOAD_PLATFORM}${CEF_DOWNLOAD_ARCH}_minimal")
set(CEF_DOWNLOAD_FILE "${CEF_BUILD_NAME}.tar.bz2")
set(CEF_DOWNLOAD_URL "https://cef-builds.spotifycdn.com/${CEF_DOWNLOAD_FILE}")

# Download CEF binaries. Could take a while...
FetchContent_Declare(
        cef
        URL ${CEF_DOWNLOAD_URL}
        URL_HASH MD5=${CEF_DOWNLOAD_MD5_HASH}
)
# libcef.so is already built, so we only need to build libcef_dll_wrapper.a
FetchContent_MakeAvailable(cef)

set(CEF_DIR "${cef_SOURCE_DIR}/")
set(CEF_RESOURCES_DIR "${CEF_DIR}/Resources/")
set(CEF_RELEASE_DIR "${CEF_DIR}/Release/")
set(CEF_INCLUDE_DIR "${CEF_DIR}/include/")

if(BUILD_PLATFORM STREQUAL "linux")
    # !!Important!!
    # Resources must be in the same directory as the CEF library or else you'll get this very cryptic error followed by a hard crash:
    # [0830/190409.395581:ERROR:base/i18n/icu_util.cc:232] Invalid file descriptor to ICU data received.
    file(COPY ${CEF_RESOURCES_DIR} DESTINATION ${CEF_RELEASE_DIR})

    # Prebuilt libs exist here
    target_link_directories(${PROJECT_NAME} PUBLIC ${CEF_RELEASE_DIR})
    target_link_libraries(${PROJECT_NAME} cef libcef_dll_wrapper)
else()
    # On macOS the CEF framework is not linked. libcef_dll_wrapper contains stubs that are bound when the framework
    # is loaded at runtime with CefScopedLibraryLoader (a requirement of the macOS sandbox). The framework and its
    # resources get copied into the app bundle (see below).
    target_link_libraries(${PROJECT_NAME} libcef_dll_wrapper "-framework AppKit" "-framework Cocoa" "-framework IOSurface")
endif()

target_include_directories(${PROJECT_NAME} SYSTEM PUBLIC ${CEF_INCLUDE_DIR})
target_include_directories(${PROJECT_NAME} SYSTEM PUBLIC ${CEF_DIR}) # INSANE decision by CEF authors to include headers relative to base dir.

### Compiler Options ###

# Treat warnings as errors
target_compile_options(${PROJECT_NAME} PUBLIC -Wall -Wextra -Werror)

# Turn off some warnings
target_compile_options(${PROJECT_NAME} PUBLIC
        # General
        -Wno-unused-parameter -Wno-unused-variable

        # Work around librtmp silliness
        -Wno-write-strings
)

### Build executable ###

if(BUILD_PLATFORM STREQUAL "linux")
    add_executable(led-wall-server src/main.cpp)
    target_link_libraries(led-wall-server ${PROJECT_NAME})
else()
    include(cmake/macos-bundle.cmake)
endif()

if(BUILD_CMD_TESTER)
    set(CMD_TESTER_NAME led-wall-server-cmd-tester)

    file(GLOB_RECURSE CMD_TESTER_SOURCES cmd-tester/*.cpp)

    add_executable(${CMD_TESTER_NAME} ${CMD_TESTER_SOURCES})
    target_link_libraries(${CMD_TESTER_NAME} ${PROJECT_NAME})
endif()

### Tests ###
if(BUILD_TESTS)
    FetchContent_Declare(
            googletest
            GIT_REPOSITORY https://github.com/google/googletest.git
            GIT_TAG v1.18.0
    )
    FetchContent_MakeAvailable(googletest)

    include(GoogleTest)

    file(GLOB_RECURSE TEST_SOURCES tests/*.cpp)

    set(TESTS_NAME led-wall-server-tests)

    add_executable(${TESTS_NAME} ${TEST_SOURCES})
    target_link_libraries(${TESTS_NAME} ${PROJECT_NAME})

    set(IMAGES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/images")
    set(FONTS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/ttf")
    set(TEST_RESOURCES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/tests/resources")
    set(TEST_OUTPUT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/test-output")
    file(MAKE_DIRECTORY ${TEST_OUTPUT_DIR})

    configure_file("tests/tests-config.hpp.in" "${CMAKE_CURRENT_BINARY_DIR}/tests/tests-config.hpp")

    target_include_directories(${TESTS_NAME} PRIVATE tests "${CMAKE_CURRENT_BINARY_DIR}/tests")

    target_link_libraries(${TESTS_NAME} GTest::gtest_main GTest::gmock_main)
    gtest_discover_tests(${TESTS_NAME})
endif()
