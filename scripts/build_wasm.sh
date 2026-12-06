#!/usr/bin/env bash
# Builds standalone freestanding WebAssembly module web/dist/bgl_engine.wasm from src/wasm/wasm_bridge.cpp.
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
cd "${REPO_ROOT}"

if ! command -v em++ >/dev/null 2>&1 && [[ -f "/opt/emsdk/emsdk_env.sh" ]]; then
  # shellcheck disable=SC1091
  source "/opt/emsdk/emsdk_env.sh" >/dev/null 2>&1 || true
fi

if ! command -v em++ >/dev/null 2>&1; then
  echo "Error: em++ (Emscripten SDK) not found in PATH or /opt/emsdk." >&2
  exit 1
fi

WASM_LD_BIN="$(command -v wasm-ld || true)"
if [[ -z "${WASM_LD_BIN}" && -x "/opt/emsdk/upstream/bin/wasm-ld" ]]; then
  WASM_LD_BIN="/opt/emsdk/upstream/bin/wasm-ld"
fi
if [[ -z "${WASM_LD_BIN}" ]]; then
  echo "Error: wasm-ld not found." >&2
  exit 1
fi

OUT_WASM="${1:-web/dist/bgl_engine.wasm}"
OBJ_FILE="$(mktemp /tmp/wasm_bridge.XXXXXX.o)"
trap 'rm -f "${OBJ_FILE}"' EXIT

mkdir -p "$(dirname "${OUT_WASM}")"

em++ -O3 -std=c++23 -Wall -Wextra -Werror -fno-exceptions -fno-rtti -ffreestanding \
  -Isrc -c src/wasm/wasm_bridge.cpp -o "${OBJ_FILE}"

"${WASM_LD_BIN}" --no-entry --strip-debug --stack-first --import-memory \
  --initial-memory=16777216 --max-memory=67108864 -z stack-size=65536 \
  --export=malloc --export=free \
  --export=bgl_init --export=bgl_resize --export=bgl_reset_scene --export=bgl_set_scene_bounds --export=bgl_load_file_buffer \
  --export=bgl_select_node --export=bgl_clear_selection --export=bgl_get_selected_node --export=bgl_pick_node \
  --export=bgl_get_camera_count --export=bgl_get_active_camera --export=bgl_select_camera \
  --export=bgl_set_animation --export=bgl_set_animation_playing --export=bgl_set_show_bbox \
  --export=bgl_toggle_bbox --export=bgl_toggle_quadtree --export=bgl_toggle_skybox \
  --export=bgl_toggle_debug_overlay --export=bgl_toggle_bump --export=bgl_toggle_mipmaps \
  --export=bgl_toggle_shadows --export=bgl_toggle_reflections --export=bgl_toggle_ao \
  --export=bgl_toggle_pom --export=bgl_toggle_lens_flare --export=bgl_toggle_ssao \
  --export=bgl_toggle_bloom --export=bgl_toggle_occlusion --export=bgl_toggle_camera_mode \
  --export=bgl_toggle_turntable --export=bgl_toggle_day_night_cycle \
  --export=bgl_toggle_lod --export=bgl_toggle_auto_lod --export=bgl_get_state_flags \
  --export=bgl_set_ssao_intensity --export=bgl_set_bloom_intensity --export=bgl_set_ao_intensity \
  --export=bgl_set_bump_scale --export=bgl_set_parallax_scale --export=bgl_set_lens_flare_intensity \
  --export=bgl_set_weather_mode --export=bgl_set_weather_intensity --export=bgl_set_wind_strength \
  --export=bgl_set_turntable_speed --export=bgl_set_time_of_day --export=bgl_set_day_night_speed \
  --export=bgl_set_lod_bias --export=bgl_set_debug_view \
  --export=bgl_camera_focus_selection --export=bgl_camera_frame_all --export=bgl_camera_set \
  --export=bgl_get_camera_yaw --export=bgl_get_camera_pitch --export=bgl_get_camera_distance \
  --export=bgl_camera_save_bookmark --export=bgl_camera_restore_bookmark \
  --export=bgl_camera_move --export=bgl_camera_zoom --export=bgl_camera_orbit --export=bgl_camera_pan \
  --export=bgl_gamepad_state \
  "${OBJ_FILE}" -o "${OUT_WASM}"

if command -v node >/dev/null 2>&1; then
  node -e "const fs = require('fs'); const m = new WebAssembly.Module(fs.readFileSync('${OUT_WASM}')); const imp = WebAssembly.Module.imports(m); if (imp.length !== 1 || imp[0].module !== 'env' || imp[0].name !== 'memory') throw new Error('Unexpected WASM imports: ' + JSON.stringify(imp));"
fi

echo "Built ${OUT_WASM} ($(wc -c < "${OUT_WASM}") bytes)"
