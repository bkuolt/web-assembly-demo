# bgl Engine Architecture

## Module Layers

```mermaid
flowchart TD
    SAMPLES["samples/* (only <bgl/bgl.hpp>)"] --> PUBLIC
    VIEWER["apps/viewer (Application : EngineCore)"] --> CORE_E
    PUBLIC["include/bgl (Engine, App, Input, Settings, Gui, Entity)"] --> IMPL["src/engine (Engine::Impl : EngineCore)"]
    IMPL --> CORE_E["EngineCore (window, RHI GPU, scene, render loop)"]
    CORE_E --> LIBS["bgl_scene / bgl_gpu / bgl_ui / bgl_audio"]
    LIBS --> RHI["bgl_rhi (C++23 RHI: Vulkan 1.3 & WebGPU backends)"]
    RHI --> CORE["bgl_core"]
```

## Layering Rules

Enforced automatically by [`scripts/check_layering.py`](../scripts/check_layering.py) (and CTest `LayeringCheck`):

1. **Public headers (`include/bgl/`)** may only include `core/*` and `bgl/*`. They must **never** include `webgpu.h`, `vulkan.hpp`, `vk_mem_alloc.h`, or `SDL*` headers.
2. **Samples (`samples/`)** may only include `bgl/*` (`<bgl/bgl.hpp>`).
3. **Engine core (`src/engine/`)** must never reference viewer code (`Application` or `apps/viewer/`).
4. **Core (`src/core/`)** depends on no other `src/*` module.
5. **RHI (`src/rhi/`)** depends only on `core/`; raw `<webgpu/webgpu.h>`, `<vulkan/vulkan.hpp>`, and `<vk_mem_alloc.h>` headers are strictly confined to `src/rhi/`.
6. **Scene (`src/scene/`)** depends only on `core/`, `rhi/`, and `audio/`; **Audio (`src/audio/`)** depends only on `core/`.
7. **UI & Fonts (`src/ui/`, `src/ui/font/`)** depends only on `core/` and `rhi/`.
8. **GPU (`src/gpu/`)** depends only on `core/`, `rhi/`, and `scene/`.

## File Responsibilities

| Component | Location | Responsibility |
| :--- | :--- | :--- |
| Public SDK | `include/bgl/*.hpp` | Backend-free API: `App`, `Engine`, `Entity`, `Gui`, `Input`, `RenderSettings`, `Sprite`, `Types` (`BackendType`) |
| Core & Math | `src/core/` | `Camera`, `CrashHandler`, `Gamepad`, `MemoryPool`, `MemoryTracker`, `NetworkFetcher` & `NetworkUri`, `Sprite`, `ThreadPool` |
| C++23 RHI | `src/rhi/`, `src/rhi/vulkan/`, `src/rhi/webgpu/` | `Device`, `CommandEncoder`, generational `Handle<Tag>` / `Unique<H>`, `SlotPool`, descriptors, and runtime-selectable native Vulkan 1.3 (`vulkan.hpp` + VMA) & WebGPU (`wgpu-native`) backends |
| GPU Renderer | `src/gpu/` | `Context`, `Pipeline*`, `RayTracingScene*` (`Bvh`), `RayTracingPass*` (`Pipelines`, `Targets`), `PostProcessPass*`, `ShadowPass`, `Skybox`, `SpriteRenderer`, `AabbRenderer`, `GpuCuller`, `ShaderManager` (WGSL + SPIR-V `#embed`), `Owned*` RHI handles |
| Scene & glTF | `src/scene/` | `FastGltfLoader*`, `Scene.*` & `SceneMeshOps.cpp` (tangents/LOD/morphs), `SceneTraversal.hpp` (cycle-safe iterative DFS), `Animation`, `Quadtree`, `RayPicker`, `TextureDecoder*` |
| UI & Fonts | `src/ui/`, `src/ui/font/` | `UiFontLibrary` (`libfontconfig`), `UiFontAtlas` (SDF + icons + auto-grow), `UiTextShaper` (LRU + rich text), `UiContext` / `UiWidget` (`UiTree`, `UiWidgetProps`, `UiWidgetValues`, `UiWidgetBuilders`, `UiBuilder`, `UiBuilderWidgets`, `UiLayout`, `UiInput`, `UiInputPointer`, `UiInputKeyboard`, `UiOverlays`, `UiGpu`) |
| `EngineCore` | `src/engine/EngineCore*` | Reusable runtime: SDL2 window, RHI context, scene loading, picking, sun/sky, full HDR + desktop RT render sequence |
| `Engine::Impl` | `src/engine/EngineImpl.*`, `Engine.cpp`, `Gui*.cpp` | Pimpl implementation of `bgl::Engine`: settings diffing, event pumping, default camera controls, retained UI facade (`Gui.cpp`, `GuiWidgets.cpp`) |
| `Application` | `apps/viewer/Application*`, `CommandLine.*` | Reference viewer app inheriting from `EngineCore`: table-driven hotkeys/CLI (`--backend vulkan\|webgpu\|auto`), studio UI (`ApplicationUI`, `ApplicationUITabs`), debug HUD, async model preset loader, turntable |
| Web Runtime | `web/app.js`, `web/js/`, `web/shaders/`, `src/wasm/` | Zero-bundler ES2022 browser modules (`logger`, `state`, `notifier`, `network`, `wasm_bridge`, `compat`, `gltf`, `gltf_accessors`, `texture_uploader`, `math`, `ubo_layout`, `shaders`, `lod`, `animation`, `pipelines`, `scene_tools`, `gltf_gpu_loader`, `renderer`, `camera_input`, `controls`), standalone `.wgsl` shaders, Web Worker, and freestanding `bgl_engine.wasm` bridge |

## Desktop vs. Browser Feature Parity

| Capability | Native Desktop (`bgl_viewer` C++23 Vulkan 1.3 / `wgpu-native`) | Browser WebGPU (`web/app.js` ES2022 + `bgl_engine.wasm`) |
| :--- | :--- | :--- |
| **glTF 2.0 PBR, MikkTSpace Tangents, POM & Mipmaps** | Full (4-group bind layout + KTX2/WebP/HDR/EXR) | Full (7-binding UBO + GPU sRGB/normal mipmaps + Web Worker) |
| **Skeletal Skinning, Keyframe Animation & 4-Tier LOD** | Full (+ morph targets & GPU compute culling) | Full (`STEP`/`LINEAR`/`CUBICSPLINE` + 4-tier LOD + frustum cull) |
| **Directional PCF Shadows, Cubemap IBL & Skybox** | Full ($2048^2$ 12-tap Poisson PCF + Split-Sum HDR IBL) | Full ($2048^2$ 3x3 PCF + 5-mip procedural cubemap IBL + Early-Z sky) |
| **Post-FX (GTAO, Bloom, SSR, DoF, Tonemapping)** | Full multi-pass HDR (`RGBA16Float`) pipeline | Single-pass analytic Khronos PBR Neutral + cavity/bloom/weather |
| **Compute BVH Hybrid Ray Tracing & Path Tracer** | Full (2-level SAH BVH, 128-slot bindless, À-Trous denoiser) | Desktop-only (gated to `BGL_PLATFORM_NATIVE`) |
| **3D Spatial Audio (`miniaudio`) & Retained SDF UI** | Full (`libbgl_audio.so` + FreeType/HarfBuzz `libbgl_ui.so`) | HTML5/CSS glassmorphic Studio HUD + delegated CSP events |

## Reference Specifications & Architecture Decision Records

- **WGSL & SPIR-V Binding Contracts:** [`docs/WGSL_SHADER_CONTRACTS.md`](WGSL_SHADER_CONTRACTS.md)
- **AAA Feature & Modularity Roadmap:** [`docs/ROADMAP.md`](ROADMAP.md)
- **ADR 0001 — Generational 64-Bit RHI Handles & RAII Ownership:** [`docs/ADR/0001-rhi-generational-handles.md`](ADR/0001-rhi-generational-handles.md)
- **ADR 0002 — Linear HDR Working Space & sRGB Surface Parity:** [`docs/ADR/0002-color-space-and-depth-conventions.md`](ADR/0002-color-space-and-depth-conventions.md)
- **ADR 0003 — WASM & Native WebGPU Unification via `emdawnwebgpu`:** [`docs/ADR/0003-wasm-emdawnwebgpu-unification.md`](ADR/0003-wasm-emdawnwebgpu-unification.md)
