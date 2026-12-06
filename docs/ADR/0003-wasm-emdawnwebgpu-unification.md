# ADR 0003: WASM & Native WebGPU Unification via `emdawnwebgpu`

- **Status:** In Progress (`bgl::rhi` WebGPU backend ported and verified against `--use-port=emdawnwebgpu`)
- **Context:** Maintaining both `src/rhi/webgpu/` (`wgpu-native`) and `web/js/renderer.js` causes feature divergence and duplicated bugs.
- **Decision:** Converge on the C++23 RHI/GPU core compiled to native (`wgpu-native`) and WASM (`emdawnwebgpu`), replacing the standalone `wasm_bridge.cpp` stub once Emscripten ports for the scene/UI dependencies (`fastgltf`, `freetype`, `harfbuzz`, `ktx`) are wired into the CMake toolchain.
- **Current Progress:** `src/rhi/webgpu/` (`WebGpuCommon.hpp`, `WebGpuTypes.cpp`, `WebGpuBackend.cpp`, `WebGpuResources.cpp`, `WebGpuPipelines.cpp`, `WebGpuCommand.cpp`), `src/rhi/Backend.hpp`, `src/core/ThreadPool.*`, and `CMakeLists.txt` compile cleanly with `em++ -std=c++23 --use-port=emdawnwebgpu`, using `WGPUEmscriptenSurfaceSourceCanvasHTMLSelector` (`#canvas`) and `wgpuInstanceProcessEvents`.
- **Consequences:** Single RHI WebGPU surface/device/pipeline codebase shared across desktop and browser targets while `web/dist/bgl_engine.wasm` remains the zero-dependency CI/GitHub Pages artifact.
