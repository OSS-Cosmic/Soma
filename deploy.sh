#!/usr/bin/env bash
# Stage a runnable game directory next to the built executable.
#
# Copies the installed SOMA assets into build-premake/soma/<Config>/ and brings in the SOMA delta
# overlay in deltas/ (.map_delta / .ent_delta / .hps_patch patches plus Redux-only assets) in one of
# two ways:
#
#   copy   The overlay is copied as-is. The engine applies the deltas to the
#          retail .map/.ent/.hps files at load time; the retail files stay pristine.
#   merge  The deltas are baked into the deployed .map/.ent/.hps files with
#          scripts/mapdelta.py (originals stashed as <file>.mapdelta-orig) and
#          only the non-delta overlay files are copied, so the output runs
#          without delta support.
#
# Examples:
#   ./deploy.sh --game-dir "$HOME/GOG Games/SOMA/game"
#   ./deploy.sh --resources merge
#   ./deploy.sh --config debug --no-game-assets     # refresh the Redux resources only
#
# Options:
#   --game-dir <path>        Installed SOMA game data dir (the one holding
#                            resources.cfg). Falls back to $SOMA_GAME_DIRECTORY
#                            and then "$HOME/GOG Games/SOMA/game"
#   --config <c>             release | debug | all (default: all that exist)
#   --resources <mode>       copy | merge | none (default copy)
#   --no-game-assets         Skip copying the game install
#   --output <dir>           Parent of the <Config> dirs (default build-premake/soma)
#   --overlay <dir>          Delta overlay to deploy (default deltas)
#
# Files the Redux step placed are listed in <Config>/.redux_overlay_manifest.
# A listed file that the current run no longer places is removed, so deleted
# assets, or delta files left behind when switching copy -> merge, do not linger.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
EDITOR_RESOURCES="$ROOT/HPL2/tools/resources"
MAPDELTA="$ROOT/scripts/mapdelta.py"
MANIFEST_NAME=".redux_overlay_manifest"
BACKUP_SUFFIX=".mapdelta-orig"

GAME_DIR=""
CONFIG="all"
RESOURCES=""
GAME_ASSETS=1
PRODUCT="soma"
OUTPUT=""
OVERLAY=""
while [[ $# -gt 0 ]]; do
    case "$1" in
        --game-dir)        GAME_DIR="${2:-}"; shift 2 ;;
        --game-dir=*)      GAME_DIR="${1#--game-dir=}"; shift ;;
        --config)          CONFIG="${2:-}"; shift 2 ;;
        --config=*)        CONFIG="${1#--config=}"; shift ;;
        --resources)       RESOURCES="${2:-}"; shift 2 ;;
        --resources=*)     RESOURCES="${1#--resources=}"; shift ;;
        --no-game-assets)  GAME_ASSETS=0; shift ;;
        --output)          OUTPUT="${2:-}"; shift 2 ;;
        --output=*)        OUTPUT="${1#--output=}"; shift ;;
        --overlay)         OVERLAY="${2:-}"; shift 2 ;;
        --overlay=*)       OVERLAY="${1#--overlay=}"; shift ;;
        -h|--help)         sed -n '2,27p' "$0"; exit 0 ;;
        *) echo "error: unknown argument '$1'" >&2; exit 1 ;;
    esac
done

if [[ -z "$OUTPUT" ]]; then
    OUTPUT="$ROOT/build-premake/$PRODUCT"
fi
if [[ -z "$OVERLAY" ]]; then
    OVERLAY="$ROOT/deltas"
fi

case "$CONFIG" in
    all)     CONFIGS=(Debug Release) ;;
    release) CONFIGS=(Release) ;;
    debug)   CONFIGS=(Debug) ;;
    *) echo "error: --config must be release, debug or all" >&2; exit 1 ;;
esac
RESOURCES="${RESOURCES:-copy}"
case "$RESOURCES" in
    copy|merge|none) ;;
    *) echo "error: --resources must be copy, merge or none" >&2; exit 1 ;;
esac

if [[ ! -d "$OVERLAY" ]]; then
    if [[ "$RESOURCES" != "none" ]]; then
        echo "error: overlay dir not found: $OVERLAY (use --resources none when no overlay is available)" >&2
        exit 1
    fi
    OVERLAY=""
fi

if [[ "$GAME_ASSETS" == 1 ]]; then
    GAME_DIR="${GAME_DIR:-${SOMA_GAME_DIRECTORY:-$HOME/GOG Games/SOMA/game}}"
    if [[ ! -d "$GAME_DIR" ]]; then
        echo "error: game dir not found: $GAME_DIR (pass --game-dir or set SOMA_GAME_DIRECTORY)" >&2
        exit 1
    fi
    GAME_DIR="$(realpath "$GAME_DIR")"
fi

is_delta() { [[ "$1" == *.map_delta || "$1" == *.ent_delta ]]; }

# Lexical absolute path that need not exist (GNU `realpath -m`; macOS ships
# BSD realpath without -m, so normalise portably).
normalize_path() {
    if realpath -m -- / >/dev/null 2>&1; then
        realpath -m -- "$1"
    else
        python3 -c 'import os, sys; print(os.path.abspath(sys.argv[1]))' "$1"
    fi
}

is_safe_destination() {
    local destination="$1" rel="$2" base candidate
    base="$(normalize_path "$destination")"
    candidate="$(normalize_path "$destination/$rel")"
    [[ "$candidate" == "$base"/* ]]
}

# Retail binaries, bundled libraries and bulky archives stay behind:
# Soma.bin.*/ModLauncher.bin.*, the macOS .app bundles, lib64/, the GOG
# metadata (goggame-* and the macOS install's Contents/), plus .rar, .pdf,
# .dll and .exe files. A Contents/ folder beside the built Soma would also make
# macOS treat the output folder as a bundle.
copy_game_assets() {
    local dest="$1"
    (cd "$GAME_DIR" && find . -type f \
        ! -path './Soma.bin.*' ! -path './ModLauncher.bin.*' ! -path './lib64/*' \
        ! -path './goggame-*' ! -path './__game/*' \
        ! -path './Contents/*' ! -path './*.app/*' \
        ! -name '*.rar' ! -name '*.pdf' ! -name '*.dll' ! -name '*.exe' \
        -print0) |
    while IFS= read -r -d '' rel; do
        mkdir -p "$dest/$(dirname "$rel")"
        # -p keeps shipped .msh caches from looking older than their .dae.
        cp -pf "$GAME_DIR/$rel" "$dest/$rel"
    done
}

# macOS: the game's FMOD Ex runtime, for SomaFmodHost. Its libraries are
# x86_64 only (the arm64 game cannot load them), so the helper loads them from
# libs/ under Rosetta. The macOS install keeps them in Soma.app; the copy above
# skips the bundle.
copy_fmod_libraries() {
    local dest="$1" frameworks="" lib
    [[ "$(uname -s)" == Darwin ]] || return 0
    for frameworks in "$GAME_DIR/Soma.app/Contents/Frameworks" "$GAME_DIR/../Soma.app/Contents/Frameworks" ""; do
        [[ -n "$frameworks" && -f "$frameworks/libfmodevent.dylib" ]] && break
    done
    if [[ -z "$frameworks" ]]; then
        echo "warning: no Soma.app/Contents/Frameworks/libfmodevent.dylib under $GAME_DIR; SOMA sound events will be silent" >&2
        return 0
    fi
    mkdir -p "$dest/libs"
    for lib in libfmodex.dylib libfmodevent.dylib; do
        cp -pf "$frameworks/$lib" "$dest/libs/$lib"
    done
    echo "    FMOD libraries from $frameworks -> $dest/libs"
    if ! /usr/bin/arch -x86_64 /usr/bin/true 2>/dev/null; then
        echo "warning: Rosetta 2 is not installed; SomaFmodHost (x86_64) cannot run and SOMA sound events will be silent." >&2
        echo "         Install it with: softwareupdate --install-rosetta --agree-to-license" >&2
    fi
}

# Put back every original an earlier merge stashed: merge re-bakes from them,
# and copy/none must not leave baked files under runtime deltas.
restore_merged_originals() {
    local dest="$1"
    (cd "$dest" && find . -type f -name "*$BACKUP_SUFFIX" -print0) |
    while IFS= read -r -d '' rel; do
        mv -f "$dest/$rel" "$dest/${rel%"$BACKUP_SUFFIX"}"
    done
}

deploy_resources() {
    local dest="$1" mode="$2"
    local manifest="$dest/$MANIFEST_NAME"
    local all placed=""
    if [[ -n "$OVERLAY" ]]; then
        all="$(cd "$OVERLAY" && find . -type f | sed 's#^\./##' | LC_ALL=C sort)"
    fi

    if [[ "$mode" != none ]]; then
        while IFS= read -r rel; do
            [[ -z "$rel" ]] && continue
            if [[ "$mode" == merge ]] && is_delta "$rel"; then
                continue
            fi
            placed+="$rel"$'\n'
        done <<<"$all"
    fi
    placed="$(printf '%s' "$placed" | LC_ALL=C sort)"

    # Remove what an earlier run placed and this one does not.
    if [[ -f "$manifest" ]]; then
        LC_ALL=C comm -23 <(LC_ALL=C sort "$manifest") <(printf '%s\n' "$placed") |
        while IFS= read -r rel; do
            [[ -z "$rel" ]] && continue
            is_safe_destination "$dest" "$rel" || {
                echo "error: manifest path escapes deployment directory: $rel" >&2
                exit 1
            }
            rm -f "$dest/$rel"
            echo "    removed $rel"
        done
    fi

    restore_merged_originals "$dest"
    if [[ "$mode" == merge ]]; then
        echo "    baking deltas into $dest"
        python3 "$MAPDELTA" apply "$dest" "$OVERLAY" --in-place --backup
    fi

    while IFS= read -r rel; do
        [[ -z "$rel" ]] && continue
        is_safe_destination "$dest" "$rel" || {
            echo "error: overlay path escapes deployment directory: $rel" >&2
            exit 1
        }
        mkdir -p "$dest/$(dirname "$rel")"
        cp -pf "$OVERLAY/$rel" "$dest/$rel"
    done <<<"$placed"

    if [[ -n "$placed" ]]; then
        printf '%s\n' "$placed" >"$manifest"
    else
        rm -f "$manifest"
    fi
}

deployed=0
for cfg in "${CONFIGS[@]}"; do
    dest="$OUTPUT/$cfg"
    if [[ ! -d "$dest" ]]; then
        [[ "$CONFIG" == all ]] && continue
        echo "error: $dest does not exist; build $cfg first" >&2
        exit 1
    fi
    if [[ "$GAME_ASSETS" == 1 ]]; then
        echo "==> Deploying game assets from $GAME_DIR to $dest"
        copy_game_assets "$dest"
        copy_fmod_libraries "$dest"
    fi
    # Editor/viewer runtime data wins over whatever the install carries.
    if [[ -d "$EDITOR_RESOURCES" ]]; then
        echo "==> Deploying editor resources to $dest"
        cp -R "$EDITOR_RESOURCES/." "$dest/"
    fi
    if [[ -n "$OVERLAY" ]]; then
        echo "==> $PRODUCT resources ($RESOURCES) -> $dest"
        deploy_resources "$dest" "$RESOURCES"
    else
        echo "==> $PRODUCT resources (none; overlay absent) -> $dest"
        deploy_resources "$dest" none
    fi
    deployed=1
done

if [[ "$deployed" == 0 ]]; then
    echo "error: no $OUTPUT/<Config> directory exists; build first" >&2
    exit 1
fi
