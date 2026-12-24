#!/usr/bin/env bash
# nBundle-Audio — Linux Full Suite Build & Install Script (all 31 plugins: VST3 + optional CLAP)
# Requirements (Ubuntu/Debian):
#   sudo apt install build-essential cmake ninja-build pkg-config git \
#     libasound2-dev libfreetype6-dev libfontconfig1-dev libx11-dev libxrandr-dev \
#     libxinerama-dev libxcursor-dev libxcomposite-dev libgl1-mesa-dev libcurl4-openssl-dev
#
# Usage:
#   ./scripts/build_install_linux.sh                  # Build Release VST3 (+CLAP) and install to ~/.vst3 (~/.clap)
#   ./scripts/build_install_linux.sh --system         # Install system-wide to /usr/local/lib/vst3 (uses sudo)
#   ./scripts/build_install_linux.sh --only nEQ nComp # Build & install selected plugins only
#   ./scripts/build_install_linux.sh --no-install     # Build only (skip copy)
#   ./scripts/build_install_linux.sh --jobs 8         # Parallel build jobs (default: nproc)

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

INSTALL_SYSTEM=0
DO_INSTALL=1
BUILD_TYPE="Release"
JOBS="$(nproc 2>/dev/null || echo 4)"
JUCE_DIR="${JUCE_SRC_DIR:-}"
ONLY_PLUGINS=()

while [[ $# -gt 0 ]]; do
  case "$1" in
    --system)     INSTALL_SYSTEM=1; shift ;;
    --no-install) DO_INSTALL=0; shift ;;
    --debug)      BUILD_TYPE="Debug"; shift ;;
    --jobs|-j)    JOBS="$2"; shift 2 ;;
    --juce-dir)   JUCE_DIR="$2"; shift 2 ;;
    --only)
      shift
      while [[ $# -gt 0 && "$1" != --* ]]; do
        ONLY_PLUGINS+=("$1")
        shift
      done
      ;;
    --help|-h)
      sed -n '2,14p' "$0"
      exit 0
      ;;
    *)
      echo "Unknown option: $1" >&2
      exit 1
      ;;
  esac
done

# Auto-discover cached JUCE checkout to avoid re-cloning 31 times
if [[ -z "${JUCE_DIR}" ]]; then
  for candidate in \
    "${ROOT_DIR}/nPhase/build/_deps/juce-src" \
    "${ROOT_DIR}/nSynth/JUCE/build/_deps/juce-src" \
    "${ROOT_DIR}/.juce-cache"; do
    if [[ -f "${candidate}/CMakeLists.txt" ]]; then
      JUCE_DIR="${candidate}"
      break
    fi
  done
fi

if [[ "${INSTALL_SYSTEM}" -eq 1 ]]; then
  VST3_DST="/usr/local/lib/vst3"
  CLAP_DST="/usr/local/lib/clap"
else
  VST3_DST="${HOME}/.vst3"
  CLAP_DST="${HOME}/.clap"
fi

# Prefer Ninja when available for much faster Linux builds
GENERATOR_ARGS=()
if command -v ninja >/dev/null 2>&1; then
  GENERATOR_ARGS=(-G Ninja)
fi

PLUGINS=()
for d in "${ROOT_DIR}"/n*; do
  [[ -d "${d}" ]] || continue
  name="$(basename "${d}")"
  if [[ -f "${d}/CMakeLists.txt" || -f "${d}/JUCE/CMakeLists.txt" ]]; then
    if [[ ${#ONLY_PLUGINS[@]} -gt 0 ]]; then
      matched=0
      for want in "${ONLY_PLUGINS[@]}"; do
        [[ "${want}" == "${name}" ]] && matched=1 && break
      done
      [[ "${matched}" -eq 1 ]] || continue
    fi
    PLUGINS+=("${name}")
  fi
done

if [[ ${#PLUGINS[@]} -eq 0 ]]; then
  echo "No matching plugins found in ${ROOT_DIR}." >&2
  exit 1
fi

echo "============================================================"
echo " nBundle-Audio Linux Build & Install"
echo " Plugins:      ${#PLUGINS[@]}"
echo " Build type:   ${BUILD_TYPE} (jobs: ${JOBS})"
echo " JUCE cache:   ${JUCE_DIR:-<will fetch once>}"
if [[ "${DO_INSTALL}" -eq 1 ]]; then
  echo " Install VST3: ${VST3_DST}"
  echo " Install CLAP: ${CLAP_DST} (if built)"
fi
echo "============================================================"

if [[ "${DO_INSTALL}" -eq 1 ]]; then
  if [[ "${INSTALL_SYSTEM}" -eq 1 ]]; then
    sudo mkdir -p "${VST3_DST}"
  else
    mkdir -p "${VST3_DST}"
  fi
fi

BUILT_COUNT=0
FAILED=()

copy_plugin() {
  local src="$1"
  local dst_dir="$2"
  local base
  base="$(basename "${src}")"
  if [[ "${INSTALL_SYSTEM}" -eq 1 ]]; then
    sudo mkdir -p "${dst_dir}"
    sudo rm -rf "${dst_dir}/${base}"
    sudo cp -r "${src}" "${dst_dir}/${base}"
  else
    mkdir -p "${dst_dir}"
    rm -rf "${dst_dir}/${base}"
    cp -r "${src}" "${dst_dir}/${base}"
  fi
}

for name in "${PLUGINS[@]}"; do
  if [[ -f "${ROOT_DIR}/${name}/CMakeLists.txt" ]]; then
    SRC_DIR="${ROOT_DIR}/${name}"
  else
    SRC_DIR="${ROOT_DIR}/${name}/JUCE"
  fi
  BUILD_DIR="${SRC_DIR}/build-linux"

  echo ""
  echo ">>> [${name}] Configuring & building..."

  CMAKE_ARGS=("${GENERATOR_ARGS[@]}" -S "${SRC_DIR}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE="${BUILD_TYPE}")
  if [[ -n "${JUCE_DIR}" && -f "${JUCE_DIR}/CMakeLists.txt" ]]; then
    CMAKE_ARGS+=(-DFETCHCONTENT_SOURCE_DIR_JUCE="${JUCE_DIR}")
  fi

  if ! cmake "${CMAKE_ARGS[@]}"; then
    echo "!!! [${name}] CMake configure FAILED" >&2
    FAILED+=("${name}")
    continue
  fi

  if [[ -z "${JUCE_DIR}" && -f "${BUILD_DIR}/_deps/juce-src/CMakeLists.txt" ]]; then
    JUCE_DIR="${BUILD_DIR}/_deps/juce-src"
  fi

  if ! cmake --build "${BUILD_DIR}" --config "${BUILD_TYPE}" -j "${JOBS}"; then
    echo "!!! [${name}] Build FAILED" >&2
    FAILED+=("${name}")
    continue
  fi

  if [[ "${DO_INSTALL}" -eq 1 ]]; then
    while IFS= read -r -d '' vst3; do
      copy_plugin "${vst3}" "${VST3_DST}"
      echo "    Installed VST3: $(basename "${vst3}")"
    done < <(find "${BUILD_DIR}" -path "*_artefacts/${BUILD_TYPE}/VST3/*.vst3" -maxdepth 4 -print0)

    while IFS= read -r -d '' clap; do
      copy_plugin "${clap}" "${CLAP_DST}"
      echo "    Installed CLAP: $(basename "${clap}")"
    done < <(find "${BUILD_DIR}" -path "*_artefacts/${BUILD_TYPE}/CLAP/*.clap" -maxdepth 4 -print0)
  fi

  BUILT_COUNT=$((BUILT_COUNT + 1))
done

echo ""
echo "============================================================"
echo " Linux Summary: ${BUILT_COUNT}/${#PLUGINS[@]} built"
if [[ ${#FAILED[@]} -gt 0 ]]; then
  echo " Failures: ${FAILED[*]}"
  exit 1
fi
echo " All plugins succeeded!"
echo "============================================================"
