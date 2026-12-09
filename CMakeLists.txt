cmake_minimum_required(VERSION 3.20)

project(KitsuEngine
    VERSION 0.1.0
    DESCRIPTION "KitsuEngine - editor viewport prototype"
    LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

# --- Dependencies ------------------------------------------------------------
find_package(OpenGL REQUIRED)
find_package(SDL2 REQUIRED)
find_package(GLEW REQUIRED)

find_path(GLM_INCLUDE_DIR
    NAMES glm/glm.hpp
    REQUIRED)

find_package(nlohmann_json 3 QUIET)
if(NOT nlohmann_json_FOUND)
    find_path(NLOHMANN_JSON_INCLUDE_DIR
        NAMES nlohmann/json.hpp
        REQUIRED)
endif()

# --- EnTT (vendored clone, v4.0.0) --------------------------------------------
set(ENTT_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/entt")
if(NOT EXISTS "${ENTT_DIR}/src/entt/entt.hpp")
    message(FATAL_ERROR
        "Falta third_party/entt. Clona el repositorio:\n"
        "  git clone --depth 1 --single-branch "
        "https://github.com/skypjack/entt.git third_party/entt")
endif()

# --- Lua (vendored clone) ----------------------------------------------------
set(LUA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/lua")
if(NOT EXISTS "${LUA_DIR}/lua.h")
    message(FATAL_ERROR "Falta third_party/lua. Clona: git clone --depth 1 --single-branch https://github.com/lua/lua.git third_party/lua")
endif()
file(GLOB LUA_CORE_SOURCES "${LUA_DIR}/*.c")
list(FILTER LUA_CORE_SOURCES EXCLUDE REGEX ".*/lua\.c$")
list(FILTER LUA_CORE_SOURCES EXCLUDE REGEX ".*/onelua\.c$")
add_library(kitsu_lua STATIC ${LUA_CORE_SOURCES})
target_include_directories(kitsu_lua PUBLIC ${LUA_DIR})
if(UNIX)
    target_link_libraries(kitsu_lua PUBLIC m ${CMAKE_DL_LIBS})
    target_compile_definitions(kitsu_lua PRIVATE LUA_USE_POSIX)
endif()
if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(kitsu_lua PRIVATE -w)
endif()

# --- Dear ImGui (vendored clone, docking branch) -----------------------------
set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui")
if(NOT EXISTS "${IMGUI_DIR}/imgui.cpp")
    message(FATAL_ERROR
        "Falta third_party/imgui. Clona la rama docking:\n"
        "  git clone --depth 1 --single-branch --branch docking "
        "https://github.com/ocornut/imgui.git third_party/imgui")
endif()

add_library(imgui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_sdl2.cpp
    ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp)

target_include_directories(imgui SYSTEM PUBLIC
    ${IMGUI_DIR}
    ${IMGUI_DIR}/backends)

target_link_libraries(imgui PUBLIC
    SDL2::SDL2
    OpenGL::GL
    ${CMAKE_DL_LIBS})

# --- Shared engine/runtime libs ----------------------------------------------
add_library(kitsu_runtime_core STATIC
    src/core/log.cpp
    src/core/uuid.cpp
    src/core/project.cpp
    src/core/project_settings.cpp
    src/core/engine_settings.cpp
    src/core/input_map.cpp
    src/core/asset_pack.cpp
    src/core/asset_guid.cpp
    src/core/crypto.cpp
    src/platform/paths.cpp
    src/platform/window.cpp
    src/gfx/shader.cpp
    src/gfx/grid.cpp
    src/gfx/mesh.cpp
    src/gfx/framebuffer.cpp
    src/gfx/debug_renderer.cpp
    src/gfx/material.cpp
    src/gfx/scene_renderer.cpp
    src/gfx/sprite_renderer.cpp
    src/gfx/ui_renderer.cpp
    src/gfx/ui_font.cpp
    src/gfx/texture.cpp
    src/scene/scene.cpp
    src/scene/ui_layout.cpp
    src/scene/ui_input.cpp
    src/scene/ui_theme.cpp
    src/scene/scene_serializer.cpp
    src/editor/camera.cpp
    src/scripting/script_system.cpp
    src/scripting/script_build_manager.cpp
    third_party/stb_image_impl.cpp)

target_include_directories(kitsu_runtime_core PUBLIC
    src
    ${ENTT_DIR}/src
    ${GLM_INCLUDE_DIR}
    ${LUA_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party)

if(nlohmann_json_FOUND)
    target_link_libraries(kitsu_runtime_core PUBLIC nlohmann_json::nlohmann_json)
else()
    target_include_directories(kitsu_runtime_core PUBLIC ${NLOHMANN_JSON_INCLUDE_DIR})
endif()

target_link_libraries(kitsu_runtime_core PUBLIC
    SDL2::SDL2
    GLEW::GLEW
    OpenGL::GL
    kitsu_lua)

target_compile_definitions(kitsu_runtime_core PUBLIC
    KITSU_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(kitsu_runtime_core PRIVATE
        -Wall -Wextra -Wpedantic -Wshadow -fno-exceptions -fno-rtti)
endif()

# --- Player / runtime executables -------------------------------------------
add_executable(kitsu-runtime
    src/runtime/runtime_main.cpp)
target_link_libraries(kitsu-runtime PRIVATE kitsu_runtime_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(kitsu-runtime PRIVATE
        -Wall -Wextra -Wpedantic -Wshadow -fno-exceptions -fno-rtti)
endif()

# Stable exported player. Built once per platform and reused by the exporter,
# following the Unity/Godot "player template" approach.
add_executable(kitsu-player
    src/runtime/runtime_main.cpp)
target_link_libraries(kitsu-player PRIVATE kitsu_runtime_core)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(kitsu-player PRIVATE
        -Wall -Wextra -Wpedantic -Wshadow -fno-exceptions -fno-rtti)
endif()

# --- Editor target -----------------------------------------------------------
add_executable(kitsu
    src/main.cpp
    src/editor/picking.cpp
    src/editor/gizmo.cpp
    src/editor/view_gizmo.cpp
    src/editor/icon_cache.cpp
    src/editor/nanosvg_impl.cpp
    src/editor/project_manager.cpp
    src/editor/editor_ui.cpp
    src/editor/asset_refs.cpp
    src/editor/scene_history.cpp
    src/runtime/runtime_process.cpp
    src/runtime/build_settings.cpp
    src/runtime/build_exporter.cpp)

target_include_directories(kitsu PRIVATE
    src
    ${ENTT_DIR}/src
    ${GLM_INCLUDE_DIR}
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/nanosvg/src)

target_link_libraries(kitsu PRIVATE
    kitsu_runtime_core
    imgui)

if(WIN32)
    target_link_libraries(kitsu PRIVATE SDL2::SDL2main)
endif()

target_compile_definitions(kitsu PRIVATE
    KITSU_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(kitsu PRIVATE
        -Wall
        -Wextra
        -Wpedantic
        -Wshadow
        -fno-exceptions
        -fno-rtti)
endif()

# Assets are copied next to the executables so apps can run from anywhere.
add_custom_command(TARGET kitsu POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/assets
        $<TARGET_FILE_DIR:kitsu>/assets
    COMMENT "Copying assets to editor")

add_custom_command(TARGET kitsu-runtime POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/assets
        $<TARGET_FILE_DIR:kitsu-runtime>/assets
    COMMENT "Copying assets to runtime")

add_custom_command(TARGET kitsu-player POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/assets
        $<TARGET_FILE_DIR:kitsu-player>/assets
    COMMENT "Copying assets to player")

file(COPY ${CMAKE_CURRENT_SOURCE_DIR}/assets
     DESTINATION ${CMAKE_CURRENT_BINARY_DIR})
