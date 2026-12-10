#!/usr/bin/env bash
# Publish a release, built here, from here.
#
# The release artifacts carry NO ROM: the launcher asks the player for their
# own copy at first launch. The ROM is needed HERE, because the build
# recompiles the cartridge's code into the executable -- so the build runs on
# the machine that owns the ROM, and the ROM never leaves it. There is no
# secret, no CI job that needs one, and no copy of the cartridge on anybody
# else's servers.
#
# This is one command that does all of it:
#
#     tools/release/release.sh              # build, package, verify
#     tools/release/release.sh --publish    # ... and publish the release
#
# What it does, in order, and what each step is for:
#
#   preflight   the toolchain is installed, the ROM is the right cartridge for
#               every build, and the tree is clean (or --allow-dirty says
#               otherwise)
#   build       Linux, then the Windows cross build, then the AppImage and
#               the Flatpak, for every cartridge (both by default)
#   gate        the Windows build's five gates, before the ZIP is made
#   package     the tarball and the ZIP, for every cartridge
#   verify      the artifacts are the ones this commit produces
#   notes       the release notes, with the checksums
#   publish     the tag, the release, and the assets
#
# The tree and HEAD checks are the point of the "verify" step: the build
# bakes the commit it came from into the binary, so an artifact built from
# a dirty tree names a commit that is not what you shipped. BUILDING from a
# dirty tree is allowed (--allow-dirty, for testing); PUBLISHING one is
# not, and the publish step refuses it whatever the preflight let through.
#
# Options:
# By default this builds BOTH cartridges -- the USA original and the Japanese
# Nekketsu Koukou Dodgeball-bu -- because they are the same game and a player
# may own either. --cartridge TAG builds one alone (usa or jp).
#   --cartridge TAG    which cartridge(s) to build and publish: usa, jp, or both
#                      (the default). Sets the ROM, the recompiler config, the
#                      SHA-1 the preflight checks and the name the archives
#                      carry; --rom / --game-config override the first two.
#   --publish          tag, create the release, upload the assets
#   --allow-dirty      build from a dirty tree (publishing still refuses it)
#   --skip-gate        do not run the Windows build's five gates
#   --skip-flatpak     do not build the Flatpak
#   --version V        the version to build (default: the VERSION file)
#   --tag T            the tag to use (default v<version>). ONE release, whatever
#                      the cartridge count: both cartridges ship as separate
#                      archives inside it, because they are the same game and a
#                      player wants one page to choose from.
#   --out DIR          where the artifacts go (default: release/)
#   --jobs N           parallelism
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
source "${SCRIPT_DIR}/cartridge.sh"

# Both cartridges, by default. --cartridge TAG builds one alone.
CARTRIDGE_LIST=("usa" "jp")
OUT="${ROOT}/release"
JOBS="$( (command -v nproc >/dev/null && nproc) || echo 4)"
VERSION=""
TAG=""
PUBLISH=0
DO_FLATPAK=1
DO_GATE=1

EXE_NAME="$(tr -d '[:space:]' < "${SCRIPT_DIR}/exe.name")"

# The tree must be clean to PUBLISH, and the check lives in two places: the
# preflight (so a dirty tree is not built and then discovered at the end)
# and the publish step (which refuses whatever the preflight let through).
#
# --allow-dirty builds from a dirty tree anyway, for testing. The artifacts
# it produces name a commit they do not match, and the publish step still
# refuses them.
ALLOW_DIRTY=0
while [ $# -gt 0 ]; do
    case "$1" in
        --cartridge)    CARTRIDGE_LIST=("$2"); shift 2 ;;
        --version)      VERSION="$2"; shift 2 ;;
        --tag)          TAG="$2"; shift 2 ;;
        --out)          OUT="$2"; shift 2 ;;
        --jobs)         JOBS="$2"; shift 2 ;;
        --publish)      PUBLISH=1; shift ;;
        --allow-dirty)  ALLOW_DIRTY=1; shift ;;
        --skip-flatpak) DO_FLATPAK=0; shift ;;
        --skip-gate)    DO_GATE=0; shift ;;
        -h|--help)      sed -n '2,/^set -euo/p' "$0" | sed '$d'; exit 0 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

# A release is ONE release, whatever the cartridge count: both cartridges go on
# the same page as separate archives, so a player chooses from one downloads
# table instead of discovering a second release. The tag is therefore global,
# and a per-cartridge tag (v<version>-jp) is not a thing this produces.
cd "${ROOT}"
mkdir -p "${OUT}"
mkdir -p "${ROOT}/tmp"

say()  { printf '\n\033[1m== %s\033[0m\n' "$*"; }
info() { printf '   %s\n' "$*"; }
die()  { printf '\nerror: %s\n' "$*" >&2; exit 2; }

# Run a long command, keep its whole output in a log, and show only the last
# few lines on success. On failure print the log's tail and stop with the
# log's path. Piping straight into `tail -3` is what turned a transient
# flatpak-builder failure into one line that named no cause and no file.
run_tail() {
    local lines="$1" log="$2"; shift 2
    if ! "$@" >"${log}" 2>&1; then
        printf '\n' >&2
        tail -n 40 "${log}" >&2
        die "this step failed: $*
       full log: ${log}"
    fi
    tail -n "${lines}" "${log}"
}

# Build one cartridge: the ROM check, then Linux, Windows, the gate, the
# AppImage, the Flatpak and the package. The toolchain preflight runs once,
# above; the tree and HEAD checks run once, below.
build_one() {
    local car="$1"
    mapfile -t _SPEC < <(cartridge_spec "${car}")
    local rom="${ROOT}/${_SPEC[0]}"
    local game_config="${ROOT}/${_SPEC[1]}"
    local sha1="${_SPEC[2]}"
    local slug="${_SPEC[5]}"      # super-dodge-ball-recomp / nekketsu-koukou-dodgeball-bu
    local tag_infix=""
    if [ "${car}" = "jp" ]; then tag_infix="-jp"; fi
    local build_dir="${ROOT}/build-release${tag_infix}"
    local mingw_dir="${build_dir}/mingw"

    say "[${car}] Preflight the ROM"
    [ -f "${rom}" ] || die "no ROM at ${rom}
       Drop a legally obtained copy there, or set NESRECOMP_ROM."
    local actual
    actual="$(sha1sum "${rom}" | awk '{print $1}')"
    [ "${actual}" = "${sha1}" ] || die "${rom} is not the cartridge this project builds for.
       expected SHA-1 ${sha1}
       got      SHA-1 ${actual}"
    info "${_SPEC[3]}: the right cartridge (SHA-1 ${actual:0:12}...)"

    export NESRECOMP_ROM="${rom}"
    export NESRECOMP_GAME_CONFIG="${game_config}"

    say "[${car}] Building the Linux artifacts"
    run_tail 3 "${ROOT}/tmp/build-${car}.log" \
        "${SCRIPT_DIR}/build.sh" --cartridge "${car}" --build-dir "${build_dir}" \
        --jobs "${JOBS}" --version "${VERSION}" --revision "${HEAD_SHORT}"

    say "[${car}] Building the Windows artifact (cross-compiled)"
    run_tail 3 "${ROOT}/tmp/build-${car}-mingw.log" \
        "${SCRIPT_DIR}/build-mingw.sh" --cartridge "${car}" --build-dir "${mingw_dir}" \
        --version "${VERSION}" --revision "${HEAD_SHORT}"

    if [ "${DO_GATE}" = "1" ]; then
        say "[${car}] Gating the Windows build"
        run_tail 8 "${ROOT}/tmp/gate-${car}.log" \
            "${SCRIPT_DIR}/gate-mingw.sh" --cartridge "${car}" --build-dir "${mingw_dir}" \
            --linux-build-dir "${build_dir}"
    else
        printf '\n\033[1m== [%s] Gating the Windows build\033[0m\n   SKIPPED (--skip-gate).\n' "${car}"
        printf '   The Windows artifact is NOT verified. Say so in the release notes.\n'
    fi

    say "[${car}] Building the AppImage"
    run_tail 2 "${ROOT}/tmp/appimage-${car}.log" \
        "${SCRIPT_DIR}/appimage/build_appimage.sh" --cartridge "${car}" \
        --build-dir "${build_dir}" --version "${VERSION}" --out "${OUT}"

    if [ "${DO_FLATPAK}" = "1" ]; then
        say "[${car}] Building the Flatpak"
        run_tail 3 "${ROOT}/tmp/flatpak-${car}.log" \
            ${FLATPAK_BUILDER[@]} --user --install --force-clean --disable-cache \
            --repo="${ROOT}/tmp/flatpak-repo" "${ROOT}/tmp/flatpak-build" \
            "${SCRIPT_DIR}/flatpak/manifest-${car}.yml"
        local bundle="${OUT}/${slug}-${VERSION}.flatpak"
        rm -f "${bundle}"
        flatpak build-bundle "${ROOT}/tmp/flatpak-repo" "${bundle}" \
            org.saftle.SuperDodgeBallRecomp
        info "built ${bundle}"
    fi

    say "[${car}] Packaging"
    run_tail 2 "${ROOT}/tmp/package-${car}-linux.log" \
        python3 "${SCRIPT_DIR}/package.py" --slug "${slug}" --cartridge "${car}" --build-dir "${build_dir}" \
        --platform linux --arch x86_64 --version "${VERSION}" --revision "${HEAD_SHORT}" \
        --out "${OUT}"
    run_tail 2 "${ROOT}/tmp/package-${car}-windows.log" \
        python3 "${SCRIPT_DIR}/package.py" --slug "${slug}" --cartridge "${car}" --build-dir "${mingw_dir}" \
        --platform windows --arch x64 --version "${VERSION}" --revision "${HEAD_SHORT}" \
        --out "${OUT}"

    # This cartridge's section of the release notes, with its checksums. The
    # sections are concatenated into ONE notes file afterwards: both cartridges
    # ship in one release, so its notes have to describe both.
    local notes="${OUT}/.notes-${slug}.md"
    {
        echo "## ${_SPEC[3]}"
        echo
        echo "The ROM this build wants: \`${_SPEC[0]}\` (SHA-1 \`${sha1}\`). "
        echo "**No ROM is included.** The launcher asks for your own copy at first launch."
        echo
        echo "| Artifact | Platform |"
        echo "|---|---|"
        echo "| ${slug}-${VERSION}-linux-x86_64.tar.gz | Linux x86-64 (tarball) |"
        echo "| ${slug}-${VERSION}-linux-x86_64.AppImage | Linux x86-64 (AppImage) |"
        echo "| ${slug}-${VERSION}-windows-x64.zip | Windows x64 |"
        if [ "${DO_FLATPAK}" = "1" ]; then
            echo "| ${slug}-${VERSION}.flatpak | Linux x86-64 (Flatpak) |"
        fi
        if [ "${DO_GATE}" = "0" ]; then
            echo
            echo "> **The Windows build was not gated for this release.** Its"
            echo "> guest state was not compared against the Linux build's."
        fi
        echo
        echo "Checksums:"
        echo
        echo '```'
        for artifact in \
            "${slug}-${VERSION}-linux-x86_64.tar.gz" \
            "${slug}-${VERSION}-linux-x86_64.AppImage" \
            "${slug}-${VERSION}-windows-x64.zip"; do
            (cd "${OUT}" && sha256sum "${artifact}")
        done
        if [ "${DO_FLATPAK}" = "1" ]; then
            (cd "${OUT}" && sha256sum "${slug}-${VERSION}.flatpak")
        fi
        echo '```'
    } > "${notes}"
    info "wrote ${notes}"

    # The slug, in the order the cartridges were built. The slug is what the
    # archive names carry; the tag is the one release all of them go on.
    printf '%s\n' "${slug}" >> "${OUT}/.tags"
}

# The release's notes: one file describing the whole release, assembled from
# the per-cartridge sections the build wrote. Written only when there is more
# than one section, so a single-cartridge release reads the same as before.
assemble_notes() {
    local notes="${OUT}/RELEASE-NOTES.md"
    local slug count=0
    while IFS= read -r slug; do
        [ -n "${slug}" ] || continue
        count=$((count + 1))
    done < "${OUT}/.tags"

    {
        echo "# Super Dodge Ball Recomp ${VERSION}"
        echo
        if [ "${count}" -gt 1 ]; then
            echo "One release, **both cartridges** — the USA original and the Japanese"
            echo "Nekketsu Koukou Dodgeball-bu — for Windows and Linux. They are the same"
            echo "game and a player may own either, so every file is here: take the ones"
            echo "that match the cartridge you own."
            echo
            echo "Each build verifies **its own** cartridge against a checksum compiled"
            echo "into the binary; a USA archive refuses the Japanese ROM, and the other"
            echo "way round."
            echo
            echo "Both cartridges are confirmed **fully playable** and have been"
            echo "**beaten numerous times** — start to finish on the USA original"
            echo "and on the Japanese Nekketsu Koukou Dodgeball-bu."
        else
            echo "Cycle-accurate recompilation of one cartridge for Windows and Linux."
            echo "**No ROM is included** — the launcher asks for your own copy at first launch."
        fi
        echo
        while IFS= read -r slug; do
            [ -n "${slug}" ] || continue
            cat "${OUT}/.notes-${slug}.md"
            echo
        done < "${OUT}/.tags"
    } > "${notes}"
    info "wrote ${notes}"
}

# ============================================================== the preflight
say "Preflight"

command -v git >/dev/null 2>&1 || die "git is not installed"
command -v cmake >/dev/null 2>&1 || die "cmake is not installed"

if [ -z "${VERSION}" ]; then
    [ -f "${ROOT}/VERSION" ] || die "no VERSION file at the repository root"
    VERSION="$(head -n 1 "${ROOT}/VERSION" | tr -d '[:space:]')"
fi
[ -n "${VERSION}" ] || die "the version is empty"
if [ -z "${TAG}" ]; then TAG="v${VERSION}"; fi
info "version  ${VERSION}"
info "release  ${TAG}  (one release, ${#CARTRIDGE_LIST[@]} cartridge(s))"
info "cartridges ${CARTRIDGE_LIST[*]}"

# The tree must be clean, and must stay clean. The build bakes the commit
# into the binary, and a dirty tree means the binary is not the commit.
if [ -n "$(git status --porcelain)" ]; then
    if [ "${ALLOW_DIRTY}" != "1" ]; then
        echo "error: the working tree has changes." >&2
        git status --short >&2
        echo "       A release must be built from a clean tree: the build bakes" >&2
        echo "       the commit into the binary, and an artifact built from a" >&2
        echo "       dirty tree names a commit that is not what you shipped." >&2
        echo "       Commit or stash first, or pass --allow-dirty to build" >&2
        echo "       anyway (the publish step refuses a dirty tree either way)." >&2
        exit 2
    fi
    printf '\n\033[1m!! the working tree has changes\033[0m\n'
    git status --short | sed 's/^/   /'
    echo "   Building anyway (--allow-dirty). The artifacts will name a commit"
    echo "   they do not match, and publishing will be refused."
fi
HEAD_SHA="$(git rev-parse HEAD)"
HEAD_SHORT="$(git rev-parse --short HEAD)"
# The tree's state is RECORDED, not required to be clean: what matters is
# that it does not CHANGE while the build runs, because then the artifacts
# are not what was built. (Being clean is the publish step's requirement.)
TREE_BEFORE="$(git status --porcelain)"
info "commit   ${HEAD_SHORT}"

command -v x86_64-w64-mingw32-g++ >/dev/null 2>&1 || die "no mingw-w64 cross compiler.
       sudo apt install g++-mingw-w64-x86-64
       The Windows build is cross-compiled from here; there is no other route."

# Wine, for the Windows build's gates. Checked here rather than left to the
# gate, so a missing loader is a preflight message and not a failure
# fifteen minutes into the build.
if [ "${DO_GATE}" = "1" ]; then
    WINE_FOUND=""
    for candidate in /usr/lib/wine/wine64 "$(command -v wine64 || true)" "$(command -v wine || true)"; do
        if [ -n "${candidate}" ] && [ -x "${candidate}" ]; then WINE_FOUND="${candidate}"; break; fi
    done
    if [ -z "${WINE_FOUND}" ]; then
        die "no wine: the Windows build's gates run the executable under it.
       sudo apt install wine wine64
       (wine64 is not optional -- 'wine' alone installs only the 32-bit
       loader, and it answers a 64-bit executable with \"Bad EXE format\")
       Or skip the gate:  --skip-gate"
    fi
    info "wine     ${WINE_FOUND}"
fi

if [ "${PUBLISH}" = "1" ]; then
    command -v gh >/dev/null 2>&1 || die "gh is not installed (needed to publish)"
    gh auth status >/dev/null 2>&1 || die "gh is not authenticated. Run: gh auth login"
fi

# flatpak-builder, as a program or as the Builder flatpak. An ARRAY, not a
# string: a string is split on whitespace, which is fine for a bare command
# but breaks the moment one of the words is a path with a space in it.
FLATPAK_BUILDER=()
if [ "${DO_FLATPAK}" = "1" ]; then
    if command -v flatpak-builder >/dev/null 2>&1; then
        FLATPAK_BUILDER=(flatpak-builder)
    elif flatpak list --user 2>/dev/null | grep -q "org.flatpak.Builder"; then
        # The Builder flatpak's command IS flatpak-builder, so the arguments
        # pass straight through -- do not put another "flatpak-builder" in
        # front of them, or it becomes a stray positional argument and
        # flatpak-builder reads the build directory as the manifest.
        FLATPAK_BUILDER=(flatpak run org.flatpak.Builder)
    else
        die "no flatpak-builder, and the Builder flatpak is not installed.
       Either:  sudo apt install flatpak-builder
       Or:      flatpak install --user flathub org.flatpak.Builder
       Or skip the Flatpak:  --skip-flatpak"
    fi
    info "flatpak  ${FLATPAK_BUILDER[*]}"
fi

# =================================================================== the build
# Every cartridge gets its own build tree (build-release/ and build-release-jp/
# never share one: generated code is per (ROM, config) revision) and its own
# archives, named with the cartridge in them. The toolchain preflight above
# and the tree/HEAD checks below run once; the ROM check, the build, the gate,
# the AppImage, the Flatpak and the packaging run per cartridge.
: > "${OUT}/.tags"
for car in "${CARTRIDGE_LIST[@]}"; do
    build_one "${car}"
done

# ================================================================== the verify
say "Verifying"
[ "${HEAD_SHA}" = "$(git rev-parse HEAD)" ] || die "HEAD moved during the build -- the artifacts are not this commit"
# The tree must be the SAME as it was when the build started. It does not
# have to be clean -- the publish step requires that -- but if it changed,
# what was built is not what is on disk now.
TREE_AFTER="$(git status --porcelain)"
[ "${TREE_BEFORE}" = "${TREE_AFTER}" ] || die "the working tree changed during the build -- the artifacts are not this commit"

# Every artifact, in the order the cartridges were built. Derived from the
# slugs file rather than hardcoded, so --cartridge usa does not demand a JP
# tarball. Each line is one slug, which is what the archive names carry.
ARTIFACTS=()
while IFS= read -r slug; do
    [ -n "${slug}" ] || continue
    ARTIFACTS+=(
        "${OUT}/${slug}-${VERSION}-linux-x86_64.tar.gz"
        "${OUT}/${slug}-${VERSION}-linux-x86_64.AppImage"
        "${OUT}/${slug}-${VERSION}-windows-x64.zip"
    )
    if [ "${DO_FLATPAK}" = "1" ]; then
        ARTIFACTS+=("${OUT}/${slug}-${VERSION}.flatpak")
    fi
done < "${OUT}/.tags"
for artifact in "${ARTIFACTS[@]}"; do
    [ -f "${artifact}" ] || die "missing artifact: ${artifact}"
    info "$(basename "${artifact}")  $(du -h "${artifact}" | cut -f1)"
done

# The archives must not carry a ROM. package.py refuses to write one for
# the tarball and the ZIP; the AppImage and the Flatpak are assembled by
# other scripts, so they are checked here, by looking inside them.
EXTRACT="$(mktemp -d)"
trap 'rm -rf "${EXTRACT}"' EXIT
for artifact in "${ARTIFACTS[@]}"; do
    listing=""
    case "${artifact}" in
        *.tar.gz)
            listing="$(tar tzf "${artifact}")" ;;
        *.zip)
            listing="$(unzip -Z1 "${artifact}")" ;;
        *.AppImage)
            # --appimage-extract reads the payload without FUSE, so this
            # works on a machine with no FUSE (and on a CI runner).
            (cd "${EXTRACT}" && "${artifact}" --appimage-extract >/dev/null 2>&1) \
                || die "could not read the AppImage's payload"
            listing="$(cd "${EXTRACT}" && find . -type f)" ;;
        *.flatpak)
            # The bundle is made from the repository, and the repository is
            # made from these files, so this is the payload's content.
            [ -d "${ROOT}/tmp/flatpak-build/files" ] \
                || die "the Flatpak's payload directory is missing; the check would measure nothing"
            listing="$(cd "${ROOT}/tmp/flatpak-build/files" && find . -type f)" ;;
        *)
            continue ;;
    esac
    # A check that read nothing is not a check that passed.
    [ -n "${listing}" ] \
        || die "could not list $(basename "${artifact}"); the ROM check would measure nothing"
    if echo "${listing}" | grep -qiE '\.(nes|fds|gb|gbc|smc|sfc)$'; then
        die "$(basename "${artifact}") contains a ROM"
    fi
done
info "no ROM in any of the ${#ARTIFACTS[@]} artifacts"

# ================================================================== the notes
# ONE notes file for the release, assembled from the per-cartridge sections
# build_one wrote. Both cartridges ship on the same release, so a player reads
# one page and one download table.
say "Release notes"
assemble_notes
NOTES="${OUT}/RELEASE-NOTES.md"
[ -f "${NOTES}" ] || die "no release notes at ${NOTES}"
cat "${NOTES}"

# ================================================================== the publish
if [ "${PUBLISH}" != "1" ]; then
    say "Built and verified. Not published."
    echo "   Publish it with:"
    echo "     tools/release/release.sh --publish"
    echo
    echo "   Or, if you want to look at the notes first:"
    echo "     less ${NOTES}"
    exit 0
fi

say "Publishing"
# The clean-tree rule, enforced again at the last moment: whatever the
# preflight let through, a release is not made from a tree that is not the
# commit being tagged.
if [ -n "$(git status --porcelain)" ]; then
    die "the working tree has changes; a release is not published from one.
       The artifacts name a commit they do not match."
fi
[ -f "${NOTES}" ] || die "no release notes (${NOTES})"
for artifact in "${ARTIFACTS[@]}"; do
    [ -f "${artifact}" ] || die "missing asset: ${artifact}"
done

# One tag, one release, every artifact -- one per cartridge. The title names
# both cartridges when both are shipped, so the page says what is on it.
TITLE="Super Dodge Ball Recomp ${VERSION}"
if [ "${#CARTRIDGE_LIST[@]}" -gt 1 ]; then
    TITLE="${TITLE} (USA + Japan)"
fi

if ! git rev-parse -q --verify "refs/tags/${TAG}" >/dev/null 2>&1; then
    git tag -a "${TAG}" -m "${TITLE}"
    git push origin "${TAG}"
    info "tagged and pushed ${TAG}"
else
    info "${TAG} already exists"
fi

if gh release view "${TAG}" >/dev/null 2>&1; then
    # The release exists: replace its assets and its notes rather than
    # deleting the release, which would take its URL and its discussion
    # with it.
    gh release upload "${TAG}" "${ARTIFACTS[@]}" --clobber
    gh release edit "${TAG}" --title "${TITLE}" --notes-file "${NOTES}"
    info "replaced the assets on the existing release ${TAG}"
else
    gh release create "${TAG}" "${ARTIFACTS[@]}" \
        --title "${TITLE}" --notes-file "${NOTES}"
    info "created the release ${TAG}"
fi

say "Published"
gh release view "${TAG}" --json name,tagName,url,assets \
    --jq '"  \(.tagName)  \(.name)\n  \(.url)\n" + (.assets[] | "  \(.name)  \(.size) bytes")'
