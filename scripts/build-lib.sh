#!/usr/bin/env bash
# SPDX-License-Identifier: BSD-3-Clause
#
# Build the shared libraries of clk_sim/ on Linux/macOS, also for Windows (MinGW-w64). In a shell of
# MSYS2 (UCRT64, CLANGARM64, ...) it builds the DLLs of that environment.
#
# Usage:
#   scripts/build-lib.sh                          # build every chip in drivers/ckc/
#   scripts/build-lib.sh --targets "<CHIP>"       # build a subset
#   scripts/build-lib.sh --build-type Debug       # override CMake build type
#   scripts/build-lib.sh --windows                # DLLs, into build/lib/windows/dist/
#   scripts/build-lib.sh --clean                  # remove build/lib/

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD="${ROOT}/build/lib"
DIST="${BUILD}/dist"

CMAKE="${CMAKE:-cmake}"
BUILD_TYPE="${BUILD_TYPE:-MinSizeRel}"
CHIPS="$(cd "${ROOT}/drivers/ckc" && for f in */include/ckc_node.h; do [ ! -f "$f" ] || echo "${f%%/*}"; done |
    tr '[:lower:]' '[:upper:]' | xargs)"
TARGETS="${TARGETS:-${CHIPS}}"
NPROC="${NPROC:-$(nproc 2>/dev/null || echo 4)}"
CMAKE_FLAGS="${CMAKE_FLAGS:-}"
WINDOWS=""

usage() {
    cat <<EOF
Usage: $(basename "$0") [options]

Options:
  --targets "<list>"     Space-separated chips (default: "${TARGETS}")
  --build-type <type>    CMake build type (default: "${BUILD_TYPE}")
  --windows              Build DLLs for 64-bit Windows (needs x86_64-w64-mingw32-gcc)
  --clean                Remove ${BUILD} and exit
  -h, --help             Show this help
EOF
}

while [ $# -gt 0 ]; do
    case "$1" in
        --targets)
            TARGETS="$2"
            shift 2
            ;;
        --build-type)
            BUILD_TYPE="$2"
            shift 2
            ;;
        --windows)
            WINDOWS=1
            shift
            ;;
        --clean)
            rm -rf "${BUILD}"
            exit 0
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            usage >&2
            exit 1
            ;;
    esac
done

if [ -n "${WINDOWS}" ]; then
    BUILD="${BUILD}/windows"
    DIST="${BUILD}/dist"
    CMAKE_FLAGS="${CMAKE_FLAGS} -DCMAKE_TOOLCHAIN_FILE=${ROOT}/cmake/mingw-w64.cmake"
fi

if [ -z "${TARGETS}" ]; then
    echo "There is no chip in drivers/ckc/" >&2
    exit 1
fi

rm -rf "${DIST}"
mkdir -p "${DIST}/include" "${DIST}/lib"
cp "${ROOT}/clk_sim/include/clk_sim.h" "${DIST}/include/"

for t in ${TARGETS}; do
    l="$(echo "${t}" | tr '[:upper:]' '[:lower:]')"
    # shellcheck disable=SC2086
    "${CMAKE}" ${CMAKE_FLAGS} \
        -DCLOCK_TARGET="${t}" \
        -DCLOCK_SHARED_LIB=ON \
        -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
        -S "${ROOT}" -B "${BUILD}/${t}"
    "${CMAKE}" --build "${BUILD}/${t}" --target "clk_sim_${l}" -j "${NPROC}"
    if [ -n "${WINDOWS}" ]; then
        cp "${BUILD}/${t}/lib/clk_sim_${l}.dll" "${DIST}/lib/"
    else
        case "${MSYSTEM:-}" in
            "") cp "${BUILD}/${t}/lib/libclk_sim_${l}.so" "${DIST}/lib/" ;;
            *) cp "${BUILD}/${t}/lib/clk_sim_${l}.dll" "${DIST}/lib/" ;;
        esac
    fi
done

ls -lh "${DIST}/include" "${DIST}/lib"
