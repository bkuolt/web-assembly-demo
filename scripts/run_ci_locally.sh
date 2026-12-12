#!/usr/bin/env bash
set -euo pipefail

MODE="full"
for arg in "$@"; do
  case "$arg" in
    --quick|--fast) MODE="quick" ;;
    --full) MODE="full" ;;
    *)
      echo "Usage: $0 [--quick|--full]" >&2
      exit 1
      ;;
  esac
done

echo "================================================================================"
echo "[Local CI Runner] Starting bgl-Engine CI Pipeline (mode: ${MODE})"
echo "================================================================================"

BUILD_DIR="build/Release"
LOCK_ARG=""
if [[ -f "conan.lock" ]]; then
  LOCK_ARG="--lockfile=conan.lock"
fi

# Step 1: Code Formatting, Static Analysis & Web Script Validation
echo "[Step 1/7] Checking C++23 formatting, clang-tidy, and web client scripts..."
if command -v python3 >/dev/null 2>&1; then
  python3 scripts/check_layering.py
  python3 scripts/check_shader_sync.py
fi
if command -v clang-format >/dev/null 2>&1; then
  find src apps include samples tests \( -name "*.cpp" -o -name "*.hpp" \) -print0 | xargs -0 clang-format --dry-run -Werror
fi
if command -v clang-tidy >/dev/null 2>&1; then
  clang-tidy --config-file=.clang-tidy src/wasm/wasm_bridge.cpp -- -std=c++23 -Wall -Wextra -Isrc
fi
if command -v node >/dev/null 2>&1; then
  node --check scripts/compile_shaders_spirv.mjs
  for f in web/js/*.js web/app.js web/gltf_worker.js; do
    node --check "$f"
  done
  node tests/test_web_unit.js
  node tests/test_webgpu_path.js
fi

if [[ "${MODE}" == "quick" ]]; then
  echo "================================================================================"
  echo "[Local CI Runner] SUCCESS: Quick validation checks passed!"
  echo "================================================================================"
  exit 0
fi

# Step 2: Optional Emscripten WebAssembly Build (mirrors wasm-emscripten CI job)
echo "[Step 2/7] Building standalone WebAssembly module (if Emscripten SDK is available)..."
if ! command -v em++ >/dev/null 2>&1 && [[ -f "/opt/emsdk/emsdk_env.sh" ]]; then
  # shellcheck disable=SC1091
  source "/opt/emsdk/emsdk_env.sh" >/dev/null 2>&1 || true
fi
if command -v em++ >/dev/null 2>&1; then
  bash scripts/build_wasm.sh
  python3 scripts/package_web.py --output dist/bgl_web_app_minimal.zip
else
  echo "  [SKIP] em++ not found; skipping local WASM rebuild."
fi

# Step 3: Conan Dependency Resolution
echo "[Step 3/7] Resolving dependencies via Conan 2.x..."
conan install . -s build_type=Release --build=missing ${LOCK_ARG}

# Step 4: CMake Configuration
echo "[Step 4/7] Configuring CMake with Conan Toolchain..."
cmake -B "${BUILD_DIR}" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DCMAKE_CXX_SCAN_FOR_MODULES=OFF \
  -DCMAKE_TOOLCHAIN_FILE="${BUILD_DIR}/generators/conan_toolchain.cmake" \
  -DBGL_BUILD_TESTING=ON

if command -v clang-tidy >/dev/null 2>&1; then
  clang-tidy -p "${BUILD_DIR}" --config-file=.clang-tidy \
    src/core/Camera.cpp src/core/MemoryPool.cpp src/gpu/ShadowPass.cpp \
    src/rhi/Device.cpp src/rhi/vulkan/VulkanBackend.cpp src/rhi/webgpu/WebGpuBackend.cpp
fi

# Step 5: Compilation
echo "[Step 5/7] Building and staging native libraries and viewer..."
cmake --build "${BUILD_DIR}" -j"$(nproc)"
rm -rf build-native
cmake --install "${BUILD_DIR}" --prefix build-native
cp -f "${BUILD_DIR}/bgl_unit_tests" build-native/bin/
cp -f "${BUILD_DIR}"/sample_* build-native/bin/ 2>/dev/null || true
if [[ -f "assets/ToyCar.glb" ]]; then
  mkdir -p build-native/bin/assets
  cp -f assets/ToyCar.glb build-native/bin/assets/
fi

# Step 6: Unit Tests (GTest & Node WebGPU Suites)
echo "[Step 6/7] Running GTest and Web unit test suites..."
ctest --test-dir "${BUILD_DIR}" --output-on-failure -E BrowserE2ETest

# Step 7: Smoke Test (Vulkan Validation + WebGPU)
echo "[Step 7/7] Running native Vulkan validation & WebGPU smoke tests (headless CI mode)..."
timeout 20s ./"${BUILD_DIR}/bgl_viewer" --backend vulkan --validation --headless assets/ToyCar.glb
timeout 20s ./"${BUILD_DIR}/bgl_viewer" --backend webgpu --headless assets/ToyCar.glb

echo "================================================================================"
echo "[Local CI Runner] SUCCESS: All CI pipeline stages passed cleanly!"
echo "================================================================================"
