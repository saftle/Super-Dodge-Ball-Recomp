# Super Dodge Ball — cycle backend game project.
#
# Mirrors external/nesrecomp/runner/cyc/project/CMakeLists.txt, which cannot be
# used directly: it declares only C (the mod runtime is C++) and has no way to
# pass MODS / GAME_ID / HOST_EXTRAS. The submodule must stay pristine, so the
# game project lives here.
#
# Differences from the shared project/CMakeLists.txt:
#   - project(... C CXX)                      the mod runtime is C++
#   - nesrecomp_add_cycle_game(... MODS GAME_ID <id>)   launcher's Mods screen
#   - ... HOST_EXTRAS src/sdb_host_extras.c    the no-sprite-limit mod
#         src/sdb_cheats.c       libretro .cht cheats (a separate unit: it
#                                writes guest RAM, the other three do not)
#         src/sdb_diorama.c      the diorama view (a separate unit: it
#                                consumes the whole present chain's output,
#                                docs/diorama.md) plus the engine's voxel
#                                renderer it drives
#         src/sdb_display.c      the picture filters: the CRT/composite
#                                presentation and the pixel-art upscaler stage
#         src/sdb_crt_filter.c   the CRT filter itself (VENDORED, NOTICE.md)
#         src/sdb_epx.c          the EPX scaler itself (ours, from the
#                                published rule table)
#         src/sdb_mmpx.c         the MMPX scaler (transcribed from McGuire and
#                                Gagiu's MIT C reference; NOTICE.md)
#         src/sdb_xbr.c          the xBR scaler at levels 2 and 3 (ported from
#                                Hyllian's MIT shaders; NOTICE.md)
#   - a post-build copy of mods/ beside the executable (preloaded packages)
#   - ... and of cheats/, for the same reason RetroArch keeps a cheats/ dir
cmake_minimum_required(VERSION 3.20)
# The dev tree used to configure with no build type (everything at -O0), which
# made overclocked runs crawl: the overclock doubles console cycles per frame
# and -O0 is ~2.2x slower than -O3 on the same engine. Default to an
# optimized build so `build_and_run.sh` is playable with overclock on, while
# keeping a Debug build one flag away: -DCMAKE_BUILD_TYPE=Debug (-O0 -g).
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()
project(NESRecompCycleGame C CXX)

set(NESRECOMP_ROM "" CACHE FILEPATH "Existing game ROM (required)")
set(NESRECOMP_GAME_CONFIG "" CACHE FILEPATH "Existing game.toml (optional)")
set(NESRECOMP_CYCLE_SEEDS "" CACHE FILEPATH "Cycle seed file override (optional)")
set(NESRECOMP_CYCLE_CAPTURES "" CACHE FILEPATH "Cycle RAM capture file override (optional)")
set(NESRECOMP_HOST_COMPILER "" CACHE FILEPATH "Prebuilt host NESRecomp (optional)")
set(NESRECOMP_FDS_BIOS "" CACHE FILEPATH "FDS BIOS (optional; default game.toml [fds] bios)")
set(NESRECOMP_BOXART "" CACHE FILEPATH "Launcher box art, 24-bit .tga (optional)")
# Manifests target this id plus the image identity (CRC-32 of the cartridge
# payload after the iNES header): "689971f9" for roms/Super Dodge Ball (USA).nes.
# The id the mod manifests target. FORCED, not merely defaulted: the
# manifests in mods/packages/ declare this id, and a CMake cache entry left
# over from an earlier configure would keep the OLD id while the manifests
# name the new one -- and then every mod silently refuses to load, with
# "This feature does not support the selected stock ROM" and nothing in the
# build output to explain it.
set(NESRECOMP_GAME_ID "super-dodge-ball" CACHE STRING "Id mod manifests target" FORCE)
# The executable's FILE name. The CMake target stays "nes_game" -- that is
# the engine's convention, and this project's own tools and gates refer to
# build-cycle/nes_game -- but the SHIPPED file can carry the project's name.
# A release build passes -DNESRECOMP_EXE_NAME=SuperDodgeBallRecomp.
set(NESRECOMP_EXE_NAME "nes_game" CACHE STRING "Name of the built executable")
option(NESRECOMP_HEADLESS "Build without SDL window/audio support" OFF)

include("${CMAKE_CURRENT_LIST_DIR}/external/nesrecomp/runner/cyc/project.cmake")

# Release identity. The engine declares NESRECOMP_GAME_VERSION and
# NESRECOMP_BUILD_REVISION as cache variables and bakes them into the binary
# (CYC_BUILD_VERSION / CYC_BUILD_REVISION), where the startup log and the
# launcher's diagnostics read them. Fill them in from the repo's VERSION file
# and from git, unless the caller set them explicitly.
if(NOT NESRECOMP_GAME_VERSION OR NESRECOMP_GAME_VERSION STREQUAL "development")
    set(SDB_VERSION "development")
    if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/VERSION")
        file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/VERSION" SDB_VERSION LIMIT_COUNT 1)
        string(STRIP "${SDB_VERSION}" SDB_VERSION)
    endif()
    if(SDB_VERSION)
        set(NESRECOMP_GAME_VERSION "${SDB_VERSION}" CACHE STRING "Game release version" FORCE)
    endif()
endif()
if(NOT NESRECOMP_BUILD_REVISION OR NESRECOMP_BUILD_REVISION STREQUAL "unknown")
    find_program(SDB_GIT git)
    if(SDB_GIT)
        execute_process(COMMAND "${SDB_GIT}" rev-parse --short HEAD
            WORKING_DIRECTORY "${CMAKE_CURRENT_LIST_DIR}"
            RESULT_VARIABLE SDB_GIT_RESULT OUTPUT_VARIABLE SDB_GIT_OUT
            OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
        if(SDB_GIT_RESULT EQUAL 0 AND SDB_GIT_OUT)
            set(NESRECOMP_BUILD_REVISION "${SDB_GIT_OUT}" CACHE STRING "Source revision in diagnostic logs" FORCE)
        endif()
    endif()
endif()
message(STATUS "nes_game: version ${NESRECOMP_GAME_VERSION}, revision ${NESRECOMP_BUILD_REVISION}")

set(options "")
if(NESRECOMP_HEADLESS)
    list(APPEND options HEADLESS)
endif()
if(NESRECOMP_BOXART)
    list(APPEND options BOXART "${NESRECOMP_BOXART}")
endif()

nesrecomp_add_cycle_game(nes_game
    ROM "${NESRECOMP_ROM}"
    GAME_CONFIG "${NESRECOMP_GAME_CONFIG}"
    SEED_FILE "${NESRECOMP_CYCLE_SEEDS}"
    CAPTURE_FILE "${NESRECOMP_CYCLE_CAPTURES}"
    RECOMPILER "${NESRECOMP_HOST_COMPILER}"
    BIOS "${NESRECOMP_FDS_BIOS}"
    MODS
    GAME_ID "${NESRECOMP_GAME_ID}"
    HOST_EXTRAS "${CMAKE_CURRENT_LIST_DIR}/src/sdb_host_extras.c"
               "${CMAKE_CURRENT_LIST_DIR}/src/sdb_cheats.c"
               "${CMAKE_CURRENT_LIST_DIR}/src/sdb_demo.c"
               "${CMAKE_CURRENT_LIST_DIR}/src/sdb_demo_ui.cpp"
               "${CMAKE_CURRENT_LIST_DIR}/src/sdb_text.c"
               "${CMAKE_CURRENT_LIST_DIR}/src/sdb_diorama.c"
               "${CMAKE_CURRENT_LIST_DIR}/src/sdb_display.c"
               "${CMAKE_CURRENT_LIST_DIR}/src/sdb_crt_filter.c"
               "${CMAKE_CURRENT_LIST_DIR}/src/sdb_epx.c"
               "${CMAKE_CURRENT_LIST_DIR}/src/sdb_mmpx.c"
               "${CMAKE_CURRENT_LIST_DIR}/src/sdb_xbr.c"
    ${options})

# The Japanese cartridge is the only build with a language choice: the USA
# game is already English. SDB_JP gates the launcher Language row's label
# declaration in sdb_host_extras.c (sdb_text re-checks the image at runtime).
if(NESRECOMP_GAME_CONFIG MATCHES "game\\.jp\\.toml$")
    target_compile_definitions(nes_game PRIVATE SDB_JP=1)
endif()

# The diorama view (src/sdb_diorama.c) rides the engine's presentation-only
# voxel renderer. The cycle host reaches it through cyc_presentation.c (the
# cycle adapter, external/nesrecomp/docs/CYCLE-MOD-ADAPTERS.md) plus the two
# shared sources, compiled with NESRECOMP_CYCLE_PRESENTATION so they read the
# cycle machine instead of the legacy function-level runner. Headless runs
# never present, and the sources are presentation-only, so they harm nothing
# when linked everywhere.
target_sources(nes_game PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/external/nesrecomp/runner/cyc/cyc_presentation.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/nesrecomp/runner/src/voxel_renderer.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/nesrecomp/runner/src/voxel_screen_profile.c"
    # the voxel adapter reads camera keybinds through it (read-only there)
    "${CMAKE_CURRENT_SOURCE_DIR}/external/nesrecomp/runner/src/keybinds.c")
set_source_files_properties(
    "${CMAKE_CURRENT_SOURCE_DIR}/external/nesrecomp/runner/src/voxel_renderer.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/external/nesrecomp/runner/src/voxel_screen_profile.c"
    PROPERTIES COMPILE_DEFINITIONS "NESRECOMP_CYCLE_PRESENTATION")

# The picture filters are hot: the CRT filter runs over nine output pixels
# for every picture pixel, the scalers over four to sixteen for every pixel
# too, on every presented frame -- and xBR is the heaviest of the four
# algorithms. The dev tree may build without optimization, and at -O0 the
# filters cost tens of milliseconds a frame, more than the frame budget.
# -O3 on these files alone is worth a third of their running time over -O2
# (xBR level 2 at 3x, 16:9: 16.3 ms -> 11.0 ms) and costs nothing elsewhere;
# it does not reorder floating-point work, so the pictures are byte-identical
# (measured), and the vendored CRT source stays byte-identical to what it says
# it is.
if(NOT MSVC)
    set_source_files_properties(
        "${CMAKE_CURRENT_SOURCE_DIR}/src/sdb_crt_filter.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/sdb_epx.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/sdb_mmpx.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/sdb_xbr.c"
        PROPERTIES COMPILE_OPTIONS "-O3")
endif()
target_include_directories(nes_game PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/external/nesrecomp/runner/include")

# The executable's file name. OUTPUT_NAME, not the target's name: renaming
# the target would move build-cycle/nes_game and break every tool and gate
# that refers to it.
if(NOT NESRECOMP_EXE_NAME STREQUAL "nes_game")
    set_target_properties(nes_game PROPERTIES OUTPUT_NAME "${NESRECOMP_EXE_NAME}")
endif()

# The mod catalog lives beside the executable. Preload the shipped packages so
# the feature is present (and default-on) on a fresh build. `text/` rides along
# for the same reason: it is the English sidecar the Japanese build's font patch
# substitutes from, and a build tree without it applies the font and leaves
# every string Japanese -- a working game with no translation, which is the one
# failure that does not look like a failure.
#
# The destination is cleared first: copy_directory merges, so a package that
# was RENAMED or removed would leave its old directory behind in the build
# tree, and the launcher's Mods screen would list both the old and the new
# one. A stale entry there is not cosmetic -- the Mods screen offers a
# package the build no longer has.
add_custom_command(TARGET nes_game POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E rm -rf
        "$<TARGET_FILE_DIR:nes_game>/mods"
        "$<TARGET_FILE_DIR:nes_game>/cheats"
        "$<TARGET_FILE_DIR:nes_game>/text"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_LIST_DIR}/mods" "$<TARGET_FILE_DIR:nes_game>/mods"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_LIST_DIR}/cheats" "$<TARGET_FILE_DIR:nes_game>/cheats"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_LIST_DIR}/text" "$<TARGET_FILE_DIR:nes_game>/text"
    COMMENT "Preloading mod packages, cheats and text beside nes_game")

# The launcher copies the hero art into the staged assets in a POST_BUILD
# step, so a changed box art would otherwise never reach the build: the
# target stays up to date and the copy never runs. Making the target depend
# on the file relinks it, and the copy runs with it.
if(NESRECOMP_BOXART)
    set_property(TARGET nes_game APPEND PROPERTY LINK_DEPENDS "${NESRECOMP_BOXART}")
endif()

# The sidecar needs the same treatment, and for a sharper reason: it is
# GENERATED (tools/text/mk_sidecar.py), so it changes without a single C source
# changing. Without this the POST_BUILD copy never re-runs and the executable
# keeps the sidecar it was last linked with -- a translation that is silently
# one revision old, which reads exactly like "the change did nothing".
set_property(TARGET nes_game APPEND PROPERTY LINK_DEPENDS
    "${CMAKE_CURRENT_LIST_DIR}/text/sdb_text_jp_en.txt")