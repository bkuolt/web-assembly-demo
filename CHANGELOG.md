# Changelog

All notable changes to **bgl Engine** are documented in this file.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html). Historical micro-releases are logically consolidated into major architectural milestones matching the repository's Git tags (`v1.0.0` and `v1.6.0`).

---

## [Unreleased]

### Codebase-Wide Deep Refactoring & Quality Pass
- **C++23 Core, Scene, GPU & Retained UI:** Eliminated the last `const_cast` in `src/scene/TextureDecoder.cpp`, deduplicated RT shadow bind-group checks, `BuildBaseMaterialFlags`, and `AppendRenderItem` in `src/gpu/PipelineRender.cpp`, shared batch buffer prep in `src/gpu/SpriteRenderer.cpp`, and split `src/ui/UiBuilderWidgets.cpp` and `src/ui/UiWidgetValues.cpp` out of `UiBuilder.cpp` / `UiWidgetProps.cpp`.
- **Browser WebGPU, WGSL & CSS Cleanup:** Extracted pointer/touch orbit-pan-zoom listeners into `web/js/camera_input.js`, decomposed `draw()` and unified pipeline/bind-group draw state in `web/js/renderer.js`, table-driven weather chips and animation button sync in `web/js/controls.js`, deduplicated direct BRDF evaluation (`evalDirectPbr`) and pruned dead locals in `web/shaders/pbr.wgsl`, and removed obsolete CSS rules in `web/style.css`.
- **Tests & Drift Guards:** Separated `RetainedUITest` / `RetainedUiRenderSmokeTest` into `tests/test_retained_ui.cpp`, pruned redundant headers across split rendering test suites, and extended `scripts/check_shader_sync.py` to verify `web/js/ubo_layout.js` `std140` byte offsets against `web/shaders/pbr.wgsl`.

---

## [1.6.0] - 2026-12-12

### ES2022 Web Modules, C++23 Hotspot Decomposition, Single-Source Assets & CI Hardening

- **Single-Source Versioning & Asset Deduplication (`VERSION`, `assets/`, `scripts/`):**
  - Established root `VERSION` (`1.6.0`) as the single source of truth feeding `CMakeLists.txt`, `conanfile.py`, `Doxyfile`, and generated `core/Version.hpp`.
  - Eliminated 56+ MB of duplicated `.glb` binaries under `web/assets/` in favor of single-source `assets/` (`ToyCar.glb`, `Sponza.glb`, `RobotExpressive.glb`, `Soldier.glb`), served locally via `scripts/serve_web.py` (`task run-web`), staged for GitHub Pages via `scripts/stage_pages.sh`, and size-guarded (< 10 MiB) in `scripts/package_web.py`.
- **Zero-Bundler ES2022 Browser Modules & Standalone WGSL (`web/`):**
  - Migrated the browser client from 12 global `<script defer>` IIFEs to native ES2022 modules (`web/app.js`, `web/package.json` `"type": "module"`, `web/tsconfig.json`) with zero JavaScript bundlers or external npm runtime dependencies.
  - Extracted standalone WGSL shader files (`web/shaders/pbr.wgsl`, `web/shaders/shadow.wgsl`), explicit `std140` byte-offset constants (`web/js/ubo_layout.js`), and focused single-responsibility modules (`logger.js`, `state.js`, `notifier.js`, `network.js`, `wasm_bridge.js`, `compat.js`, `camera_input.js`, `gltf_accessors.js`, `texture_uploader.js`).
- **C++23 Subsystem & Test Suite Modularization (`src/`, `apps/viewer/`, `tests/`):**
  - Decomposed large C++23 translation units into cohesive modules: `UiTree.cpp` / `UiWidgetProps.cpp` / `UiWidgetBuilders.cpp`, `UiInput.cpp` / `UiInputPointer.cpp` / `UiInputKeyboard.cpp`, `Gui.cpp` / `GuiWidgets.cpp`, `NetworkFetcher.cpp` / `NetworkUri.cpp`, and `ApplicationUI.cpp` / `ApplicationUITabs.cpp`; removed dead `apps/viewer/WebExports.cpp`.
  - Split C++ rendering tests (`test_rendering_features.cpp`, `test_rendering_weather_culler.cpp`, `test_rendering_rhi_headless.cpp`) and Node.js web unit tests (`tests/web/suite_*.js`, 85/85 passing).
- **CI/CD, Shader Drift & Sanitizer Hardening (`.github/workflows/`, `CMakePresets.json`, `Taskfile.yml`):**
  - Registered `ShaderSyncCheck` (`scripts/check_shader_sync.py`) in CTest and CI, added `--check` drift detection to `scripts/compile_shaders_spirv.mjs`, added a unified `sanitizers` (ASan + UBSan) CMake preset and headless viewer smoke check, added `--require-browser` to `tests/test_browsers_e2e.py`, and published `SHA256SUMS.txt` release checksums.

---

## [1.1.0 - 1.5.0] - 2026-12-06

### Backend-Agnostic C++23 RHI, Public SDK, Retained SDF UI, Hybrid Ray Tracing & Security Hardening

*Consolidates intermediate releases `v1.1.0`, `v1.2.0`, `v1.3.0`, `v1.4.0`, `v1.4.1`, and `v1.5.0`.*

- **Backend-Agnostic C++23 RHI (`src/rhi/`, `libbgl_rhi.so`):**
  - Introduced `bgl::rhi` (`Device`, PMR `CommandEncoder`, generational 64-bit `Handle<Tag>` / `Unique<H>`, `SlotPool`) with runtime-selectable **Vulkan 1.3** (`vulkan.hpp`, VMA, Dynamic Rendering, Synchronization2) and **WebGPU** (`wgpu-native` / Emscripten `emdawnwebgpu`) backends (`--backend auto|vulkan|webgpu`).
  - Confined raw Vulkan and WebGPU headers strictly to `src/rhi/` (enforced by `scripts/check_layering.py`), added offline WGSL-to-SPIR-V `#embed` compilation (`scripts/compile_shaders_spirv.mjs` + `spirv-val`), hardened buffer/row-pitch staging and compressed Vulkan texture copies, and verified pixel-level Vulkan vs. WebGPU parity (`GoldenImageTest`).
- **Public C++23 Engine SDK & Retained-Mode 2D SDF UI (`include/bgl/`, `src/engine/`, `src/ui/`, `samples/`):**
  - Separated reusable `EngineCore` (`libbgl_engine.so`) from the `apps/viewer/` reference application and exposed a backend-free public SDK (`#include <bgl/bgl.hpp>`: `Engine`, `App`, `Input`, `RenderSettings`, `Entity`, `Sprite`, `bgl::gui`) with standalone `samples/01..03`.
  - Replaced immediate-mode UI with a retained-mode analytical 2D SDF widget tree (`UiContext`, generational `UiWidget` handles, frosted-glass backdrop blur, two-pass layout, tabs, dropdowns, HSV color pickers, modals, loading screens, tooltips, callback re-entrancy protection, and cross-platform FreeType 2 / HarfBuzz font discovery).
- **Desktop Hybrid Ray Tracing, HDR Post-Processing & Sprites (`src/gpu/`):**
  - Implemented 2-level binned-SAH BVH2 (`RayTracingScene`), 128-slot bindless textures, compute RT soft shadows, RTAO, 1-bounce GGX reflections, temporal + À-Trous denoisers, and a progressive multi-bounce compute path tracer (`[Ctrl+R]` / `[Ctrl+P]`).
  - Added batched 2D swapchain sprites and 3D HDR billboards (`SpriteRenderer`) alongside the full HDR post-processing suite (linear depth resolve, half-res GTAO, 5-mip Bloom, GPU Auto-Exposure, Hi-Z SSR, bokeh DoF, Sun God Rays, color grading, Khronos PBR Neutral / AgX / ACES tonemapping, and FXAA 3.11).
- **Security Hardening & Freestanding WASM / Browser Parity (`src/core/`, `src/scene/`, `src/wasm/`, `web/`):**
  - Added cycle-safe iterative `SceneTraversal.hpp` (zero `const_cast` in `src/gpu/`), strict glTF/accessor/morph/texture/KTX2/EXR bounds validation, HTTPS-only + SSRF socket filtering in `NetworkFetcher`, async-signal-safe POSIX `CrashHandler`, ELF/WASM stack-first binary hardening, and ASan + UBSan CI verification.
  - Enforced strict browser CSP (`script-src-attr 'none'` with delegated `data-*` events), built freestanding `bgl_engine.wasm` (`64` C-ABI exports including 3D ray-AABB picking and VEC3 bounds scanning), and added browser WebGPU 2048x2048 PCF shadows, 6-face mipmapped cubemap IBL, Early-Z skybox, and 3D AABB/Quadtree wireframe overlays.

---

## [1.0.0] - 2026-11-16

### Production C++23 glTF 2.0/2.1 PBR Engine & WebAssembly Foundation

*Consolidates pre-release milestones `v0.6.0` through `v0.9.18` and the `v1.0.0` production baseline.*

- **Modular C++23 Runtime & RAII Architecture:**
  - Built shared-library subsystem architecture (`bgl_core`, `bgl_gpu`, `bgl_scene`, `bgl_ui`, `bgl_audio`) with deterministic Conan 2.x lockfiles (`conan.lock`), Zero-GLFW SDL2 desktop windowing, block `MemoryPool` + `std::pmr` staging arenas, concurrent `ThreadPool`, `MemoryTracker` RAM/VRAM telemetry, table-driven CLI, and strict RAII GPU handle ownership.
- **Physically Based Rendering, Clustered Forward+ & Spatial Culling:**
  - Implemented multithreaded `fastgltf` glTF 2.0/2.1 ingestion, toggleable PNG / JPEG / WebP / KTX2 Basis Universal / HDR / EXR decoders, MikkTSpace tangent generation, and GPU/CPU normal-renormalized mip chains.
  - Delivered Cook-Torrance GGX PBR (Clearcoat, Sheen, Transmission/Volume refraction, Iridescence, Anisotropy), compute Split-Sum HDR IBL ($128^2$ BRDF LUT, prefiltered GGX cubemaps, $L_2$ SH irradiance), 1024-cluster Forward+ punctual lights, 2048x2048 12-tap rotated Poisson PCF shadows, steep Parallax Occlusion Mapping (POM), atmospheric skybox & weather (`rain`, `snow`, `fog`, `smoke`), skeletal skinning, morph targets, `EXT_mesh_gpu_instancing`, 4-tier mesh/shader LOD (`LOD0`–`LOD3`), and loose-bounds XZ `Quadtree` frustum + Hi-Z occlusion culling.
- **Browser WebGPU Viewer, Documentation & Verification:**
  - Delivered the zero-framework WebGPU browser viewer with Web Worker glTF parsing, `ReadableStream` progress & `CacheStorage` offline model caching, multi-touch and DualSense/standard gamepad controls, warning-free Doxygen HTML documentation on GitHub Pages, C++ GoogleTest suites, headless Node.js WebGPU tests, and Chrome/Firefox E2E automation.
