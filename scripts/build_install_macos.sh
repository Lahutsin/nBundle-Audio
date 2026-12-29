#!/usr/bin/env bash
# nBundle-Audio — macOS Full Suite Build, Install & Validation Script (all 34 plugins)
# Usage:
#   ./scripts/build_install_macos.sh                  # Build Release AU+VST3 and install to ~/Library/Audio/Plug-Ins
#   ./scripts/build_install_macos.sh --system         # Install system-wide to /Library/Audio/Plug-Ins (uses sudo)
#   ./scripts/build_install_macos.sh --only nEQ nComp # Build & install selected plugins only
#   ./scripts/build_install_macos.sh --no-install     # Build only (skip copy to Plug-Ins)
#   ./scripts/build_install_macos.sh --auval          # Also run Apple auval on every installed AU
#   ./scripts/build_install_macos.sh --jobs 8         # Parallel build jobs (default: sysctl hw.ncpu)

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/.." && pwd)"

INSTALL_SYSTEM=0
DO_INSTALL=1
RUN_AUVAL=0
BUILD_TYPE="Release"
JOBS="$(sysctl -n hw.ncpu 2>/dev/null || echo 4)"
JUCE_DIR="${JUCE_SRC_DIR:-}"
ONLY_PLUGINS=()

while [[ $# -gt 0 ]]; do
  case "$1" in
    --system)     INSTALL_SYSTEM=1; shift ;;
    --no-install) DO_INSTALL=0; shift ;;
    --auval)      RUN_AUVAL=1; shift ;;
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
      sed -n '2,10p' "$0"
      exit 0
      ;;
    *)
      echo "Unknown option: $1" >&2
      exit 1
      ;;
  esac
done

# Auto-discover cached JUCE source tree so offline/fast builds reuse a single JUCE checkout
if [[ -z "${JUCE_DIR}" ]]; then
  for candidate in \
    "${ROOT_DIR}/nPhase/build/_deps/juce-src" \
    "${ROOT_DIR}/nSynth/JUCE/build/_deps/juce-src" \
    "${ROOT_DIR}/nComp/JUCE/build/_deps/juce-src" \
    "${ROOT_DIR}/.juce-cache"; do
    if [[ -f "${candidate}/CMakeLists.txt" ]]; then
      JUCE_DIR="${candidate}"
      break
    fi
  done
fi

if [[ "${INSTALL_SYSTEM}" -eq 1 ]]; then
  AU_DST="/Library/Audio/Plug-Ins/Components"
  VST3_DST="/Library/Audio/Plug-Ins/VST3"
  CLAP_DST="/Library/Audio/Plug-Ins/CLAP"
else
  AU_DST="${HOME}/Library/Audio/Plug-Ins/Components"
  VST3_DST="${HOME}/Library/Audio/Plug-Ins/VST3"
  CLAP_DST="${HOME}/Library/Audio/Plug-Ins/CLAP"
fi

# Discover all plugins (directories starting with 'n' containing CMakeLists.txt at root or JUCE/)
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
echo " nBundle-Audio macOS Build & Install"
echo " Plugins:    ${#PLUGINS[@]}"
echo " Build type: ${BUILD_TYPE} (jobs: ${JOBS})"
echo " JUCE cache: ${JUCE_DIR:-<will fetch once>}"
if [[ "${DO_INSTALL}" -eq 1 ]]; then
  echo " Install AU:   ${AU_DST}"
  echo " Install VST3: ${VST3_DST}"
fi
echo "============================================================"

if [[ "${DO_INSTALL}" -eq 1 ]]; then
  if [[ "${INSTALL_SYSTEM}" -eq 1 ]]; then
    sudo mkdir -p "${AU_DST}" "${VST3_DST}"
  else
    mkdir -p "${AU_DST}" "${VST3_DST}"
  fi
fi

BUILT_COUNT=0
FAILED=()

copy_bundle() {
  local src="$1"
  local dst_dir="$2"
  local base
  base="$(basename "${src}")"
  if [[ "${INSTALL_SYSTEM}" -eq 1 ]]; then
    sudo rm -rf "${dst_dir}/${base}"
    sudo cp -R "${src}" "${dst_dir}/${base}"
    sudo xattr -cr "${dst_dir}/${base}" 2>/dev/null || true
    sudo codesign --force --deep --sign - "${dst_dir}/${base}" >/dev/null 2>&1 || true
  else
    rm -rf "${dst_dir}/${base}"
    cp -R "${src}" "${dst_dir}/${base}"
    xattr -cr "${dst_dir}/${base}" 2>/dev/null || true
    codesign --force --deep --sign - "${dst_dir}/${base}" >/dev/null 2>&1 || true
  fi
}

for name in "${PLUGINS[@]}"; do
  if [[ -f "${ROOT_DIR}/${name}/CMakeLists.txt" ]]; then
    SRC_DIR="${ROOT_DIR}/${name}"
  else
    SRC_DIR="${ROOT_DIR}/${name}/JUCE"
  fi
  BUILD_DIR="${SRC_DIR}/build"

  echo ""
  echo ">>> [${name}] Configuring & building..."

  CMAKE_ARGS=(-S "${SRC_DIR}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE="${BUILD_TYPE}")
  if [[ -n "${JUCE_DIR}" && -f "${JUCE_DIR}/CMakeLists.txt" ]]; then
    CMAKE_ARGS+=(-DFETCHCONTENT_SOURCE_DIR_JUCE="${JUCE_DIR}")
  fi

  if ! cmake "${CMAKE_ARGS[@]}"; then
    echo "!!! [${name}] CMake configure FAILED" >&2
    FAILED+=("${name}")
    continue
  fi

  # Capture first fetched JUCE directory for all subsequent plugins
  if [[ -z "${JUCE_DIR}" && -f "${BUILD_DIR}/_deps/juce-src/CMakeLists.txt" ]]; then
    JUCE_DIR="${BUILD_DIR}/_deps/juce-src"
  fi

  if ! cmake --build "${BUILD_DIR}" --config "${BUILD_TYPE}" -j "${JOBS}"; then
    echo "!!! [${name}] Build FAILED" >&2
    FAILED+=("${name}")
    continue
  fi

  if [[ "${DO_INSTALL}" -eq 1 ]]; then
    while IFS= read -r -d '' comp; do
      copy_bundle "${comp}" "${AU_DST}"
      echo "    Installed AU:   $(basename "${comp}")"
    done < <(find "${BUILD_DIR}" -path "*_artefacts/${BUILD_TYPE}/AU/*.component" -maxdepth 4 -print0)

    while IFS= read -r -d '' vst3; do
      copy_bundle "${vst3}" "${VST3_DST}"
      echo "    Installed VST3: $(basename "${vst3}")"
    done < <(find "${BUILD_DIR}" -path "*_artefacts/${BUILD_TYPE}/VST3/*.vst3" -maxdepth 4 -print0)

    while IFS= read -r -d '' clap; do
      if [[ "${INSTALL_SYSTEM}" -eq 1 ]]; then sudo mkdir -p "${CLAP_DST}"; else mkdir -p "${CLAP_DST}"; fi
      copy_bundle "${clap}" "${CLAP_DST}"
      echo "    Installed CLAP: $(basename "${clap}")"
    done < <(find "${BUILD_DIR}" -path "*_artefacts/${BUILD_TYPE}/CLAP/*.clap" -maxdepth 4 -print0)
  fi

  BUILT_COUNT=$((BUILT_COUNT + 1))
done

if [[ "${DO_INSTALL}" -eq 1 ]]; then
  # Refresh macOS Audio Unit component cache
  killall -9 AudioComponentRegistrar 2>/dev/null || true
fi

if [[ "${RUN_AUVAL}" -eq 1 && "${DO_INSTALL}" -eq 1 ]]; then
  echo ""
  echo ">>> Running Apple auval on installed nBundle Audio units..."
  for name in "${PLUGINS[@]}"; do
    cm="${ROOT_DIR}/${name}/CMakeLists.txt"
    [[ -f "${cm}" ]] || cm="${ROOT_DIR}/${name}/JUCE/CMakeLists.txt"
    mf="$(grep -m1 'PLUGIN_MANUFACTURER_CODE' "${cm}" | awk '{print $2}' | tr -d '")')"
    pc="$(grep -m1 'PLUGIN_CODE' "${cm}" | awk '{print $2}' | tr -d '")')"
    au_type="aufx"
    if grep -q 'kAudioUnitType_MusicDevice' "${cm}"; then
      au_type="aumu"
    elif grep -q 'kAudioUnitType_MusicEffect' "${cm}"; then
      au_type="aumf"
    fi
    if [[ -n "${mf}" && -n "${pc}" ]]; then
      echo "    auval -v ${au_type} ${pc} ${mf} (${name})"
      if ! auval -v "${au_type}" "${pc}" "${mf}" >/dev/null 2>&1; then
        echo "!!! auval FAILED for ${name} (${au_type} ${pc} ${mf})" >&2
        FAILED+=("${name}:auval")
      fi
    fi
  done
fi

echo ""
echo "============================================================"
echo " macOS Summary: ${BUILT_COUNT}/${#PLUGINS[@]} built"
if [[ ${#FAILED[@]} -gt 0 ]]; then
  echo " Failures: ${FAILED[*]}"
  exit 1
fi
echo " All plugins succeeded!"
echo "============================================================"
