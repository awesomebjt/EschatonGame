# Assembles a self-contained copy of the game (cmake --build build --target dist):
#
#   <DIST_DIR>/eschaton             the game
#   <DIST_DIR>/eschaton_server      the multiplayer server alone (no window, world or shaders)
#   <DIST_DIR>/shaders/<backend>/   compiled shaders
#   <DIST_DIR>/world/               manifest, prototypes and chunks: what load_world reads
#   <DIST_DIR>/assets/models/buildings/   LOD0 building models (index.json, */lod0.glb)
#   <DIST_DIR>/assets/models/bridges/     bridge stonework (index.json, */lod*.glb)
#   <DIST_DIR>/assets/models/maglev/      the maglev lines' guideway, likewise
#   <DIST_DIR>/assets/models/props/       the parks' benches, likewise
#   <DIST_DIR>/assets/models/stations/    the stations, likewise
#   <DIST_DIR>/assets/models/trains/      the trains, likewise; without them none run
#   <DIST_DIR>/assets/models/craft/       the passenger craft, likewise; without them none fly
#   <DIST_DIR>/assets/models/hub/         the hubs, their drums' furniture and its layout (interior.json)
#   <DIST_DIR>/assets/models/figures/     people, pigeons and cars
#   <DIST_DIR>/assets/audio/              the sounds (*/*.ogg); without them the game is silent
#   <DIST_DIR>/assets/story/              the conversations (*.talk, *.pairs); without them there is no story
#   <DIST_DIR>/assets/fonts/              the menus' font and its licence; without it they are plain text
#
# plus <DIST_DIR>.tar.gz beside it (.zip for a Windows build). The executable
# finds world/, assets/ and shaders/ next to itself (resolve_data_dirs in main.cpp). Run
# with cmake -P; globbing here rather than at configure time picks up a
# re-export without re-running CMake.

foreach(var EXE SERVER_EXE SHADER_DIR WORLD_DIR DIST_DIR)
    if(NOT DEFINED ${var})
        message(FATAL_ERROR "package_dist.cmake: ${var} not set")
    endif()
endforeach()

if(NOT EXISTS "${WORLD_DIR}/manifest.json")
    message(FATAL_ERROR "package_dist.cmake: no manifest.json in ${WORLD_DIR}")
endif()

# Start clean so files dropped from the world don't linger in the package.
file(REMOVE_RECURSE "${DIST_DIR}")
file(MAKE_DIRECTORY "${DIST_DIR}/world")

file(COPY "${EXE}" "${SERVER_EXE}" DESTINATION "${DIST_DIR}")
file(COPY "${SHADER_DIR}/" DESTINATION "${DIST_DIR}/shaders")

# Only what the game loads, which is every .bin; the .blend, height map and .npz fields stay behind.
file(GLOB world_files
     "${WORLD_DIR}/manifest.json"
     "${WORLD_DIR}/prototypes.json"
     "${WORLD_DIR}/*.bin")
file(COPY ${world_files} DESTINATION "${DIST_DIR}/world")
# The tablet's map: without it the tablet is blank.
if(EXISTS "${WORLD_DIR}/minimap")
    file(COPY "${WORLD_DIR}/minimap/" DESTINATION "${DIST_DIR}/world/minimap" FILES_MATCHING PATTERN "*.png" PATTERN "*.json")
endif()

# The Forma-modelled LOD0 buildings: optional, the game falls back to the
# prototypes.bin greybox without them. Sources (units.forma) stay behind.
if(DEFINED ASSETS_DIR AND EXISTS "${ASSETS_DIR}/models/buildings/index.json")
    file(COPY "${ASSETS_DIR}/models/buildings/" DESTINATION "${DIST_DIR}/assets/models/buildings"
         FILES_MATCHING PATTERN "index.json" PATTERN "lod0.glb")
endif()
# The bridges' stonework: without it they collide but only their roadways are drawn. The same
# goes for the maglev lines, which have no roadway. The trains' index is also their timetable's
# and collision's: without it there are none. Without the props' the benches collide unseen.
foreach(modules bridges maglev stations props lamps diner shops eateries lobbies cellars landmarks features trains craft figures)
    if(DEFINED ASSETS_DIR AND EXISTS "${ASSETS_DIR}/models/${modules}/index.json")
        file(COPY "${ASSETS_DIR}/models/${modules}/" DESTINATION "${DIST_DIR}/assets/models/${modules}"
             FILES_MATCHING PATTERN "index.json" PATTERN "*lod*.glb")     # figures/ names them car_lod0.glb
    endif()
endforeach()
# The hubs: their models, the furniture's, and where it stands (interior.json, which is also the drums'
# collision and the start).
if(DEFINED ASSETS_DIR AND EXISTS "${ASSETS_DIR}/models/hub/index.json")
    file(COPY "${ASSETS_DIR}/models/hub/" DESTINATION "${DIST_DIR}/assets/models/hub"
         FILES_MATCHING PATTERN "*.json" PATTERN "*.glb")
endif()
# The trees' models: without them the trees still collide but aren't drawn.
if(DEFINED ASSETS_DIR AND EXISTS "${ASSETS_DIR}/models/trees/index.json")
    file(COPY "${ASSETS_DIR}/models/trees/" DESTINATION "${DIST_DIR}/assets/models/trees"
         FILES_MATCHING PATTERN "index.json" PATTERN "lod*.glb")
endif()

# The sounds: without them the game runs silent. tools/sounds.py's README stays behind.
if(DEFINED ASSETS_DIR AND EXISTS "${ASSETS_DIR}/audio/music")
    file(COPY "${ASSETS_DIR}/audio/" DESTINATION "${DIST_DIR}/assets/audio" FILES_MATCHING PATTERN "*.ogg")
endif()

# The roads', pavements' and walls' textures (CC0).
foreach(textures ground walls)
    if(DEFINED ASSETS_DIR AND EXISTS "${ASSETS_DIR}/textures/${textures}")
        file(COPY "${ASSETS_DIR}/textures/${textures}/" DESTINATION "${DIST_DIR}/assets/textures/${textures}" FILES_MATCHING PATTERN "*.dds")
    endif()
endforeach()

# The menus' font, with the licence that has to travel with it.
if(DEFINED ASSETS_DIR AND EXISTS "${ASSETS_DIR}/story")
    file(COPY "${ASSETS_DIR}/story/" DESTINATION "${DIST_DIR}/assets/story" FILES_MATCHING PATTERN "*.talk" PATTERN "*.pairs")
endif()
if(DEFINED ASSETS_DIR AND EXISTS "${ASSETS_DIR}/fonts")
    file(COPY "${ASSETS_DIR}/fonts/" DESTINATION "${DIST_DIR}/assets/fonts"
         FILES_MATCHING PATTERN "*.ttf" PATTERN "*LICENSE*")
endif()

list(LENGTH world_files n_world)
get_filename_component(dist_parent "${DIST_DIR}" DIRECTORY)
get_filename_component(dist_name "${DIST_DIR}" NAME)
# A Windows build gets a zip, which Explorer opens without extra tools.
if(EXE MATCHES "\\.exe$")
    set(archive "${dist_name}.zip")
    set(tar_args cf "${archive}" --format=zip)
else()
    set(archive "${dist_name}.tar.gz")
    set(tar_args czf "${archive}")
endif()
execute_process(
    COMMAND "${CMAKE_COMMAND}" -E tar ${tar_args} "${dist_name}"
    WORKING_DIRECTORY "${dist_parent}"
    RESULT_VARIABLE tar_result)
if(NOT tar_result EQUAL 0)
    message(FATAL_ERROR "package_dist.cmake: tar failed")
endif()

message(STATUS "dist: ${DIST_DIR} (${n_world} world files) and ${dist_parent}/${archive}")
