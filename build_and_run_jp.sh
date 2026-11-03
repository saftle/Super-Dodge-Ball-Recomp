#!/bin/bash
# Quick build + run on the cycle-accurate backend -- the JAPANESE cartridge.
#
# Nekketsu Koukou Dodgeball-bu is the same engine on the same mapper as the
# USA original, but a different build: 19.96% of the payload differs, five of
# the twelve mod hook sites are at different addresses, and its own recompiler
# config declares them (src/game.jp.toml). So it gets its own config AND its
# own build directory -- generated code is per (ROM, config) revision, and the
# launcher verifies the ROM this binary was built from, so a JP binary cannot
# run the USA ROM and vice versa.
#
# The mods' hook plugins are resolved by CONTENT KEY against the program's own
# declared sites, so one binary serves either cartridge without a compile-time
# switch; only the config differs. See src/sdb_host_extras.c (sdb_site_addr).
#
# A bare run opens the launcher, which asks for the JP ROM:
#     ./build_and_run_jp.sh
# Scripts pass the host's headless-implying flags instead:
#     ./build_and_run_jp.sh --frames 400 --input tas/vectors/sdb_sweep.input
set -e

cd "$(dirname "$0")"

source tools/release/cartridge.sh
mapfile -t SPEC < <(cartridge_spec jp)
ROM="${SPEC[0]}"
GAME_CONFIG="${SPEC[1]}"
BUILD_DIR="build-jp"

# The ROM, the config and the SHA-1 the launcher checks all come from
# cartridge.sh, which is the single source of truth for both cartridges --
# the release chain sources it too, so the two can never drift apart.

# recomp-ui: the pre-boot launcher + in-game menu. Set to OFF to build the
# window without them (NESRECOMP_RECOMP_UI=OFF ./build_and_run_jp.sh).
RECOMP_UI="${NESRECOMP_RECOMP_UI:-$PWD/external/recomp-ui}"

echo "=== Building (cycle backend): jp, $GAME_CONFIG -> $BUILD_DIR ==="
# Vendored SDL2 ships Windows libs only: point the windowed build at system SDL2.
# RECOMP_UI is passed explicitly because project.cmake's auto-detect looks in
# ${CMAKE_SOURCE_DIR}/external/recomp-ui is passed explicitly (project.cmake's
# auto-detect only looks in ${CMAKE_SOURCE_DIR}/recomp-ui) -- being explicit
# keeps the build from depending on that coincidence.
#
# The project's own CMakeLists.txt (not the submodule's runner/cyc/project one)
# is configured here: it declares CXX and passes MODS / GAME_ID / HOST_EXTRAS,
# which the stock project file cannot express. The submodule stays pristine.
cmake -S . -B "$BUILD_DIR" \
  -DNESRECOMP_ROM="$PWD/$ROM" \
  -DNESRECOMP_GAME_CONFIG="$PWD/$GAME_CONFIG" \
  -DNESRECOMP_HEADLESS=OFF \
  -DNESRECOMP_RECOMP_UI="$RECOMP_UI" \
  -DSDL2_DIR=/usr/lib/x86_64-linux-gnu/cmake/SDL2
cmake --build "$BUILD_DIR" -j$(nproc)

echo "=== Running (cycle backend) ==="
./"$BUILD_DIR"/nes_game "$ROM" "$@"