cmake_minimum_required(VERSION 3.25)

project(Eschaton
    VERSION 0.1.0
    DESCRIPTION "First-person 3D game set inside a pair of counter-rotating O'Neill cylinders"
    LANGUAGES CXX
)

# ---------------------------------------------------------------------------
# Language standard
# ---------------------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)    # No GNU extensions — keep it portable

# ---------------------------------------------------------------------------
# Build-type default
# ---------------------------------------------------------------------------
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "Build type" FORCE)
endif()

# ---------------------------------------------------------------------------
# Dependencies via FetchContent
#
# Recommended compiler: Clang/LLVM
#   cmake -DCMAKE_TOOLCHAIN_FILE=cmake/toolchain-clang.cmake -B build
#
# All three libraries are fetched at configure time.  On a fresh clone
# this takes a few minutes; subsequent configures use the CMake cache.
# ---------------------------------------------------------------------------
include(FetchContent)
set(FETCHCONTENT_QUIET OFF)

# MSVC: link the C runtime statically (/MT) in every target, dependencies and
# mruby included (cmake/mruby_config.rb), so the game runs on machines without
# the Visual C++ redistributable. Set before the dependencies are declared.
# Ignored by other compilers.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")   # Show download progress during first configure

# --- ENet (UDP networking for multiplayer) ----------------------------------
# Reliable and unreliable channels over UDP, connection management, no
# dependencies. Its CMakeLists only sets include dirs for itself, so add them.
FetchContent_Declare(
    enet
    GIT_REPOSITORY https://github.com/lsalzman/enet.git
    GIT_TAG        v1.3.18
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(enet)
target_include_directories(enet INTERFACE ${enet_SOURCE_DIR}/include)
if(WIN32)
    target_link_libraries(enet INTERFACE ws2_32 winmm)
    # enet.h pulls in <windows.h>, whose min/max macros break std::min/std::max.
    target_compile_definitions(enet INTERFACE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

# ---------------------------------------------------------------------------
# eschaton_server: the multiplayer server alone (same as `eschaton --server`),
# without SDL, bgfx, mruby or the world, so it runs on a bare headless machine.
# ---------------------------------------------------------------------------
add_executable(eschaton_server
    src/server_main.cpp
    src/net/dedicated.cpp
    src/net/protocol.cpp
    src/net/server.cpp
)
target_include_directories(eschaton_server PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(eschaton_server PRIVATE enet)
target_compile_options(eschaton_server PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall -Wextra -Wpedantic>
    $<$<CXX_COMPILER_ID:MSVC>:/W4 /permissive- /utf-8>
)
# Bundle the C++ runtime where the toolchain can (it needs libstdc++.a; Fedora
# ships it separately as libstdc++-static), leaving only glibc as a dependency.
if(NOT MSVC)
    include(CheckLinkerFlag)
    check_linker_flag(CXX "-static-libstdc++" HAVE_STATIC_LIBSTDCXX)
    if(HAVE_STATIC_LIBSTDCXX)
        target_link_options(eschaton_server PRIVATE -static-libstdc++ -static-libgcc)
    endif()
endif()

find_package(Threads REQUIRED)

# Headless multiplayer checks: an in-process server and bot clients over loopback.
add_executable(net_check EXCLUDE_FROM_ALL
    tests/net_check.cpp
    src/net/client.cpp
    src/net/protocol.cpp
    src/net/server.cpp
)
target_include_directories(net_check PRIVATE ${CMAKE_SOURCE_DIR}/src)
target_link_libraries(net_check PRIVATE Threads::Threads enet)

# -DESCHATON_SERVER_ONLY=ON stops here: the server and its checks, in seconds and with nothing
# to install. cmake/build_server_rocky9.sh uses it.
option(ESCHATON_SERVER_ONLY "Configure only the multiplayer server and net_check" OFF)
if(ESCHATON_SERVER_ONLY)
    return()
endif()

# --- EnTT (header-only ECS) -------------------------------------------------
FetchContent_Declare(
    entt
    GIT_REPOSITORY https://github.com/skypjack/entt.git
    GIT_TAG        v3.13.1
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(entt)

# --- SDL3 -------------------------------------------------------------------
# Build as a static library so the binary is self-contained.
set(SDL_SHARED       OFF CACHE BOOL "" FORCE)
set(SDL_STATIC       ON  CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_TESTS        OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG        release-3.2.8
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(SDL3)

# --- bgfx (via bgfx.cmake community CMake wrapper) --------------------------
# bgfx.cmake wraps bgfx + bx + bimg and exposes them as CMake targets. It used
# to carry them as git submodules (bgfx_cmake-src/bgfx, …); since late 2026 it
# fetches each one itself with FetchContent (_deps/bgfx-src, …) at commits it
# pins. Pin the wrapper too: its master moves every few days, and a fresh clone
# should build the bgfx this tree was tested with. To update bgfx, move this to
# a newer bgfx.cmake commit, then rebuild and look at the game.
set(BGFX_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BGFX_BUILD_TOOLS    ON  CACHE BOOL "" FORCE)   # shaderc required for shader compilation
set(BGFX_INSTALL        OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
    bgfx_cmake
    GIT_REPOSITORY https://github.com/bkaradzic/bgfx.cmake.git
    # 2026-12-17: bgfx 991098b, bx 48c6256, bimg 8ac8ecf
    GIT_TAG        bde764cb5c705241fb9cb1bab22cc9e7327e61cb
)
FetchContent_MakeAvailable(bgfx_cmake)

# bgfxToolUtils.cmake is not auto-included via FetchContent; bring it in
# manually so bgfx_compile_shaders() and friends are available.
include(${bgfx_cmake_SOURCE_DIR}/cmake/bgfxToolUtils.cmake)

# Point shaderc at the shader headers (bgfx_shader.sh, …) of the bgfx that is
# linked, wherever bgfx.cmake found it: a checkout passed as -DBGFX_DIR=…, its
# own FetchContent download (FetchContent properties are global, so readable
# from here), or an in-tree copy inside the wrapper. Don't hard-code a path
# into _deps: the layout changed once already, and a stale folder left by the
# old layout silently paired old shader headers with a new bgfx.
if(BGFX_DIR)
    get_filename_component(_bgfx_dir "${BGFX_DIR}" ABSOLUTE BASE_DIR "${bgfx_cmake_SOURCE_DIR}")
else()
    FetchContent_GetProperties(bgfx SOURCE_DIR _bgfx_dir)
    if(NOT _bgfx_dir)
        set(_bgfx_dir "${bgfx_cmake_SOURCE_DIR}/bgfx")
    endif()
endif()
if(NOT EXISTS "${_bgfx_dir}/src/bgfx_shader.sh")
    message(FATAL_ERROR "bgfx_shader.sh not found in ${_bgfx_dir}/src: "
                        "has bgfx.cmake changed where it puts bgfx?")
endif()
set(BGFX_SHADER_INCLUDE_PATH "${_bgfx_dir}/src"
    CACHE STRING "bgfx shader include directory" FORCE)
message(STATUS "bgfx shader headers: ${BGFX_SHADER_INCLUDE_PATH}")

# --- cgltf (glTF / glb reader) ---------------------------------------------
# Single header; the implementation is compiled in src/world/building_models.cpp.
# Reads the Forma-modelled LOD0 buildings in assets/models/buildings/, the bridges in
# assets/models/bridges/ and maglev/, and the trees in assets/models/trees/ (src/world/tree_models.cpp).
FetchContent_Declare(
    cgltf
    GIT_REPOSITORY https://github.com/jkuhlmann/cgltf.git
    GIT_TAG        v1.14
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(cgltf)

# --- stb_truetype (the menus' font) -------------------------------------------
# One public-domain header; src/render/crt_text.cpp compiles it, and turns assets/fonts/ into a
# distance-field atlas at startup. stb has no CMakeLists, so MakeAvailable only downloads it.
FetchContent_Declare(
    stb
    GIT_REPOSITORY https://github.com/nothings/stb.git
    GIT_TAG        21866938dc8288aec83f31bb02e655a0d3847cd7
)
FetchContent_MakeAvailable(stb)

# --- miniaudio (audio output, mixing, 3D positioning) -------------------------
# One C header (public domain or MIT-0), compiled with the stb_vorbis in its extras, which decodes
# the game's Ogg Vorbis sounds (assets/audio/), in src/audio/miniaudio.c. Its own CMakeLists isn't
# used: SOURCE_SUBDIR names a folder without one, so MakeAvailable only downloads it. It opens the
# system's sound server (PulseAudio, PipeWire, ALSA; WASAPI on Windows) at run time, so building
# needs no audio headers or libraries.
enable_language(C)
FetchContent_Declare(
    miniaudio
    GIT_REPOSITORY https://github.com/mackron/miniaudio.git
    GIT_TAG        0.11.26
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  none
)
FetchContent_MakeAvailable(miniaudio)
add_library(miniaudio STATIC src/audio/miniaudio.c)
target_include_directories(miniaudio SYSTEM PUBLIC ${miniaudio_SOURCE_DIR})
# Public: the header must be read with the same options as the implementation was built with.
target_compile_definitions(miniaudio PUBLIC MA_NO_ENCODING MA_NO_FLAC MA_NO_MP3)
target_link_libraries(miniaudio PUBLIC Threads::Threads ${CMAKE_DL_LIBS} $<$<NOT:$<PLATFORM_ID:Windows>>:m>)

# --- mruby (embedded Ruby for the debug console) ----------------------------
# mruby builds with its own rake toolchain, not CMake, so fetch the source only
# and drive rake from a custom command. Requires ruby and rake on the host.
# mruby has no CMakeLists.txt, so MakeAvailable only downloads it.
FetchContent_Declare(
    mruby
    GIT_REPOSITORY https://github.com/mruby/mruby.git
    GIT_TAG        3.4.0
    GIT_SHALLOW    TRUE
)
FetchContent_MakeAvailable(mruby)

if(WIN32)
    # rake is a .bat on Windows; run it through ruby rather than rely on the
    # custom command's shell to launch batch files.
    find_program(RUBY_EXECUTABLE ruby REQUIRED)
    set(RAKE_COMMAND ${RUBY_EXECUTABLE} -S rake)
else()
    find_program(RAKE_EXECUTABLE rake REQUIRED)
    set(RAKE_COMMAND ${RAKE_EXECUTABLE})
endif()

# mruby's own toolchain for the compiler CMake is using (read by mruby_config.rb).
if(MSVC)
    set(MRUBY_TOOLCHAIN visualcpp)
elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set(MRUBY_TOOLCHAIN gcc)
else()
    set(MRUBY_TOOLCHAIN clang)
endif()

set(MRUBY_CONFIG    ${CMAKE_SOURCE_DIR}/cmake/mruby_config.rb)
set(MRUBY_BUILD_DIR ${CMAKE_BINARY_DIR}/mruby)
if(MSVC)
    set(MRUBY_LIB   ${MRUBY_BUILD_DIR}/host/lib/libmruby.lib)
else()
    set(MRUBY_LIB   ${MRUBY_BUILD_DIR}/host/lib/libmruby.a)
endif()

add_custom_command(
    OUTPUT  ${MRUBY_LIB}
    COMMAND ${CMAKE_COMMAND} -E env
            MRUBY_CONFIG=${MRUBY_CONFIG}
            MRUBY_BUILD_DIR=${MRUBY_BUILD_DIR}
            MRUBY_TOOLCHAIN=${MRUBY_TOOLCHAIN}
            ${RAKE_COMMAND} -f ${mruby_SOURCE_DIR}/Rakefile all
    WORKING_DIRECTORY ${mruby_SOURCE_DIR}
    DEPENDS ${MRUBY_CONFIG}
    COMMENT "Building mruby"
    VERBATIM
)
add_custom_target(mruby_build DEPENDS ${MRUBY_LIB})

# The presym headers mruby generates live in the build tree, not the source.
file(MAKE_DIRECTORY ${MRUBY_BUILD_DIR}/host/include)
add_library(mruby STATIC IMPORTED)
set_target_properties(mruby PROPERTIES
    IMPORTED_LOCATION             ${MRUBY_LIB}
    INTERFACE_INCLUDE_DIRECTORIES "${mruby_SOURCE_DIR}/include;${MRUBY_BUILD_DIR}/host/include"
    INTERFACE_LINK_LIBRARIES      $<$<NOT:$<PLATFORM_ID:Windows>>:m>
)
add_dependencies(mruby mruby_build)

# ---------------------------------------------------------------------------
# Shader compilation
# ---------------------------------------------------------------------------
set(SHADER_OUTPUT_DIR ${CMAKE_BINARY_DIR}/shaders)
set(SHADER_SRC_DIR    ${CMAKE_SOURCE_DIR}/shaders)

# bgfx's defaults elsewhere (spirv, glsl, essl) are kept. On Windows it would
# add s_6_0 (DXIL), which needs DXC beside shaderc; Direct3D 11 and 12 both take
# s_5_0 (DXBC), and spirv covers Vulkan.
if(WIN32)
    set(SHADER_PROFILES PROFILES s_5_0 spirv)
else()
    set(SHADER_PROFILES "")
endif()

bgfx_compile_shaders(
    TYPE        VERTEX
    SHADERS     ${SHADER_SRC_DIR}/vs_terrain.sc
                ${SHADER_SRC_DIR}/vs_building.sc
                ${SHADER_SRC_DIR}/vs_terrain_mirror.sc
                ${SHADER_SRC_DIR}/vs_building_mirror.sc
                ${SHADER_SRC_DIR}/vs_bridge_mirror.sc
                ${SHADER_SRC_DIR}/vs_tree_mirror.sc
                ${SHADER_SRC_DIR}/vs_overlay.sc
                ${SHADER_SRC_DIR}/vs_cloud.sc
                ${SHADER_SRC_DIR}/vs_avatar.sc
                ${SHADER_SRC_DIR}/vs_ball.sc
                ${SHADER_SRC_DIR}/vs_figure.sc
                ${SHADER_SRC_DIR}/vs_held.sc
                ${SHADER_SRC_DIR}/vs_tablet.sc
                ${SHADER_SRC_DIR}/vs_endcap.sc
                ${SHADER_SRC_DIR}/vs_tree.sc
                ${SHADER_SRC_DIR}/vs_tree_shadow.sc
                ${SHADER_SRC_DIR}/vs_beacon.sc
                ${SHADER_SRC_DIR}/vs_plate.sc
                ${SHADER_SRC_DIR}/vs_plate_building.sc
                ${SHADER_SRC_DIR}/vs_bridge.sc
                ${SHADER_SRC_DIR}/vs_train.sc
                ${SHADER_SRC_DIR}/vs_hub.sc
                ${SHADER_SRC_DIR}/vs_pipe.sc
                ${SHADER_SRC_DIR}/vs_sky.sc
                ${SHADER_SRC_DIR}/vs_star.sc
                ${SHADER_SRC_DIR}/vs_outside.sc
                ${SHADER_SRC_DIR}/vs_dome.sc
                ${SHADER_SRC_DIR}/vs_dome_star.sc
                ${SHADER_SRC_DIR}/vs_craft.sc
                ${SHADER_SRC_DIR}/vs_shade_cover.sc
                ${SHADER_SRC_DIR}/vs_lamp_pool.sc
                ${SHADER_SRC_DIR}/vs_head_beam.sc
                ${SHADER_SRC_DIR}/vs_lamp_glow.sc
                ${SHADER_SRC_DIR}/vs_marking.sc
                ${SHADER_SRC_DIR}/vs_crt_text.sc
                ${SHADER_SRC_DIR}/vs_sign.sc
                ${SHADER_SRC_DIR}/vs_tint.sc
                ${SHADER_SRC_DIR}/vs_water.sc
                ${SHADER_SRC_DIR}/vs_spray.sc
                ${SHADER_SRC_DIR}/vs_boat_wake.sc
    VARYING_DEF ${SHADER_SRC_DIR}/varying.def.sc
    INCLUDE_DIRS ${SHADER_SRC_DIR}
    OUTPUT_DIR  ${SHADER_OUTPUT_DIR}
    ${SHADER_PROFILES}
    OUT_FILES_VAR VS_OUTPUT_FILES
)

bgfx_compile_shaders(
    TYPE        FRAGMENT
    SHADERS     ${SHADER_SRC_DIR}/fs_world.sc
                ${SHADER_SRC_DIR}/fs_overlay.sc
                ${SHADER_SRC_DIR}/fs_pane.sc
                ${SHADER_SRC_DIR}/fs_cloud.sc
                ${SHADER_SRC_DIR}/fs_building.sc
                ${SHADER_SRC_DIR}/fs_train.sc
                ${SHADER_SRC_DIR}/fs_hub.sc
                ${SHADER_SRC_DIR}/fs_pipe.sc
                ${SHADER_SRC_DIR}/fs_sky.sc
                ${SHADER_SRC_DIR}/fs_star.sc
                ${SHADER_SRC_DIR}/fs_outside.sc
                ${SHADER_SRC_DIR}/fs_dome.sc
                ${SHADER_SRC_DIR}/fs_avatar.sc
                ${SHADER_SRC_DIR}/fs_ball.sc
                ${SHADER_SRC_DIR}/fs_figure.sc
                ${SHADER_SRC_DIR}/fs_held.sc
                ${SHADER_SRC_DIR}/fs_tablet.sc
                ${SHADER_SRC_DIR}/fs_endcap.sc
                ${SHADER_SRC_DIR}/fs_tree.sc
                ${SHADER_SRC_DIR}/fs_tree_shadow.sc
                ${SHADER_SRC_DIR}/fs_shade_cover.sc
                ${SHADER_SRC_DIR}/fs_lamp_pool.sc
                ${SHADER_SRC_DIR}/fs_head_beam.sc
                ${SHADER_SRC_DIR}/fs_marking.sc
                ${SHADER_SRC_DIR}/fs_beacon.sc
                ${SHADER_SRC_DIR}/fs_plate.sc
                ${SHADER_SRC_DIR}/fs_crt_text.sc
                ${SHADER_SRC_DIR}/fs_sign.sc
                ${SHADER_SRC_DIR}/fs_tint.sc
                ${SHADER_SRC_DIR}/fs_water.sc
                ${SHADER_SRC_DIR}/fs_bed.sc
                ${SHADER_SRC_DIR}/fs_spray.sc
                ${SHADER_SRC_DIR}/fs_boat_wake.sc
    VARYING_DEF ${SHADER_SRC_DIR}/varying.def.sc
    INCLUDE_DIRS ${SHADER_SRC_DIR}
    OUTPUT_DIR  ${SHADER_OUTPUT_DIR}
    ${SHADER_PROFILES}
    OUT_FILES_VAR FS_OUTPUT_FILES
)

# bgfx_compile_shaders only tracks the .sc and varying.def; make the shared
# includes rebuild their users too (fog.sh includes cylinder.sh, and vs_cloud
# includes fog.sh, so both stages depend on both).
foreach(out ${VS_OUTPUT_FILES})
    add_custom_command(OUTPUT ${out} APPEND DEPENDS ${SHADER_SRC_DIR}/cylinder.sh ${SHADER_SRC_DIR}/fog.sh
                                                    ${SHADER_SRC_DIR}/body_terrain.sh ${SHADER_SRC_DIR}/body_building.sh
                                                    ${SHADER_SRC_DIR}/body_bridge.sh ${SHADER_SRC_DIR}/body_tree.sh)
endforeach()
foreach(out ${FS_OUTPUT_FILES})
    add_custom_command(OUTPUT ${out} APPEND DEPENDS ${SHADER_SRC_DIR}/cylinder.sh ${SHADER_SRC_DIR}/fog.sh
                                                    ${SHADER_SRC_DIR}/lighting.sh ${SHADER_SRC_DIR}/tree_shadow.sh
                                                    ${SHADER_SRC_DIR}/grass.sh ${SHADER_SRC_DIR}/water.sh ${SHADER_SRC_DIR}/pool.sh
                                                    ${SHADER_SRC_DIR}/bank.sh ${SHADER_SRC_DIR}/surroundings.sh ${SHADER_SRC_DIR}/paving.sh ${SHADER_SRC_DIR}/walls.sh)
endforeach()

add_custom_target(compile_shaders ALL DEPENDS ${VS_OUTPUT_FILES} ${FS_OUTPUT_FILES})

# ---------------------------------------------------------------------------
# Executable
# ---------------------------------------------------------------------------
add_executable(eschaton
    src/main.cpp
    src/audio/mixer.cpp
    src/audio/soundscape.cpp
    src/core/film.cpp
    src/core/settings.cpp
    src/input/input.cpp
    src/core/json.cpp
    src/debug/bindings.cpp
    src/debug/console.cpp
    src/game/cellars.cpp
    src/game/craft.cpp
    src/game/hubs.cpp
    src/game/player.cpp
    src/game/seats.cpp
    src/game/ground_seats.cpp
    src/game/street_life.cpp
    src/game/thrown.cpp
    src/game/thrown_link.cpp
    src/game/signs.cpp
    src/game/notebook.cpp
    src/game/opening.cpp
    src/game/save.cpp
    src/game/story_places.cpp
    src/game/talk.cpp
    src/game/trains.cpp
    src/net/client.cpp
    src/net/dedicated.cpp
    src/net/protocol.cpp
    src/net/server.cpp
    src/physics/axis_world.cpp
    src/physics/character.cpp
    src/physics/collision_world.cpp
    src/physics/contact.cpp
    src/physics/drum_collision.cpp
    src/physics/float_body.cpp
    src/physics/free_body.cpp
    src/render/avatar_renderer.cpp
    src/render/ball_renderer.cpp
    src/render/bridge_renderer.cpp
    src/render/cloud_renderer.cpp
    src/render/crt_text.cpp
    src/render/light_modes.cpp
    src/render/map_tiles.cpp
    src/render/monument_lights.cpp
    src/render/point_lights.cpp
    src/render/boat_lights.cpp
    src/render/craft_lights.cpp
    src/render/lamp_lights.cpp
    src/render/head_lights.cpp
    src/render/marking_renderer.cpp
    src/render/shader.cpp
    src/render/surface_textures.cpp
    src/render/tablet_renderer.cpp
    src/render/screen_tint.cpp
    src/render/train_renderer.cpp
    src/render/craft_renderer.cpp
    src/render/hub_renderer.cpp
    src/render/pipe_renderer.cpp
    src/render/sign_renderer.cpp
    src/render/sky_window.cpp
    src/render/outside.cpp
    src/render/tree_renderer.cpp
    src/render/figure_renderer.cpp
    src/render/wake.cpp
    src/render/water_renderer.cpp
    src/render/tree_shadow.cpp
    src/render/world_renderer.cpp
    src/world/bridge_models.cpp
    src/world/building_models.cpp
    src/world/clouds.cpp
    src/world/facades.cpp
    src/world/formats.cpp
    src/world/train_models.cpp
    src/world/craft_models.cpp
    src/world/craft_shape.cpp
    src/world/hub_interior.cpp
    src/world/hub_models.cpp
    src/world/markings.cpp
    src/world/pipes.cpp
    src/world/train_shape.cpp
    src/world/tree_models.cpp
    src/world/figure_models.cpp
    src/world/water.cpp
    src/world/world_loader.cpp
)

add_dependencies(eschaton compile_shaders)

target_compile_definitions(eschaton PRIVATE
    SHADER_DIR="${SHADER_OUTPUT_DIR}"
    WORLD_DIR="${CMAKE_SOURCE_DIR}/world"
    ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets"
)

target_compile_options(eschaton PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:
        -Wall -Wextra -Wpedantic
        -Wno-unused-parameter   # EnTT internals trigger this
    >
    $<$<CXX_COMPILER_ID:MSVC>:
        /W4 /permissive-
        /utf-8                  # sources are UTF-8 without a BOM
    >
)

target_link_libraries(eschaton PRIVATE
    Threads::Threads
    EnTT::EnTT
    SDL3::SDL3-static
    bgfx
    bx
    bimg
    bimg_decode
    mruby
    enet
    miniaudio
)

target_include_directories(eschaton PRIVATE
    ${CMAKE_SOURCE_DIR}/src
    ${cgltf_SOURCE_DIR}
    ${stb_SOURCE_DIR}
)

# ---------------------------------------------------------------------------
# Headless physics checks against the exported world (no window or GPU)
# ---------------------------------------------------------------------------
add_executable(physics_check EXCLUDE_FROM_ALL
    tests/physics_check.cpp
    tests/maglev_check.cpp
    tests/hub_check.cpp
    tests/float_check.cpp
    tests/craft_check.cpp
    tests/signs_check.cpp
    tests/life_check.cpp
    tests/suit_check.cpp
    tests/thrown_check.cpp
    tests/water_check.cpp
    tests/river_check.cpp
    tests/catch_check.cpp
    tests/audio_check.cpp
    tests/talk_check.cpp
    tests/cellar_check.cpp
    tests/ferry_check.cpp
    tests/save_check.cpp
    src/audio/mixer.cpp
    src/audio/soundscape.cpp
    src/core/json.cpp
    src/game/cellars.cpp
    src/game/craft.cpp
    src/game/hubs.cpp
    src/game/player.cpp
    src/game/seats.cpp
    src/game/ground_seats.cpp
    src/game/street_life.cpp
    src/game/thrown.cpp
    src/game/thrown_link.cpp
    src/game/signs.cpp
    src/game/notebook.cpp
    src/game/opening.cpp
    src/game/save.cpp
    src/game/story_places.cpp
    src/game/talk.cpp
    src/game/trains.cpp
    src/physics/axis_world.cpp
    src/physics/character.cpp
    src/physics/collision_world.cpp
    src/physics/contact.cpp
    src/physics/drum_collision.cpp
    src/physics/float_body.cpp
    src/physics/free_body.cpp
    src/net/client.cpp
    src/net/protocol.cpp
    src/net/server.cpp
    src/world/building_models.cpp
    src/world/clouds.cpp
    src/world/formats.cpp
    src/world/craft_shape.cpp
    src/world/hub_interior.cpp
    src/world/hub_models.cpp
    src/world/pipes.cpp
    src/world/train_shape.cpp
    src/world/water.cpp
    src/world/world_loader.cpp
)
target_compile_definitions(physics_check PRIVATE WORLD_DIR="${CMAKE_SOURCE_DIR}/world"
                                                 ASSETS_DIR="${CMAKE_SOURCE_DIR}/assets")
target_include_directories(physics_check PRIVATE ${CMAKE_SOURCE_DIR}/src ${cgltf_SOURCE_DIR})
# bgfx only for headers (CameraPos lives beside the renderer); miniaudio for the sounds, mixed
# without a device.
target_link_libraries(physics_check PRIVATE Threads::Threads EnTT::EnTT bgfx miniaudio enet)

add_executable(clouds_check EXCLUDE_FROM_ALL tests/clouds_check.cpp src/world/clouds.cpp)
target_include_directories(clouds_check PRIVATE ${CMAKE_SOURCE_DIR}/src)

# The tablet's map, baked from the exported world into world/minimap/ (tools/minimap_bake.cpp).
# Offline, like the generator: only where zlib is there to compress the tiles.
find_package(ZLIB)
if(ZLIB_FOUND)
    add_executable(minimap_bake EXCLUDE_FROM_ALL
        tools/minimap_bake.cpp
        src/core/json.cpp
        src/world/facades.cpp
        src/world/formats.cpp
        src/world/water.cpp
        src/world/world_loader.cpp
    )
    target_compile_definitions(minimap_bake PRIVATE WORLD_DIR="${CMAKE_SOURCE_DIR}/world")
    target_include_directories(minimap_bake PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(minimap_bake PRIVATE Threads::Threads ZLIB::ZLIB)
endif()

# ---------------------------------------------------------------------------
# dist: a self-contained copy to hand to other machines (build/dist/eschaton and
# a .tar.gz of it, .zip on Windows). The game looks for world/, assets/ and shaders/ beside itself.
# ---------------------------------------------------------------------------
set(DIST_DIR ${CMAKE_BINARY_DIR}/dist/eschaton)
add_custom_target(dist
    COMMAND ${CMAKE_COMMAND}
            -DEXE=$<TARGET_FILE:eschaton>
            -DSERVER_EXE=$<TARGET_FILE:eschaton_server>
            -DSHADER_DIR=${SHADER_OUTPUT_DIR}
            -DWORLD_DIR=${CMAKE_SOURCE_DIR}/world
            -DASSETS_DIR=${CMAKE_SOURCE_DIR}/assets
            -DDIST_DIR=${DIST_DIR}
            -P ${CMAKE_SOURCE_DIR}/cmake/package_dist.cmake
    DEPENDS eschaton eschaton_server compile_shaders
    COMMENT "Packaging the game into ${DIST_DIR}"
    VERBATIM
)

# ---------------------------------------------------------------------------
# Install (optional, for packaging later)
# ---------------------------------------------------------------------------
install(TARGETS eschaton DESTINATION bin)
