#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
VENV_DIR="${SCRIPT_DIR}/venv"
PYTHON_BIN="${VENV_DIR}/bin/python3"
NESASM_BIN="${VENV_DIR}/bin/nesasm"
MESENCE_DIR="${SCRIPT_DIR}/external/mesence"
MESEN_BIN="${SCRIPT_DIR}/external/mesence/Mesen"
FRAME_GEN_DIR="${SCRIPT_DIR}/tools/frame_gen"
RECOMP_UI_DIR="${SCRIPT_DIR}/external/recomp-ui"

echo "=== Super Dodge Ball Recomp Setup ==="
echo ""

# ---- Build dependencies check ----
echo ""
echo "Checking build dependencies..."
DEPS_OK=1
if ! command -v g++ &>/dev/null; then echo "MISSING: g++ — required to build MesenCE"; DEPS_OK=0; fi
if ! command -v make &>/dev/null; then echo "MISSING: make — required to build MesenCE"; DEPS_OK=0; fi
if ! command -v sdl2-config &>/dev/null; then echo "MISSING: SDL2 dev — required to build MesenCE. Install: sudo apt-get install libsdl2-dev"; DEPS_OK=0; fi
if ! command -v dotnet &>/dev/null; then echo "NOTE: .NET SDK not found — needed only if building MesenCE from source. Download pre-built binary instead (see README.md)."; fi
if ! command -v xvfb-run &>/dev/null; then echo "MISSING: xvfb — required for headless Mesen. Install: sudo apt-get install xvfb"; DEPS_OK=0; fi
if [ "${DEPS_OK}" = "0" ]; then echo "" ; echo "Install missing dependencies and re-run setup.sh."; exit 1; fi

# ---- Virtual environment ----
if [ ! -d "${VENV_DIR}" ]; then
    echo "Creating virtual environment at ${VENV_DIR}..."
    python3 -m venv "${VENV_DIR}"
fi

echo "Installing Python dependencies (non-fatal — venv pip is broken on some machines)..."
if "${PYTHON_BIN}" -m pip install --upgrade pip 2>&1 | tail -1 \
    && "${PYTHON_BIN}" -m pip install -e "${SCRIPT_DIR}" 2>&1 | tail -1; then
    echo ""
    echo "Verifying nesasm..."
    "${NESASM_BIN}" asm --help 2>&1 | head -3 \
        || echo "  (nesasm check failed — round-trip tooling unavailable, game build unaffected)"
else
    echo "WARNING: pip install failed — continuing without Python deps (nesasm/round-trip tooling unavailable, game build unaffected)."
fi

# ---- NESRecomp submodule (pristine upstream; active patches applied below) ----
# Check out the revision this repo records, never origin/master. Floating the
# pin here silently upgraded the engine 26 commits without anyone asking, and
# left the working tree disagreeing with the recorded commit. Bump it
# deliberately (and gate the bump) instead.
if [ -d "${SCRIPT_DIR}/external/nesrecomp" ]; then
    echo ""
    echo "Updating NESRecomp submodule to the recorded revision..."
    git -C "${SCRIPT_DIR}/external/nesrecomp" fetch origin 2>&1 | tail -1
    git -C "${SCRIPT_DIR}" submodule update --init --recursive -- "${SCRIPT_DIR}/external/nesrecomp" 2>&1 | tail -1
else
    echo ""
    echo "Initializing NESRecomp submodule..."
    git -C "${SCRIPT_DIR}" submodule update --init --recursive -- "${SCRIPT_DIR}/external/nesrecomp" 2>&1 | tail -1
fi
echo "nesrecomp: $(git -C "${SCRIPT_DIR}/external/nesrecomp" rev-parse --short HEAD 2>/dev/null || echo 'MISSING')"

# ---- Game-specific runner patches (re-applied after every submodule checkout) ----
# Active patches live in patches/*.patch (sorted order); patches/archived/ holds
# dormant ones that setup.sh deliberately ignores. See patches/README.md.
# Active: 005 (launcher language), 006 (controller clock during the extra
# blank scanlines) and 007 (a title's default audio synthesis). 001-004 landed
# upstream (PRs #92, #93, #94) and were deleted when the pin passed their
# merges — see patches/README.md.
if ls "${SCRIPT_DIR}"/patches/*.patch >/dev/null 2>&1; then
    echo ""
    echo "Applying game patches to NESRecomp submodule..."
    cd "${SCRIPT_DIR}/external/nesrecomp"
    for p in "${SCRIPT_DIR}"/patches/*.patch; do
        [ -e "$p" ] || break
        if git apply --check "$p" 2>/dev/null; then
            git apply "$p" && echo "  applied: $(basename "$p")"
        else
            echo "  skipped (already applied or conflicts): $(basename "$p")"
        fi
    done
    cd "${SCRIPT_DIR}"
fi

# ---- recomp-ui submodule (launcher + in-game menu for the window) ----
# Pinned like nesrecomp, not floated: the launcher's C ABI grows append-only and
# its headers must match the sources compiled in, so never mix revisions.
if [ ! -f "${RECOMP_UI_DIR}/recomp_ui.cmake" ]; then
    echo ""
    echo "Initializing recomp-ui submodule..."
    git -C "${SCRIPT_DIR}" submodule update --init -- "${RECOMP_UI_DIR}" 2>&1
fi
echo "recomp-ui: $(git -C "${RECOMP_UI_DIR}" rev-parse --short HEAD 2>/dev/null || echo 'MISSING — the build continues without the launcher')"

# ---- MesenCE (build or use pre-built binary) ----
mkdir -p "${MESENCE_DIR}"

if [ -f "${MESEN_BIN}" ]; then
    echo ""
    echo "Mesen binary already exists at ${MESEN_BIN} — skipping build."
else
    if [ -d "${MESENCE_DIR}/.git" ]; then
        echo ""
        echo "Updating MesenCE source..."
        cd "${MESENCE_DIR}"
        git fetch origin 2>&1
        git checkout master 2>&1
        cd "${SCRIPT_DIR}"
    else
        echo ""
        echo "Cloning MesenCE source..."
        git clone https://github.com/nesdev-org/MesenCE "${SCRIPT_DIR}/external/mesence" 2>&1
    fi

    echo ""
    echo "Building MesenCE..."
    cd "${MESENCE_DIR}"
    USE_GCC=true make clean 2>&1 || true
    USE_GCC=true make -j$(nproc) 2>&1 || echo "WARNING: MesenCE build failed. Download the pre-built binary instead."
    cd "${SCRIPT_DIR}"

    if [ ! -f "${MESEN_BIN}" ]; then
        echo "No Mesen binary at ${MESEN_BIN}."
        echo "Download from: https://github.com/nesdev-org/MesenCE/releases/download/2.2.1/Mesen_2.2.1_Linux_x64.zip"
    fi
fi
echo "Mesen binary ready: ${MESEN_BIN}"

# ---- blargg test ROMs (tools/blargg harness) ----
TEST_ROMS_DIR="${SCRIPT_DIR}/external/nes-test-roms"
if [ -d "${TEST_ROMS_DIR}" ]; then
    echo ""
    echo "Updating nes-test-roms..."
    git -C "${TEST_ROMS_DIR}" pull --ff-only 2>&1 | tail -1 || echo "  (update failed — continuing with existing checkout)"
else
    echo ""
    echo "Cloning nes-test-roms (blargg suite)..."
    git clone --depth 1 https://github.com/christopherpow/nes-test-roms "${TEST_ROMS_DIR}" 2>&1 | tail -1 || echo "  (clone failed — run: python3 tools/blargg/run_blargg.py --fetch)"
fi

# ---- Frame generation tools ----
echo ""
echo "Setting up frame generation tools..."
mkdir -p "${FRAME_GEN_DIR}"

# ---- Cycle-accurate backend (default play path) ----
echo ""
echo "Configuring cycle-accurate backend..."
cmake -S "${SCRIPT_DIR}/external/nesrecomp/runner/cyc/project" -B "${SCRIPT_DIR}/build-cycle" \
  -DNESRECOMP_ROM="${SCRIPT_DIR}/roms/Super Dodge Ball (USA).nes" \
  -DNESRECOMP_GAME_CONFIG="${SCRIPT_DIR}/src/game.toml" \
  -DNESRECOMP_HEADLESS=OFF \
  -DNESRECOMP_RECOMP_UI="${RECOMP_UI_DIR}" \
  -DSDL2_DIR=/usr/lib/x86_64-linux-gnu/cmake/SDL2 2>&1
cmake --build "${SCRIPT_DIR}/build-cycle" -j$(nproc) 2>&1

# ---- Verify setup ----
echo ""
echo "=== Setup complete ==="
echo ""
echo "Play: ./build_and_run.sh (windowed)"
echo "Headless: ./build_and_run.sh --frames 400 --input tas/cyc400.input --screenshot out.png"
echo ""
echo "=== MesenCE / Frame Generation ==="
echo "  Mesen binary: ${MESEN_BIN}"
echo "  Frame export: ${FRAME_GEN_DIR}/export_frames.lua"
echo ""
echo "Generate reference frames with Mesen:"
echo "  MESEN_BIN=${MESEN_BIN} \\"
echo "    ./tools/frame_gen/run_frames.sh \"roms/Super Dodge Ball (USA).nes\" 100 nes_reference --start"
echo ""
echo "Then compare frames:"
echo "  ./build_and_run.sh --frames 100 --shot-every 1 --screenshot cyc_shots/shot.png"
echo "  python3 tools/compare_frames.py --ref nes_reference --recomp cyc_shots --frames 100"
echo ""
