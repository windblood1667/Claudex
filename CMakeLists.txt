cmake_minimum_required(VERSION 3.16)

# Keep the executable self-contained instead of requiring the VC++ runtime.
# This must be set before project() so it applies while the toolchain is
# initialized.
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY
        "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

project(ClaudeX VERSION 2.0.0 LANGUAGES CXX)

set(CLAUDEX_AUTHOR "Wind_Blood")

option(CLAUDEX_BUILD_TESTS "Build the unit tests (run them with ctest)" ON)
option(CLAUDEX_WERROR "Treat compiler warnings in project sources as errors" OFF)

# Windows resource compiler, used to embed the application icon.
if(WIN32)
    enable_language(RC)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# --- Icon assets -------------------------------------------------------------

set(CLAUDEX_ICON_FILE ""
    CACHE FILEPATH "Square PNG master used to generate .ico/.icns/PNG icons")
set(CLAUDEX_WINDOWS_ICON
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/claudex.ico"
    CACHE FILEPATH "Windows .ico embedded in ClaudeX.exe")
set(CLAUDEX_MACOS_ICON
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/claudex.icns"
    CACHE FILEPATH "macOS .icns used by ClaudeX.app")
set(CLAUDEX_LINUX_ICON
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/claudex-icon.png"
    CACHE FILEPATH "PNG shipped next to the Linux binary")
set(CLAUDEX_ICON_OUTPUT_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated/icons")

if(CLAUDEX_ICON_FILE)
    if(NOT EXISTS "${CLAUDEX_ICON_FILE}")
        message(FATAL_ERROR
            "CLAUDEX_ICON_FILE does not exist: ${CLAUDEX_ICON_FILE}")
    endif()
    find_program(CLAUDEX_NODE_EXECUTABLE NAMES node)
    if(NOT CLAUDEX_NODE_EXECUTABLE)
        message(FATAL_ERROR
            "CLAUDEX_ICON_FILE needs Node.js to generate icon assets")
    endif()
    message(STATUS "Generating icon assets from ${CLAUDEX_ICON_FILE}")
    execute_process(
        COMMAND "${CLAUDEX_NODE_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate-icon.js"
                "${CLAUDEX_ICON_FILE}"
                --out "${CLAUDEX_ICON_OUTPUT_DIR}"
        RESULT_VARIABLE CLAUDEX_ICON_RESULT
        OUTPUT_VARIABLE CLAUDEX_ICON_STDOUT
        ERROR_VARIABLE CLAUDEX_ICON_STDERR)
    if(NOT CLAUDEX_ICON_RESULT EQUAL 0)
        message(FATAL_ERROR
            "Icon generation failed:\n${CLAUDEX_ICON_STDOUT}\n"
            "${CLAUDEX_ICON_STDERR}")
    endif()
    set(CLAUDEX_WINDOWS_ICON "${CLAUDEX_ICON_OUTPUT_DIR}/claudex.ico")
    set(CLAUDEX_MACOS_ICON "${CLAUDEX_ICON_OUTPUT_DIR}/claudex.icns")
    set(CLAUDEX_LINUX_ICON "${CLAUDEX_ICON_OUTPUT_DIR}/claudex-icon.png")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${CLAUDEX_ICON_FILE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/generate-icon.js")
endif()

if(WIN32 AND NOT EXISTS "${CLAUDEX_WINDOWS_ICON}")
    message(FATAL_ERROR "Missing Windows icon: ${CLAUDEX_WINDOWS_ICON}")
endif()
if(APPLE AND NOT EXISTS "${CLAUDEX_MACOS_ICON}")
    message(FATAL_ERROR "Missing macOS icon: ${CLAUDEX_MACOS_ICON}")
endif()
if(UNIX AND NOT APPLE AND NOT EXISTS "${CLAUDEX_LINUX_ICON}")
    message(FATAL_ERROR "Missing Linux icon: ${CLAUDEX_LINUX_ICON}")
endif()

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/ftxui/CMakeLists.txt")
    message(FATAL_ERROR "Missing third_party/ftxui. Restore the bundled dependency.")
endif()
if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/nlohmann/json.hpp")
    message(FATAL_ERROR "Missing third_party/nlohmann/json.hpp. Restore the bundled dependency.")
endif()

set(FTXUI_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_TESTS_FUZZER OFF CACHE BOOL "" FORCE)
set(FTXUI_BUILD_MODULES OFF CACHE BOOL "" FORCE)
set(FTXUI_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
set(FTXUI_QUIET ON CACHE BOOL "" FORCE)

add_subdirectory(third_party/ftxui)

set(DEFAULT_CONFIG_SOURCE
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/default-config.json")
set(DEFAULT_CONFIG_HEADER
    "${CMAKE_CURRENT_BINARY_DIR}/generated/default_config.hpp")
if(NOT EXISTS "${DEFAULT_CONFIG_SOURCE}")
    message(FATAL_ERROR "Missing resources/default-config.json.")
endif()
file(READ "${DEFAULT_CONFIG_SOURCE}" DEFAULT_CONFIG_CONTENT)
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(WRITE "${DEFAULT_CONFIG_HEADER}"
    "// Generated from resources/default-config.json. Do not edit.\n"
    "#pragma once\n\n"
    "namespace claudex_defaults {\n"
    "inline constexpr const char kConfigJson[] = R\"CLAUDEX_DEFAULT(\n"
    "${DEFAULT_CONFIG_CONTENT}\n"
    ")CLAUDEX_DEFAULT\";\n"
    "}\n"
)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${DEFAULT_CONFIG_SOURCE}")

set(DEFAULT_THEME_SOURCE
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/default-theme.json")
set(DEFAULT_THEME_HEADER
    "${CMAKE_CURRENT_BINARY_DIR}/generated/default_theme.hpp")
if(NOT EXISTS "${DEFAULT_THEME_SOURCE}")
    message(FATAL_ERROR "Missing resources/default-theme.json.")
endif()
file(READ "${DEFAULT_THEME_SOURCE}" DEFAULT_THEME_CONTENT)
file(WRITE "${DEFAULT_THEME_HEADER}"
    "// Generated from resources/default-theme.json. Do not edit.\n"
    "#pragma once\n\n"
    "namespace claudex_defaults {\n"
    "inline constexpr const char kThemeJson[] = R\"CLAUDEX_THEME(\n"
    "${DEFAULT_THEME_CONTENT}\n"
    ")CLAUDEX_THEME\";\n"
    "}\n"
)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${DEFAULT_THEME_SOURCE}")

# --- Helpers ---------------------------------------------------------------

function(claudex_apply_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE
            $<$<COMPILE_LANGUAGE:CXX>:/utf-8 /W4>)
        if(CLAUDEX_WERROR)
            target_compile_options(${target} PRIVATE
                $<$<COMPILE_LANGUAGE:CXX>:/WX>)
        endif()
    else()
        target_compile_options(${target} PRIVATE
            $<$<COMPILE_LANGUAGE:CXX>:-Wall -Wextra -Wpedantic>)
        if(CLAUDEX_WERROR)
            target_compile_options(${target} PRIVATE
                $<$<COMPILE_LANGUAGE:CXX>:-Werror>)
        endif()
    endif()
endfunction()

# Statically link the MinGW runtime so executables are single portable files.
function(claudex_link_static target)
    if(WIN32 AND NOT MSVC AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_link_options(${target} PRIVATE
            -static
            -static-libgcc
            -static-libstdc++
            # Drop the symbol table from release binaries; it is not needed
            # at runtime and roughly halves the MinGW executable size.
            $<$<CONFIG:Release>:-s>
        )
    endif()
endfunction()

# --- Libraries -------------------------------------------------------------

# Everything that does not need a terminal UI: text and path handling, config
# loading, Claude discovery and process launching.
add_library(claudex_core STATIC
    src/text_util.cpp
    src/text_edit.cpp
    src/platform.cpp
    src/path_resolver.cpp
    src/config_types.cpp
    src/config_json.cpp
    src/config_manager.cpp
    src/icon_container.cpp
    src/claude_finder.cpp
    src/cwd_project.cpp
    src/default_focus.cpp
    src/focus_order.cpp
    src/recent_list.cpp
    src/launcher.cpp
    src/app_icon.cpp
)
if(WIN32)
    target_sources(claudex_core PRIVATE src/exe_icon_patch_windows.cpp)
    target_link_libraries(claudex_core PUBLIC user32 shell32 ole32 uuid)
endif()
target_include_directories(claudex_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party"
    PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/generated"
)
claudex_apply_warnings(claudex_core)

# Menu markup, screen layout, and key matching built on FTXUI.
add_library(claudex_ui STATIC
    src/menu_markup.cpp
    src/screens.cpp
    src/grid_menu.cpp
    src/key_events.cpp
    src/scroll_bar.cpp
    src/dialog_buttons.cpp
)
target_link_libraries(claudex_ui PUBLIC claudex_core ftxui::ftxui)
claudex_apply_warnings(claudex_ui)

# --- Launcher executable -----------------------------------------------------

add_executable(ClaudeX main.cpp)

if(WIN32)
    file(TO_CMAKE_PATH "${CLAUDEX_WINDOWS_ICON}" CLAUDEX_ICON_PATH)
    set(CLAUDEX_ICON_RC "${CMAKE_CURRENT_BINARY_DIR}/generated/claudex.rc")
    set(CLAUDEX_VERSION_COMMA
        "${PROJECT_VERSION_MAJOR},${PROJECT_VERSION_MINOR},${PROJECT_VERSION_PATCH},0")
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/claudex.rc.in"
        "${CLAUDEX_ICON_RC}"
        @ONLY)
    set_source_files_properties("${CLAUDEX_ICON_RC}"
        PROPERTIES OBJECT_DEPENDS "${CLAUDEX_ICON_PATH}")
    target_sources(ClaudeX PRIVATE "${CLAUDEX_ICON_RC}")
endif()

target_link_libraries(ClaudeX PRIVATE claudex_ui)
claudex_apply_warnings(ClaudeX)
claudex_link_static(ClaudeX)

if(APPLE)
    set(CLAUDEX_INFO_PLIST
        "${CMAKE_CURRENT_BINARY_DIR}/generated/Info.plist")
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/resources/Info.plist.in"
        "${CLAUDEX_INFO_PLIST}"
        @ONLY)
    add_custom_command(TARGET ClaudeX POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:ClaudeX>/ClaudeX.app/Contents/MacOS"
            "$<TARGET_FILE_DIR:ClaudeX>/ClaudeX.app/Contents/Resources"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "$<TARGET_FILE:ClaudeX>"
            "$<TARGET_FILE_DIR:ClaudeX>/ClaudeX.app/Contents/MacOS/ClaudeX-bin"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/resources/macos-app-run.sh"
            "$<TARGET_FILE_DIR:ClaudeX>/ClaudeX.app/Contents/MacOS/ClaudeX"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CLAUDEX_INFO_PLIST}"
            "$<TARGET_FILE_DIR:ClaudeX>/ClaudeX.app/Contents/Info.plist"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CLAUDEX_MACOS_ICON}"
            "$<TARGET_FILE_DIR:ClaudeX>/ClaudeX.app/Contents/Resources/ClaudeX.icns"
        COMMAND /bin/chmod 755
            "$<TARGET_FILE_DIR:ClaudeX>/ClaudeX.app/Contents/MacOS/ClaudeX"
            "$<TARGET_FILE_DIR:ClaudeX>/ClaudeX.app/Contents/MacOS/ClaudeX-bin"
        COMMENT "Assembling ClaudeX.app"
        VERBATIM)
endif()

if(UNIX AND NOT APPLE)
    add_custom_command(TARGET ClaudeX POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CLAUDEX_LINUX_ICON}"
            "$<TARGET_FILE_DIR:ClaudeX>/claudex-icon.png"
        COMMENT "Copying the Linux icon"
        VERBATIM)
endif()

# --- Tests -------------------------------------------------------------------

if(CLAUDEX_BUILD_TESTS)
    enable_testing()

    file(GLOB CLAUDEX_TEST_SOURCES CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/*.cpp")
    add_executable(claudex_tests ${CLAUDEX_TEST_SOURCES})
    target_include_directories(claudex_tests PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/tests")
    # Lets the tests read the shipped theme presets from the source tree.
    target_compile_definitions(claudex_tests PRIVATE
        CLAUDEX_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(claudex_tests PRIVATE claudex_ui)
    claudex_apply_warnings(claudex_tests)
    claudex_link_static(claudex_tests)

    add_test(NAME unit COMMAND claudex_tests)
endif()
