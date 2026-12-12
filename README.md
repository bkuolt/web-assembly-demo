# bgl Engine (v1.6.0)

[![C++23](https://img.shields.io/badge/C%2B%2B-23-blue?style=flat)](https://en.cppreference.com/w/cpp/23)
[![Backend](https://img.shields.io/badge/Backend-Vulkan%201.3%20%7C%20WebGPU-0284c7?style=flat)](https://gpuweb.github.io/gpuweb/)
[![API Docs](https://img.shields.io/badge/Docs-Doxygen-0f766e?style=flat)](https://bkuolt.github.io/web-assembly-demo/docs/)
[![Live Demo](https://img.shields.io/badge/Demo-GitHub_Pages-15803d?style=flat)](https://bkuolt.github.io/web-assembly-demo/)
[![Changelog](https://img.shields.io/badge/Changelog-v1.0.0_%E2%86%92_v1.6.0-d97706?style=flat)](CHANGELOG.md)

Modular C++23 3D graphics engine built on a backend-agnostic C++23 Render Hardware Interface (`bgl::rhi`) with runtime-selectable **Vulkan 1.3** (`vulkan.hpp` + VMA) and **WebGPU** (`wgpu-native`) backends on Linux desktop, paired with an Emscripten WebAssembly core and native WebGPU client for browsers. It supports glTF 2.0/2.1 PBR rendering, HDR Image-Based Lighting (IBL), Forward+ clustered lighting, directional PCF shadows, desktop hybrid ray tracing and progressive path tracing, spatial Quadtree culling, and a retained-mode SDF UI behind a backend-free public API (`#include <bgl/bgl.hpp>`).

### Online Demo & Documentation

| Resource | Purpose | Link |
| :--- | :--- | :--- |
| **Web Viewer (GitHub Pages)** | Primary hosted browser build (WebGPU + `bgl_engine.wasm`) | [bkuolt.github.io/web-assembly-demo](https://bkuolt.github.io/web-assembly-demo/) |
| **API Reference (Doxygen)** | Generated HTML reference across `bgl` modules and headers | [bkuolt.github.io/web-assembly-demo/docs](https://bkuolt.github.io/web-assembly-demo/docs/) |
| **Web Client Architecture** | Browser WebGPU renderer, WGSL pipeline, and touch/worker notes | [`web/README.md`](web/README.md) |
| **Engine Architecture & ADRs** | Module layering, WGSL shader contracts, and Architecture Decision Records | [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md) / [`docs/WGSL_SHADER_CONTRACTS.md`](docs/WGSL_SHADER_CONTRACTS.md) |

---

![Sponza Atrium Rendered in bgl-Engine WebGPU PBR](assets/sponza_screenshot.png)
*Crytek Sponza Atrium (`assets/Sponza.glb`, 103 primitives, 69 PBR textures, 262,267 triangles) rendered with Cook-Torrance GGX PBR, 16x anisotropic mipmapping, MikkTSpace normal/bump mapping, Parallax Occlusion Mapping (POM), and multi-level LOD (`LOD0`–`LOD3`).*

---

## Public Engine API & Quickstart

### Minimal Example (`samples/01_hello_engine/main.cpp`)

```cpp
// Minimal bgl Engine app: load a glTF model, orbit cleanly, and build a persistent retained SDF GUI.
// Run from the repository root:  ./build/Release/sample_01_hello_engine
#include <bgl/bgl.hpp>

class HelloEngine : public bgl::App {
public:
    void OnStart() override {
        bgl::gui::SetDefaultFont("sans");
        if (auto result = GetEngine().LoadModel("assets/ToyCar.glb"); !result) {
            bgl::gui::ShowMessage("Load Failed", result.error(), bgl::gui::MessageType::Error);
        }

        auto win = bgl::gui::CreateWindow("Hello bgl");
        auto sec = win.AddSection("Scene Controls", true);
        sec.AddSlider({
            .label = "Exposure",
            .min = 0.2f,
            .max = 4.0f,
            .bind = &GetEngine().Settings().exposure,
            .tooltip = "Adjust HDR camera exposure",
        });
        sec.AddToggle("Auto Orbit", autoOrbit_, "Continuously orbit the active camera");
        sec.AddButton("About bgl GUI", [] {
            bgl::gui::ShowMessage("bgl Engine GUI",
                                  "Persistent frosted-glass SDF widgets with hover highlights and OS font discovery.");
        });
    }

    void OnUpdate(float deltaTime) override {
        if (bgl::Input::IsKeyPressed(bgl::Key::Escape)) {
            Quit();
        }
        if (autoOrbit_) {
            GetEngine().GetCamera().Orbit(0.3f * deltaTime, 0.0f);
        }
    }

private:
    bool autoOrbit_{true};
};

BGL_RUN(HelloEngine)
```

```bash
task build
./build/Release/sample_01_hello_engine
```

### Core Public Types

| Concept | Role | Public Header |
| :--- | :--- | :--- |
| **`bgl::App` & `BGL_RUN`** | Lifecycle hooks (`Configure`, `OnStart`, `OnUpdate`, `OnResize`, `OnFileDrop`, `OnShutdown`) | [`include/bgl/App.hpp`](include/bgl/App.hpp) |
| **`bgl::Engine`** | Facade owning window, RHI device, renderer, camera, retained UI, and active scene | [`include/bgl/Engine.hpp`](include/bgl/Engine.hpp) |
| **`bgl::Input`** | Frame-buffered polling for keyboard and mouse (`IsKeyDown/Pressed/Released`, `MouseDelta`) | [`include/bgl/Input.hpp`](include/bgl/Input.hpp) |
| **`bgl::RenderSettings`** | Plain-data rendering, post-processing, and desktop RT configuration applied per frame | [`include/bgl/Settings.hpp`](include/bgl/Settings.hpp) |
| **`bgl::gui`** | Retained-mode SDF UI (`CreateWindow`, `CreatePanel`, persistent `bgl::gui::Widget` handles, containers/sections/groups, sliders/toggles/dropdowns/color pickers, tooltips, hover effects, `ShowMessage`, `ShowLoadingScreen`, font discovery) | [`include/bgl/Gui.hpp`](include/bgl/Gui.hpp) |
| **`bgl::Entity`** | Lightweight handle to a scene node (transform, parent/child hierarchy, punctual lights) | [`include/bgl/Entity.hpp`](include/bgl/Entity.hpp) |
| **`bgl::Sprite` & `Billboard`** | Batched 2D screen sprites, animated sprite sheets (`AnimatedSprite`), and 3D HDR billboards | [`include/bgl/Sprite.hpp`](include/bgl/Sprite.hpp) |

### Using `bgl::engine` as a CMake Dependency

```cmake
add_subdirectory(bgl-engine)                       # or FetchContent
target_link_libraries(my_game PRIVATE bgl::engine)
```

> [!NOTE]
> Conan 2.x dependencies (`conanfile.py` / `conan.lock`) and `third_party/wgpu-native` must be available in your build environment. See [docs/GETTING_STARTED.md](docs/GETTING_STARTED.md) for setup details.

### Reference Viewer (`apps/viewer`)

The desktop viewer (`bgl_viewer`) in [`apps/viewer/`](apps/viewer/) serves as a reference application built on top of `bgl::engine`. See the CLI flags and controls below, or [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md) and [docs/CHEATSHEET.md](docs/CHEATSHEET.md) for engine internals.

---

## Overview & Capabilities

`bgl Engine` separates a modular C++23 runtime (`bgl_core`, `bgl_rhi`, `bgl_gpu`, `bgl_scene`, `bgl_ui`, `bgl_audio`, `bgl_engine`) from platform integration (SDL2 + Vulkan 1.3 / `wgpu-native` on Linux x86_64; freestanding Emscripten WebAssembly + JS WebGPU client in browsers). Memory lifetimes are managed explicitly via generational `bgl::rhi::Handle<Tag>` / `Unique<H>` (`bgl::gpu::Owned*`) GPU wrappers, `std::pmr` scratch arenas, and concurrent asset workers.

| Subsystem | Key Capabilities | Runtime Toggle / CLI |
| :--- | :--- | :--- |
| **Desktop Hybrid RT & Path Tracing** | 2-level binned-SAH BVH2 (`RayTracingScene`), G-Buffer pass, 128-slot bindless textures, compute RT soft shadows, RTAO, 1-bounce GGX reflections, temporal + À-Trous denoiser, GPU timestamps, and progressive compute path tracer | `[Ctrl+R]` / `[Ctrl+P]` / Studio UI / `RenderSettings` |
| **2D Sprites & 3D HDR Billboards** | Layer-sorted 2D swapchain sprites, grid/region `SpriteClip` animators, and depth-sorted 3D `Spherical`/`CylindricalY`/`ScreenAligned` HDR billboards feeding Bloom & Tonemapping | `bgl::Engine::DrawSprite` / `DrawBillboard` |
| **Multi-Level LOD & Debug Views** | 4-stage Mesh & Shader LOD (`LOD0`–`LOD3`), Screen-Space Error (SSE) Quadtree selection, Shadow-Pass `LOD1`, $4\times 4$ Bayer dithered cross-fade, Adaptive 60 FPS Auto-LOD, and 7 Diagnostic Views (`Lit`, `LOD Heatmap`, `Normals`, `PBR`, `UV`, `Clay + Wireframe`, `Toon / Cel`) | `[F9]`–`[F12]` / `[;]`/`[']` / `--lod-bias` / `--lod-heatmap` / `--debug-view` |
| **SDF Studio UI & Async Model Switcher** | Single-batch 2D SDF UI (`sdRoundedBox`, drop shadows, frosted HDR glass backdrop blur), containers/panels/groups/toggle boxes/option groups, 19-model glTF dropdown, non-blocking `std::jthread` loader with progress bar, FPS sparkline, and HSV `ColorEdit3` | `[F2]` / Studio UI Panel |
| **Post-Processing Pipeline** | `Depth24Plus` -> `R32Float` linear depth resolve, half-res Depth GTAO + bilateral blur, 5-mip Jimenez Bloom pyramid, GPU Auto-Exposure, View-space SSR reflections, Vogel bokeh DoF, depth-gated Sun God Rays, edge chromatic aberration, 5 Color Grading presets, Film Grain, and FXAA 3.11 | Studio UI / `[X]` / `[Z]` / `[G]` / `[J]` |
| **KHR PBR & Shader Extensions** | `KHR_materials_iridescence` thin-film interference, `KHR_materials_anisotropy`, wrapped SSS backlight, roughness-aware 5-mip frosted refraction glass, 3D selection silhouette outline (`outline.wgsl`), procedural rain puddles, and Rayleigh/Mie + FBM volumetric cloud skybox | Automatic / Studio UI |
| **glTF 2.0 Animations & Skinning** | Skeletal animation (up to 128 joints with inverse bind matrices), morph target delta blending, decoupled TRS local transforms, and keyframe interpolation (`LINEAR`, `STEP`, `CUBICSPLINE` Hermite) | Automatic / glTF Animations |
| **Web Client PBR Engine** | Native browser WebGPU renderer (`BglWebGpuRenderer`, Cook-Torrance GGX PBR, 7-slot bind groups, WGSL shaders, Khronos PBR Neutral tonemapping) paired with `bgl_engine.wasm` | Automatic (Web) |
| **GPU Compute Offloading** | Parallel view-frustum culling (`GpuCuller`) and parallel compute ray-bounding picking (`GpuRayPicker`) | Automatic / GPU Compute |
| **RAM & VRAM Telemetry** | Process RSS memory (MB) from the OS kernel and atomic WebGPU VRAM buffer/texture accounting displayed on the in-engine HUD | In-Engine HUD (`[O]` / `[F3]`) |
| **Controller & Input Curves** | Native `SDL_GameController` (`0x054c` DualSense recognition, exponential aim response $mag^{2.1}$, pitch dampening `0.70`, rumble) and HTML5 Web Gamepad API with 0.12 deadzone | Auto-detected |
| **Ray Picking & Selection Outline** | Ray unprojection with Möller-Trumbore triangle picking, 3D selection outline, and bidirectional sync with hierarchy tree | Click in 3D / Scene Tree |
| **Camera Focus, Navigation & Bookmarks** | `[F]` frames selection, `[Home]` frames scene, Orbit & Fly (WASD) modes, turntable autorotation, 9 bookmarks (`Ctrl+1..9` / `1..9`), and glTF camera import | `[F]` / `[Home]` / `[C]` / `[T]` / `[1]`–`[9]` |
| **Touch Controls (Web)** | 1-finger orbit, 2-finger pinch-zoom, and 2-finger pan gestures for mobile and tablet browsers | Touch gestures on canvas |
| **Diurnal Sun / Day-Night Cycle** | Continuous 24-hour diurnal cycle updating skybox, directional PCF shadows, lens flares, and specular highlights | `[I]` / `[F8]` / Slider / `--day-night-cycle` |
| **Alpha-Tested Shadows** | Directional shadow pre-pass evaluates textures and alpha cutoff ($\alpha < \alpha_{\text{cutoff}}$) for `MASK` and `BLEND` foliage/cutouts | Automatic (`alphaMode == MASK`) |
| **Transmission & Refraction** | `KHR_materials_volume` support with view-space Snell's law screen refraction and Beer-Lambert volume attenuation | Automatic (`KHR_materials_volume`) |
| **Native Compressed Textures** | KTX1/KTX2 Basis Universal transcoding (`libktx`) to BC7, ASTC 4x4, or ETC2 based on WebGPU adapter features | Automatic GPU feature detection |
| **Parallax Occlusion Mapping (POM)** | Steep parallax raymarching (8–32 view-adaptive layers) with secant refinement and contact self-shadowing | `[P]` / Slider / HUD |
| **Atmospheric Weather** | Directional rain streaks & surface ripples (`[X]`/`[F4]`), drifting snowflakes (`[Y]`/`[F5]`), height/distance fog (`[F6]`), and turbulent FBM smoke (`[F7]`) | `[F4]`–`[F7]` / `--rain` / `--snow` / `--fog` / `--smoke` |
| **HDR Rendering & Tonemapping** | 4x MSAA `RGBA16Float` targets with Khronos PBR Neutral, AgX, and ACES Filmic tonemapping and exposure control | `[X]` / `Shift+`[`+`/`-`] / `--exposure` |
| **Image-Based Lighting (IBL)** | Compute-generated Split-Sum BRDF LUT ($128\times 128$ RGBA16F), pre-filtered GGX specular cubemap mip chains, and $L_2$ Spherical Harmonics diffuse irradiance | `[E]` / `--env <preset>` |
| **HDR Environments** | 4 built-in presets (*Mediterranean Courtyard*, *Sunset Studio*, *Overcast Atelier*, *Night Neon*), custom `.hdr`/`.exr` loading, 360° rotation, and Sharp/Blurred/Hidden skybox modes | `[E]` / `[K]` / `[` / `]` / `--env-rot` |
| **Clustered Forward+ Lighting** | glTF `KHR_lights_punctual` (Directional, Point, Spot) assigned across a $16\times 8\times 8 = 1024$ 3D frustum cluster grid | Automatic / glTF Lights |
| **Spatial Quadtree & Occlusion Culling** | 4-way XZ-plane partitioning, front-to-back traversal, $32\times 16$ Hi-Z `OcclusionBuffer`, and single-draw batched AABB wireframes | `[B]` / `[H]` / `[Q]` / `--no-occlusion` |
| **Remote Asset Streaming** | `http://`, `https://`, `file://`, and `data:` loading via `libcurl` (desktop) and Fetch API (Wasm), including URL drag-and-drop and external `.gltf` buffer resolution | `--asset <url>` / Drag & Drop |
| **HarfBuzz & FreeType 2 HUD** | Dynamic $1024\times 1024$ RGBA8 shelf-packed font atlas, Unicode shaping, embedded Liberation Mono fallback font, and telemetry overlay | `[O]` / `[F3]` / `--no-hud` |
| **Browser Pre-Flight Checks (Web)** | Checks WebAssembly, WebGPU API, GPU adapter availability, and Secure Context (`HTTPS`/`localhost`) with clear diagnostics | Automatic (Web) |

---

## Architecture Highlights

### Modules & Namespaces (`bgl`)

- `bgl::core`: Math, types (`AABB`, `Ray`, `Frustum`, `Vertex`, `Result<T>`), camera, block memory pool, PMR arenas, concurrent `ThreadPool`, POSIX signal crash handler, C++23 `std::stacktrace` diagnosis, `libcurl` fetcher, and `spdlog` logging.
- `bgl::rhi`: Backend-agnostic C++23 Render Hardware Interface (`Device`, `CommandEncoder`, generational `Handle<Tag>` / `Unique<H>`, `SlotPool`, indirect draws, `ClearBuffer`, 256-byte texture staging, ref-counted async readback) with runtime-selectable **Vulkan 1.3** (`vulkan.hpp` + VMA) and **WebGPU** (`wgpu-native`) backends.
- `bgl::gpu`: RHI-backed GPU device context, swapchain surface, 4x MSAA, modular WGSL/SPIR-V `#embed` shader pipeline (`#include`, `#pragma once`, hot-reload), Forward+ rendering, directional shadows, IBL, post-processing, 2-level SAH BVH & RT passes, skybox, and dynamic-offset batched AABB/sprite renderers.
- `bgl::scene`: Multithreaded glTF ingestion (`fastgltf`), cycle-safe iterative scene-graph traversal (`SceneTraversal.hpp`), toggleable KTX / PNG / JPEG / WebP / HDR / EXR decoders, Basis Universal transcoding, CPU mip generation, MikkTSpace tangents, loose-bounds XZ Quadtree with `Refit()` and Hi-Z occlusion, and Möller-Trumbore ray picking.
- `bgl::ui` & `bgl::ui::font`: Retained-mode SDF UI tree (`UiContext`, `UiWidget`) with two-pass layout, containers, panels, visual groups, widgets, tooltips, hover animations, modals/loading banners, and cross-platform font discovery (`UiFontLibrary`), FreeType 2 SDF/alpha atlases (`UiFontAtlas`), and HarfBuzz shaping (`UiTextShaper`).
- `bgl::audio`: 3D spatial sound engine via `miniaudio`.
- `bgl::engine` & `bgl` (`include/bgl/`, `src/engine/`): Backend-free public SDK (`Engine`, `App`, `Input`, `RenderSettings`, `gui`, `Entity`) and `EngineCore` runtime.
- `bgl::app` (`apps/viewer/`): Reference desktop viewer built on `EngineCore` with table-driven CLI parser, 19-model preset switcher, and retained SDF studio UI.

### Subsystem Details

- **Quadtree Frustum & Occlusion Culling**:
  - Hierarchical 4-way XZ partitioning with loose bounding boxes (`looseBounds_`) and `ContainsXZ` containment. Primitives spanning quadrant dividers remain at the parent node to prevent clipping or popping.
  - On `Sponza.glb` (`103` primitives partitioned into `53` Quadtree nodes), interior frustum queries cull out-of-view quadrants across all primary courtyard viewing axes (`+X`, `-X`, `+Z`, `-Z`).
  - Scene, primitive, and quadtree wireframe AABBs are submitted in one batched GPU draw call.
- **POSIX Crash Handler & Callstack Diagnostics**:
  - Intercepts `SIGSEGV`, `SIGABRT`, `SIGFPE`, `SIGILL`, and `SIGBUS` via `sigaction` on an alternate signal stack (`sigaltstack`).
  - Logs signal name, fault address, PID/TID, raw `execinfo` trace, and demangled C++23 `std::stacktrace`. Intentional test triggers are available via `--test-crash [segv|abrt|fpe]`.
- **Configurable Texture Format Decoders (All `ON` by Default)**:
  - `-DBGL_ENABLE_PNG=ON/OFF` (`libpng`)
  - `-DBGL_ENABLE_JPEG=ON/OFF` (`libjpeg-turbo` with `setjmp` error handling)
  - `-DBGL_ENABLE_WEBP=ON/OFF` (`libwebp`)
  - `-DBGL_ENABLE_KTX=ON/OFF` (`libktx 4.4.2`, KTX1/KTX2 + Basis Universal UASTC/ETC1S transcoding + magic-byte sniffing)
  - Query compiled capabilities via `./build/Release/bgl_viewer --formats` or `TextureDecoder::GetSupportedFormats()`.
- **Concurrent Asset Loading & Text Shaping**:
  - Parallel image decoding and scene primitive/LOD extraction via `ThreadPool` (`std::jthread`).
  - `FontLibrary::Discover` / `Find` resolves system and workspace `.ttf`/`.otf`/`.ttc` fonts alongside `"sans"`, `"mono"`, `"serif"`, and `"embedded"` (Liberation Mono Regular).
- **Zero-GLFW Windowing & Deterministic Dependencies**:
  - Desktop uses native SDL2; browser builds target freestanding Emscripten C-ABI (`src/wasm/wasm_bridge.cpp`, `web/dist/bgl_engine.wasm`) paired with the JS WebGPU frontend (with `BGL_PLATFORM_WASM` guards in place for direct `emdawnwebgpu` binding).
  - Third-party libraries are pinned via Conan 2.x and `conan.lock` (`freetype/2.13.2`, `harfbuzz/11.4.1`, `ktx/4.4.2`, `miniaudio/0.11.25`).

---

## Repository Structure

```text
.
├── VERSION                            # Single-source engine version (1.6.0)
├── CMakeLists.txt / CMakePresets.json # C++23 CMake targets & Release/Clang/Sanitizer presets
├── conanfile.py / conan.lock          # Deterministic Conan 2.x dependency recipe & lockfile
├── Taskfile.yml                       # Build, lint, shader, test, docs & web tasks
├── Doxyfile                           # Warning-free Doxygen + Graphviz configuration
├── CHANGELOG.md                       # Consolidated milestone release history (v1.0.0 -> v1.6.0)
├── AGENT_INSTRUCTIONS.md              # Normative architecture & coding directives
├── assets/                            # Single-source GLB benchmarks (Sponza, ToyCar, Robot, Soldier) & fonts
├── docs/                              # ARCHITECTURE, GETTING_STARTED, CHEATSHEET, WGSL contracts, ROADMAP & ADRs
├── include/bgl/                       # Backend-free public C++23 SDK (<bgl/bgl.hpp>)
├── src/
│   ├── core/                          # libbgl_core.so: Math, Camera, MemoryPool, ThreadPool, NetworkFetcher/Uri, CrashHandler
│   ├── rhi/                           # libbgl_rhi.so: Generational Handles, CommandEncoder, Vulkan 1.3 & WebGPU backends
│   ├── gpu/                           # libbgl_gpu.so: Forward+ PBR, IBL, Shadows, PostProcess, Hybrid RT/BVH, WGSL + SPIR-V
│   ├── scene/                         # libbgl_scene.so: fastgltf loader, KTX2/PNG/JPEG/WebP/HDR/EXR, Quadtree, Animation
│   ├── ui/                            # libbgl_ui.so: Retained 2D SDF UiContext/UiWidget tree & FreeType/HarfBuzz font system
│   ├── audio/                         # libbgl_audio.so: 3D spatial audio via miniaudio
│   ├── engine/                        # libbgl_engine.so: EngineCore runtime & public SDK Pimpl implementation
│   └── wasm/                          # Freestanding C++23 Emscripten C-ABI bridge (WasmAllocator, WasmGltfScanner)
├── apps/viewer/                       # Reference desktop viewer (bgl_viewer, CLI parser, 19-model studio UI)
├── samples/                           # Standalone SDK samples (01_hello_engine, 02_entities_and_lights, 03_sprites_and_billboards)
├── scripts/                           # WASM build, layering & shader-sync checks, SPIR-V compiler, dev server & packagers
├── tests/                             # 373 C++ GoogleTests, headless GPU parity fixtures, tests/web/ ES2022 suites & Browser E2E
└── web/                               # Zero-bundler ES2022 WebGPU browser viewer
    ├── index.html / style.css         # CSP-hardened Studio HUD, Scene Graph Inspector & viewport
    ├── app.js / gltf_worker.js        # ES2022 module entry point & off-thread glTF/GLB Web Worker
    ├── shaders/                       # Standalone browser WGSL shaders (pbr.wgsl, shadow.wgsl)
    ├── js/                            # Focused ES2022 modules (renderer, pipelines, gltf_gpu_loader, ubo_layout, controls, ...)
    ├── tsconfig.json / package.json   # Strict checkJs configuration & native ES module manifest
    └── dist/bgl_engine.wasm           # Freestanding WebAssembly runtime (64 C-ABI exports)
```

---

## Real-Time Rendering Pipeline

Every frame records a backend-agnostic multi-pass GPU command stream into an `rhi::CommandEncoder` (replayed onto Vulkan 1.3 or WebGPU): a **Directional Shadow Depth Pre-Pass** (`2048×2048 Depth32Float`), an optional **Desktop Hybrid RT Pre-Pass** (1x G-Buffer + half-res/full-res RT Shadows and RTAO with temporal + À-Trous denoising), a **4x MSAA Split HDR Forward+ PBR Pass** (`Opaque` -> `Opaque Copy 5-Mip Chain` -> `Atmospheric Skybox` -> `RT Reflections` -> `Transparent & Transmission` + `Selection Outline`), the **`PostProcessPass` Suite** (`Depth Linearize` -> `Half-Res GTAO + Bilateral Blur` -> `5-Mip Bloom` -> `GPU Auto-Exposure` -> `View-space SSR / Bokeh DoF / God Rays / Color Grading / Tonemapping` -> `FXAA 3.11`), and the final **2D SDF Studio UI & HarfBuzz Overlay**. Desktop builds can also switch into a **Progressive Compute Path Tracer**.

```mermaid
flowchart LR
    subgraph Pass1["1. Shadow Depth Pre-Pass (2048×2048 Depth32Float)"]
        LightMat["ComputeDirectionalLightMatrix()\nOrthoRH_ZO fitted to Scene AABB"]
        QuadShadow["Quadtree Frustum Culling\n(Light Space)"]
        ShadowVS["shadow.wgsl (LOD1 / Mask Discard)"]
        ShadowTex["shadowDepthTexture_\n(Hardware Depth Bias)"]
        LightMat --> QuadShadow --> ShadowVS --> ShadowTex
    end

    subgraph Pass2["2. 4× MSAA Split HDR PBR Pass (RGBA16Float)"]
        Opaque["Opaque PBR Pass\n1024-Cluster Forward+ & IBL"]
        OpaqueMip["5-Mip Opaque Copy\n(Rough Frosted Transmission)"]
        Skybox["Rayleigh/Mie + FBM Skybox"]
        Trans["Transparent & Volume Refraction\n+ 3D Selection Outline"]
        Opaque --> OpaqueMip --> Skybox --> Trans
    end

    subgraph Pass3["3. Post-Processing & SDF UI"]
        Post["Depth Linearize + Half-Res GTAO\n5-Mip Bloom + Auto-Exposure\nHi-Z SSR + DoF + God Rays + FXAA"]
        UI["Retained UiContext SDF Studio\n(Frosted Glass Backdrop)\n+ HarfBuzz Debug Overlay"]
        Post --> UI
    end

    ShadowTex -->|"Group 0 Depth + Comparison Sampler"| Opaque
    Trans --> Post
```

### 1. Bump Mapping & Tangent-Space Normal Mapping (`[V]` / `--no-bump`)
- **MikkTSpace / Lengyel Tangent Generation (`MeshPrimitive::ComputeTangents()`):**
  When a glTF primitive omits explicit `TANGENT` attributes, the loader computes per-vertex tangents $\mathbf{T}$ and bitangents $\mathbf{B}$ from triangle edges $(\Delta \mathbf{p}_1, \Delta \mathbf{p}_2)$ and UV deltas $(\Delta u_1, \Delta v_1, \Delta u_2, \Delta v_2)$, orthogonalized via Gram-Schmidt against the vertex normal $\mathbf{N}$:
  $$\mathbf{T}' = \text{normalize}\!\left(\mathbf{T} - \mathbf{N}(\mathbf{N} \cdot \mathbf{T})\right), \quad w = \text{sign}\!\left((\mathbf{N} \times \mathbf{T}) \cdot \mathbf{B}\right) \in \{-1, +1\}$$
- **Normal & Screen-Space Height Bump Perturbation:**
  In `pbr.wgsl`, when `MaterialFlags::EnableBumpMapping` is active, tangent-space normal maps (`normalTexture`) are combined with screen-space height derivatives (`dpdx(height)`, `dpdy(height)`) to perturb the shading normal $\mathbf{N}$ along $\mathbf{T}$ and $\mathbf{B}$ controlled by `ubo.bumpScale`. All derivatives and texture samples execute in uniform control flow prior to alpha-mask `discard`.

### 2. Mip-Mapping with Normal-Map Vector Renormalization (`[L]` / `--no-mipmaps`)
- **Full Mip Pyramid Generation (`CalculateMipLevels` & `GenerateNextMipLevel`):**
  Every 2D texture generates $\lfloor \log_2(\max(W, H)) \rfloor + 1$ mip levels down to $1 \times 1$.
  - **Color & Material Maps (`isNormalMap = false`):** 2x2 box-filter downsampling preserving average luminance and alpha coverage.
  - **Normal Maps (`isNormalMap = true`):** Decodes 4 parent texels into 3D vectors $\mathbf{n}_i \in [-1, 1]^3$, averages, and renormalizes $\bar{\mathbf{n}} = \text{normalize}(\sum \mathbf{n}_i)$ before re-packing to `RGBA8Unorm`, avoiding normal-length decay at oblique angles.
- **Live Sampler Switching:**
  Pressing **`L`** toggles `PipelineManager::SetMipmappingEnabled()`, rebuilding material bind groups between `defaultSampler_` (**16x Anisotropic Trilinear**, `lodMaxClamp = 32.0`) and `noMipSampler_` (**Base Mip 0 Only**, `lodMaxClamp = 0.0`).

### 3. Directional Shadow Mapping with 12-Tap Rotated Poisson PCF (`[M]` / `--no-shadows`)
- **Scene-Fitted Orthographic Light Projection (`ComputeDirectionalLightMatrix`):**
  Constructs a right-handed zero-to-one orthographic projection (`glm::orthoRH_ZO`) centered on `sceneAABB.Center()` with radius $R = \max(\|\text{Extents}\|, 5.0)$ enclosing all 8 transformed scene AABB corners plus a $15\%$ light-space safety margin inside WebGPU clip space $[-1, 1]^2 \times [0, 1]$.
- **Dedicated Shadow Pass & Adaptive Poisson PCF (`ShadowPass`, `pbr.wgsl`):**
  Executes a `2048×2048` `Depth32Float` pre-pass over `LOD1` proxy slices (binding dynamic per-draw UBOs, material alpha-mask textures, and skeletal skinning SSBOs without binding `shadowDepthTexture_` for read/write hazard safety). In `pbr.wgsl`, `sampleShadowPCF()` evaluates a **12-tap rotated Poisson disk PCF** kernel (jittered per pixel via interleaved gradient noise) on `LOD0`/`LOD1` and a 1-tap `textureSampleCompareLevel` on `LOD2`/`LOD3`.

### 4. Environment Cubemap Reflections & Specular IBL (`[R]` / `--no-reflections`)
- **GPU-Prefiltered 6-Face Roughness Cubemap (`PipelineIBL`):**
  Generates a **$128 \times 128 \times 6$ `rhi::TextureViewDimension::Cube` (`RGBA16Float`) texture with 8 GGX mip levels** via compute shaders (`ggx_prefilter.wgsl`, `roughness` $\in [0, 1]$), alongside $L_2$ Spherical Harmonics diffuse irradiance and $128\times 128$ Split-Sum BRDF LUT (`brdf_lut.wgsl`). Custom `.hdr`/`.exr` equirectangular maps scale face size cleanly between $64\times 64$ and $256\times 256$.
- **Karis Split-Sum Specular & Clearcoat IBL:**
  Samples `textureSampleLevel(envCubemap, defaultSampler, R, roughness * maxMip)` along $\mathbf{R} = \text{reflect}(-\mathbf{V}, \mathbf{N})$ and applies the $128\times 128$ Split-Sum BRDF LUT plus clearcoat reflection weighting.

### 5. Desktop Compute-Shader Ray Tracing & Progressive Path Tracer (`[Ctrl+R]` / `[Ctrl+P]`)
- **2-Level Binned-SAH BVH2 (`RayTracingScene`, `RayTracingSceneBvh.cpp`):**
  Builds compact 32-byte `RtBvhNode` bottom-level trees (`BLAS`) per unique `MeshPrimitive` in parallel across `ThreadPool` alongside a dirty-tracked scene-level `TLAS` (`RtInstance`, 176 bytes) supporting `EXT_mesh_gpu_instancing` and small-scale glTF transforms (`abs(det) >= 1e-24`).
- **128-Slot Bindless Texture Arrays (`Context.cpp`, `rt_traversal.wgsl`):**
  Queries RHI bindless capabilities (Vulkan descriptor indexing / `wgpu-native` `TextureBindingArray` with non-uniform indexing and partially bound arrays) so secondary ray hits sample base-color textures from `@group(2)` `binding_array<texture_2d<f32>, 128>`, falling back seamlessly to material factor shading when bindless slots are unavailable.
- **Hybrid RT Passes & Temporal / À-Trous Denoiser (`RayTracingPass`, `rt_denoise.wgsl`, `rt_denoise_hdr.wgsl`):**
  Renders a 1x `G-Buffer` (`rt_gbuffer.wgsl`), traces jittered soft sun + up to 3 punctual light shadows (`rt_shadows.wgsl` -> `@group(0) @binding(6)` in `pbr.wgsl`), 2-sample cosine RTAO (`rt_ao.wgsl` overriding GTAO in `PostProcessPass`), and 1-bounce GGX specular reflections (`rt_reflections_core.wgsl`, suppressing SSR and blending smoothly across `roughness` $\in [0.40, 0.65]$), stabilized via temporal reprojection, 3-step À-Trous spatial filtering, and bilateral half-res upsampling.
- **Progressive Compute Path Tracer (`rt_pathtrace_core.wgsl`, `[Ctrl+P]`):**
  Accumulates multi-bounce diffuse, GGX specular, and dielectric transmission paths in a linear fp32 `pathAccum` storage buffer (`1`–`6` bounces) using Next-Event Estimation (NEE) and Russian Roulette, automatically resetting accumulation on camera, light, or scene changes and reporting non-blocking `rhi::QuerySetHandle` GPU timings in `DebugOverlay` and `"Desktop Ray Tracing"` Studio UI (`BGL_PLATFORM_WASM` safely retains raster/IBL/GTAO/SSR rendering).

---

## Spatial Quadtree Partitioning & Frustum Culling

To maintain stable frame times on multi-mesh scenes such as Sponza (103 primitives, 69 textures), the engine uses a hierarchical 4-way **Quadtree spatial partition** on the XZ ground plane.

```mermaid
flowchart TD
    Root["Root Quadtree Node\n[looseBounds_ enclosing scene]"]
    NW["NW Quadrant\n(Child 0)"]
    NE["NE Quadrant\n(Child 1)"]
    SW["SW Quadrant\n(Child 2)"]
    SE["SE Quadrant\n(Child 3)"]

    Root --> NW
    Root --> NE
    Root --> SW
    Root --> SE

    ItemA["Contained Primitive A\n(Fully inside NW)"] --> NW
    ItemB["Spanning Primitive B\n(Straddles X or Z boundary)"] --> Root
```

### Key Mechanisms

1. **Strict `ContainsXZ` Containment:**
   Primitives are pushed into child quadrants only if their world-space AABB fits within that quadrant on the XZ plane:
   $$\text{inner.min} \ge \text{outer.min} - \epsilon \quad \text{and} \quad \text{inner.max} \le \text{outer.max} + \epsilon$$
   Primitives straddling dividing boundaries stay at the parent node level.

2. **Loose Bounding Boxes (`looseBounds_`):**
   Each Quadtree node maintains a bounding box enclosing all contained primitives and descendant subtrees:
   - If `!frustum.IntersectsAABB(looseBounds_)`, the entire quadrant subtree is culled in one check.
   - Geometry extending outside geometric quadrant lines is not clipped or culled prematurely.

3. **WebGPU $[0, 1]$ Depth Frustum Extraction:**
   Frustum planes use Gribb-Hartmann extraction adapted for WebGPU's right-handed zero-to-one clip space (`perspectiveRH_ZO`):
   - Near plane: $Z_{\text{clip}} \ge 0 \implies \text{row}_2 \cdot P \ge 0$
   - Far plane: $Z_{\text{clip}} \le W_{\text{clip}} \implies (\text{row}_3 - \text{row}_2) \cdot P \ge 0$

4. **Sponza Courtyard Frustum Culling (`QuadtreeTest.SponzaFrustumCullingDiagnostic`):**
   `assets/Sponza.glb` (`103` primitives partitioned across `53` loose-bounds Quadtree nodes) is verified against an interior courtyard perspective camera at `(-0.5, 2.0, -0.3)` (`45°` FOV, `16:9` aspect), asserting strict subset visibility along all four horizontal cardinal views (`+X`, `-X`, `+Z`, `-Z`).

---

## Building and Running

### Prerequisites

- C++23 compiler (GCC 13+ or Clang 17+)
- CMake 3.28+
- Ninja
- Conan 2.x
- Vulkan SDK and GPU drivers with WebGPU support

### 1. Install Dependencies with Conan

```bash
conan install . -s build_type=Release --build=missing --lockfile=conan.lock
```

### 2. Configure and Build

```bash
cmake -B build/Release -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=build/Release/generators/conan_toolchain.cmake \
  -DBGL_ENABLE_PNG=ON \
  -DBGL_ENABLE_JPEG=ON \
  -DBGL_ENABLE_WEBP=ON \
  -DBGL_ENABLE_KTX=ON

cmake --build build/Release -j$(nproc)
```

> [!NOTE]
> Texture decoders can be toggled individually at configure time (e.g., `-DBGL_ENABLE_KTX=OFF` or `-DBGL_ENABLE_WEBP=OFF`).

### 3. Run the Test Suite

```bash
# Run C++ unit tests, layering check, smoke test, and Web/WebGPU Node suites via CTest
ctest --test-dir build/Release --output-on-failure -E BrowserE2ETest

# Filter C++ GoogleTest suites directly
./build/Release/bgl_unit_tests --gtest_filter=QuadtreeTest*
./build/Release/bgl_unit_tests --gtest_filter="*RayTracing*"
```

### 4. Launch Native Desktop Viewer

The executable resolves relative RPATHs to its shared libraries and WebGPU backend:

```bash
# Default scene (Sponza.glb)
./build/Release/bgl_viewer

# CLI help and hotkeys
./build/Release/bgl_viewer --help

# Query compiled image/asset format support
./build/Release/bgl_viewer --formats

# Load a glTF/GLB from local disk or HTTP/HTTPS URL
./build/Release/bgl_viewer --asset assets/ToyCar.glb -w 1600 -H 900 --log-level debug
./build/Release/bgl_viewer https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/main/Models/BoxTextured/glTF/BoxTextured.gltf

# Visualize 3D Quadtree partitions
./build/Release/bgl_viewer --quadtree

# Test crash signal handler
./build/Release/bgl_viewer --test-crash segv
```

#### Command-Line Arguments

| Option | Argument | Description | Default |
| :--- | :--- | :--- | :--- |
| `-h`, `--help` | — | Display formatted help screen with arguments and controls | — |
| `-v`, `--version` | — | Print engine version string | `1.6.0` |
| `--formats` | — | Query compiled texture decoders and `libcurl` availability | — |
| `-a`, `--asset` | `<path\|url>` | Load `.glb` or `.gltf` model from path or HTTP/HTTPS URL | Auto-detect |
| `--backend` | `<auto\|vulkan\|webgpu>` | Select RHI backend at runtime (also configurable via `BGL_BACKEND`) | `auto` |
| `--validation` | — | Enable backend GPU validation layers (Vulkan validation / WebGPU debug) | `Disabled` |
| `-w`, `--width` | `<pixels>` | Initial window width | `1280` |
| `-H`, `--height` | `<pixels>` | Initial window height | `720` |
| `-l`, `--log-level` | `<level>` | Log level (`trace`, `debug`, `info`, `warn`, `error`) | `info` |
| `--no-skybox` | — | Start with procedural atmospheric skybox disabled | `Enabled` |
| `--no-hud` | — | Start with Debug Overlay HUD hidden | `Visible` |
| `--no-bounds` / `--bounds` | — | Hide / show 3D wireframe bounding boxes | `Visible` |
| `--quadtree` | — | Start with 3D Quadtree partitions visible | `Disabled` |
| `--no-bump` / `--bump` | — | Toggle tangent-space normal & bump mapping | `Enabled` |
| `--no-mipmaps` / `--mipmaps` | — | Toggle 16x anisotropic mipmapping vs Mip-0 | `Enabled` |
| `--no-shadows` / `--shadows` | — | Toggle directional shadow mapping (2048x2048 12-tap Poisson PCF) | `Enabled` |
| `--no-reflections` / `--reflections` | — | Toggle environment cubemap reflections (IBL) | `Enabled` |
| `--no-ao` / `--ao` | — | Toggle glTF ambient occlusion & micro-cavities | `Enabled` |
| `--no-occlusion` / `--occlusion` | — | Toggle Quadtree hierarchical occlusion culling | `Enabled` |
| `--no-lod` / `--lod` | — | Toggle multi-level mesh & shader LOD (`LOD0`–`LOD3`) | `Enabled` |
| `--auto-lod` / `--no-auto-lod` | — | Enable / disable adaptive 60 FPS Auto-LOD | `Disabled` |
| `--lod-bias` | `<0.25-4.0>` | Screen-space error LOD distance bias multiplier | `1.0` |
| `--lod-heatmap` | — | Start in LOD heatmap diagnostic mode | `Disabled` |
| `--debug-view` | `<lit\|lod\|normals\|pbr\|uv>` | Select initial diagnostic shading mode | `lit` |
| `--rain` / `--snow` / `--fog` / `--smoke` | — | Start with Rain, Snow, Fog, or Smoke shader active | `Clear` |
| `--weather` | `<clear\|rain\|snow\|fog\|smoke>` | Select initial weather mode | `clear` |
| `--weather-intensity` | `<0.0-2.0>` | Weather density/particle multiplier | `1.0` |
| `--wind` | `<-1.0-1.0>` | Lateral wind direction and speed | `0.3` |
| `--time` | `<0.0-24.0>` | Initial time of day in hours | `14.0` |
| `--day-night-cycle` | — | Enable continuous day/night progression | `Disabled` |
| `--day-night-speed` | `<hrs/sec>` | Day/night cycle speed multiplier | `1.0` |
| `--test-crash` | `[segv\|abrt\|fpe]` | Trigger test crash for signal/stacktrace verification | `segv` |
| `--headless` | — | Headless CI smoke mode (renders 10 frames and exits) | `Disabled` |

#### Desktop Controls

- **Mouse / Picking**: `LMB + Drag` Orbit, `RMB / Shift + Drag` Pan, `Scroll Wheel` Zoom, `Double-Click / MMB` Pick node (`RayPicker`) & show 3D Selection Outline.
- **Studio UI & Overlays**: `F1` Wireframe Overlay, `F2` SDF Studio Settings UI (19-model selector, async loading progress bar, scene tree, theme customizer, desktop RT controls), `O` / `F3` Debug Overlay HUD.
- **PBR & Lighting**: `V` Bump/Normal Mapping, `L` 16x Aniso Mipmapping, `M` PCF Shadows, `R` Specular IBL Reflections, `U` Ambient Occlusion, `P` Parallax Occlusion Mapping, `E` Environment Preset, `[` / `]` Rotate Environment (-5° / +5°), `K` Skybox Mode (`Sharp` / `Blurred` / `Hidden`).
- **Desktop Ray Tracing**: `Ctrl+R` Toggle Desktop Hybrid Ray Tracing (Shadows, RTAO, 1-Bounce GGX Reflections), `Ctrl+P` Toggle Progressive Compute Path Tracer.
- **Post-Processing & Exposure**: `X` Cycle Tonemapper (`Khronos PBR Neutral` / `AgX` / `ACES`), `Z` Emissive HDR Bloom, `G` GTAO/SSAO, `J` Sun Lens Flare, `Shift + (+ / -)` Exposure.
- **Weather & Diurnal Sun**: `Y` Cycle Weather (`Clear` / `Rain` / `Snow` / `Fog` / `Smoke`), `F4`–`F7` Direct Weather Toggles, `I` / `F8` Auto Day/Night Cycle, `,` / `.` Step Time (-30m / +30m).
- **Culling, LOD & Views**: `B` AABB Wireframes, `Q` Quadtree Boundaries, `H` Hi-Z Occlusion Culling, `N` / `F9` Cycle Diagnostic View, `F10` LOD Heatmap, `F11` Multi-Level LOD, `F12` Auto-LOD, `;` / `'` LOD Bias (-0.15 / +0.15).
- **Camera & Streaming**: `W`/`A`/`S`/`D` + Arrows Move, `+` / `-` Zoom, `F` Focus Selection/Bounds, `C` Orbit / Fly Mode, `T` Turntable, `Ctrl+1..9` / `1..9` Camera Bookmarks, Drag & Drop `.glb`/`.gltf` or HTTP/HTTPS URL, `ESC` Exit.

---

## Generating & Browsing Doxygen API Documentation

HTML API documentation (with module groups, Graphviz collaboration/dependency SVGs, treeview, and MathJax equations) is generated from [`Doxyfile`](https://github.com/bkuolt/web-assembly-demo/blob/main/Doxyfile) and published automatically to GitHub Pages via [`.github/workflows/pages.yml`](https://github.com/bkuolt/web-assembly-demo/blob/main/.github/workflows/pages.yml):

- **Online:** [bkuolt.github.io/web-assembly-demo/docs](https://bkuolt.github.io/web-assembly-demo/docs/)
- **Generate Locally:**
  ```bash
  doxygen Doxyfile
  # Or via Taskfile / CMake:
  task docs
  cmake --build build/Release --target docs
  ```
  Open `build/docs/html/index.html` locally to view the generated HTML site.

---

## WebAssembly Browser Viewer & Minimal Packaging

### Hosted Browser Viewer

You can run the WebAssembly and WebGPU viewer directly in a supported desktop browser (Chrome / Edge / Firefox Nightly with WebGPU enabled) without installing local build tools:

- **GitHub Pages (Primary):** [https://bkuolt.github.io/web-assembly-demo/](https://bkuolt.github.io/web-assembly-demo/)

### Serving the Web Viewer Locally

```bash
task run-web
# or directly (serves web/ and mounts single-source /assets/*):
python3 scripts/serve_web.py --port 8080
```

Open `http://localhost:8080` for:
- Streaming WebAssembly startup via `WebAssembly.instantiateStreaming`
- Real-time download progress tracking (received MB, total size, percentage, `MB/s`)
- Toast notifications for network errors, parse failures, and WebGPU initialization diagnostics
- Structured console logs (`[Engine]`, `[Wasm]`, `[WebGPU]`, `[Network]`, `[glTF]`, `[Perf]`)
- Interactive scene graph tree, collapsible glTF 2.0 JSON inspector, and AABB geometry telemetry
- Quick toggles (`[B]` Bounds, `[Q]` Quadtree, `[K]` Skybox, `[O]` HUD) and 19 built-in sample models (`ToyCar`, `Sponza`, `RobotExpressive`, `Soldier`, Khronos samples)

### Minimal Web Distribution Archive

```bash
cmake --build build/Release --target package_web
# or directly:
python3 scripts/package_web.py
```

Produces `dist/bgl_web_app_minimal.zip` (~5.8 MB) with the web runtime and core assets while excluding large benchmark `.glb` files.

---

## Test Suite Overview

The repository includes **373 C++ GoogleTests across 52 suites**, static module-layering and WGSL/SPIR-V contract checks (`LayeringCheck`, `ShaderSyncCheck`), headless GPU smoke checks (`NativeHeadlessSmokeTest` across Vulkan 1.3 and WebGPU), **85 Node.js ES2022 web unit tests** (`tests/web/suite_*.js`), a 14-step headless WebGPU/WASM pipeline check (`WebGPUPipelineTest`), ASan/UBSan sanitizer presets and CI smoke runs, and cross-browser Chrome/Firefox E2E tests (`BrowserE2ETest`).

| Verification Layer | Command / Target | Coverage Scope |
| :--- | :--- | :--- |
| **Core, Memory & Networking** | `bgl_unit_tests` (`TypesMath`, `Camera`, `MemoryPool`, `ThreadPool`, `NetworkFetcher`, `CrashHandler`) | AABB/Ray/Frustum math, 96-byte `Vertex` layout, block pools & PMR arenas, concurrent `ParallelFor`, URI/SSRF filtering, RAM/VRAM counters, and async-signal-safe crash diagnostics. |
| **C++23 RHI & Shader Parity** | `bgl_unit_tests` (`RhiTest`, `ShaderManager`, `WgslCompilation`, `GoldenImageTest`) + `ShaderSyncCheck` | Generational `SlotPool` ABA safety, 256-byte texture pitch staging, indirect draw/clear, 100% WGSL + SPIR-V validation, native/web shader sync, and pixel-level Vulkan 1.3 vs. WebGPU parity. |
| **GPU Rendering & Ray Tracing** | `bgl_unit_tests` (`RenderingFeatures*`, `RayTracing*`, `PostProcess*`, `Sprite*`) | Forward+ clustering, Split-Sum IBL, PCF shadow matrices, POM, weather/diurnal sun, `GpuCuller`/`GpuRayPicker`, 2-level SAH BVH2, headless hybrid RT & path tracing, and 2D/3D HDR sprites. |
| **Scene, glTF & Decoders** | `bgl_unit_tests` (`GltfLoader`, `SceneMesh`, `Quadtree`, `RayPicker`, `Animation`, `TextureDecoder*`) | `fastgltf` KHR extensions, async progress/cancellation, cycle-safe `SceneTraversal`, 4-tier LODs, Sponza Quadtree/Hi-Z culling, skeletal skinning/morphs, and PNG/JPEG/WebP/KTX2/HDR/EXR bounds guards. |
| **Retained SDF UI & Fonts** | `bgl_unit_tests` (`RetainedUI*`, `TextRendering`, `UiFont*`) | Retained `UiContext`/`UiWidget` lifecycle, callback re-entrancy safety, two-pass layout, tabs/dropdowns/modals/color pickers, FreeType 2 SDF atlases, and HarfBuzz Unicode shaping. |
| **Public SDK, CLI & Layering** | `bgl_unit_tests` (`EnginePublicApi`, `Entity*`, `InputState`, `CommandLine`) + `LayeringCheck` | Backend-free `<bgl/bgl.hpp>` headers (`check_layering.py`), `Engine`/`Entity`/`RenderSettings` contracts, `SoundEngine` spatial safety, and table-driven CLI parsing. |
| **Web ES2022 & WASM Suites** | `node tests/test_web_unit.js` (85 tests) & `node tests/test_webgpu_path.js` | Matrix/frustum math, std140 512-byte UBO offsets, Cook-Torrance/POM WGSL contracts, GLB bounds security, URL/CSP validation, 4-tier LODs, `bgl_engine.wasm` (64 exports), and zero-allocation WebGPU draw loop. |
| **Sanitizers & Browser E2E** | `cmake --preset sanitizers` & `python3 tests/test_browsers_e2e.py` | ASan + UBSan unit & headless viewer verification, plus live Chrome (CDP) and Firefox (Marionette) WebGPU rendering checks. |

---

## Changelog & Release History

See [**CHANGELOG.md**](CHANGELOG.md) for the consolidated milestone release notes:

- **[1.6.0](CHANGELOG.md#160---2026-12-12)**: Single-source `VERSION` and deduplicated `assets/` (+ `scripts/serve_web.py`), zero-bundler ES2022 browser modules (`web/app.js`, standalone `web/shaders/*.wgsl`, `ubo_layout.js`), C++23 hotspot decomposition (`UiTree`/`UiInput`/`Gui`/`NetworkUri`/`ApplicationUITabs`), modularized C++ and Node.js test suites (373 C++ + 85 Web unit tests), `ShaderSyncCheck` & SPIR-V `--check` CI gates, `sanitizers` preset, `SHA256SUMS.txt` release checksums, and consolidated tags/docs.
- **[1.1.0 – 1.5.0](CHANGELOG.md#110---150---2026-12-06)**: Backend-agnostic C++23 RHI (`bgl::rhi` with runtime Vulkan 1.3 & WebGPU backends and SPIR-V `#embed` shaders), backend-free public SDK (`<bgl/bgl.hpp>`, `EngineCore`, `samples/01..03`), retained-mode 2D SDF UI (`UiContext`/`UiWidget`), desktop 2-level SAH BVH hybrid ray tracing & progressive path tracer, 2D/3D HDR sprites, SSRF/CSP/bounds security hardening, and freestanding `bgl_engine.wasm` (64 exports) + browser WebGPU shadows/IBL/skybox parity.
- **[1.0.0](CHANGELOG.md#100---2026-11-16)**: Production C++23 glTF 2.0/2.1 PBR foundation (`0.6.0`–`1.0.0` consolidated): RAII GPU handle lifecycle, Conan 2.x deterministic build, Zero-GLFW SDL2 runtime, multithreaded `fastgltf` + KTX2/HDR/EXR ingestion, Cook-Torrance GGX PBR, Split-Sum IBL, 1024-cluster Forward+, 2048 PCF shadows, POM, weather, skeletal skinning, 4-tier LODs, XZ Quadtree + Hi-Z culling, and WebGPU browser viewer.

---

## License

MIT License. See [LICENSE](LICENSE) for details.
