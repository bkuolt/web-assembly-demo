# bgl-Engine AAA Feature Roadmap & Module Architecture Report

**Date:** 2026-12-12 | **Baseline:** `v1.6.0` (`bgl::rhi` Vulkan 1.3 & WebGPU, ES2022 Web Modules, `SceneTraversal`, `Owned*` RHI handles, `RenderTestHarness`, `WGSL_SHADER_CONTRACTS.md`, `ADR 0001..0003`)

This report outlines the **AAA Feature & Architecture Roadmap** across the full application (`bgl_viewer` and the browser WebGPU viewer) and every engine subsystem (`bgl_rhi`, `bgl_gpu`, `bgl_scene`, `bgl_ui`, `bgl_engine`, `bgl_audio`, `web/js` & `wasm`, and `tests` / `CI`). Each item defines the architectural goal, implementation strategy, and measurable acceptance criteria.

---

## 1. Application Layer (`apps/viewer/` & `web/`)

### 1.1 Live Material & Post-FX Inspector
- **Goal:** Real-time inspection and tuning of glTF PBR material properties (`baseColor`, `metallic`, `roughness`, `clearcoat`, `transmission`, `ior`, `sheen`) and post-processing controls (tonemapper: Khronos PBR Neutral / AgX / ACES, exposure, bloom threshold, vignette, film grain) directly inside the Studio UI.
- **Design:** Dirty-flag synchronization on 256-byte `MaterialUniforms` via `Device::WriteBuffer` without pipeline rebuilds, plus JSON preset export.
- **Acceptance Criteria:** UI parameter edits apply within 1 frame with zero pipeline stutter.

### 1.2 GPU Pass Profiler & Diagnostic Views
- **Goal:** Per-pass GPU frame timing (`ShadowPass`, `RT PrePass`, `OpaquePBR`, `GTAO`, `SSR`, `Bloom`, `Tonemap`, `UI`) alongside diagnostic render modes (`Lit`, `LOD Heatmap`, `World Normals`, `Metallic/Roughness/AO`, `UV Checker`, `Clay + Wireframe`, `Cel`).
- **Design:** Triple-buffered `rhi::QuerySet` timestamp ring (`ResolveQuerySet` -> non-blocking `MapReadAsync`) scaled by `timestampPeriodNs`.
- **Acceptance Criteria:** `< 0.1 ms` CPU overhead and zero main-thread stalls.

### 1.3 High-Resolution Offscreen Capture & Material Variants
- **Goal:** Deterministic 4K/8K supersampled offscreen captures, automated camera turntable presets, and `KHR_materials_variants` switching.
- **Design:** Offscreen `RGBA16Float` + post-process target path using `CopyTextureToBuffer` -> PNG/EXR export.

---

## 2. `bgl_rhi` Module (`src/rhi/`)

| Feature | Architectural Description | Priority |
| :--- | :--- | :---: |
| **Completed RHI Hardening** | 4-byte tail-safe `WriteBuffer`, automatic 256-byte row-pitch staging in `WriteTexture`, ref-counted `MapReadAsync` (`wgpuBufferAddRef`), validation-gated error scopes, `DepthClipControl` negotiation, `ClearBuffer`, and `Draw(Indexed)Indirect`. | Done |
| **Render Bundles (`WGPURenderBundle`)** | Record static opaque draw packets once into reusable `RenderBundle` handles and replay them in `O(1)` CPU time per frame. | High |
| **Async Timestamp & Occlusion Query Ring** | `QueryRing<N=3>` encapsulating `QuerySet` + `MapReadAsync` for non-blocking per-pass GPU timings and hardware occlusion queries. | High |
| **Subgroup Capability Negotiation** | Expose `DeviceCapabilities::supportsSubgroups` across `VulkanBackend` and `WebGpuBackend` for wave-accelerated light/tile culling. | Medium |

---

## 3. `bgl_gpu` Module (`src/gpu/` & `src/gpu/shaders/`)

### 3.1 4-Cascade Shadow Maps (Texel-Snapped CSM)
- **Motivation:** Single directional shadow maps lose near-field texel density across large scenes.
- **Design:** `Depth32Float` `2DArray` (4 cascades), practical logarithmic-uniform split (`lambda = 0.75`), light-space texel snapping, 10% cascade blend band, and 16-tap rotated Poisson PCF via `textureSampleCompareLevel`.

### 3.2 Temporal Anti-Aliasing (TAA) & Motion Vectors
- **Motivation:** Eliminate subpixel specular aliasing and geometric shimmering under camera/animation motion.
- **Design:** Halton(2,3) projection jitter, `RG16Float` unjittered motion vectors (`prevClip - currClip`), 3x3 velocity dilation, Catmull-Rom history sampling, and YCoCg variance clipping.

### 3.3 256-Bin Luminance Histogram Auto-Exposure
- **Design:** Two-dispatch compute histogram (`16x16` workgroup-shared `localHist[256]` -> `256x1x1` percentile average with exponential temporal adaptation `1 - exp(-dt * speed)`).

### 3.4 Roughness-Aware Hi-Z SSR & Ambient-Only GTAO
- **Design:** Hierarchical depth pyramid (`hiz_downsample.wgsl`), half-resolution screen-space GTAO modulating ambient IBL diffuse/specular terms, and Hi-Z raymarched screen-space reflections with binary refinement.

### 3.5 GPU-Driven Indirect Culling & Compute Skinning
- **Design:** `GpuCuller` clears atomic draw counters in-band via `CommandEncoder::ClearBuffer` and emits `DrawIndexedIndirectArgs` into `Storage | Indirect` buffers; compute skinning/morphing (`skin_morph.wgsl`) writes deformed vertices once per frame for reuse across Shadow, Opaque, and RT passes.

---

## 4. `bgl_scene` Module (`src/scene/`)

1. **Unified Iterative Traversal (`SceneTraversal.hpp` — Implemented):** Cycle-safe, depth-bounded iterative `TraverseNodeSubtree`, `TraverseSceneNodes`, `TraverseSceneNodesMutable`, and `TraverseSceneTransforms` eliminating recursive lambdas and `const_cast` across `src/gpu/`.
2. **Pure CPU Scene Decoupling (`GpuScene`):** Move GPU resource handles out of `scene::MeshPrimitive` into an index-addressed `gpu::GpuScene` cache so `bgl_scene` compiles and tests without RHI dependencies.
3. **Async KTX2 Streaming & Animation Blending:** Background BasisU mip transcoding on `ThreadPool` and cross-fade `AnimationClip` blending with optional Two-Bone IK hooks.

---

## 5. `bgl_ui` Module (`src/ui/`)

1. **Subtree Batch Caching:** Rebuild SDF quad batches only for dirty UI subtrees.
2. **Fluent Widget Chaining:** Chainable configuration methods on `UiWidget` handles for concise studio panel layout.
3. **Curve/Gradient Editors & DPI Scaling:** Interactive color-grading curve widget, dockable split panes, and dynamic DPI font-atlas regeneration.

---

## 6. `bgl_engine` (`src/engine/`) & `bgl_audio` (`src/audio/`)

1. **`IWindowSurface` Abstraction:** Decouple `SDL_Window*` (`SdlWindowSurface` vs. `HeadlessWindowSurface`) for fast display-free integration tests.
2. **`GpuServices` Dependency Injection:** Replace global singletons (`ShaderManager`, `MemoryTracker`, `ThreadPool`) with injected service contexts supporting multi-viewport instances.
3. **Spatial Audio Occlusion:** Couple `RayPicker` / `Quadtree` line-of-sight queries to `SoundEngine` low-pass filtering and distance attenuation.

---

## 7. Browser WebGPU (`web/app.js`, `web/js/`, `web/shaders/`) & WebAssembly (`src/wasm/`)

1. **Implemented Browser WebGPU & ES2022 Modularization:** Zero-bundler ES2022 modules, standalone `web/shaders/pbr.wgsl` and `web/shaders/shadow.wgsl`, explicit `std140` `ubo_layout.js`, renormalized normal-map GPU mip generation (`fs_mip_normal`), zero-allocation per-frame back-to-front `BLEND` sorting, dedicated `line-list` 3D AABB wireframe overlay (`vs_bbox` / `fs_bbox`), sRGB swapchain double-gamma protection, `_loadGeneration`-guarded async texture cache cleanup, and `tsconfig.json` (`checkJs`) configuration.
2. **`emdawnwebgpu` C++23 Convergence ([ADR 0003](ADR/0003-wasm-emdawnwebgpu-unification.md)):** Compile `bgl_rhi` + `bgl_gpu` + `EngineCore` directly to WebAssembly via Emscripten `emdawnwebgpu` so desktop and browser share one C++23 rendering core.

---

## 8. Testing & CI (`tests/`, `.github/workflows/`)

1. **Hermetic GPU Fixtures (`RenderTestHarness.hpp` & `GpuReadbackTestHelper.hpp` — Implemented):** Headless WebGPU and Vulkan offscreen render harness with validation enabled and `ReadbackTextureRGBA8` MAE/PSNR verification.
2. **Implemented GPU Parity & Shader Coverage:** `GoldenImageTest` (real WebGPU vs. Vulkan triangle parity + multi-flush dynamic-offset `AabbRenderer` isolation with zero skips), `WgslCompilationTest` (100% WGSL + SPIR-V validation), and `WebGpuIndirectDrawAndClearBuffer`.
3. **CI Matrix Expansion:** Headless Vulkan (Lavapipe) + WebGPU (`wgpu-native`) CTest runs, `compile_shaders_spirv.mjs` `spirv-val` gate, and browser E2E smoke verification.
