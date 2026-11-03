#!/bin/bash
# Quick build + run on the cycle-accurate backend (the default play path).
# No extras.c, no legacy patches: raw ROM on accurate hardware timing.
# A bare run opens a window; scripts pass the host's headless-implying
# flags (--frames/--input/--screenshot) instead.
set -e

cd "$(dirname "$0")"

# This script builds and runs the USA cartridge. The Japanese original
# (Nekketsu Koukou Dodgeball-bu) is a separate build with its own config and
# its own tree: build_and_run_jp.sh. The two must never share a build
# directory -- generated code is per (ROM, config) revision, and the launcher
# verifies the ROM this binary was built from, so a JP binary cannot run the
# USA ROM and vice versa.
ROM="roms/Super Dodge Ball (USA).nes"
GAME_CONFIG="src/game.toml"
BUILD_DIR="build-cycle"

# recomp-ui: the pre-boot launcher + in-game menu. Set to OFF to build the
# window without them (NESRECOMP_RECOMP_UI=OFF ./build_and_run.sh).
RECOMP_UI="${NESRECOMP_RECOMP_UI:-$PWD/external/recomp-ui}"

echo "=== Building (cycle backend): usa, $GAME_CONFIG -> $BUILD_DIR ==="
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