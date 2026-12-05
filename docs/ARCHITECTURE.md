# bgl Engine Architecture

## Module Layers

```mermaid
flowchart TD
    SAMPLES["samples/* (only <bgl/bgl.hpp>)"] --> PUBLIC
    VIEWER["apps/viewer (Application : EngineCore)"] --> CORE_E
    PUBLIC["include/bgl (Engine, App, Input, Settings, Gui, Entity)"] --> IMPL["src/engine (Engine::Impl : EngineCore)"]
    IMPL --> CORE_E["EngineCore (window, RHI GPU, scene, render loop)"]
    CORE_E --> LIBS["bgl_scene / bgl_gpu / bgl_ui / bgl_text / bgl_audio"]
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
7. **Text (`src/text/`)** depends only on `core/` and `rhi/`; **UI (`src/ui/`)** depends on `core/`, `rhi/`, and `text/`.
8. **GPU (`src/gpu/`)** depends only on `core/`, `rhi/`, and `scene/`.

## File Responsibilities

| Component | Location | Responsibility |
| :--- | :--- | :--- |
| Public SDK | `include/bgl/*.hpp` | Backend-free API: `App`, `Engine`, `Entity`, `Gui`, `Input`, `RenderSettings`, `Sprite`, `Types` (`BackendType`) |
| Core & Math | `src/core/` | `Camera`, `CrashHandler`, `Gamepad`, `MemoryPool`, `MemoryTracker`, `NetworkFetcher`, `Sprite`, `ThreadPool` |
| C++23 RHI | `src/rhi/`, `src/rhi/vulkan/`, `src/rhi/webgpu/` | `Device`, `CommandEncoder`, generational `Handle<Tag>` / `Unique<H>`, `SlotPool`, descriptors, and runtime-selectable native Vulkan 1.3 (`vulkan.hpp` + VMA) & WebGPU (`wgpu-native`) backends |
| GPU Renderer | `src/gpu/` | `Context`, `Pipeline*`, `RayTracingScene*` (`Bvh`), `RayTracingPass*` (`Pipelines`, `Targets`), `PostProcessPass*`, `ShadowPass`, `Skybox`, `SpriteRenderer`, `ShaderManager` (WGSL + SPIR-V `#embed`) |
| Scene & glTF | `src/scene/` | `FastGltfLoader*`, `Scene.*` & `SceneMeshOps.cpp` (tangents/LOD/morphs), `Animation`, `Quadtree`, `RayPicker`, `TextureDecoder*` |
| Text & UI | `src/text/`, `src/ui/` | `FontLibrary`, `FontAtlas`, `TextShaper`, `TextRenderer`, `UiContext` / `UiWidget` (retained tree, 2-pass layout, input, overlays, RHI GPU), `DebugOverlay` |
| `EngineCore` | `src/engine/EngineCore*` | Reusable runtime: SDL2 window, RHI context, scene loading, picking, sun/sky, full HDR + desktop RT render sequence |
| `Engine::Impl` | `src/engine/EngineImpl.*`, `Engine.cpp` | Pimpl implementation of `bgl::Engine`: settings diffing, event pumping, default camera controls, retained UI lifecycle |
| `Application` | `apps/viewer/Application*`, `CommandLine.*` | Reference viewer app inheriting from `EngineCore`: table-driven hotkeys/CLI (`--backend vulkan\|webgpu\|auto`), studio UI, debug HUD, async model preset loader, turntable |
| Web Runtime | `web/app.js`, `web/js/` | Browser coordinator, `core.js`, `gltf.js`, `math.js`, `shaders.js`, `renderer.js`, Web Worker, and `bgl_engine.wasm` bridge |
