# ADR 0003: WASM & Native WebGPU Unification via `emdawnwebgpu`

- **Status:** Proposed
- **Context:** Maintaining both `src/rhi/webgpu/` (`wgpu-native`) and `web/js/renderer.js` causes feature divergence and duplicated bugs.
- **Decision:** Converge on the C++23 RHI/GPU core compiled to native (`wgpu-native`) and WASM (`emdawnwebgpu`), replacing the standalone `wasm_bridge.cpp` stub.
- **Consequences:** Single PBR/PostProcess/Shader codebase across desktop and browser.
