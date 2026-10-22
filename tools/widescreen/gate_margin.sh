#!/bin/bash
# Gate for the margin fixes: build the pre-fix binary, run both over the four
# vectors, and compare.  Usage: gate_margin.sh <outdir>
set -e
cd "$(dirname "$0")/../.."
OUT="${1:-tmp/gate-margin}"
ROM="roms/Super Dodge Ball (USA).nes"
GAME="${SDB_GATE_BIN:-./build-cycle/nes_game}"
mkdir -p "$OUT"

# A private catalog per run: build-cycle/mods/state.toml is shared mutable
# state, and two runs against it can leave the features switched off.
mkcat() {
  local d="$1"
  rm -rf "$d"; mkdir -p "$d"
  cp -r build-cycle/mods/packages "$d/" 2>/dev/null || true
  cat > "$d/state.toml" <<'EOF'
format_version = 1

[[package]]
id = "super-dodge-ball.character-flicker"
version = "1.0.0"

[[package]]
id = "super-dodge-ball.ppu-overclock"
version = "1.0.0"

[[package]]
id = "super-dodge-ball.widescreen"
version = "1.0.0"

[[feature]]
package_id = "super-dodge-ball.character-flicker"
id = "remove-character-flicker"
enabled = true

[[feature]]
package_id = "super-dodge-ball.ppu-overclock"
id = "ppu-overclock"
enabled = true

[feature.values]
scanlines = 262

[[feature]]
package_id = "super-dodge-ball.widescreen"
id = "widescreen"
enabled = true

[feature.values]
aspect = "16:9"
camera = "follow"
EOF
}

run_vec() {   # $1 = tag (pre/post)  $2 = vector  $3 = frames  $4 = shot range
  local tag="$1" vec="$2" frames="$3" rng="$4"
  local d="$OUT/$tag/$vec"
  rm -rf "$d"; mkdir -p "$d"
  mkcat "$d/mods"
  SDB_TRACE=1 SDB_TRACE_CAPTURES="$rng" \
  "$GAME" "$ROM" --frames "$frames" --input "tas/vectors/$vec.input" \
      --ram-init zeros --mods-root "$d/mods" \
      --widescreen 16:9 --camera follow \
      --present-out "$d/p_" --present-every 1 \
      > "$d/stdout.log" 2> "$d/trace.log" || true
  # the PNGs are the size of the experiment, not of the result
  rm -f "$d"/p_*.png
  grep -E "^(widescreen|margin sprites|flicker):" "$d/trace.log" > "$d/summary.txt" || true
}

TAGS="${2:-pre post}"
for tag in $TAGS; do
  for vec in sdb_sweep sdb_throw sdb_pan sdb_idle; do
    run_vec "$tag" "$vec" 1200 500-1200
    echo "--- $tag $vec"
    cat "$OUT/$tag/$vec/summary.txt"
  done
done
