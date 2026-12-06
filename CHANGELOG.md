# Changelog

All notable changes to **WebAssembly and WebGPU Demo (bgl-Engine)** are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

---

## [Unreleased]

### WebAssembly, WebGPU RHI & Browser Modularization Pass
- **C++23 RHI & Freestanding WASM Core (`src/rhi/webgpu/`, `src/wasm/`):**
  - Guarded `wgpuSurfacePresent` under `#if defined(BGL_PLATFORM_NATIVE)` (avoiding `emdawnwebgpu` abort), switched browser adapter/device and validation error pops to `WGPUCallbackMode_WaitAnyOnly` + `wgpuInstanceWaitAny`, enabled surface `CopySrc` on WASM when configured, and fixed `ToWgpuStr`/`FromWgpuStr` empty-string handling plus `ReadBufferSync` heap-allocated `SyncReadState`.
  - Fixed `FastSin` domain reduction over `[-pi, pi]` (`< 2e-4` error), rejected empty exponent floats (`"1e"` / `"1e+"`) in `WasmGltfScanner::ParseJsonFloat`, constrained `ExtractSceneVec3Bounds` strictly to mesh `POSITION` accessors (falling back when omitted), and added pitch-aware Fly-mode translation in `bgl_camera_move`.
- **Browser WebGPU Modularization & Rendering Fixes (`web/js/`, `web/app.js`, `web/index.html`):**
  - Split `web/js/renderer.js` (~3,092 -> ~530 lines) into focused modules: `js/lod.js` (`BglLodTools`), `js/animation.js` (`BglAnimator`), `js/pipelines.js` (`BglWebGpuPipelines`), and `js/gltf_gpu_loader.js` (`BglGltfGpuLoader`).
  - Added cutout `fs_shadow_mask` pipelines, double-sided skinned shadows, texel-snapped light-space shadow bounds with smooth noon `lookAt` up vector and reduced PCF leakage, gamma-correct `fs_mip_srgb` downsampling, UV-scale-corrected POM stepping, diurnal sun specular reflections, Early-Z skybox draw ordering, GPU allocation rollback on `loadModel` errors, and parallel `.bin` fetches.

---

## [1.5.0] - 2026-12-06

### Runtime Hardening, Subsystem Modularization & Documentation Consolidation
- **UI & Engine Lifetime Safety (`src/ui/`, `src/engine/`, `apps/viewer/`):**
  - Eliminated retained-UI callback re-entrancy and slot-vector invalidation hazards in `UiInput::SyncBindings` and `UiInput::HandleNodePointer` by snapshotting node IDs and copying bound values/callbacks before invocation.
  - Replaced function-local `static` SDL cursor/clipboard state in `Engine::Impl` and `Application` with instance members and deterministic `SDL_FreeCursor` teardown on shutdown.
- **RHI & Shader Safety (`src/rhi/`, `web/js/shaders.js`):**
  - Fixed Vulkan `CopyTextureToBuffer` row-length scaling for 4x4 block-compressed textures and `Tex3D` depth extents, gated `SetBlendConstant`/`SetStencilReference` safely, freed allocated descriptor sets on `CreateBindGroup` error paths, and removed dead allocation code in `WebGpuResources.cpp`.
  - Fixed degenerate zero-vector fallback normals in `getTBN` inside `web/js/shaders.js` and added `scripts/check_shader_sync.py` to verify alignment between native `pbr.wgsl` / `uniforms.wgsl` and web WGSL shaders.
- **Subsystem Modularization (`src/ui/`, `src/gpu/`, `src/engine/`, `apps/viewer/`):**
  - Split `UiContext::EmitNodeSelf` into per-widget helpers and centralized box-style resolution (`ResolvedBoxStyle`); deduplicated ~40 `bgl::gui::Widget` wrappers via `detail::GuiAccess::WithWidget` / `QueryWidget`.
  - Introduced `gpu::FrameView` to replace 12-parameter camera/viewport lists across `PipelineManager` render and preparation paths, extracted shared `CollectNodeInstanceTransforms` into `DrawHelpers.hpp`, and split `Application::Update` and `Application::BuildSettingsUI` into focused section builders.
- **Build, Tests & Documentation Consolidation:**
  - Added `BGL_SOURCE_DIR` working-directory auto-resolution in `tests/test_main.cpp`, consolidated docs (`docs/ROADMAP.md`, updated `README.md`, `AGENT_INSTRUCTIONS.md`, `docs/ARCHITECTURE.md`, `docs/WGSL_SHADER_CONTRACTS.md`, `web/README.md`), and verified `373/373` C++ unit tests, `83/83` Web unit tests, WebGPU E2E pipeline tests, `check_layering.py`, `check_shader_sync.py`, `clang-format`, and `doxygen` (`0` warnings).

---

## [1.4.1] - 2026-12-06

### WebGPU & Vulkan RHI Hardening, Unified Scene Traversal, Browser WebGPU Fixes & Parity Verification
- **C++23 RHI & WebGPU Backend (`src/rhi/`):**
  - Hardened `WebGpuBackend::WriteBuffer` against 4-byte partial-tail corruption, added automatic 256-byte row-pitch staging in `WriteTexture`, retained `wgpuBufferAddRef` across `MapReadAsync` callbacks, gated synchronous error-scope pops on `enableValidation_`, negotiated `DepthClipControl`, honored `DeviceConfig` VSync/sRGB preferences, and wired `ClearBuffer`, `DrawIndirect`, `DrawIndexedIndirect`, stencil/blend state, debug groups, and pipeline override constants across WebGPU and Vulkan.
- **GPU Pipeline, WGSL/SPIR-V Parity & Unified Traversal (`src/gpu/`, `src/scene/`):**
  - Consolidated all scene-graph walks onto `SceneTraversal.hpp` (`TraverseNodeSubtree`, `TraverseSceneNodes`, `TraverseSceneNodesMutable`, `TraverseSceneTransforms`) with zero `const_cast` in `src/gpu/`.
  - Batched `EncodeGpuMipChain` into a single `CommandEncoder` submission, upgraded `AabbRenderer` to a 16-slot 256-byte dynamic-offset uniform ring, enforced monotonic sRGB/normal classification for shared textures, switched `GpuCuller` atomic counter resets to in-band `ClearBuffer`, wired punctual scene lights into post-opaque RT reflections, fixed `NaN`-safe strict-weak-ordering draw sorting, and synchronized all 32 precompiled `.spv` shaders (`mipgen.wgsl` 3x3 polyphase NPOT filter, `tonemap.wgsl` sRGB dither parity).
- **WebAssembly & Browser WebGPU Refactor (`src/wasm/`, `src/rhi/webgpu/`, `web/`, `scripts/`):**
  - Ported `bgl::rhi` WebGPU backend (`src/rhi/webgpu/*`, `Backend.hpp`, `ThreadPool.*`, `CMakeLists.txt`) to compile natively against Emscripten `--use-port=emdawnwebgpu` (C++23) with `#canvas` surface selection and `wgpuInstanceProcessEvents` polling (`ADR-0003`).
  - Modularized freestanding WASM core into `WasmAllocator.hpp`, `WasmGltfScanner.hpp` (including JSON float & VEC3 accessor bounds scanning), and `wasm_bridge.cpp` with unified `scripts/build_wasm.sh` (`17,118 bytes`, `64` exports including `bgl_reset_scene`, `bgl_set_scene_bounds`, real 3D ray-AABB `bgl_pick_node`, and camera framing) plus `BglWasmBridge.syncToWasm()`.
  - Split browser client cleanly by extracting `web/js/scene_tools.js` (`BglSceneTools`: 3D ray-AABB picking, glTF camera switching, AABB & XZ quadtree wireframe overlay) and `web/js/controls.js` (`BglControls`: HUD/slider/gamepad/keyboard/Fly-mode/Occlusion handlers); implemented 2048x2048 directional 3x3 PCF shadow pass (`vs_shadow`/`vs_shadow_skinned`, `@group(2)`), mipmapped 6-face procedural cubemap IBL (`envCubemap`), procedural skybox pass (`vs_skybox`/`fs_skybox`), analytic SSAO/Bloom/Sun-Glare controls, screen-space occlusion culling, remote `.gltf` external `.bin`/relative texture URI support, inline SVG favicon, and `fs_mip_normal`.
- **Verification & English Documentation (`tests/`, `docs/`, `README.md`):**
  - Added `RenderTestHarness.hpp`, `GpuReadbackTestHelper.hpp`, real offscreen WebGPU vs. Vulkan `GoldenImageTest` parity & multi-flush `AabbRenderer` isolation tests, `WgslCompilationTest`, `SceneTraversalSafetyTest`, and Step 14/BglSceneTools/WasmSync web tests (**373 C++ GoogleTests across 52 suites + 83 Web unit tests**), and standardized all architecture/shader/roadmap docs in English.

---

## [1.4.0] - 2026-12-05

### Retained-Mode SDF UI (`UiContext`, `UiWidget`), Hardened WASM Binary & Documentation Alignment
- **Retained-Mode SDF UI Architecture (`src/ui/`, `include/bgl/Gui.hpp`, `src/engine/`, `apps/viewer/`):**
  - Replaced `ImmediateUI` with a persistent, retained-mode 2D analytical SDF UI tree (`UiContext` and copyable generational `UiWidget` handles) organized across [`UiTypes.hpp`](src/ui/UiTypes.hpp), [`UiContext.hpp`](src/ui/UiContext.hpp), [`UiTree.cpp`](src/ui/UiTree.cpp), [`UiBuilder.cpp`](src/ui/UiBuilder.cpp), [`UiLayout.cpp`](src/ui/UiLayout.cpp), [`UiInput.cpp`](src/ui/UiInput.cpp), [`UiOverlays.cpp`](src/ui/UiOverlays.cpp), and [`UiGpu.cpp`](src/ui/UiGpu.cpp).
  - Updated the public `bgl::gui` SDK (`bgl::gui::Widget`, `CreateWindow`, `CreatePanel`, reactive bindings, tooltips, hover highlights, frosted-glass modals, loading screens, and multi-font slots), simplified `bgl::App` lifecycle hooks (`OnStart` / `OnUpdate` / `OnResize` / `OnFileDrop` / `OnShutdown`), and migrated [`apps/viewer/`](apps/viewer/ApplicationUI.cpp), [`samples/01_hello_engine`](samples/01_hello_engine/main.cpp), [`samples/03_sprites_and_billboards`](samples/03_sprites_and_billboards/main.cpp), and [`tests/test_text_rendering.cpp`](tests/test_text_rendering.cpp) (`RetainedUITest` & `RetainedUiSafetyTest`).
- **WebAssembly Binary Synchronization & CI Coverage (`web/dist/`, `.github/workflows/`, `scripts/`, `Taskfile.yml`):**
  - Rebuilt tracked [`web/dist/bgl_engine.wasm`](web/dist/bgl_engine.wasm) from the hardened C++23 [`wasm_bridge.cpp`](src/wasm/wasm_bridge.cpp) (`8,948 bytes`, `54` exports, strict `env.memory`-only import, O(1) free-list coalescing, `BlockHeader` magic checks, and finite-value guards).
  - Extended `clang-tidy` CI checks in [`.github/workflows/ci.yml`](.github/workflows/ci.yml), [`scripts/run_ci_locally.sh`](scripts/run_ci_locally.sh), and [`Taskfile.yml`](Taskfile.yml) to cover `bgl::rhi` alongside `core`, `scene`, and `gpu`, and verified **342 C++ GoogleTests across 46 suites**, **80 Web unit tests**, headless Vulkan/WebGPU validation, ASan/UBSan sanitizers, and Firefox/Chrome Browser E2E.
- **English Documentation & Code Style Polish (`README.md`, `AGENT_INSTRUCTIONS.md`, `docs/`):**
  - Synchronized architecture guides, quickstart snippets, test suite inventory, and inline comments with `bgl::rhi` and the retained-mode `UiContext` architecture while maintaining 0 Doxygen warnings and 0 module-layering violations.

---

## [1.3.0] - 2026-11-29

### C++23 Render Hardware Interface (`bgl::rhi`) & Runtime Vulkan 1.3 / WebGPU Backends
- **Modular C++23 RHI (`src/rhi/`, `libbgl_rhi.so`):**
  - Introduced a backend-agnostic C++23 Render Hardware Interface (`Device`, `CommandEncoder`, `RenderPassEncoder`, `ComputePassEncoder`, generational 64-bit `Handle<Tag>` / `Unique<H>`, `SlotPool`, and `std::pmr` command recording).
  - Confined all raw `<vulkan/vulkan.hpp>`, `<vk_mem_alloc.h>`, and `<webgpu/webgpu.h>` headers strictly to `src/rhi/vulkan/` and `src/rhi/webgpu/`, enforced by [`scripts/check_layering.py`](scripts/check_layering.py).
  - Extracted dedicated Vulkan/WebGPU type conversion helpers (`VulkanTypes.cpp`, `WebGpuTypes.cpp`), `VulkanSwapchain.cpp`, unified `FillTimestampWrites` and one-shot submit helpers, and hardened buffer-offset bounds checks across command recording, `WriteBuffer`, and bind-group creation.
- **Runtime-Selectable Backends (`--backend auto|vulkan|webgpu`, `BGL_BACKEND`):**
  - Implemented the native **Vulkan 1.3** backend (`vulkan.hpp` Dynamic Rendering + Synchronization2 + VMA allocator + `StagedBindGroupState` descriptor compatibility flushing) alongside the modularized **WebGPU** (`wgpu-native`) backend.
  - Added offline WGSL → SPIR-V compilation (`scripts/compile_shaders_spirv.mjs`) and `#embed` `.spv` shader bundles for `src/gpu/`, `src/text/`, and `src/ui/`.
  - Added `bgl::rhi` parity, generational ABA safety, and multi-pipeline descriptor-switch unit tests in [`tests/test_rhi.cpp`](tests/test_rhi.cpp), alongside parameterized offscreen WebGPU & Vulkan pipeline/culler validation in [`tests/test_rendering_features.cpp`](tests/test_rendering_features.cpp) (**348 C++ GoogleTests across 52 suites**).

---

## [1.2.0] - 2026-11-22

### Comprehensive Security Hardening, Web CSP & Compliance, CI Sanitizers & Expanded Verification
- **glTF & Geometry Ingestion Hardening (`src/scene/`, `src/engine/`):**
  - Replaced unguarded recursive hierarchy traversals with disjoint-set cycle detection, explicit `visited` sets, and bounded depth limits across [`FastGltfSceneBuilder.cpp`](src/scene/FastGltfSceneBuilder.cpp), [`Scene.cpp`](src/scene/Scene.cpp), [`RayPicker.cpp`](src/scene/RayPicker.cpp), [`FastGltfLoader.cpp`](src/scene/FastGltfLoader.cpp), [`Quadtree.cpp`](src/scene/Quadtree.cpp), and [`EntityOps.cpp`](src/engine/EntityOps.cpp).
  - Enforced strict vertex (`5,000,000`), index (`15,000,000`), morph-target (`64`), sparse accessor, and `NaN`/non-finite TRS/matrix/quaternion guards across [`FastGltfParser.cpp`](src/scene/FastGltfParser.cpp) and [`Animation.cpp`](src/scene/Animation.cpp).
  - Disabled implicit `fastgltf` external buffer loading so every external buffer URI routes through [`NetworkFetcher::ResolveExternalAssetUri`](src/core/NetworkFetcher.hpp) containment and SSRF validation.
- **Texture Decoders, Font Rasterizer & UI Lifetime Safety (`src/scene/`, `src/text/`, `src/ui/`, `src/engine/`):**
  - Added header dimension, channel, row-byte, and `ktxTexture_GetDataSize()` slice bounds (`kMaxKtxMipLevels = 16`) across [`TextureDecoder.cpp`](src/scene/TextureDecoder.cpp) and non-negative finite channel sanitization in [`TextureDecoderHdr.cpp`](src/scene/TextureDecoderHdr.cpp).
  - Added bounds-safe `FT_PIXEL_MODE_MONO` / `FT_PIXEL_MODE_BGRA` rasterization in [`FontAtlas.cpp`](src/text/FontAtlas.cpp) and `64 MiB` regular-file caps in [`FontLibrary.cpp`](src/text/FontLibrary.cpp).
  - Eliminated dangling `std::span<const char* const>` lifetimes in `PendingDropdownOverlay` ([`ImmediateUI.hpp`](src/ui/ImmediateUI.hpp), [`ImmediateUIOverlays.cpp`](src/ui/ImmediateUIOverlays.cpp)), marked `EngineCore::Shutdown()` `virtual` with `override` cleanup, capped queued load cancellations, and separated texture caches cleanly by key domain in [`AssetManager.hpp`](src/scene/AssetManager.hpp).
- **Network SSRF Protection, Async-Signal-Safe Crash Handler & WASM Heap Hardening (`src/core/`, `src/wasm/`, `apps/viewer/`):**
  - Enforced HTTPS-only remote transfers, TLSv1.2+, `CURLOPT_MAXFILESIZE_LARGE`, HTTP `2xx` verification, non-local `file://` rejection, and `CurlOpenSocketCallback` POSIX socket filtering blocking RFC1918/loopback/CGNAT/link-local/IMDS SSRF targets (with `ScopedAllowLoopbackHttpForTests` for unit tests) in [`NetworkFetcher.cpp`](src/core/NetworkFetcher.cpp).
  - Made POSIX `SignalActionHandler` in [`CrashHandler.cpp`](src/core/CrashHandler.cpp) async-signal-safe (raw POSIX `write`/`sigprocmask`/`_exit`, fixed `INT64_MIN` / shift UB), added O(1) free-list coalescing + `BlockHeader` magic & range checks in [`wasm_bridge.cpp`](src/wasm/wasm_bridge.cpp), sanitized log strings via `core::SanitizeForLog`, and hardened [`CommandLine.cpp`](apps/viewer/CommandLine.cpp) against flag swallowing and non-positive dimensions.
- **WebGPU/BVH/WGSL Pipeline & Context Loss Resilience (`src/gpu/`, `src/gpu/shaders/`):**
  - Guarded BVH traversal stacks (`64` entries), TDR step caps (`4096`), out-of-bounds storage indexing, `NaN`-safe transparent sorting, outline `indexFormat` + LOD0 slicing, `ShaderManager` symlink containment, `Context::AbortFrame()`, and WebGPU device-lost/error callbacks.
- **Browser WebGPU Client & Strict CSP Hardening (`web/`):**
  - Replaced all inline `onclick`/`onchange`/`oninput` HTML attributes in [`web/index.html`](web/index.html) with `data-*` delegated listeners in [`web/app.js`](web/app.js) under `script-src-attr 'none'`, eliminated unsafe `innerHTML` and CSS selector interpolation, and added `BglNetwork.validateAssetUrl` with scheme/credential/traversal checks, `128 MiB` streaming caps, and `60s` request timeouts ([`web/js/core.js`](web/js/core.js)).
  - Added worker timeout/root-object validation and iterative cyclic hierarchy guards across [`web/gltf_worker.js`](web/gltf_worker.js), [`web/js/gltf.js`](web/js/gltf.js), and [`web/js/renderer.js`](web/js/renderer.js).
- **Build System, Toolchain Hardening & Expanded Verification (`CMakeLists.txt`, `.github/workflows/`, `tests/`):**
  - Enabled Linux ELF binary hardening (`-fPIE`, `-fstack-protector-strong`, `-D_FORTIFY_SOURCE=2`, `-Wl,-z,relro,-z,now`, `-Wl,-z,noexecstack`), `wasm-ld --stack-first`, configure-time `SHA256SUMS` verification for `libwgpu_native.so`, expanded [`check_layering.py`](scripts/check_layering.py) coverage, and added the `native-sanitizers` (ASan + UBSan) CI job in [`.github/workflows/ci.yml`](.github/workflows/ci.yml).
  - Expanded automated verification to **334 C++ GoogleTests across 51 suites** and **80 Web runtime unit tests** (`tests/test_web_unit.js`), hardened [`test_golden_image.cpp`](tests/test_golden_image.cpp) and [`test_browsers_e2e.py`](tests/test_browsers_e2e.py) (ephemeral ports, CDP console/exception checks, and live delegated UI toggle assertions under strict CSP), and added adversarial regression coverage across loaders, decoders, SSRF networking, CLI parsing, and UI lifetimes.

---

## [1.1.0] - 2026-11-22

### Modularity, Security Hardening, Documentation & Test Coverage (`src/`, `apps/viewer/`, `web/`, `tests/`, `.github/`, `docs/`)
- **Input & Parser Security Hardening:**
  - Enforced cross-scheme subresource containment in [`NetworkFetcher::ResolveExternalAssetUri`](src/core/NetworkFetcher.hpp) across [`FastGltfLoader.cpp`](src/scene/FastGltfLoader.cpp) and [`FastGltfParser.cpp`](src/scene/FastGltfParser.cpp) (blocking `file://` / local path escalation from remote `http(s)://` or inline `data:` glTF payloads), plus control-character and `%00` NUL-byte rejection in `FetchSync`.
  - Added pre-decode dimension bounds (`WebPGetInfo`, JPEG `image_width`/`image_height` before `jpeg_start_decompress`) and overflow-safe slice/64-bit bounds arithmetic across [`TextureDecoder.cpp`](src/scene/TextureDecoder.cpp), [`TextureDecoderHdr.cpp`](src/scene/TextureDecoderHdr.cpp) (OpenEXR/HDR), and [`wasm_bridge.cpp`](src/wasm/wasm_bridge.cpp), alongside DOM `textContent` construction in [`web/app.js`](web/app.js).
- **Modular Subsystem Splits:** Split monolithic source units into focused translation units — [`RayTracingSceneBvh.cpp`](src/gpu/RayTracingSceneBvh.cpp), [`RayTracingPassTargets.cpp`](src/gpu/RayTracingPassTargets.cpp), [`PipelineScene.cpp`](src/gpu/PipelineScene.cpp), [`SceneMeshOps.cpp`](src/scene/SceneMeshOps.cpp), [`ApplicationInput.cpp`](apps/viewer/ApplicationInput.cpp), [`web/js/math.js`](web/js/math.js), and [`web/js/shaders.js`](web/js/shaders.js) — preserving zero module-layering violations (`scripts/check_layering.py`) and warning-free `Doxyfile` builds.
- **Expanded C++ & Web Unit Test Suites (`tests/`):** Expanded automated test coverage to **324 GoogleTests across 51 C++ suites** (`src/core/`, `src/scene/`, `src/gpu/`, `src/text/`, `src/ui/`, `src/audio/`, `src/engine/`, `apps/viewer/`) alongside **74 Web runtime unit tests** (`tests/test_web_unit.js`) and headless WebGPU pipeline validation (`tests/test_webgpu_path.js`).
- **CI & Tooling Consistency:** Synchronized [`Taskfile.yml`](Taskfile.yml), [`run_ci_locally.sh`](scripts/run_ci_locally.sh), [`.github/workflows/ci.yml`](.github/workflows/ci.yml), and [`.github/workflows/pages.yml`](.github/workflows/pages.yml) to validate the split web modules (`math.js`, `shaders.js`) and current repository layout.

### Desktop Compute-Shader Ray Tracing, Bindless Texture Arrays & Progressive Path Tracer (`src/gpu/`, `src/engine/`, `apps/viewer/`, `include/bgl/`, `tests/test_ray_tracing.cpp`)
- **WebGPU Capability Negotiation & Telemetry (`src/gpu/Context.*`, `Handle.hpp`, `Uniforms.hpp`):**
  - Queried and enabled native `wgpu-native` capabilities on `BGL_PLATFORM_NATIVE`: bindless texture arrays (`WGPUNativeFeature_TextureBindingArray`, `WGPUNativeFeature_SampledTextureAndStorageBufferArrayNonUniformIndexing`, `WGPUNativeFeature_PartiallyBoundBindingArray` with `maxBindingArrayElementsPerShaderStage = 128`), `WGPUNativeFeature_Subgroup`, and `WGPUFeatureName_TimestampQuery`.
  - Added `QuerySetHandle` RAII wrapper in [`Handle.hpp`](src/gpu/Handle.hpp) and `MaterialFlags::UseRtShadows` / `MaterialFlags::UseRtReflections` in [`Uniforms.hpp`](src/gpu/Uniforms.hpp).
- **2-Level Binned-SAH BVH2 & Bindless Texture Pool (`src/gpu/RayTracingScene.*`, `RayTracingSceneBvh.cpp`):**
  - Parallel CPU construction of per-primitive bottom-level BVH2 (`BLAS`) trees via `ThreadPool` alongside dirty-tracked per-frame `TLAS` updates supporting `EXT_mesh_gpu_instancing` and millimeter-scaled glTF transforms (`abs(det) >= 1e-24`).
  - Packed GPU storage buffers (`RtVertex`, `RtBvhNode`, `RtInstance`, `RtMaterial`), `@group(2)` `binding_array<texture_2d<f32>, 128>` descriptor management with graceful fallback, and CPU reference `TraceRayCpu()` verification.
- **Hybrid Ray Tracing Pipeline & Progressive Compute Path Tracer (`src/gpu/RayTracingPass.*`, `RayTracingPassPipelines.cpp`, `RayTracingPassTargets.cpp`, `src/gpu/shaders/`):**
  - Implemented 1× MSAA G-Buffer (`rt_gbuffer.wgsl`), jittered soft sun + punctual RT shadows (`rt_shadows.wgsl` -> `@group(0) @binding(6)` in `pbr.wgsl`), 2-sample cosine RTAO (`rt_ao.wgsl` overriding GTAO in `PostProcessPass`), 1-bounce GGX specular reflections (`rt_reflections*.wgsl` suppressing SSR and blending in `pbr.wgsl`), temporal + 3-step edge-stopping À-Trous denoisers (`rt_denoise*.wgsl`), additive compositing (`rt_composite.wgsl`), and a progressive multi-bounce compute path tracer (`rt_pathtrace*.wgsl` with NEE, Russian Roulette, fp32 `pathAccum`, and automatic reset on scene/camera/sun edits).
  - Exposed via [`RenderSettings`](include/bgl/Settings.hpp) (`rayTracing`, `rtShadows`, `rtAmbientOcclusion`, `rtReflections`, `rtPathTracing`, `rtHalfRes`, `rtAoRadius`, `rtShadowSoftness`, `rtReflectionIntensity`, `rtPathBounces`), `Engine::Impl` / `EngineCore`, `"Desktop Ray Tracing"` UI in [`ApplicationUI.cpp`](apps/viewer/ApplicationUI.cpp), `[Ctrl+R]` / `[Ctrl+P]` hotkeys in [`ApplicationInput.cpp`](apps/viewer/ApplicationInput.cpp) & [`CommandLine.cpp`](apps/viewer/CommandLine.cpp), GPU timestamp readback in [`DebugOverlay.cpp`](src/ui/DebugOverlay.cpp), and [`tests/test_ray_tracing.cpp`](tests/test_ray_tracing.cpp) (`BGL_PLATFORM_WASM` cleanly keeps raster shadows/GTAO/SSR).

### Simplified Table-Driven Viewer CLI (`apps/viewer/ApplicationConfig.hpp`, `CommandLine.*`, `main.cpp`)
- Extracted shared startup settings into backend-free [`ApplicationConfig`](apps/viewer/ApplicationConfig.hpp) and derived [`CliOptions`](apps/viewer/CommandLine.hpp) directly from it, eliminating duplicated struct fields and the 24-line manual copy in [`apps/viewer/main.cpp`](apps/viewer/main.cpp).
- Replaced the manual `if/else` parser chain and duplicate hardcoded help string in [`CommandLine.cpp`](apps/viewer/CommandLine.cpp) with declarative option tables (`kStringOpts`, `kUIntOpts`, `kBoolOpts`, `kFloatOpts`, `kEnumOpts`, `kPresets`) that drive both parsing and `--help` output, added `--flag=value` and `--` support, restored symmetric `--hud`/`--no-quadtree`/`--no-day-night-cycle` toggles, and expanded [`tests/test_command_line.cpp`](tests/test_command_line.cpp) (`20` tests).

### Sprites, Animated Sprites & 3D Billboards (`include/bgl/Sprite.hpp`, `src/core/Sprite.*`, `src/gpu/SpriteRenderer.*`, `src/gpu/shaders/sprite.wgsl`, `samples/03_sprites_and_billboards/`)
- **Core Sprite & Billboard Primitives (`src/core/Sprite.*`):**
  - Added [`Sprite`](src/core/Sprite.hpp), [`AnimatedSprite`](src/core/Sprite.hpp), [`SpriteClip`](src/core/Sprite.hpp), [`SpriteFrame`](src/core/Sprite.hpp), [`SpriteAnimator`](src/core/Sprite.hpp) (`Loop`, `Once`, `PingPong` playback modes, `FromGrid` uniform slicing with bleed guard, and pixel-region frames), [`Billboard`](src/core/Sprite.hpp), [`AnimatedBillboard`](src/core/Sprite.hpp) (`Spherical`, `CylindricalY`, and `ScreenAligned` camera basis math with roll), and [`SpriteTexture`](src/core/Sprite.hpp) (`FromRGBA8`, `CreateSolid`, `CreateRadialGlow`, `CreateRing`, `CreateChecker`).
- **Batched WebGPU Sprite & HDR Billboard Renderer (`src/gpu/SpriteRenderer.*`, `src/gpu/shaders/sprite.wgsl`):**
  - Added [`SpriteRenderer`](src/gpu/SpriteRenderer.hpp) with separated 2D swapchain pass pipelines (`Alpha`/`Additive`, layer-sorted, automatic linear/nearest sampler selection and sRGB output normalization) and 3D MSAA `RGBA16Float` HDR transparent-pass pipelines (back-to-front depth-sorted, optional depth testing, linear HDR emission into bloom & tonemap), automatic weak-ref GPU texture cache cleanup, and separate per-pass uniform/geometry buffers.
  - Integrated into [`EngineCore`](src/engine/EngineCore.cpp) with [`ShaderManager`](src/gpu/ShaderManager.cpp) hot-reload (`sprite.wgsl`) and exposed via [`bgl::Engine`](include/bgl/Engine.hpp) (`LoadSpriteTexture`, `DrawSprite`, `DrawBillboard`), [`include/bgl/Sprite.hpp`](include/bgl/Sprite.hpp), [`samples/03_sprites_and_billboards`](samples/03_sprites_and_billboards/main.cpp), and [`tests/test_sprites.cpp`](tests/test_sprites.cpp).

### Simplified UI API, Optional Hover Effects, Modals & Cross-Platform Font Discovery (`include/bgl/`, `src/text/`, `src/ui/`, `src/engine/`, `apps/viewer/`)
- **Cross-Platform Font Discovery & Text Subsystem Upgrade (`src/text/FontLibrary.*`, `FontAtlas.*`, `TextShaper.*`, `TextRenderer.*`):**
  - Added [`FontLibrary`](src/text/FontLibrary.hpp) (`Discover()`, `Find(FontQuery)`, `InspectFile()`, `ReadFontBytes()`) scanning workspace assets and Linux/Windows/macOS/WASM font directories via FreeType 2 without external Fontconfig dependencies, with thread-safe metadata caching, `.ttc`/`.otc` collection index support, weight/style scoring, and generic role aliases (`"sans"`, `"mono"`, `"serif"`, `"embedded"`).
  - Upgraded [`FontAtlas`](src/text/FontAtlas.hpp) with `InitializeWithQuery()`, multi-face Unicode fallback chain (`AddFallbackFromFile` / `AddFallbackFromMemory`, up to 4 fallback faces indexed cleanly inside `glyphCache_`), `GetFamilyName()`/`GetStyleName()`, and `GetGpuTextureGeneration()` change tracking.
  - Added allocation-free [`TextShaper::Measure`](src/text/TextShaper.hpp) and word-aware `TextShaper::WrapText()`, plus `TextRenderer::SetFontAtlas()`, `MeasureText()`, `DrawTextAligned()`, auto bind-group synchronization, and GPU capacity checks.
  - Simplified [`DebugOverlay`](src/ui/DebugOverlay.cpp) font startup to `FontAtlas::InitializeWithQuery("mono")` and cleaned up viewer font/UI controls (`UI Hover Effects`, `UI Font` dropdown, hover tooltips, modal demo in [`ApplicationUI.cpp`](apps/viewer/ApplicationUI.cpp)).
- **Optional Hover Effects, Frosted-Glass Modals, Multi-Font UI & Expanded `bgl::gui` (`src/ui/`, `include/bgl/Gui.hpp`, `src/engine/Gui.cpp`):**
  - Unified all `ImmediateUI` elements (`BeginWindow` header, `Label`, `Separator`, `CollapsingHeader`, `Button`, `Checkbox`, `SliderFloat`, `ColorEdit3`, `Sparkline` crosshair + sample snapping, `Dropdown` anchor & popup rows, `ProgressBar`, `BeginScrollArea`/`EndScrollArea` frame & thumb, `DrawFloatingBadge`) around `EvalHover()` / `EmitHoverHighlight()` with global `Style().enableHoverEffects`, scoped `PushHoverEnabled`/`PopHoverEnabled`, `IsItemHovered()`, and deferred cursor `Tooltip()` overlays.
  - Added frosted-glass [`ImmediateUIModals.cpp`](src/ui/ImmediateUIModals.cpp): immediate & queued callback `MessageBox` / `ShowMessageBox` / `CloseMessageBox`, fullscreen determinate/indeterminate cancellable `DrawLoadingScreen` / `ShowLoadingScreen` / `HideLoadingScreen`, and click/drag blocking behind open modals (`HasOpenModal()`).
  - Added [`ImmediateUILayout.cpp`](src/ui/ImmediateUILayout.cpp): nestable vertical and multi-column horizontal layout containers (`BeginContainer`/`EndContainer`), in-flow/collapsible/standalone panels (`BeginPanel`/`EndPanel`), framed visual groups (`BeginGroup`/`EndGroup`), sliding pill switches (`ToggleBox`/`Toggle`), radio options & segmented/vertical bars (`Option`/`OptionGroup`), and configurable hover glow intensity (`hoverGlowStrength`/`hoverBorder`).
  - Added named multi-font `FontSlot` management (`LoadFont`, `SetDefaultFont`, `PushFont`, `PopFont`, `GetActiveFontName()`) with automatic per-font WebGPU bind-group switching in `ImmediateUIGpu.cpp`, and exposed the complete simplified feature set through [`bgl::gui`](include/bgl/Gui.hpp) and [`samples/01_hello_engine`](samples/01_hello_engine/main.cpp).

### Engine Architecture & Public SDK (`include/bgl/`, `src/engine/`, `apps/viewer/`, `samples/`)
- **Public Engine API (`include/bgl/bgl.hpp`):** Introduced `bgl::Engine` (Pimpl facade with file/URL and `std::span<const uint8_t>` in-memory `LoadModel()` overloads, plus `const` accessors for camera and settings), `bgl::Camera` / `bgl::CameraMode` public aliases, `bgl::App` + `BGL_RUN` lifecycle runner, `bgl::Input` polling API, `bgl::RenderSettings` plain-data configuration, `bgl::gui` immediate-mode helpers, and copyable `bgl::Entity` handles (`explicit operator bool()`, `operator==`, transforms, hierarchy, lights) without exposing WebGPU or SDL headers.
- **Reusable Runtime (`src/engine/EngineCore.*`):** Extracted window, WebGPU, scene loading, picking, and HDR render-loop orchestration from `Application` into `bgl::engine::EngineCore` (`libbgl_engine.so`), with idempotent `Shutdown()` and partial-initialization rollback (`SDL_Quit()` + GPU/audio cleanup).
- **Viewer Separation (`apps/viewer/`):** Moved the desktop viewer (`Application`, `CommandLine`, `main.cpp`, `WebExports.cpp`) out of `src/` into `apps/viewer/` (`bgl_viewer_lib` / `bgl_viewer`) as a reference application inheriting from `EngineCore`.
- **Samples & Layering Guard:** Added `samples/01_hello_engine` and `samples/02_entities_and_lights` (`BGL_BUILD_SAMPLES=ON`), `scripts/check_layering.py` (`LayeringCheck` CTest), and `docs/ARCHITECTURE.md`, `docs/GETTING_STARTED.md`, `docs/CHEATSHEET.md`.

### Custom UI Studio Upgrade, Advanced Post-Processing Suite & Physically Based Shader Extensions
- **Analytical SDF Custom UI (`src/ui/ImmediateUI.*`, `src/ui/shaders/ui.wgsl`):**
  - Replaced flat quads with analytical 2D signed-distance rounded boxes (`sdRoundedBox`), soft Gaussian drop shadows, hover rim glows, HSV 2D/1D gradient picker planes, and real-time frosted glassmorphism sampling `PostProcessPass`'s downsampled blurred HDR mip view (`GetUiBackdropView()`).
  - Added draggable `BeginWindow`, `SliderFloat`, `CollapsingHeader`, shaded area + polyline `Sparkline`, interactive HSV `ColorEdit3`, `Separator`, world-to-screen `DrawFloatingBadge`, and wheel-scrollable scissor-clipped `BeginScrollArea` / `EndScrollArea` without breaking single-draw-call batching for unclipped layouts.
  - Upgraded `Application::UpdateSettingsUI()` into a collapsible live studio panel with FPS sparkline, scrollable scene node hierarchy selector, live HSV theme accent picker, and sliders for post-processing, DoF, SSR, GTAO, weather, and grading.
  - Added a scrollable native **glTF Model** selector dropdown (`Application::GetBuiltinModelPresets()` resolving local `assets/` / `web/assets/` first with Khronos sample remote fallback) paired with non-blocking asynchronous background loading (`NetworkFetcher` `libcurl` + chunked disk progress callbacks, `FastGltfLoader` multi-stage decode progress & cooperative cancellation), inline `ProgressBar` widget, and frosted-glass floating `DrawLoadingBanner` overlay.
- **Full-Featured Cinematic Post-Processing Pipeline (`src/gpu/Context.*`, `src/gpu/PostProcessPass.*`, `src/gpu/shaders/`):**
  - Exposed readable `Depth24Plus` (`depthReadView_`) plus dedicated `depth_linearize.wgsl` / `depth_linearize_1x.wgsl` linear view-Z `R32Float` resolve pass.
  - Replaced luminance approximation SSAO with half-resolution horizon Ground-Truth Ambient Occlusion (`gtao.wgsl`) smoothed via a depth-aware edge-preserving bilateral filter (`gtao_blur.wgsl`).
  - Added 5-Mip Jimenez 13-tap Karis-averaged downsample + 9-tap tent upsample HDR Bloom (`bloom.wgsl`), GPU compute log-luminance Auto-Exposure (`auto_exposure.wgsl`), Hi-Z ray-marched Screen-Space Reflections (SSR), Vogel bokeh Depth of Field (DoF) with focus distance tied to object picking, depth-gated Volumetric Sun God Rays, edge Chromatic Aberration, 5 Color Grading presets (`Neutral`, `Warm Cinema`, `Cool Sci-Fi`, `Bleach Bypass`, `Noir`), Vignette, Film Grain/Dither, and FXAA 3.11 (`fxaa.wgsl`) cleanly executed prior to UI rendering.
- **3D Material Shaders, Frosted Glass & Selection Silhouettes (`src/gpu/shaders/`, `src/gpu/Pipeline.*`, `src/scene/FastGltfLoader.cpp`):**
  - Added 3D mesh selection silhouette rendering (`outline.wgsl` + `outline_comp.wgsl`) compositing a warm anti-aliased HDR rim around `selectedNode_` primitives.
  - Upgraded `opaqueColorCopyTexture_` to a 5-mip `RGBA16Float` chain downsampled via `GenerateOpaqueCopyMips()` so refractive `KHR_materials_transmission` surfaces sample roughness-appropriate frosted glass mip levels.
  - Wired `KHR_materials_iridescence` (Airy thin-film spectral interference), `KHR_materials_anisotropy` (anisotropic GGX NDF/visibility + bent IBL), wrapped Subsurface Scattering (SSS), 12-tap rotated Poisson disk shadow PCF, procedural rain puddles (`calculateRainPuddleMask`), Rayleigh/Mie + FBM volumetric cloud sky (`skybox.wgsl`), and two extra inspection views (`ClayWireframe`, `ToonCel`).
- **Modular Code Decomposition & Readability Refactor (`apps/viewer/`, `src/gpu/`, `src/scene/`, `src/ui/`):**
  - Split [`Application.cpp`](apps/viewer/Application.cpp) into lifecycle/UI orchestration, hotkeys ([`ApplicationInput.cpp`](apps/viewer/ApplicationInput.cpp)), asynchronous glTF model loading & selection ([`ApplicationModelLoader.cpp`](apps/viewer/ApplicationModelLoader.cpp)), and per-section UI studio builders ([`ApplicationUI.cpp`](apps/viewer/ApplicationUI.cpp)), deduplicating banner/error updates and KTX target lookups.
  - Split [`PostProcessPass.cpp`](src/gpu/PostProcessPass.cpp) and [`Pipeline.cpp`](src/gpu/Pipeline.cpp) by responsibility ([`PostProcessHelpers.hpp`](src/gpu/PostProcessHelpers.hpp), [`PostProcessPassRender.cpp`](src/gpu/PostProcessPassRender.cpp), [`PipelineRender.cpp`](src/gpu/PipelineRender.cpp), [`PipelineEffects.cpp`](src/gpu/PipelineEffects.cpp)), extracting shared Bloom bind-group and spotlight cone helpers.
  - Split [`FastGltfLoader.cpp`](src/scene/FastGltfLoader.cpp) into orchestrator + stage parsers ([`FastGltfInternal.hpp`](src/scene/FastGltfInternal.hpp), [`FastGltfParser.cpp`](src/scene/FastGltfParser.cpp)) and separated [`ImmediateUI.cpp`](src/ui/ImmediateUI.cpp) core batching from widget implementations & `UI::` facade ([`ImmediateUIWidgets.cpp`](src/ui/ImmediateUIWidgets.cpp)).
- **Online Doxygen API Reference & Documentation Sync (`Doxyfile`, `.github/workflows/ci.yml`, `README.md`):**
  - Added [`Doxyfile`](Doxyfile), [`docs/modules.dox`](docs/modules.dox), [`scripts/doxygen_md_filter.py`](scripts/doxygen_md_filter.py), `Taskfile.yml` `docs` task, and an optional CMake `docs` target generating SVG Graphviz UML diagrams, MathJax equations, and Dark/Light HTML output.
  - Added a `doxygen-docs` CI validation job and staged compiled HTML documentation into `_site/docs/` and `_site/web/docs/` inside `deploy-pages` so API docs are published online alongside the WebGPU app on GitHub Pages.
  - Synchronized [`README.md`](README.md), [`web/README.md`](web/README.md), and [`AGENT_INSTRUCTIONS.md`](AGENT_INSTRUCTIONS.md) with the refactored source structure, full CLI/hotkey tables, exact `276` C++ (`32` suites) / `73` Web unit test counts, added root MIT [`LICENSE`](LICENSE), removed the finished `docs/PROGRESS.md` tracker, and updated [`CMakeLists.txt`](CMakeLists.txt) to include split targets [`PostProcessPassTargets.cpp`](src/gpu/PostProcessPassTargets.cpp), [`FastGltfSceneBuilder.cpp`](src/scene/FastGltfSceneBuilder.cpp), [`ImmediateUIGpu.cpp`](src/ui/ImmediateUIGpu.cpp), and [`ImmediateUIOverlays.cpp`](src/ui/ImmediateUIOverlays.cpp).
- **Critical Audit & Reliability Hardening (`src/`, `apps/`, `web/`, `tests/`):**
  - **Engine & SDK (`bgl::Engine`, `EngineCore`, `Entity`):** Eliminated 1-frame camera/settings latency by synchronizing camera/listener and applying `RenderSettings` inside `Render()`, added zero-quaternion identity fallback in `Entity::SetRotation()`, rejected cross-scene/expired `Entity::SetParent()` calls, updated `AttachLight()` in place instead of duplicating lights, clamped `deltaTime` spikes across `App` & `Engine`, converted `loggedFirstFrame_` into a member flag, and added explicit `Shutdown()` cleanup to `DebugOverlay`, `TextRenderer`, and `FontAtlas`.
  - **UI, Loader & Shader Hardening:** Split `ImmediateUI` GPU pipeline/buffer lifecycle into [`ImmediateUIGpu.cpp`](src/ui/ImmediateUIGpu.cpp) with full rollback on partial initialization failure and GPU capacity checks, made `g_activeUiContext` `thread_local`, canceled active async loads upon drag-and-drop and forwarded cancellation callbacks into external buffer/image fetches, blocked absolute/traversal paths in `ShaderManager::ReadSourceFile()`, and removed redundant KTX staging copies.
  - **WebAssembly Bridge & Native WebGPU Viewer:** Guarded 32-bit `chunkLen` wraparound, integer overflow in `WasmMalloc`, invalid/duplicate frees via free-list validation in `WasmFree`, and unterminated JSON arrays in [`wasm_bridge.cpp`](src/wasm/wasm_bridge.cpp); added transparent `BLEND` pipelines (`alphaMode === 2`), async texture load generation cancellation (`_loadGeneration`), transformed POM surface height coordinates, `lookAt` zero-length fallback, cycle-guarded `updateNodeHierarchy()`, zero-copy `BufferView` views, and direct JS WebGPU camera bindings for WASD/bookmarks/zoom.

---

## [1.0.0] - 2026-11-16

### Official 1.0.0 Release — Production Hardening, RAII Uniformity & Architecture Polish
- **Uniform RAII WebGPU Handle Lifecycle & Dead-Code Removal (`src/gpu/`):**
  - Migrated all remaining raw owning WebGPU handles and pass encoders in [`PostProcessPass`](src/gpu/PostProcessPass.hpp), [`GpuRayPicker`](src/gpu/GpuRayPicker.hpp), [`GpuCuller`](src/gpu/GpuCuller.hpp), and [`ShadowPass`](src/gpu/ShadowPass.cpp) to zero-overhead RAII `Handle<>` wrappers (`Handle.hpp`), eliminating manual `wgpu*Release` boilerplate and guaranteeing leak-free move/shutdown semantics.
  - Removed the unused `tonemapVertexBuffer_` member from `PostProcessPass` and consolidated tracked storage buffer reallocation in `GpuCuller` via `FreeTrackedBuffer` / `RecreateTrackedBuffer`.
- **Swapchain & Render-Pass Helper Consolidation (`src/gpu/Context.cpp`):**
  - Extracted `ConfigureSwapchainSurface()`, `CreateRenderTarget()`, `BuildHdrColorAttachment()`, and `EndAndReleasePass()` helpers, removing 3x duplicated surface configuration blocks and duplicated MSAA/resolve attachment branches across `BeginFrame()`, `BeginTransparentPass()`, `BeginPostProcessPass()`, and `EndFrame()`.
- **Clean Subsystem Decomposition & Modernization (`src/scene/`, `src/gpu/`, `src/app/`):**
  - Decomposed the 1,000-line `FastGltfLoader::ParseAndAssembleScene()` into focused stages (`ResolveExternalBuffers`, `DecodeImagesAndTextures`, `ParseMaterialsAndLogStructure`, `ParsePunctualLights`, `ParseMeshesAndGenerateLods`, `BuildSceneHierarchy`, `ParseCamerasSkinsAndAnimations`, `LogSceneSummary`) and removed redundant single-use lambdas in `PipelineManager::GenerateNextMipLevel()`.
  - Decomposed `PipelineManager::Initialize()` into `CreateSharedBindGroupLayouts()`, `CreateDummyStorageBuffers()`, `CreateSamplersAndLightingBuffer()`, and `CreateFallbackTextures()` with consistent rollback via `Shutdown()` on initialization failure.
  - Extracted `Application::HandleKeyDown()` using a clean `switch` dispatch, replaced `std::snprintf` in `Application::UpdateSettingsUI()` with C++23 `std::format`, and pruned unused standard headers across `Pipeline*.cpp`, `FastGltfLoader.cpp`, `Scene.cpp`, and `main.cpp`.
- **Documentation & Version Alignment (`CMakeLists.txt`, `conanfile.py`, `src/core/Version.hpp`, `README.md`, `AGENT_INSTRUCTIONS.md`, `web/`):**
  - Elevated engine version to `1.0.0` across CMake, Conan, WASM metadata, web HUD/console banner, and documentation, and aligned hotkey documentation in `README.md` and `AGENT_INSTRUCTIONS.md` with `Application::HandleKeyDown()`.

---

## [0.9.18] - 2026-11-16

### Modular WGSL Shader Pipeline, Transparent/Transmission Pass, Hardware GPU Instancing & Quality Hardening
- **Modular External WGSL Shaders & Live Hot-Reload (`src/gpu/ShaderManager.hpp/.cpp`, `src/gpu/shaders/`):**
  - Replaced the monolithic 1,880-line inline shader string in `src/gpu/Shaders.hpp` with 15 modular `.wgsl` files (`pbr.wgsl`, `shadow.wgsl`, `tonemap.wgsl`, `skybox.wgsl`, `aabb.wgsl`, `wireframe.wgsl`, `mipgen.wgsl`, `brdf_lut.wgsl`, `ggx_prefilter.wgsl`, `gpu_cull.wgsl`, `gpu_ray_pick.wgsl`, plus `common/` headers).
  - Added `#include` / `#pragma once` preprocessing, circular-include/traversal guards, C++23 `#embed` bundles, WebGPU validation error scopes, and automatic native filesystem hot-reloading (`Application::PollShaderHotReload()`).
- **Split Opaque / Skybox / Transparent & Transmission HDR Pass (`src/gpu/Context.cpp`, `src/gpu/Pipeline.cpp`, `src/app/Application.cpp`):**
  - Split scene rendering into `RenderOpaqueScene()` -> `Skybox::Render()` -> `Context::BeginTransparentPass()` (resolving HDR MSAA + snapshotting `opaqueColorCopyTexture_`) -> `RenderTransparentScene()` with `SrcAlpha` / `OneMinusSrcAlpha` blending and `depthWriteEnabled = false` for accurate `AlphaMode::Blend` and refractive `KHR_materials_transmission` glass.
- **Hardware `EXT_mesh_gpu_instancing` & Dynamic `Quadtree::Refit()` (`src/scene/FastGltfLoader.cpp`, `src/gpu/DrawHelpers.hpp`, `src/scene/Quadtree.cpp`):**
  - Parsed glTF `EXT_mesh_gpu_instancing` (`TRANSLATION`, `ROTATION`, `SCALE`) into `SceneNode::instanceTransforms` rendered via 2-slot vertex/instance buffers (`DynamicInstanceBuffer`).
  - Added `Quadtree::Refit()` keyed on `Scene::transformVersion_` to dynamically recompute loose bounds and relocate animated/translated nodes across spatial quadrants.
- **Modular Code & Client Architecture (`src/gpu/Pipeline*.cpp`, `web/js/*`, `CMakeLists.txt`):**
  - Split `PipelineManager` cleanly across `Pipeline.cpp`, `PipelineIBL.cpp`, `PipelineScene.cpp`, and `PipelineHelpers.hpp`.
  - Modularized the web viewer runtime from a single script into `web/js/core.js`, `web/js/gltf.js`, `web/js/renderer.js`, and coordinator `web/app.js`, updated packaging/CI/E2E pipelines (`package_web.py`, `ci.yml`, `Taskfile.yml`, `run_ci_locally.sh`), and added `NativeHeadlessSmokeTest` (`246` C++ GTests + `72` Web unit tests).
- **Static Analysis, Documentation & Dependency Maintenance (`src/`, `docs/`, `scripts/`, `conanfile.py`, `Taskfile.yml`):**
  - Resolved all `clang-tidy` findings across all 36 C++23 source units (`ZERO_USER_WARNINGS`) and `src/wasm/wasm_bridge.cpp`, checked hot-reload `Result<void>` handling, replaced empty catch blocks in `CommandLine.cpp` with `std::from_chars`, and enforced `clang-format` compliance across `src/` and `tests/`.
  - Standardized all documentation in English (including `docs/FEATURE_AND_PHYSICS_REPORT.md`, `README.md`, `AGENT_INSTRUCTIONS.md`) and updated `Taskfile.yml`, `CMakePresets.json`, `scripts/run_ci_locally.sh`, and Conan dependencies (`glm/1.0.3`, `spdlog/1.15.3`, `libpng/1.6.59`, `libjpeg-turbo/3.2.0`, `libwebp/1.6.0`, `ktx/4.4.2`, `harfbuzz/11.4.1`, `gtest/1.17.0`).

---

## [0.9.17] - 2026-11-15

### Architecture Hardening, GPU Skinning/Morphs/Mipmaps, Dynamic Per-Draw Ring & Performance Optimizations
- **Dynamic Uniform Ring & Shared 4-Group Pipeline Layout (`src/gpu/Uniforms.hpp`, `src/gpu/DrawHelpers.hpp`, `src/gpu/Pipeline.cpp`, `src/gpu/ShadowPass.cpp`, `src/gpu/Shaders.hpp`):**
  - Replaced legacy per-primitive `PrimitiveUniforms` and 8608-byte `ShadowUniforms` with a unified 256-byte-aligned `DynamicUniformRing<PerDrawUniforms>`, static `MaterialUniforms`, and `SceneLightingUniforms`.
  - Shared `PopulatePerDrawMorphAndSkin()` helper and 4-group (`SceneGlobals`, `PerDrawDynamic`, `MaterialStatic`, `SkinStorage`) / 3-group shadow bindings eliminate redundant uniform rebuilds and enable independent per-instance transforms, morph weights, and animation states on shared meshes.
  - Moved GPU skeletal skinning matrices to a dynamically sized `@group(3)` storage buffer (`Skin` SSBO with per-frame joint matrix upload caching), removing the previous 128-joint ceiling (`Scene.cpp`, `Shaders.hpp`).
  - Offloaded morph target blending (`morphTargetCount` up to 8 active targets) and multi-level mipmap generation (`kMipGenShaderWGSL`) directly to GPU compute/render passes.
- **Per-Channel `KHR_texture_transform`, Frustum Culling & CPU/Threading Optimizations (`src/scene/*`, `src/core/*`, `src/app/*`):**
  - Parsed independent `KHR_texture_transform` (`offset`, `scale`, `rotation`) for all 5 PBR texture channels (`baseColor`, `metallicRoughness`, `normal`, `occlusion`, `emissive`) on both Native WebGPU (`Material::UvTransform`, `Shaders.hpp`) and Client WebGPU (`web/app.js` 512B UBO + `transformUv` / `transformUvDeriv`).
  - Upgraded `ThreadPool` (`src/core/ThreadPool.cpp`) to per-worker deques with work-stealing and bounded nesting recursion depth (`t_parallelDepth < 2`); parallelized `ComputeTangents`, `FastGltfLoader` primitive ingestion, LOD index packing, wireframe index extraction, and flat sorted `GenerateLODs()`.
  - Added shadow-pass light frustum culling (`Quadtree::QueryVisible` / recursive node AABB tests), zero-allocation `Quadtree` visibility queries, cached `OcclusionBuffer`, 4 Hz single-read `/proc/self/statm` memory telemetry (`MemoryTracker.cpp`), and cached UI overlay strings (`Application.cpp`).
- **Real Emscripten WASM Bridge, Web Worker Offloading & Unified Browser Frame Loop (`src/wasm/wasm_bridge.cpp`, `web/gltf_worker.js`, `web/app.js`, `web/dist/bgl_engine.wasm`):**
  - Implemented freestanding C++23 Emscripten WASM engine bridge (`src/wasm/wasm_bridge.cpp`) compiled with `em++` + `wasm-ld` exporting `malloc`, `free`, and all `bgl_*` C-ABI functions with `--import-memory` (`{ env: { memory } }`).
  - Offloaded GLB/glTF JSON extraction, AABB telemetry, and base64 buffer decoding to Web Worker `web/gltf_worker.js` with synchronous fallback for workerless hosts.
  - Consolidated 4 separate `requestAnimationFrame` loops into `BglFrameScheduler`, added cached DOM references, throttled telemetry DOM writes (200 ms), camera frustum culling, `normalMatrix` caching, sorted draw batching with pipeline/bindGroup/buffer state caching, and single-submit mipmap encoding (`queueMipmapGeneration` / `flushPendingMipmaps`).
- **Build Config, Quality Tooling & Dependencies (`conanfile.py`, `conan.lock`, `.clang-tidy`, `CMakePresets.json`, `.github/workflows/ci.yml`):**
  - Updated `miniaudio` dependency to `0.11.25` and regenerated `conan.lock`.
  - Added `.clang-tidy`, `clang` preset in `CMakePresets.json`, and updated CI workflows (`clang-tidy`, Emscripten `.wasm` build verification, `gltf_worker.js` syntax check & GitHub Pages staging).

---

## [0.9.16] - 2026-11-15

### End-to-End Multi-Level Mesh & Shader LOD System, Screen-Space Error (SSE), Bayer Dithered Cross-Fading & Diagnostic Render Views
- **Multi-Level Mesh LOD Generation (`LOD0`–`LOD3`) (`src/scene/Scene.hpp`, `src/scene/Scene.cpp`, `src/scene/FastGltfLoader.cpp`, `web/app.js`):**
  - Added `struct LodSubMesh { uint32_t firstIndex{0}; uint32_t indexCount{0}; float errorMetric{0.0f}; };` and `lodIndices[4]` / `lodLevels[4]` to `MeshPrimitive` (`kMaxLODLevels = 4`).
  - Implemented `MeshPrimitive::GenerateLODs()` (C++23) and `BglWebGpuRenderer.generateLodData()` (WebGPU JS) using crease-preserving 3D spatial grid vertex clustering (with normal-octant preservation) and geometric area/stride fallback to build `LOD0` ($100\%$), `LOD1` ($\approx 55\%$), `LOD2` ($\approx 30\%$), and `LOD3` ($\approx 15\%$).
  - Concatenates all 4 LOD index buffers into a single shared GPU index buffer per primitive, allowing zero-rebind `wgpuRenderPassEncoderDrawIndexed` / `pass.drawIndexed` slice selection via `firstIndex` and `indexCount`.
- **Screen-Space Error (SSE) & Quadtree 4-Stage LOD Selection (`src/scene/Quadtree.hpp`, `src/scene/Quadtree.cpp`):**
  - Expanded `scene::LODLevel` with `LOD3 = 3` and added `lodTransition` ($[0.0, 1.0]$) and `screenSpaceArea` to `QuadtreeItem`.
  - Combines relative distance (`(dist / radius) * lodBias`) with projected NDC screen-space bounding area (`ndcArea`) to select `LOD0` (`< 8.0`), `LOD1` (`< 25.0`), `LOD2` (`< 85.0`), and `LOD3` (`>= 85.0`) along with smooth transition weights across the outer $20\%$ band of each LOD range.
- **Shader-LOD, Shadow-Pass LOD & $4\times 4$ Bayer Dithering (`src/gpu/Shaders.hpp`, `src/gpu/Pipeline.cpp`, `src/gpu/ShadowPass.cpp`, `web/app.js`):**
  - **Shader-LOD:** Automatically skips 32-step Parallax Occlusion Mapping (POM) raymarching and contact self-shadowing for `LOD1+`, and switches from 9-tap $3\times 3$ PCF shadows + 4-tap occlusion bump derivatives to fast single-tap evaluation for `LOD2+`.
  - **Shadow-Pass LOD:** `ShadowPass::Render` and `PipelineManager::RenderShadowNode` automatically render `LOD1` geometry into the $2048\times 2048$ directional shadow map, cutting shadow vertex throughput by ~45% with zero visible shadow degradation.
  - **Bayer $4\times 4$ Ordered Dithering:** Added `bayerDither4x4()` in WGSL and `PipelineManager::EvaluateBayerDither4x4()` for smooth screen-space LOD cross-fading.
- **Multi-Mode Diagnostic Render Views & Adaptive 60 FPS Auto-LOD (`src/gpu/Pipeline.hpp`, `src/gpu/Pipeline.cpp`, `web/index.html`, `web/app.js`):**
  - Added 5 real-time diagnostic shading modes (`[N]` / `[F9]` / `--debug-view <lit|lod|normals|pbr|uv>`):
    - `0`: **Lit PBR** (Full Cook-Torrance GGX + IBL + Weather)
    - `1`: **LOD Heatmap** (`[F10]` / `--lod-heatmap` — `LOD0` Emerald, `LOD1` Sky Cyan, `LOD2` Warm Amber, `LOD3` Deep Rose with $4\times 4$ Bayer dithered transitions)
    - `2`: **World Normals** ($\vec{N} \cdot 0.5 + 0.5$)
    - `3`: **Metallic / Roughness / AO** (`R = AO`, `G = Roughness`, `B = Metallic`)
    - `4`: **UV Checkerboard** ($16\times 16$ procedural UV grid)
  - Added **Adaptive Auto-LOD (`[F12]` / `--auto-lod`)** dynamically scaling `lodBias` ($[0.25\times, 4.0\times]$) using exponential frame-time smoothing to maintain a 60 FPS target.
  - Added Sponza atrium WebGPU showcase screenshot (`assets/sponza_screenshot.png`) embedded in `README.md` and `web/README.md`.

---

## [0.9.15] - 2026-11-01

### Atmospheric Weather Simulation (Rain, Snow, Fog, Smoke), Dynamic Day/Night Cycle & Sponza WebGPU Texturing
- **Atmospheric Weather WGSL Shaders (`web/app.js`, `src/gpu/Shaders.hpp`, `src/gpu/Pipeline.cpp`):**
  - **Dynamic Rain Simulation (`[X]` / `[F4]` / `--rain`):**
    - High-velocity directional rain streaks oriented along wind vectors using multi-frequency 3D volumetric hash ray cells with depth-attenuated atmospheric mist.
    - Procedural concentric raindrop ripples on upward-facing surfaces ($N.y > 0.15$), computing dynamic wave propagation and exponential decay in tangent space.
    - Physically based wet surface glaze: dielectric diffuse albedo darkening through liquid layer internal absorption and specular glossiness boost (roughness pulled down towards $0.08$ water sheen).
  - **Atmospheric Snowfall Simulation (`[Y]` / `[F5]` / `--snow`):**
    - Volumetric drifting snowflakes with sinusoidal lateral turbulence wobble ($\sin(\omega t + \phi)$) and soft Gaussian particle profiles across two parallax depth layers.
    - Surface snow accumulation on upward-facing geometry ($N.y > 0.2$), transitioning albedo to crisp crystalline snow ($[0.93, 0.95, 0.99]$), increasing roughness to $0.70$, and zeroing metallic reflectance.
    - Direct solar micro-sparkles on accumulated snow crystals under sun key light.
  - **Exponential Height & Distance Fog (`[F6]` / `--fog`):**
    - Beer-Lambert exponential distance extinction combined with ground-hugging height falloff (`exp(-max(worldY + 2.0, 0.0) * 0.12)`), animated 3D FBM mist banks, and anisotropic Mie forward solar/lunar scattering.
  - **Volumetric Rising Smoke Plumes (`[F7]` / `--smoke`):**
    - 3-octave 3D Fractal Brownian Motion (`fbm3`) turbulent smoke rising with buoyancy and wind advection, charcoal-to-ash coloring, and warm subsurface ember glow near ground level.
- **Dynamic 24-Hour Day/Night Cycle (`[I]` / `[F8]` / `--day-night-cycle` / `--time`):**
  - Continuous diurnal progression across the full 24-hour cycle with configurable speed (`--day-night-speed` / UI slider).
  - Dynamic solar/lunar elevation and azimuth driving sun key radiance (crisp daylight at noon, warm golden-hour orange at sunrise/sunset, cool silver-blue moonlight at night), ambient hemisphere irradiance, and procedural skybox atmosphere (`src/gpu/Skybox.cpp`).
- **Sponza WebGPU Texturing, Mipmap Generation & MikkTSpace Tangents (`web/app.js`):**
  - Configured `defaultSampler` with `addressModeU: 'repeat'`, `addressModeV: 'repeat'`, `mipmapFilter: 'linear'`, and `maxAnisotropy: 16` to conform to the glTF 2.0 default sampler specification (`10497` repeat mode) for tiled architectural UV coordinates.
  - Added GPU render-pass mipmap chain generator (`generateMipmaps`, `vs_mip`, `fs_mip`) producing full mip pyramids down to $1\times 1$ for every loaded texture.
  - Expanded interleaved vertex layout to 48 bytes (`position`, `normal`, `uv`, `tangent`) with glTF `TANGENT` (`vec4<f32>`) ingestion and Gram-Schmidt orthogonalization in `getTBN()`.
  - Switched fragment shader texture fetches to uniformity-safe `textureSampleGrad` using precomputed screen-space UV gradients (`duv1`, `duv2`).
  - Added asynchronous `textureCache` deduplication (`waiters` queue) reducing Sponza GPU texture uploads from 307 redundant decodes to 69 unique textures.
  - Added automatic interior atrium camera framing for Sponza (`isSponza`).
- **Comprehensive Unit Test Expansion (`tests/test_web_unit.js`, `tests/test_webgpu_path.js`, `tests/test_rendering_features.cpp`, `tests/test_command_line.cpp`):**
  - Expanded test suite to **283 passing unit tests** (219 C++ engine unit tests + 64 Web runtime unit tests) plus `WebGPUPipelineTest` and `BrowserE2ETest`.

## [0.9.14] - 2026-11-01

### Photorealistic Cook-Torrance glTF 2.0 PBR Shading & Pure WebGPU Migration
- **Photorealistic Cook-Torrance glTF 2.0 PBR Shading (`web/app.js`):**
  - Replaced legacy Blinn-Phong shading with full glTF 2.0 Metallic-Roughness Physically Based Rendering (PBR) microfacet BRDF in native WebGPU WGSL.
  - Implemented Trowbridge-Reitz GGX normal distribution function ($D$), Smith Joint Masking-Shadowing visibility function ($Vis$), and Schlick's Fresnel approximation ($F$) with roughness attenuation for ambient reflections.
  - Added Lambertian diffuse BRDF with metallic energy conservation: $\vec{c}_{\text{diffuse}} = (1 - F) \cdot (1 - \text{metallic}) \cdot \frac{\vec{c}_{\text{albedo}}}{\pi}$.
  - Derives dynamic tangent space and screen-space cotangent TBN basis via `dpdx` and `dpdy` derivatives, enabling normal mapping with glTF `normalScale` without requiring precomputed 4-component vertex tangents.
  - Added dual-lobe directional lighting (Sun Key Light + Diurnal angle + Cool Sky Fill Light) alongside hemispheric ambient diffuse irradiance and GGX specular environment reflection.
  - Integrated official Khronos PBR Neutral tonemapping curve (`tonemapKhronosPbrNeutral`) and linear-to-sRGB display encoding.
  - Supported glTF `alphaMode` modes (`OPAQUE`, `MASK` with `alphaCutoff`, and `BLEND`).
- **Sculptural 3D Bump Mapping & Parallax Occlusion Mapping (POM) (`web/app.js`):**
  - Resolved tangent plane distortion by replacing ad-hoc cross products with the direct analytic solution of the $2\times 2$ cotangent system from screen-space derivatives (`dpdx`, `dpdy`).
  - Aligned glTF 2.0 tangent space orientation ($+Y$ up, opposite of texture $V$) and added dynamic relief scaling via `BglState.bumpScale` ($0.0\times$ to $3.0\times$, default $1.5\times$).
  - Integrated Steep Parallax Occlusion Mapping (POM) with adaptive view-dependent raymarching ($8$ to $32$ layers) and linear interpolation for true geometric perspective shifts.
  - Added Parallax Contact Self-Shadowing along the tangent-space light vector, casting crisp micro-shadows into crevices.
  - Added Surface Gradient Bump fallback computing spatial gradients $\nabla H = \left(\frac{\partial H}{\partial u}, \frac{\partial H}{\partial v}\right)$ from base color luminance and occlusion cavity data, providing tangible 3D relief for models lacking normal maps.
  - Implemented micro-cavity occlusion and horizon shadowing to prevent flat ambient washout in deep crevices and enhance specular glints on bump ridges.
  - Added interactive `Bump / Normal Relief` slider (`#slider-bump-scale`) in the web UI and live WebGPU binding for `[V]` (Bump) and `[P]` (POM) keyboard shortcuts.
- **Full Multi-Texture Pipeline & 7-Slot GPU Bind Groups:**
  - Expanded WebGPU bind group layout to 7 dedicated resources per primitive: 512-byte uniform buffer, linear filtering sampler, `baseColorTexture`, `metallicRoughnessTexture` (G=roughness, B=metallic), `normalTexture`, `emissiveTexture`, and `occlusionTexture`.
  - Added default 1x1 fallback textures for untextured or partially textured glTF primitives (`defaultWhiteTexture`, `defaultMrTexture`, `defaultNormalTexture`, `defaultBlackTexture`).
  - Added full support for the `KHR_texture_transform` glTF extension (UV scale and offset coordinates).
  - Deduplicated texture caching in `this.textureCache` by GLB bufferView and external URI to prevent redundant GPU memory allocation.
- **Pure Native WebGPU Architecture & WebGL Fallback Eradication:**
  - Completely removed the legacy WebGL 2 fallback runtime (`BglWebGlRenderer`, ~870 lines of GLSL ES 3.0 / VAO legacy code).
  - Streamlined web UI: removed backend switch button `#btn-toggle-backend` and `.badge-webgl`, updated live telemetry HUD to pure native WebGPU PBR status.
  - Removed `tests/test_webgl_path.js` and deleted `WebGLPipelineTest` from CMake and CTest suites.
  - Hardened WebGPU re-entrancy safety: added `if (this.isActive && this.device) return true;` to prevent duplicate `GPUDevice` instantiation in Google Chrome Dawn.
- **Dedicated Web Runtime Unit Test Suite (`tests/test_web_unit.js`, 44 Tests):**
  - Added standalone, isolated JavaScript unit test suite covering 44 granular test cases:
    - `Vector & Matrix Mathematics`: 4x4 identity, multiplication associativity, perspective clip space $[0, 1]$ depth mapping, lookAt view matrices, inverse-transpose normal matrices, and degenerate zero-determinant fallbacks.
    - `glTF 2.0 / GLB Binary Parser`: Magic header (`0x46546C67`), version checks, truncated buffer security, chunk length bounds validation, AABB extents and telemetry calculation.
    - `PBR & Cook-Torrance Mathematics`: GGX normal distribution, Smith Joint masking-shadowing, Schlick Fresnel, energy conservation, Khronos PBR Neutral tonemapping, and sRGB gamma transfer symmetry.
    - `Cotangent Frame & POM`: Analytic $2\times 2$ cotangent system solving, glTF tangent space orientation, view-adaptive POM layer scaling ($8$ to $32$ layers), and contact self-shadowing.
    - `WebGPU UBO Layout (std140)`: 16-byte alignment, 512-byte scratch buffer, flags bit packing, zero-allocation typed array views.
    - `Reactive State & UI Handlers`: Feature toggles, slider numeric updates, camera pitch clamping $[-1.55, 1.55]$, zoom distance clamping, and structured logger.
  - Integrated `WebUnitTests` into CMake and CTest test runner (now testing 4 test suites: 210 C++ unit tests + 44 Web unit tests = 254 unit tests total).
- **Automated Verification:**
  - Node.js WebGPU simulation test `tests/test_webgpu_path.js` verifies Cook-Torrance GGX functions, 512-byte UBOs, and 7-entry PBR bind groups.
  - Dedicated unit test suite `tests/test_web_unit.js` executes 44 unit tests with 100% pass rate.
  - Real browser end-to-end tests `tests/test_browsers_e2e.py` confirm native WebGPU execution with 0 errors across Google Chrome and Mozilla Firefox.
  - 100% CTest pass rate across all 4 test suites (`AllUnitTests` with 210 tests, `WebGPUPipelineTest`, `WebUnitTests` with 44 tests, `BrowserE2ETest`).

---

## [0.9.13] - 2026-10-31

### Production Optimization, Cross-Browser WebGPU Hardening & Conan 2.x Lock
- **Comprehensive Web App Architecture & Client Documentation (`web/README.md`):**
  - Created standalone, in-depth architectural guide for the browser client covering the dual-backend architecture, WGSL and GLSL ES 3.0 shaders, memory lifecycles, mobile gestures, and testing workflows.
- **Zero-Allocation Render Loop & Memory Safety:**
  - Eliminated heap memory allocations in `BglWebGpuRenderer.draw()` and `BglWebGlRenderer.draw()` via preallocated scratch matrices and vectors (`_scratchProj`, `_scratchView`, `_scratchViewProj`, `_scratchNormalMat`, `_scratchEye`, `_scratchLightDir`, `_scratchUboBuffer`), removing garbage collection micro-stutter at 60/120 FPS.
  - Implemented systematic GPU buffer and texture lifecycle management: destroys previous WebGPU buffers (`destroy()`) and frees WebGL 2 resources (`gl.deleteVertexArray()`, `gl.deleteBuffer()`, `gl.deleteTexture()`) during model reloads to eliminate VRAM leaks.
- **glTF 2.0 / GLB Parsing Robustness & Bounds Validation:**
  - Added strict bounds checks for GLB headers ($\ge 20$ bytes), chunk lengths, bufferViews, and accessor strides, preventing runtime `RangeError` exceptions on truncated or malformed files.
- **Cross-Browser WebGPU Hardening (Firefox & Chrome):**
  - Resolved `OperationError: GPUQueue.writeBuffer: Byte size must be a multiple of 4` in Firefox's `wgpu` engine by automatically padding odd `uint16` index buffers to 4-byte boundaries during upload.
  - Replaced ambiguous WGSL vector `select()` intrinsics with universal `if-else` branches for normal vector fallback and specular intensity calculation, guaranteeing 100% compatibility across Google Dawn (Chrome/Edge) and Mozilla wgpu (Firefox).
  - Enhanced device loss handling (`device.lost`) to automatically recover and fallback to WebGL 2 on runtime driver resets.
- **Conan 2.x & Dependency Lock Optimization:**
  - Updated `conanfile.py` to `required_conan_version = ">=2.28"` and recipe version `0.9.13`, optimizing transitive dependency graph computation.
  - Re-locked all 17 direct and transitive Conan dependencies in `conan.lock` for fully deterministic, reproducible builds.
- **Significant Unit Test Suite Expansion (168 → 210 Tests, +25%):**
  - Added new dedicated test suite `tests/test_thread_pool.cpp` covering multi-worker task queuing, `ParallelFor` chunk partitioning, atomic accumulators, re-entrancy starvation guards, and exception propagation through `std::future`.
  - Added new dedicated test suite `tests/test_audio_engine.cpp` verifying miniaudio 3D spatial `SoundEngine` lifecycle, listener orientation, non-existent file error handling, and emitter tracking.
  - Expanded `tests/test_types_math.cpp` with zero-component axis-aligned ray intersection, AABB extents/size/center math, internal ray origins, plane signed distance, and quaternion slerp edge cases.
  - Expanded `tests/test_ray_picker.cpp` with behind-ray rejection, exact vertex and edge hits, closest triangle depth sorting, and multi-node picking.
  - Expanded `tests/test_command_line.cpp` with positional asset parsing, trailing flag robustness, 4K/8K resolutions, and option precedence.
  - Expanded `tests/test_gltf_loader.cpp`, `tests/test_memory_pool.cpp`, and `tests/test_animation.cpp` with deep hierarchy evaluation, rapid LIFO memory reuse, zero-duration animation handling, and material clamping.
- **Automated End-to-End Multi-Browser Test Suite (`BrowserE2ETest`):**
  - Integrated `tests/test_browsers_e2e.py` into CMake and CTest test runner.
  - Simultaneously tests real instances of Google Chrome and Mozilla Firefox over local HTTP servers, validating WebGPU pipeline execution, WebGL 2 fallback, glTF model ingestion, and draw execution with a 100% test pass rate across all 4 test suites.

---

## [0.9.12] - 2026-10-31

### Native WebGPU Browser Implementation & Dual-Backend Architecture
- **Full Native WebGPU 3D Browser Rendering (`BglWebGpuRenderer`):**
  - Implemented genuine browser WebGPU rendering pipeline using standard W3C WebGPU APIs (`navigator.gpu`, `canvas.getContext('webgpu')`, `GPUDevice`, `GPUQueue`, and `GPUCommandEncoder`).
  - Added native WGSL shader pipeline with `@vertex` and `@fragment` stages supporting directional sun lighting, Blinn-Phong specular highlights, ambient shading, multi-angle fill lighting, and gamma 2.2 tonemapping.
  - Interleaved vertex attributes (`position`, `normal`, `uv`) into cache-coherent 32-byte GPU buffers with automatic `(0, 1, 0)` normal and `(0, 0)` UV fallbacks.
  - Implemented 256-byte aligned uniform buffers for view-projection, world, and 4x4 inverse-transpose normal matrices.
  - Added asynchronous texture ingestion via `createImageBitmap` and `device.queue.copyExternalImageToTexture` with dynamic GPU bind group generation.
  - Added dual render pipelines for backface-culled and double-sided (`cullMode: 'none'`) glTF materials.
- **Robust Automatic Dual-Backend Architecture (`WebGPU` / `WebGL 2`):**
  - Automatic hardware priority: prioritizes native WebGPU on modern Chrome/Edge browsers; seamlessly falls back to WebGL 2 on mobile devices (e.g., Samsung Galaxy S22) or unsupported environments.
  - Clean canvas node isolation preventing `HTMLCanvasElement` context collision locks between WebGPU and WebGL 2.
  - Added backend status badge in HUD (`WebGPU` in green, `WebGL 2` in amber) and a one-click backend switcher button (`Switch Backend` / `?backend=webgl`).
- **Comprehensive Automated Web Testing Suite (`WebGPUPipelineTest` & `BrowserE2ETest`):**
  - Added standalone `tests/test_webgpu_path.js` mock test suite verifying WebGPU device initialization, WGSL shader compiling, GPU buffer allocation, draw command encoding on `ToyCar.glb` and `Sponza.glb`, turntable rotation, and touch controls.
  - Added multi-browser end-to-end suite `tests/test_browsers_e2e.py` controlling real instances of Google Chrome (via CDP) and Mozilla Firefox (via geckodriver) against local HTTP servers.
  - Integrated `WebGPUPipelineTest` and `BrowserE2ETest` into `CMakeLists.txt` alongside `WebGLPipelineTest` with 100% test pass rate in CTest.
- **Firefox & Chrome Cross-Browser WebGPU Hardening:**
  - Resolved `OperationError: GPUQueue.writeBuffer: Byte size must be a multiple of 4` in Firefox's `wgpu` engine by automatically padding odd `uint16` index buffers to 4-byte boundaries during upload.
  - Replaced ambiguous WGSL vector `select()` intrinsics with universal `if-else` branches for normal vector fallback and specular intensity calculation, guaranteeing 100% compatibility across Google Dawn (Chrome/Edge) and Mozilla wgpu (Firefox).

---

## [0.9.11] - 2026-10-31

### Production Readiness, Universal Cross-Platform Web Rendering, Link Audit & Engine Polish
- **Universal Cross-Platform Web Rendering (Desktop, Laptop & Mobile):**
  - Resolved fatal blank canvas failure where WebGPU pre-flight validation on modern browsers (Chrome/Edge on Desktop and Laptop) bypassed WebGL 2 initialization without active render loops.
  - Ensured universal, immediate initialization of the hardware-accelerated WebGL 2 pipeline on all browsers, devices, and platforms (Desktop PCs, MacBooks, Chromebooks, Android smartphones like Samsung S22, iPhones, and tablets).
- **Dynamic Bounding Box & Camera Framing Engine:**
  - Removed artificial minimum radius clamp (`Math.max(..., 0.5)`), enabling millimeter-modeled glTF assets (such as `ToyCar.glb`, radius $0.054$ m) to accurately fill $70.9\%$ of the viewport instead of shrinking to microscopic $20$-pixel specks.
  - Dynamically scaled camera `near`, `far`, `minDistance`, and `maxDistance` bounds directly to scene extents, preventing clipping and camera clamping on large architectural scenes like `Sponza.glb`.
- **GLSL ES 300 Shader Hardening & Two-Sided PBR Lighting:**
  - Added safe vector length checks before normalization in vertex and fragment shaders (`dot(n, n) > 0.0001 ? normalize(n) : vec3(0.0, 1.0, 0.0)`), completely eliminating GLSL ES 300 `NaN` fragment discards on primitives lacking normals.
  - Added `gl_FrontFacing` inverted normal handling (`if (!gl_FrontFacing) N = -N;`) and soft multi-angle fill lighting (`fillLight`) to prevent backside shading blackouts.
  - Implemented dynamic per-primitive backface culling toggle honoring glTF `material.doubleSided` specifications (`gl.disable(gl.CULL_FACE)` for foliage, flags, and interior walls).
- **Strided/Interleaved Accessor & Base64 Data URI Support:**
  - Added full support for interleaved vertex buffers (`bufferView.byteStride`) and unaligned byte offsets using `DataView` fallback extraction.
  - Added direct decoding for base64-encoded `data:application/octet-stream;base64,...` buffer URIs in glTF containers.
- **Mobile Touch Interaction & High-DPI AMOLED Polish:**
  - Added `touch-action: none;` to `#canvas` CSS, preventing mobile Chrome/Safari from hijacking 1-finger orbit or 2-finger pinch-to-zoom gestures for page scrolling or pull-to-refresh.
  - Dynamic DPR capping ($\le 2.0$) for smooth 60 FPS performance on high-density Samsung Galaxy AMOLED screens.
- **Strict English Language Harmonization:**
  - Standardized all codebase documentation, HUD text, changelogs, and user-facing notifications to English.
- **Link Integrity & Offline Preview Audit:**
  - Audited and verified all external model and documentation links across `README.md`, `web/index.html`, and `web/app.js`.
  - Replaced dead GitHub Pages link with verified, instant GitHack preview on `main` branch.
- **Directional PCF Shadow Map Synchronization:**
  - Synchronized material bind group `@binding(11)` with `shadowPass_.GetShadowMapView()`.
  - Fixed sun light double-rotation in WGSL fragment shader (`sunL`).
  - Added adaptive normal-offset bias scaling to eliminate shadow acne and peter-panning.
- **Centralized Skinning Matrix Computation & Code Refactoring:**
  - Implemented `Skin::ComputeJointMatrices` in `scene::Skin`, eliminating 45 lines of duplicated joint matrix loops across `Pipeline.cpp` (forward and depth passes) and `ShadowPass.cpp`.
  - Converted glTF loader string mappers (`AccessorTypeToString`, `ComponentTypeToString`) to `[[nodiscard]] constexpr std::string_view ... noexcept`.
- **CMake & Conan 2.x Build Resilience:**
  - Automatically prepended Conan generator directories to `CMAKE_PREFIX_PATH` in `CMakeLists.txt`, resolving target collisions with system CMake configs.
  - Added dual target fallback for `libwebp::libwebp` and `WebP::webp`.
  - Added `required_conan_version = ">=2.0"` to `conanfile.py` and validated dependency locks via `conan lock create`.
- **HUD Usability & Compact Design Polish:**
  - Auto-collapsing download progress bar (`.progress-bar-container.ready`).
  - Mobile & adaptive layout breakpoints (`@media (max-width: 640px)`).

---

## [0.9.10] - 2026-10-25

### glTF-Sample-Assets Dropdown Integration & Browser CacheStorage
- Added official Khronos glTF-Sample-Assets model dropdown with 15 verified models.
- Integrated `CacheStorage` browser offline storage (`bgl-gltf-models-v1`) with instant cache reloads and live badges.
- Dedicated modal streaming download screen with real-time transfer speed, byte counts, and cancel support.

---

## [0.9.9] - 2026-10-25
- **Modernized & Compact Glassmorphism UI:**
  - Modernized HUD overlay with 3-state cycling (`Full` -> `Minimal` -> `Hidden` -> `Full`) via `[O]` / `[F3]`.
  - Added real-time FPS pills, RAM & VRAM telemetry indicators, and structured camera metrics.
  - Eliminated telemetry void in native HUD by adding Row 6 with camera target, distance, and quadtree node metrics.
  - Modernized web client interface with interactive chip toggles, drawer accordions, and real-time browser FPS ticker.
- **Keyboard Shortcut Harmonization & Conflict Resolution:**
  - Resolved shadowed key collisions in `Application.cpp`:
    - Moved Hi-Z Occlusion Culling to `[H]`.
    - Moved Tonemapping operator cycling to `[X]`.
    - Added Emissive HDR Bloom toggle on `[Z]`.
    - Restored Camera Fly / Orbit switching to `[C]`.
    - Restored Turntable autorotation to `[T]`.
  - Aligned Web client shortcuts: mapped `[B]` to 3D Bounding Boxes, `[Z]` to Bloom, and `[H]` to Hi-Z Occlusion Culling.
- **Idiomatic C++23 RAII & Memory Safety:**
  - Enforced RAII handle encapsulation for `AabbRenderer` with clean `MemoryTracker` buffer accounting in destructor.
  - Sanitized PMR `ScratchArena` using `std::unique_ptr` dynamic allocation and strict reverse-member destruction order.
  - Pinned zero-copy glTF parsing via `fastgltf::GltfDataBuffer::loadFromFile`.
  - Added strict KTX1/KTX2 signature validation and truncated header guards before libktx ingestion.
  - Verified 0 memory leaks across adapter info, surface capabilities, font initialization, and scene loading under AddressSanitizer (ASan).
- **Test Infrastructure & CTest Stability:**
  - Added test working directory and `LSAN_OPTIONS=suppressions=...` to CTest `AllUnitTests` properties in `CMakeLists.txt`.
  - Added dynamic asset path resolution (`assets/`, `../assets/`, `../../assets/`) in `test_golden_image.cpp`, `test_gltf_loader.cpp`, and `test_quadtree_lod.cpp`.
  - Added `RenderingFeaturesTest.DebugOverlayModeCyclingAndStatsState` unit test.
  - 159/159 tests passing across all 13 test suites under ASan.

---

## [0.9.8] - 2026-10-25

### Shared Mesh Primitive Access Synchronization & Shadow Pass Uint16 Index Format
- **Zero-Copy Mesh Primitive Synchronization Across All Render Passes:**
  - Resolved regression where geometry was omitted from main render pass, shadow depth pass, and GPU culling because nodes were reading empty `node.primitives` instead of `node.GetPrimitives()`.
  - Rebuilt material bind groups for shared meshes (`scene.meshes`) and nodes, ensuring all primitives receive valid WebGPU bind groups.
  - Aligned `AabbRenderer`, `GpuCuller`, `ShadowPass`, and `Pipeline` to use `node.GetPrimitives()`.
- **Shadow Pass Uint16 Dynamic Index Format Support:**
  - Fixed hardcoded `WGPUIndexFormat_Uint32` in `ShadowPass.cpp:378` which caused validation overflow on models with `WGPUIndexFormat_Uint16` (e.g. `ToyCar.glb`).
- **Expanded Test Coverage (158 Passing Tests):**
  - Added `SceneNodeGetPrimitivesReturnsSharedMeshPrimitives` in `tests/test_golden_image.cpp`.
  - 158/158 unit tests passing across all 13 test suites.

---

## [0.9.7] - 2026-10-25

### ThreadPool Re-entrancy, Work-Stealing Wait & WebGPU Index Buffer 4-Byte Alignment
- **Work-Stealing & Re-Entrancy in `core::ThreadPool`:**
  - Added thread-local worker detection (`t_isWorkerThread`) to execute nested parallel-for loops inline, eliminating thread starvation deadlocks when outer loops dispatch inner parallel operations.
  - Added active work-stealing during `future.wait_for(...)`: waiting threads assist with pending tasks from the queue rather than idly blocking.
- **WebGPU Index Buffer Alignment & ToyCar Validation:**
  - Padded `indices16` buffer upload to ensure exact 4-byte write alignment for `wgpuQueueWriteBuffer`, resolving panic on models with odd index counts (e.g., `ToyCar.glb`).
  - Successfully verified headless execution with 10 rendered frames on both `assets/ToyCar.glb` and `assets/Sponza.glb` in under 1.2s.
- **Codebase Cleanup & Testing:**
  - Full clean rebuild with 0 compiler warnings.
  - 157/157 unit tests passing across all 13 test suites.

---

## [0.9.6] - 2026-10-25

### CI/CD Robustness & GitHub Pages Staging Stabilization
- **GitHub Pages Staging Resilience:**
  - Hardened `.github/workflows/ci.yml` staging step with conditional directory inspection for `web/dist`, ensuring clean builds when distribution artifacts are built dynamically.
- **Specification and Tag Alignment:**
  - Synchronized engine version constants in `Version.hpp.in`, `CMakeLists.txt`, `README.md`, and `web/index.html` to `v0.9.6`.
  - All 157 unit tests verified and passing.

---

## [0.9.5] - 2026-10-25

### Documentation Synchronization, Master Architecture Specifications & Release Hardening
- **Master Architecture Alignment:**
  - Synchronized `AGENT_INSTRUCTIONS.md` to engine release `v0.9.5` reflecting thread-safe worker pools, mesh sharing, zero-copy span accessors, and dynamic index buffers.
  - Aligned project documentation and runtime version tags across all build targets.
- **Verification and Release:**
  - Automated CMake configuration generation with synchronized `Version.hpp`.
  - 157/157 tests passing across all test suites.

---

## [0.9.4] - 2026-10-25

### Thread Pool, Mesh Sharing, Front-to-Back Sorting, Content Hashing, Golden Image Tests & Emscripten CI
- **Centralized Work Stealing Thread Pool (`core::ThreadPool`):**
  - Implemented thread-safe `core::ThreadPool` with `Enqueue` (returning `std::future`) and `ParallelFor(start, end, func)` chunked parallel dispatch.
  - Replaced all scattered, ad-hoc `std::jthread` creations across image decoding, mesh parsing, node hierarchy instantiation, tangent generation, cubemap generation, and mipmap processing, eliminating thread oversubscription.
- **Mesh Sharing & Zero-Copy Instance Primitives:**
  - Introduced `scene::Mesh` as a shared resource (`std::vector<std::shared_ptr<Mesh>> meshes` on `Scene`), with `SceneNode` referencing `std::shared_ptr<Mesh> mesh`.
  - Added zero-copy `node->GetPrimitives()` span accessor, drastically reducing memory footprint when instancing geometry across complex scenes like Sponza.
- **Dynamic Uint16 Index Buffers & Draw Call Sorting:**
  - Implemented dynamic index buffer allocation: uploads `WGPUIndexFormat_Uint16` whenever `vertexCount < 65536`, cutting index bandwidth in half for the majority of glTF primitives.
  - Implemented multi-tier draw call sorting: opaque primitives are sorted front-to-back from camera to maximize GPU early-Z rejection; transparents back-to-front; draw calls grouped by pipeline and material to minimize state transitions.
- **Thread-Safe AssetManager with Cryptographic FNV-1a Content Hashing:**
  - Converted `AssetManager` to use true content hashing (`Fnv1a64` on binary memory payload) rather than fragile string path hashing.
  - Protected cache tables with `std::shared_mutex` reader-writer locking for safe multithreaded loading.
- **Centralized Versioning & Branding:**
  - Automated `Version.hpp` generation via CMake `configure_file` from `Version.hpp.in`, keeping version and titles centralized and fixing legacy typos.
- **Integrated Engine Scaffolding & Logging Optimization:**
  - Wired `RayPicker` picking directly into `soundEngine_.PlaySound3D` for spatial audio cues at ray hit intersections.
  - Connected `NetworkFetcher::FetchAsync` directly to `core::ThreadPool`.
  - Demoted per-primitive, per-attribute, and per-texture logging in `FastGltfLoader.cpp` and `Pipeline.cpp` from `INFO` to `DEBUG`, eliminating seconds of I/O latency on large asset loads.
- **Golden Image Headless Verification & Fuzzing Targets:**
  - Added `tests/test_golden_image.cpp` for deterministic headless geometry verification, offscreen framebuffer checksum testing, and FNV-1a content hash regression guards.
  - Added libFuzzer fuzzing targets `tests/fuzz/fuzz_texture_decoder.cpp` and `tests/fuzz/fuzz_gltf_loader.cpp`.
- **Comprehensive CI/CD Pipeline & Repo Hygiene:**
  - Added dedicated Emscripten build job in `.github/workflows/ci.yml` that builds WASM artifacts and deploys releases.
  - Added `CMakePresets.json` with ASan, UBSan, and TSan configurations.
  - Integrated `clang-format` and `clang-tidy` quality checks in CI.
  - Configured Git LFS (`.gitattributes`) for `.glb`, `.ktx2`, and `.bin` assets; removed stub binaries from repository history.
- **Unit Test Suite Expanded (157 Passing Tests):**
  - 157 unit tests across 13 test suites passing with 100% success rate.

---

## [0.9.3] - 2026-10-25

### GPU Compute Offloading, RAM/VRAM Telemetry, PS5 DualSense Controller & Architectural Modularization
- **WebGPU Compute Shader Offloading (Frustum Culling & Ray Picking):**
  - Implemented `gpu::GpuCuller` executing parallel view-frustum culling on GPU compute workgroups (`cs_cull` WGSL) evaluating all scene primitive bounding boxes against 6 analytical plane equations simultaneously.
  - Implemented `gpu::GpuRayPicker` running parallel ray-bounding slab intersections on GPU compute workgroups (`cs_pick` WGSL) with atomic minimum distance tracking (`atomicMin(&result.hitDistanceBits, distBits)`), offloading complex scene ray tests from CPU.
- **Process RAM & WebGPU VRAM Telemetry in Debug Overlay:**
  - Implemented `core::MemoryTracker` tracking real-time resident set size (RAM in MB) via OS kernel interfaces (`/proc/self/statm` on Linux, `getrusage` fallback).
  - Added atomic tracking of WebGPU VRAM buffer and texture memory allocations and deallocations.
  - Enhanced in-engine `DebugOverlay` with live memory metrics (`Memory: RAM {:.1f} MB | VRAM {:.1f} MB`).
- **PS5 DualSense Controller Support & Console Camera Feel:**
  - Integrated full Sony PS5 DualSense controller identification via Vendor ID `0x054c` and Product IDs `0x0ce6` / `0x0df2` across native SDL2 and Web Gamepad API.
  - Implemented PS5 exponential response curve `ApplyPs5ResponseCurve(stick, 2.1f, 0.70f)`: fine precision near center deflection and rapid turning at full stick extension, with pitch dampening ($0.70$) for horizon stabilization.
  - Added inertial look damping (`smoothedLook` interpolation) and native DualSense haptic rumble.
- **WebUI Controller Visibility & Toast Indicators:**
  - Added animated `#gamepad-badge` in the web header featuring a pulsing emerald indicator dot and active controller label.
  - Added real-time controller connection and disconnection toast notifications with gamepad identification.
- **Major Codebase Modularization (`Pipeline.cpp` Decomposition):**
  - Broken down monolithic rendering file into dedicated, independently testable rendering modules:
    - `gpu::AabbRenderer`: batched 3D wireframe bounding box rendering, line batching, and dynamic VBO streaming in a single draw call.
    - `gpu::ShadowPass`: directional 2048x2048 PCF shadow depth pre-pass and alpha-tested shadow pipelines.
    - `gpu::PostProcessPass`: fullscreen HDR tonemapping (Khronos PBR Neutral, AgX, ACES), SSAO, bloom, and sun lens flare passes.
    - `gpu::GpuCuller`: compute-shader parallel frustum culling.
    - `gpu::GpuRayPicker`: compute-shader parallel ray-AABB intersection picking.
  - Preserved 100% backward compatibility for all existing public APIs on `PipelineManager`.
- **Test Suite Expansion (154 Passing Tests):**
  - Added dedicated unit tests for `MemoryTracker` RAM/VRAM accounting, PS5 DualSense response curves, GPU culler analytical planes, GPU ray picking slab ordering, and modular pass RAII lifecycle.
  - All **154 unit tests across 12 test suites** passing with 100% success rate.

---

## [0.9.2] - 2026-10-25

### Click-Picking & Outline, Focus [F], Fly/WASD Camera, glTF Cameras, Touch, Gamepad & Diurnal Sun
- **Interactive Click-Picking with RayPicker & Outline Highlighting:**
  - Implemented precise Möller-Trumbore ray unprojection from screen coordinates (`bgl_pick_node`).
  - Added vibrant gold/amber selection outline and bounding box rendering in WebGPU render pass (`pipelineManager_.AppendAABBLines(selectedNode_->worldAABB, gold)`).
  - Bidirectionally synchronized with the Scene Hierarchy tree (`#node-tree-panel`): picking an object in the 3D canvas expands and highlights its row in the tree, while clicking any tree row selects and frames the node in 3D.
- **Selection Focus ("F"), "Frame All" & 9 Camera Bookmarks:**
  - Added `FocusSelection()` triggered by key `[F]`: smoothly frames camera target and distance onto the selected node bounds (or active scene if none selected).
  - Added `FrameAll()` triggered by `[Home]` / UI button: frames the entire scene AABB.
  - Implemented 9 camera viewpoint bookmark slots: save current viewpoint with `Ctrl + 1..9` (or UI `+1`..`+3` buttons), recall with `1..9` (or UI `1`..`3` buttons).
  - Added unit tests `CameraTest.FocusOnBoundsFraming` and `CameraTest.CameraBookmarksSaveAndRecall`.
- **First-Person Fly / WASD Camera & Turntable Autorotation:**
  - Added dual camera navigation modes: `CameraMode::Orbit` and `CameraMode::Fly` (`[C]` key / UI button).
  - In Fly mode, WASD keys and left stick smoothly translate the camera eye through scene interiors (ideal for exploring the interior of Sponza).
  - Added continuous Turntable autorotation (`[T]` key / UI button) with live speed slider `[0.05–2.0 rad/s]`.
  - Added unit test `CameraTest.FlyModeFreeNavigation`.
- **glTF Camera Ingestion & Switching (`fastgltf::Camera`):**
  - Integrated complete parsing of perspective and orthographic cameras from glTF files.
  - Automatically binds cameras to their parent node world transforms in `SceneNode`.
  - Added camera selector dropdown in web HUD and cycling support (`CycleCamera()`, `SelectCamera(idx)`).
  - Added unit tests `CameraTest.glTFCameraTransformIngestion` and `RenderingFeaturesTest.SceneNodeHierarchyAndCameraData`.
- **Touch Controls for Mobile & Tablet Browsers:**
  - Added touch event listeners on the 3D WebGPU canvas with gesture isolation (`passive: false`).
  - 1-finger drag enables smooth camera orbit.
  - 2-finger pinch gesture smoothly controls camera zoom.
  - 2-finger midpoint drag performs view-space panning.
- **Dual Gamepad Support (Native SDL_GameController & HTML5 Web Gamepad API):**
  - Native desktop `SDL_GameController` polling with normalized radial deadzone filtering ($0.12$).
  - HTML5 Web Gamepad API in browser (`navigator.getGamepads()`) integrated into continuous animation loop.
  - Left stick translates/pans, right stick orbits/looks, triggers zoom in/out, and face buttons toggle bounds and ray-pick.
  - Added unit test `RenderingFeaturesTest.GamepadRadialDeadzoneRemapping`.
- **Diurnal Time-of-Day & Sun Angle Live Slider:**
  - Added live time-of-day slider `[0.0h–24.0h]` calculating continuous solar elevation and azimuth angles.
  - Atmospheric skybox, directional PCF shadows, lens flares, and specular cubemap reflections update live in real time.
  - Added unit test `RenderingFeaturesTest.DiurnalSunTrajectoryCalculation`.
- **Test Suite Expansion (149 Passing Tests):**
  - Expanded test suite to **149 unit tests across 12 test suites** with 100% pass rate.

---

## [0.9.1] - 2026-10-25

### Alpha-Tested Shadows, SSAO, Emissive Bloom, True Transmission & Native Compressed Textures
- **Alpha-Tested Directional Shadows:**
  - Implemented `@fragment fn fs_shadow(in : VertexOutput)` in `kShadowShaderWGSL` taking `baseColorTexture` and `defaultSampler`.
  - Directional shadow map pass now tests primitive materials for `alphaMode == MASK` (and `BLEND`), discarding fragments where $\alpha < \alpha_{\text{cutoff}}$.
  - Foliage, leaf cutouts, grates, and fences (such as in Sponza) now cast accurate, cutout shadow silhouettes instead of solid rectangular block shadows.
  - Added unit test `RenderingFeaturesTest.AlphaTestedShadowMaskDiscardLogic`.
- **Screen-Space Ambient Occlusion (SSAO/GTAO Complement):**
  - Added screen-space ambient occlusion post-processing evaluating geometric depth and contrast gradients via Poisson-disc horizon sampling.
  - Complements static material glTF occlusion textures, normal-curvature micro-cavities, and horizon contact angles with dynamic view-dependent ambient shadowing.
  - Added live intensity slider `[0.0×–2.0×]`, keyboard shortcut `[G]`, and unit test `RenderingFeaturesTest.ScreenSpaceAmbientOcclusionHorizonFactor`.
- **HDR Bloom for Emissive Materials:**
  - Implemented linear HDR bright-pass extraction and golden-angle multi-ring scatter glow filter in `kTonemapShaderWGSL` prior to tonemapping.
  - Neon surfaces, lamps, car headlights, and materials with `KHR_materials_emissive_strength` now emit a radiant optical glow.
  - Added live intensity slider `[0.0×–2.5×]`, keyboard shortcut `[F]`, and unit test `RenderingFeaturesTest.EmissiveBloomThresholdAndScatter`.
- **True Physical Transmission & Screen-Space Refraction (`KHR_materials_volume`):**
  - Integrated full parsing for `KHR_materials_volume` (`thicknessFactor`, `attenuationDistance`, `attenuationColor`, `thicknessTexture`).
  - Added screen-space refraction offset in `kPbrShaderWGSL` derived from Snell's law, view-space surface normal, IOR, and material thickness.
  - Implemented Beer-Lambert volume light extinction law:
    $$\text{extinction} = -\frac{\ln(\text{attenuationColor})}{\text{attenuationDistance}}$$
    $$\text{transmittance} = \exp(-\text{extinction} \times \text{opticalPath})$$
  - Created dedicated `opaqueColorCopyTexture_` (`RGBA16Float`) allowing transmissive dielectric geometry to sample background scenes with chromatic refraction and physical absorption.
  - Added unit test `RenderingFeaturesTest.TrueTransmissionBeerLambertVolumeAttenuation`.
- **Native GPU Compressed Textures (KTX2 Transcoding by GPU Features):**
  - Integrated automatic detection of WebGPU hardware block compression features (`TextureCompressionBC`, `TextureCompressionASTC`, `TextureCompressionETC2`).
  - Configures default KTX2 Basis Universal transcoding target based on GPU adapter capabilities (desktop BC7 `BC7_RGBA`, mobile ASTC `ASTC_4x4_RGBA`, fallback ETC2 `ETC2_RGBA`, or RGBA32).
  - Eliminates uncompressed RGBA32 GPU memory bloat by uploading block-compressed mip chains directly.
  - Added unit test `RenderingFeaturesTest.Ktx2TranscodeTargetSelectionByGPUFeatures`.
- **Test Suite Expansion (142 Passing Tests):**
  - Expanded test suite to **142 tests across 12 test suites** with 100% pass rate.

---

## [0.9.0] - 2026-10-25

### Parallax Occlusion Mapping, Multi-Bounce AO, Sun Lens Flares & Keyboard Navigation
- **Immersive Parallax Occlusion Mapping (POM) & Self-Shadowing:**
  - Implemented steep parallax occlusion mapping in `kPbrShaderWGSL` with adaptive view-dependent ray-marching (8 to 32 depth layers).
  - Linear secant interpolation between pre- and post-intersection height layers provides smooth displacement relief on surfaces.
  - Added directional tangent-space light raymarching to evaluate real-time self-shadowing, simulating true 3D surface depth on stone, brick, wood, and metallic surfaces without mesh tessellation.
  - Added live configurable displacement scale parameter (slider 0.005–0.080) and keyboard shortcut `[P]`.
- **Advanced Multi-Bounce Ambient Occlusion (AO):**
  - Upgraded Ambient Occlusion with contact horizon attenuation based on $\text{dot}(N, N_{\text{geom}})$.
  - Integrated high-frequency normal curvature micro-cavity occlusion.
  - Implemented Jimenez multi-bounce color conservation to prevent flat desaturated black shadows in crevices and preserve realistic diffuse reflections.
  - Added live configurable AO intensity slider (0.0×–2.0×) and keyboard shortcut `[U]`.
- **Cinematic Directional Sun Lens Flares:**
  - Implemented real-time directional sun lens flare effect in `kTonemapShaderWGSL`, evaluated in linear HDR space before tonemapping.
  - Features central solar core glow and radial corona, cinematic anamorphic horizontal flare streak, multi-element chromatic lens ghosts, optical halo ring, and smooth viewport border fade.
  - Added live configurable lens flare intensity slider (0.0×–2.5×) and keyboard shortcut `[J]`.
- **Smooth Keyboard Navigation (WASD, Arrows, +/- Zoom):**
  - Implemented camera translation methods `Camera::MoveForward()`, `Camera::MoveRight()`, and `Camera::MoveUp()` in `bgl::core::Camera`.
  - Added continuous keyboard polling in native `Application.cpp` and web `web/app.js` using `W`/`S` and `Up`/`Down` for forward/backward translation, and `A`/`D` and `Left`/`Right` for lateral strafing.
  - Bound `+` and `-` keys directly to camera zoom in/out with smooth step clamping.
- **Clean Live Tuning UI & Startup Capability Diagnostics:**
  - Modernized HUD interface with an uncluttered layout, collapsible "Live Parameter Tuning" drawer, and navigation cheat-sheet.
  - Enhanced startup diagnostics card displaying verified status for WebAssembly SIMD/Streaming and WebGPU hardware adapter information.
- **Comprehensive glTF 2.0 Material Extension Verification & WGSL Documentation:**
  - Verified and documented 100% support for all Khronos glTF extensions (`KHR_materials_clearcoat`, `KHR_materials_transmission`, `KHR_materials_sheen`, `KHR_materials_specular`, `KHR_materials_ior`, `KHR_materials_emissive_strength`, `KHR_materials_unlit`).
  - Added detailed Doxygen and mathematical WGSL comments throughout `src/gpu/Shaders.hpp`.
- **Test Suite Expansion (137 Passing Tests):**
  - Expanded test suite to **137 tests across 12 test suites** with 100% pass rate.
  - Added `CameraTest.WASDAndArrowKeyNavigation`, `CameraTest.KeyboardZoomInOut`, `CameraTest.DiagonalWASDNavigationInvariance`, and `CameraTest.ExtremeDistanceDynamicClippingPlanes`.
  - Added `RenderingFeaturesTest.ParallaxOcclusionMappingTangentSpaceProjection`, `RenderingFeaturesTest.MultiBounceAmbientOcclusionConservation`, `RenderingFeaturesTest.DirectionalSunLensFlareScreenProjection`, and `RenderingFeaturesTest.PipelineTonemapOperatorAndExposureCPU`.

---

## [0.8.9] - 2026-10-24

### Major Test Suite Expansion & Hardening (129 Passing Tests)
- **Massive Test Coverage Growth (+47 New Tests, +57% Expansion):**
  - Expanded test suite from 82 to **129 passing tests across 12 test suites** with zero warnings or failures.
- **`MemoryPoolTest` (11 Tests):**
  - Added destructor invocation tracking (`DestructorInvocationTracking`) ensuring proper cleanup of pooled instances.
  - Added move semantics transfer tests (`MoveSemanticsTransfer`) verifying block ownership handover.
  - Added safety checks for `pool.Deallocate(nullptr)` and `pool.Clear()` complete block reclamation.
  - Added 2000-allocation stress test with interleaved odd/even deallocations and free-list slot reuse.
  - Added 64-byte aligned type allocation verification (`alignas(64)` pointer alignment).
  - Added multi-frame PMR vector reset stress test under `ScratchArena`.
- **`CameraTest` (10 Tests):**
  - Added extreme pitch angle clamping verification (-89° to +89°) preventing gimbal lock or division-by-zero.
  - Added aspect ratio resilience tests for ultrawide (32:9) and portrait (9:16) viewports.
  - Added 4-corner unprojected ray direction divergence and unit length validation.
  - Added camera look-at target frustum plane containment invariants.
- **`TypesMathTest` (18 Tests):**
  - Added `AABB::Intersects(const AABB&)` implementation and comprehensive overlap/containment tests (disjoint, partial, full, face-touching).
  - Added near-boundary edge grazing ray intersection tests.
  - Added analytical plane symmetry tests for perspective frustums.
  - Added affine transformation matrix inversion and roundtrip identity tests.
- **`RayPickerTest` (9 Tests):**
  - Added ray pointing away negative distance rejection test.
  - Added ray hits on triangle vertices and hypotenuse boundary edges.
  - Added triangle hit normal orthogonality tests against triangle edge vectors.
  - Added hierarchical child node transform picking through multi-level parent nodes.
  - Added empty scene picking safety.
- **`QuadtreeTest` (10 Tests):**
  - Added deep subdivision and maximum depth safety benchmark with 60 clustered objects.
  - Added out-of-bounds object insertion handling.
  - Added occlusion buffer NDC screen edge clipping and scissor boundary tests.
- **`CommandLineTest` (10 Tests):**
  - Added missing flag value bounds safety tests (preventing out-of-bounds argv index access).
  - Added invalid non-numeric string fallback tests for `-w` and `-H`.
  - Added full feature toggle roundtrip verification for all engine submodules.
- **`TextureDecoderTest` (8 Tests):**
  - Added odd and NPOT dimension mip-level calculations ($1920\times 1080$, $33\times 17$, $3\times 1$).
  - Added uncompressed Radiance HDR multi-pixel RGBE decoding verification.
  - Added invalid extension auto-routing rejection.
- **`TextRenderingTest` (9 Tests):**
  - Added empty string shaping safety test.
  - Added whitespace and tab advance cursor tracking.
  - Added Unicode UTF-8 accented and special symbol shaping (`°C`, `α`, `β`).
  - Added custom quad tint color preservation verification.
- **`GltfLoaderTest` (7 Tests):**
  - Added graceful failure on non-existent file paths.
  - Added deep 4-level transform hierarchy composition.
  - Added scene-wide AABB union expansion tests.
- **`CrashHandlerTest` (6 Tests):**
  - Added 1024-character stress header safety tests.
  - Added consecutive install/uninstall cycle idempotence tests.
- **`RenderingFeaturesTest` (23 Tests):**
  - Added exact byte offset and size verification for 352-byte `PrimitiveUniforms` and 5360-byte `SceneLightingUniforms`.
  - Added logarithmic depth partition verification for 16x8x8 clustered shading grid.
  - Added spherical harmonics extreme radiance evaluation and firefly clamping verification (25.0f max threshold).
  - Added 8-corner bounding box containment validation under directional shadow light projection.

---

## [0.8.8] - 2026-10-24

### Optimized Web App & Client Runtime
- **High-Performance Streaming Compilation & Fast Startup:**
  - Implemented streaming WebAssembly compilation via `WebAssembly.instantiateStreaming` for concurrent background compilation during byte download, drastically reducing initial engine boot latency.
  - Added HTML `<link rel="preload">` resource hint in `web/index.html` for `dist/bgl_engine.wasm`.
  - Re-architected startup flow into non-blocking parallel `Promise.all([initWasm(), loadDefaultModel()])`.
  - Added real-time streaming asset download reader (`ReadableStream`) reporting live byte counters, percentages, and transfer bandwidth (`MB/s`) to HUD progress indicator.
  - Added instant scene preset pills in HUD to switch between fast demo asset (`ToyCar.glb` ~5.1 MB) and architectural benchmark (`Sponza.glb` ~52.6 MB).
- **User-Facing Floating Toast Notification System (`BglNotifier`):**
  - Introduced floating glassmorphism toast notification container (`#user-toast-container`) providing instant visual feedback for runtime events.
  - User-friendly error banners for network failures (HTTP 404/500), CORS policy blocks, corrupted glTF/GLB containers, invalid dropped files, and WebGPU context loss.
  - Interactive auto-dismiss with pause-on-hover and close button.
- **Structured Developer Logging (`BglLogger`):**
  - Integrated color-coded console badges with millisecond timestamps (`[Engine]`, `[Wasm]`, `[WebGPU]`, `[Network]`, `[glTF]`, `[Perf]`, `[UI]`, `[Error]`).
  - Added high-resolution performance timers (`performance.now()`) measuring compilation, glTF JSON chunk extraction, and scene hierarchy generation.
  - Added startup platform diagnostic banner reporting User Agent, Viewport Dimensions, Device Pixel Ratio, Secure Context status, and WebGPU adapter vendor/architecture metadata.
- **Code Modularity & Readability:**
  - Modernized `web/app.js` into clean, modular, self-contained components (`BglLogger`, `BglNotifier`, `BglNetwork`, `BglWasmBridge`, `BglGltf`, `BglUI`).
  - Cached DOM selectors and eliminated redundant queries and unhandled promise rejections.

---

## [0.8.7] - 2026-10-24

### Added & Hardened
- **Headless CI Smoke Testing (`--headless`):**
  - Added native `--headless` command-line flag to `CliOptions` and `Application` interactive loop in `bgl_viewer`.
  - When `--headless` is provided, `bgl_viewer` initializes all subsystems, loads the active scene, executes 10 full render frames, and cleanly terminates with code 0.
  - Modernized `.github/workflows/ci.yml` smoke-test step to execute `xvfb-run timeout 15s ./build/Release/bgl_viewer --headless` cleanly without masking errors via `|| true`.
- **Unit Test Suite Expansion (82 Passing Tests):**
  - Added unit test `CommandLineTest.HeadlessOption` in `tests/test_command_line.cpp`, expanding test suite to 82 passing tests across 12 suites (100% pass rate).

### Documentation & Versioning
- **Comprehensive Doxygen Coverage:**
  - Added Doxygen `@param`, `@return`, and API descriptions across `Application.hpp`, `Quadtree.hpp`, `TextureDecoder.hpp`, `SoundEngine.hpp`, `Camera.hpp`, `Skybox.hpp`, `TextRenderer.hpp`, and `DebugOverlay.hpp`.
  - Updated Master Architecture Guide (`AGENT_INSTRUCTIONS.md`) with modern C++23 subsystem directives, 352-byte uniform layouts, and hotkey controls.
- **Version Alignment:**
  - Synchronized engine version constants to `0.8.7` across `Version.hpp`, `CMakeLists.txt`, `conanfile.py`, `conan.lock`, `README.md`, `AGENT_INSTRUCTIONS.md`, and `web/index.html`.

---

## [0.8.6] - 2026-10-24

### Refactoring & Resource Hygiene
- **Scene RAII Cleanup (`bgl::scene::Scene`):**
  - Explicitly reset non-owning sampler handles (`t.sampler = nullptr;`) in `Scene::~Scene()` along with WebGPU texture and texture-view releases, eliminating dangling references to pipeline-managed samplers upon scene unloading.
- **Code Modernization & Simplicity:**
  - Audited core submodules (`gpu`, `scene`, `core`, `app`, `text`, `ui`) ensuring strict C++23 standards compliance, zero compiler warnings under `-std=c++23 -Wall -Wextra -Wpedantic`, and consistent resource lifetime management.

### Added & Expanded Tests (81 Passing Tests)
- **Unit Test Suite Expansion (`tests/`):**
  - Expanded test coverage from 76 to 81 tests (100% pass rate across all 12 test suites).
  - **Occlusion Buffer Direct Operations (`tests/test_quadtree_lod.cpp`):**
    - Added `QuadtreeTest.OcclusionBufferDirectTileOperationsAndEdgeCases` verifying conservative screen-space depth tile initialization, AABB clipping against the camera near plane, projection validation, conservative occluder rasterization, occlusion testing, and buffer clearing.
  - **Mathematical Parametrics & Sampler Safety (`tests/test_types_math.cpp`):**
    - Added `TypesMathTest.RaySegmentParametricEvaluator` verifying 3D ray point evaluation along positive, zero, and negative parametric distances.
    - Added `TypesMathTest.SceneDestructorTextureSamplerNulling` verifying texture resource reset and safe sampler nulling upon `Scene` destruction.
  - **Forward+ Cluster Grids & Spherical Harmonics (`tests/test_rendering_features.cpp`):**
    - Added `RenderingFeaturesTest.ClusteredForwardGridBoundsValidation` testing light grid bitmask assignment across all 1,024 frustum clusters for directional vs punctual point lights and boundary conditions.
    - Added `RenderingFeaturesTest.SphericalHarmonicsDiffuseReconstruction` verifying Ramamoorthi & Hanrahan $L_2$ diffuse spherical harmonics projection and radiance reconstruction against uniform white cubemaps across 6 cardinal surface normals.

### Documentation & Versioning
- **Version Synchronization:**
  - Synchronized engine version constants to `0.8.6` across `Version.hpp`, `CMakeLists.txt`, `conanfile.py`, `conan.lock`, `README.md`, and `web/index.html`.
- **Conan 2.x Lockfile:**
  - Pinned and verified all dependency hashes in `conan.lock`.

---

## [0.8.5] - 2026-10-24

### Added & Improved
- **Automated GitHub Pages Deployment & Dual-Target Hosting (`.github/workflows/ci.yml`):**
  - Configured resilient GitHub Pages workflow supporting both **GitHub Actions Pages** (`actions/deploy-pages@v4`) and branch-based deployment (**`gh-pages`** via `peaceiris/actions-gh-pages@v4`).
  - Added dedicated `_site` staging pipeline with `.nojekyll` generation to prevent Jekyll from skipping underscore folders or WebAssembly binary chunks.
  - Mirrored web app files across both root (`/`) and `/web/` subpaths, enabling instant direct browser access at `https://bkuolt.github.io/web-assembly-demo/` with zero redirect latency, as well as via `https://bkuolt.github.io/web-assembly-demo/web/index.html`.
  - Added automated minimal web viewer packaging (`dist/bgl_web_app_minimal.zip`) attached directly to GitHub release assets alongside desktop Linux binaries.
  - Enabled automated Pages deployment on pushes to `main`, annotated release tags (`v*`), and manual `workflow_dispatch`.
- **Client WebAssembly Initialization Refinement (`web/app.js`):**
  - Standardized English status message when WebAssembly is unsupported in the host environment.
- **Version Alignment:**
  - Synchronized engine version constants to `0.8.5` across `Version.hpp`, `CMakeLists.txt`, `conanfile.py`, `conan.lock`, `README.md`, and `web/index.html`.

---

## [0.8.4] - 2026-10-24

### Added & Expanded Tests (76 Passing Tests)
- **Unit Test Suite Expansion (`tests/`):**
  - Expanded test coverage from 67 to 76 tests (100% pass rate across all 12 test suites).
  - **Crash Handler Edge Cases (`tests/test_crash_handler.cpp`):**
    - Added `CrashHandlerTest.MultipleInstallUninstallCycles` verifying handler lifecycle idempotence.
    - Added `CrashHandlerTest.PrintStackTraceSubsliceAndEmpty` validating memory safety when invoking `PrintStackTrace` with empty string views and non-null-terminated string view slices.
  - **Mathematical Bounds & Copy Safety (`tests/test_types_math.cpp`):**
    - Added `TypesMathTest.ArvoBoundingBoxTransformAlgorithm` verifying Arvo transformation correctness across identity, translation, rotation, and non-uniform negative scale matrices, checking strict containment for all 8 transformed corners.
    - Added `TypesMathTest.MeshPrimitiveCopySemanticsAndGPUHandleSafety` testing copy constructors, assignment operators, and move semantics to verify GPU pointer safety (`nullptr` initialization preventing double-free).
  - **Texture Decoders & HDR / EXR Signatures (`tests/test_texture_decoders.cpp`):**
    - Added `TextureDecoderTest.RadianceHdrAndOpenExrSignatures` verifying uncompressed `.hdr` RGBE decoding, float conversions, and OpenEXR magic signature recognition.
    - Added `TextureDecoderTest.KtxTranscodeTargetNamesAndDefaultTarget` testing KTX target string mapping and default target state management.
  - **Asset Manager Lifecycle & Staging Arena (`tests/test_asset_manager.cpp`):**
    - Added `AssetManagerTest.ClearCacheAndScratchArena` verifying cache purging and PMR monotonic scratch arena allocation/reset.
  - **Command-Line & Help Text Validation (`tests/test_command_line.cpp`):**
    - Added `CommandLineTest.AdditionalFlagsAndHelpOutput` testing `--no-occlusion`, `--quadtree`, `--no-bounds`, and clean execution of `PrintHelp()` and `PrintVersion()`.
  - **Network Fetcher Error Bounds & Percent Decoding (`tests/test_rendering_features.cpp`):**
    - Added `RenderingFeaturesTest.NetworkFetcherErrorHandlingAndPercentDecoding` verifying clean error returns on empty URIs, non-existent files, directories, invalid base64 payloads, and robust URL percent decoding.

### Documentation & Build
- **Test Metrics & Documentation Updates:**
  - Updated `README.md` test metrics badge to `76_Passing` and synchronized engine version badges to `v0.8.4`.
  - Regenerated `conan.lock` pinned lockfile for version `0.8.4`.
  - Updated engine version constants across `Version.hpp`, `CMakeLists.txt`, `conanfile.py`, `conan.lock`, and `web/index.html`.

---

## [0.8.3] - 2026-10-24

### Security & Hardening
- **CrashHandler Bounds Safety (`bgl::core::CrashHandler`):**
  - Resolved potential out-of-bounds memory read in `PrintStackTrace(std::string_view)` by introducing an async-signal-safe `SafeWriteStderr(const char*, size_t)` primitive and `SafeWriteStderr(std::string_view)` overload, avoiding assumptions of null termination on sliced string views.
- **Asset Allocation Bounds & DoS Prevention (`bgl::core::NetworkFetcher`):**
  - Enforced a 1 GiB maximum asset size threshold (`kMaxAssetFileSize`) in `ReadLocalFileBytes` to prevent unbounded memory allocation and denial-of-service attacks from malicious local files or pseudo-devices.
  - Implemented streaming buffer capacity enforcement in `CurlWriteCallback` to abort remote HTTP/HTTPS downloads exceeding 1 GiB.
  - Updated libcurl User-Agent client identifier to reference `kEngineVersion` dynamically.
- **glTF Index Accessor Clamping (`bgl::scene::FastGltfLoader`):**
  - Added boundary validation and defensive index clamping on glTF index accessors, mitigating GPU out-of-bounds vertex fetching and driver panic risks on corrupted or adversarial 3D assets.

### Improvements & Documentation
- **Client Internationalization (`web/app.js`):**
  - Standardized all WebAssembly and WebGPU compatibility modal alerts, technical diagnostics, and troubleshooting instructions into serious, professional English.
- **Conan 2.x Lockfile Synchronization (`conan.lock`, `conanfile.py`):**
  - Updated recipe package version to `0.8.3` and regenerated `conan.lock` across all 17 graph dependencies and 5 build requirements.
- **Version Alignment:**
  - Synchronized version constants to `0.8.3` across `Version.hpp`, `CMakeLists.txt`, `conanfile.py`, `conan.lock`, `README.md`, and `web/index.html`.

---

## [0.8.2] - 2026-10-24

### Added
- **GitHub Actions CI/CD Pipeline Modernization (`.github/workflows/ci.yml`):**
  - Added `pkg-config` and `libcurl4-openssl-dev` to Ubuntu runner system dependencies to support native libcurl asset streaming.
  - Enforced strict Conan lockfile validation using `--lockfile=conan.lock` during dependency resolution.
  - Added pre-build JavaScript validation job (`node --check web/app.js`).
  - Integrated continuous deployment to GitHub Pages using official GitHub Actions (`actions/configure-pages@v5`, `actions/upload-pages-artifact@v3`, `actions/deploy-pages@v4`).
  - Added headless engine runtime smoke testing (`xvfb-run timeout 5s ./build/Release/bgl_viewer --headless`) into CI test execution.
  - Enhanced binary distribution packaging to include runtime fonts, documentation, and shared libraries.
- **Root Redirection Page Fix (`index.html`):**
  - Corrected engine title and link description typo in root landing redirect.
- **Engine Version Bump (`bgl::core::Version.hpp`, `CMakeLists.txt`, `conanfile.py`):**
  - Synchronized engine version to `0.8.2` (`kEngineVersionPatch = 2`).

---

## [0.8.1] - 2026-10-24

### Added
- **Browser Compatibility Warning System (`web/index.html`, `web/app.js`, `web/style.css`):**
  - Implemented pre-flight checks validating WebAssembly support, WebGPU API availability (`navigator.gpu`), GPU adapter initialization (`requestAdapter`), and Secure Context compliance (`window.isSecureContext`).
  - Created a glassmorphism warning dialog with detailed technical diagnostic cards and browser troubleshooting guidance (Chrome 113+, Edge 113+, Firefox `dom.webgpu.enabled`, hardware acceleration, and GPU driver requirements).
  - Integrated status warnings into the in-engine telemetry HUD and wired dismiss controls to mouse events and the `Escape` key.
- **glTF Image Deduplication & Mesh Pre-Parsing Optimizations (`bgl::scene::FastGltfLoader`):**
  - Implemented image decoding deduplication by processing unique `asset.images` entries across worker threads, eliminating redundant decoding passes for textures sharing image buffers.
  - Implemented mesh pre-parsing to compute vertex buffers, fallback flat normals, and MikkTSpace / Lengyel tangents once per `asset.meshes` before instantiating scene nodes.
- **Arvo Bounding Box Transformation Algorithm (`bgl::core::AABB::Transformed`):**
  - Replaced 8-corner matrix multiplication with Arvo's Center-Extents transformation algorithm ($c' = M \cdot c$ and $e'_k = \sum_j |M_{jk}| e_j$), accelerating hierarchical spatial queries and view frustum culling.
- **Conan 2.x Lockfile Synchronization (`conan.lock`, `conanfile.py`):**
  - Updated recipe package version to `0.8.1` and regenerated the Conan 2.x lockfile to lock all 17 direct and transitive dependencies and build tools.
- **In-Code API Documentation Modernization:**
  - Enriched Doxygen class headers, method descriptions, parameter tags (`@param`, `@return`), and architectural documentation across `Types.hpp`, `Pipeline.hpp`, `Context.hpp`, `Skybox.hpp`, and `FastGltfLoader.hpp`.
- **MeshPrimitive Copy Safety & Lifetime Management (`bgl::scene::MeshPrimitive`):**
  - Added dedicated copy constructor and assignment operator that deep-copy CPU geometry buffers while ensuring GPU resource handles remain safely initialized to `nullptr`, eliminating double-free hazards during node instantiation.
- **Unified Ambient Occlusion Controls:**
  - Wired `--no-ao` / `--ao` flags into CLI parsing (`CommandLine.cpp`), exposed `bgl_toggle_ao()` in Emscripten WASM exports (`main.cpp`), and added unit test coverage in `test_command_line.cpp`.

---

## [0.8.0] - 2026-10-24

### Added
- **HDR Render Target (RGBA16Float) & Tonemapping Post-Processing:**
  - Implemented 4x MSAA `WGPUTextureFormat_RGBA16Float` HDR scene rendering resolved to `hdrResolveTexture_`, followed by a fullscreen tonemapping pass onto the swapchain surface (`BeginPostProcessPass()`).
  - Added selectable tonemappers with real-time exposure control: **Khronos PBR Neutral**, **AgX** (Blender 4.0 curve), and **ACES Filmic**, with automatic linear-to-sRGB conversion when rendering to linear swapchains.
- **HDR Environment Maps (.hdr / .exr) & True IBL:**
  - Added Radiance `.hdr` (RGBE with adaptive RLE) and OpenEXR `.exr` (FP16/FP32 scanline) image decoders (`TextureDecoder::DecodeHDR`, `TextureDecoder::DecodeEXR`).
  - Implemented $L_2$ Spherical Harmonics (9 coefficients) CPU diffuse irradiance reconstruction and convolved sun/sky extraction.
  - Added WebGPU Compute Shaders (`@compute`):
    - `kBrdfLutComputeWGSL`: computes the $128\times 128$ `RGBA16Float` Split-Sum BRDF LUT.
    - `kGgxPrefilterComputeWGSL`: computes GGX importance-sampled specular cubemap mip chains across roughness levels into `texture_storage_2d_array<rgba16float, write>`.
- **Selectable & Rotatable HDR Environments:**
  - Added 4 built-in procedural HDR environments (*Mediterranean Courtyard*, *Sunset Studio*, *Overcast Atelier*, *Night Neon*) plus custom `.hdr`/`.exr` loading via drag & drop and CLI.
  - Added environment rotation (`envRotation`) affecting IBL diffuse/specular reflections and rotating the directional sun shadow map.
  - Skybox background modes: **Sharp** (Mip 0), **Blurred** (prefiltered specular LOD), and **Hidden** (dark studio background with active IBL).
- **glTF KHR_lights_punctual & Clustered Forward+ Shading:**
  - Parsed `asset.lights` and `node.lightIndex` in `FastGltfLoader` for Directional, Point, and Spot lights.
  - Implemented a Forward+ 3D frustum cluster grid ($16 \times 8 \times 8 = 1024$ clusters) with per-cluster 32-bit light masks and angular spot falloff in WGSL.
- **Native Block-Compressed GPU Textures:**
  - Enabled `WGPUFeatureName_TextureCompressionBC`, `WGPUFeatureName_TextureCompressionASTC`, and `WGPUFeatureName_TextureCompressionETC2`.
  - Transcoded KTX2 Basis Universal textures directly into hardware formats (`BC7_RGBA`, `ASTC_4x4_RGBA`, `ETC2_RGBA8`) with full 4x4 block-aligned mip chains uploaded straight to WebGPU.
- **Ambient Occlusion & Micro-Cavity Control:**
  - Added glTF ambient occlusion support with real-time toggle hotkey `[U]` and HUD telemetry display.
- **Accurate Triangle Wireframe Edge Generation:**
  - Added `gpuWireframeIndexBuffer` with 6 line indices per triangle $(a \to b, b \to c, c \to a)$ so wireframe rendering draws complete, closed geometric wireframe triangles without edge dropouts.
- **Centralized Engine Versioning (`bgl::core::Version.hpp`):**
  - Unified branding and version strings across desktop viewer, CLI, telemetry HUD, CMake, and WebAssembly web interface.

### Fixed
- **WebGPU Attachment Format & Depth Stencil State Alignment:**
  - Ensured all 3D scene and skybox render pipelines target `RGBA16Float` within the HDR pass.
  - Explicitly configured `TextRenderer` with `depthStencil = nullptr` matching the swapchain post-process pass attachment descriptor.
- **Overdraw Optimization via Deferred Skybox Rendering:**
  - Rendered the Atmospheric Skybox ($Z = 1.0$) after opaque geometry, allowing the GPU depth test to reject occluded skybox fragments and eliminating atmospheric shader overdraw on all geometry pixels.
- **MemoryPool Move Semantics Safety (`bgl::core::MemoryPool`):**
  - Implemented move constructor and assignment with `std::exchange` to safely nullify `freeHead_` and reset `allocatedCount_` on source instances.
- **Camera Framing Radius Calculation:**
  - Corrected bounding sphere radius calculation from `AABB::Extents()` by removing redundant 0.5x scaling.
- **CLI Resolution Input Validation:**
  - Added range clamping $[64, 16384]$ on `--width` and `--height` arguments.
- **Asset Ingestion Logging Overhead:**
  - Reduced per-primitive and per-attribute logging from `INFO` to `DEBUG` in `FastGltfLoader`, dramatically accelerating large scene ingestion.

---

## [0.7.2] - 2026-10-22

### Fixed
- **Audio Engine (`bgl::audio::SoundEngine`):** Stored `ma_sound` instances as `std::unique_ptr<ma_sound>` in `activeSounds_` (preventing dangling internal miniaudio pointers caused by value-copying) and properly stopped/uninitialized existing sounds before reusing an ID.
- **Web Inspector Security (`web/app.js`):** Replaced `innerHTML` assignments in `showNodeDetails` with DOM elements and `textContent` to eliminate XSS vectors, escaped node search queries via `CSS.escape()` in `filterNodes`, and ignored keyboard shortcuts when `Ctrl`/`Alt`/`Meta` modifiers are held.
- **Wireframe Buffer Synchronization (`bgl::gpu::PipelineManager`):** Added `BatchSceneAABBs()`, `BatchQuadtreeBounds()`, and per-frame aligned dynamic vertex buffer offsets (`aabbFrameByteOffset_`) in `FlushAABBLines()` so simultaneously active Scene AABBs and Quadtree Bounds are rendered in a single batch without overwriting offset 0.
- **Texture Decoder Hardening (`bgl::scene::TextureDecoder`):**
  - Isolated `setjmp`/`longjmp` error-recovery scopes in `DecodePNG` and `DecodeJPEG` from C++ objects with non-trivial destructors (`std::vector`, `DecodedImage`).
  - Added `png_set_add_alpha` for palette PNGs (`PNG_COLOR_TYPE_PALETTE`) without `tRNS` chunks so 8-bit palette textures reliably expand to 4-byte RGBA.
  - Enforced 64-bit `size_t` dimension arithmetic and `16384x16384` dimension bounds across PNG, JPEG, WebP, and KTX2 decoders, and queried `ktxTexture_GetImageOffset` for level-0 KTX2 mip data.
- **Ray-Picking World-Space AABB & Index Safety (`bgl::scene::RayPicker`):** Fixed `RayPicker::Pick()` to transform primitive AABBs by `worldMat` before testing ray intersection, added index buffer bounds validation, and wired interactive ray-picking (middle-click / double-click) into `Application::Update()`.

### Changed
- **glTF 2.0 Color Space, Normal Matrix & Extensions (`bgl::gpu::PipelineManager`, `bgl::scene::FastGltfLoader`):**
  - Uploaded `baseColor`, `emissive`, and `sheen` textures as `WGPUTextureFormat_RGBA8UnormSrgb` while keeping `normal`, `metallicRoughness`, and `occlusion` maps linear (`WGPUTextureFormat_RGBA8Unorm`).
  - Transformed vertex normals in `vs_main` using the $3\times 3$ cofactor/inverse-transpose matrix of `ubo.model` for accurate shading under non-uniform scaling, restricted backface normal flipping to `DoubleSided` materials, and removed artificial `baseColor` luminance derivative noise from materials with tangent-space normal maps.
  - Added support for `KHR_texture_basisu` (`basisuImageIndex`) and `EXT_texture_webp` (`webpImageIndex`), enabled `fastgltf::Options::LoadExternalBuffers`, respected `asset.defaultScene`, and added `bufferView` slice bounds checks.
- **Modern C++23 Refactoring (`bgl::gpu::Handle`, `bgl::gpu::Context`, `bgl::gpu::PipelineManager`, `bgl::text`, `bgl::scene`, `bgl::core`):**
  - Introduced `bgl::gpu::Handle<T, Deleter>` and `constexpr ToWgpuStringView(std::string_view)` in [`src/gpu/Handle.hpp`](src/gpu/Handle.hpp) and migrated all WebGPU resource-owning classes (`Context`, `PipelineManager`, `Skybox`, `FontAtlas`, `TextRenderer`) to zero-overhead RAII handles, eliminating manual `wgpu...Release` boilerplate and `strlen(...)` calls.
  - Adopted C++23 explicit object parameters / deducing `this` (`[&](this auto&& self, ...)`) for recursive lambdas (`Application::CacheSceneMetrics`, `FastGltfLoader::LoadFromMemory`, `RayPicker::Pick`), `std::bit_width` (`<bit>`) in `PipelineManager::CalculateMipLevels`, `std::to_underlying` (`<utility>`) in `PipelineManager::RenderPrimitive`, `std::ranges::equal` / `std::ranges::find_if`, `std::span` for HarfBuzz glyph buffers (`TextShaper::ShapeUTF8`), and `std::unique_ptr` custom deleters for C library handles (`hb_buffer_t`, `CURL`, `ktxTexture`, `WebPFree`).
  - Centralized scene loading in `Application::LoadScene()`, ordered `Application::Shutdown()` so WebGPU resources are released before `SDL_DestroyWindow()`, and implemented native SDL2 `SDL_GameController` polling in `Gamepad::Update()`.

---

## [0.7.1] - 2026-10-22

### Changed
- **Modular Source Organization (`bgl::scene` & `bgl::core`):**
  - Extracted `MeshPrimitive`, `SceneNode`, and `Scene` method implementations (including multithreaded MikkTSpace/Lengyel `ComputeTangents()`, hierarchical `UpdateTransforms()`, and WebGPU resource cleanup) from [`src/scene/Scene.hpp`](src/scene/Scene.hpp) into a dedicated compilation unit [`src/scene/Scene.cpp`](src/scene/Scene.cpp), removing `<thread>` from public headers and ensuring every subsystem in `src/scene/` follows a clean `.hpp`/`.cpp` separation.
  - Added [`core::AABB::Transformed()`](src/core/Types.hpp) to centralize 8-corner world-space AABB transformation across `SceneNode::UpdateTransforms()`, `PipelineManager::PrepareScene()`, and `PipelineManager::RenderSceneAABBs()`.
- **Git Commit History Standardization:**
  - Standardized historical git commit messages across the repository to follow clear, descriptive Conventional Commits formatting (`feat`, `fix`, `perf`, `refactor`, `test`, `docs`, `ci`, `chore`).

---

## [0.7.0] - 2026-10-22

### Added
- **HTTP/HTTPS URL Support & External glTF URI Streaming via `libcurl` (`bgl::core::NetworkFetcher`):**
  - Integrated **`libcurl`** (`BGL_HAS_CURL`) on native desktop and Fetch API on WebAssembly to stream `.glb` and `.gltf` models directly from `http://`, `https://`, `file://`, and `data:` URIs via CLI (`--asset <url>` or positional argument) and programmatic APIs (`Application::LoadSceneFromUri()`).
  - **URL Drag-and-Drop:** Added support for dragging and dropping URLs (`SDL_DROPFILE` / `SDL_DROPTEXT` on native SDL2 desktop and `text/uri-list` / `text/plain` in `web/app.js`, plus `?model=<url>` browser query parameter).
  - **External glTF Buffer & Texture URI Resolution:** Upgraded `FastGltfLoader::LoadFromMemory()` to parse both binary `.glb` and JSON `.gltf` files (`parser_.loadGltf`) and automatically resolve relative or absolute external URIs (`NetworkFetcher::ResolveRelativeUri`) for binary geometry buffers (`.bin`) and external textures (`.png`, `.jpg`, `.webp`, `.ktx2`), downloading textures concurrently across `std::jthread` worker threads via thread-safe `libcurl` handles.
- **Quadtree Hierarchical Occlusion Culling & Performance Optimizations (`[C]` / `--no-occlusion` / `--occlusion`):**
  - Implemented `bgl::scene::OcclusionBuffer` (an L1-cache-resident $32\times 16$ screen-space Hierarchical-Z depth tile buffer), Front-to-Back child quadrant and primitive distance sorting, and sub-pixel screen-space contribution culling in `Quadtree::QueryVisible()`.
  - Added static shadow map caching (`shadowMapDirty_` in `PipelineManager::RenderShadowPass()`), hardware back-face culling (`opaqueBackCulledPipeline_` with `WGPUCullMode_Back`) for single-sided meshes, pre-cached AABB wireframe geometry (`cachedSceneAabbVertices_`), and unlocked present mode (`WGPUPresentMode_Immediate` / `Mailbox` without artificial sleep throttling).
- **Bump & Tangent-Space Normal Mapping (`[V]` / `--no-bump` / `--bump`):**
  - Automatic MikkTSpace / Lengyel triangle tangent & bitangent basis generation (`MeshPrimitive::ComputeTangents()`) with Gram-Schmidt orthogonalization and handedness sign (`tangent.w`) whenever a glTF primitive omits explicit `TANGENT` attributes or provides degenerate tangents.
  - Scale-invariant `getTBN` normalization in `vs_main` and `fs_main` (preserving unit-length tangents on scaled scenes such as `Sponza.glb` with `scale = 0.008`), paired with true UV-texel-space central-difference height gradients (`dHdU`, `dHdV`) via `textureSampleGrad` on `baseColorTexture` and `occlusionTexture`, `bumpCavity` self-occlusion, and courtyard fill lighting (`L_fill`).
- **Advanced Mipmapping Support (`[L]` / `--no-mipmaps` / `--mipmaps`):**
  - 3D vector-renormalized normal map mip downsampling (`PipelineManager::GenerateNextMipLevel(..., isNormalMap = true)`) that decodes $2\times 2$ normal texels into $[-1, 1]^3$, averages, renormalizes to unit length, and re-packs to `RGBA8Unorm` to preserve specular fidelity across mip levels.
  - Multithreaded CPU mip-pyramid generation across all scene textures in `PipelineManager::PrepareScene()` using lock-free `std::atomic<size_t>` work-stealing across `std::jthread` workers, plus row-parallel downsampling for high-resolution textures.
  - Live runtime sampler switching (`PipelineManager::SetMipmappingEnabled()`) between **16× Anisotropic Trilinear Mipmapping** (`defaultSampler_`, `lodMaxClamp = 32.0`) and **Base-Mip-0-Only** (`noMipSampler_`, `lodMaxClamp = 0.0`).
- **Directional Shadow Mapping with 3×3 PCF (`[M]` / `--no-shadows` / `--shadows`):**
  - $2048\times 2048$ `Depth32Float` directional shadow depth pre-pass (`PipelineManager::RenderShadowPass()`) recorded on the active `WGPUCommandEncoder` via `Context::PrepareFrame()` prior to the 4× MSAA color pass.
  - Scene-fitted right-handed zero-to-one orthographic light matrix (`PipelineManager::ComputeDirectionalLightMatrix()` via `glm::orthoRH_ZO`) enclosing all 8 world-space AABB corners.
  - Dedicated 1-entry `shadowBindGroupLayout_` to prevent WebGPU read/write resource hazards on `shadowDepthTexture_`, paired with hardware depth bias (`depthBias = 2`, `depthBiasSlopeScale = 2.0`).
  - 9-tap $3\times 3$ Percentage-Closer Filtering (`sampleShadowPCF`) using `textureSampleCompareLevel` and slope-scaled normal offset bias.
- **Environment Cubemap Reflections & Specular IBL (`[R]` / `--no-reflections` / `--reflections`):**
  - Pre-filtered 6-face atmospheric environment cubemap (`64×64×6`, `WGPUTextureViewDimension_Cube`) with 7 roughness-convolved mip levels (`PipelineManager::GenerateEnvCubemapFaceMip()`), generated in parallel across 6 `std::jthread` worker threads.
  - Analytic Karis split-sum BRDF approximation (`envBRDFApprox`) and roughness-based mip LOD sampling (`textureSampleLevel`) for metallic, dielectric, and clearcoat reflections.
- **Expanded Unit Test Suite (`65` Total Tests across 12 Suites):**
  - Added comprehensive tests in `tests/test_rendering_features.cpp`, `tests/test_quadtree_lod.cpp`, and `tests/test_command_line.cpp` covering Bump Mapping (including scaled model matrix TBN invariance), Mipmapping, Shadow Mapping, Environment Cubemap Reflections, Quadtree Hierarchical Occlusion Culling, `NetworkFetcher` URI classification/resolution, `data:`/`file://` fetching, and end-to-end HTTP/1.1 `libcurl` streaming of external `.gltf` + `.bin` + `.png` assets.

### Changed
- **Application Branding:** Renamed application display title across native SDL2 window, In-Engine Debug Overlay HUD, CLI `--help`/`--version`, and Web UI to **"WebAssembly an WebGPU Demo"**.
- **Modern C++23 Idioms (`{}` & `std::span`):**
  - Refactored member initializers, local variables, and aggregates across `bgl::core`, `bgl::gpu`, `bgl::scene`, `bgl::text`, `bgl::ui`, `bgl::audio`, and `bgl::app` to use C++23 uniform brace initialization `{}`.
  - Adopted `std::span` across buffer and range APIs (`PipelineManager::GenerateNextMipLevel`, `CliOptions::Parse`, `Quadtree::InsertNodes`, `QuadtreeNode::GetItems`, `RayPicker::Pick`, `TextRenderer::DrawQuads`).
- **Documentation & Live Demo Links:** Added live GitHub Pages and `raw.githack.com` browser preview links and badges to `README.md`, along with a comprehensive architectural deep-dive and this retroactive `CHANGELOG.md`.

---

## [0.6.8] - 2026-10-22

### Added
- **Modular CMake Texture Format Options:** Added independent build toggles `-DBGL_ENABLE_PNG=ON`, `-DBGL_ENABLE_JPEG=ON`, `-DBGL_ENABLE_WEBP=ON`, and `-DBGL_ENABLE_KTX=ON` (all enabled by default) with runtime format querying (`./bgl_viewer --formats`).
- **POSIX Crash Signal Handler & C++23 Stacktrace (`bgl::core::CrashHandler`):**
  - Installed `sigaction` handlers with an alternate signal stack (`sigaltstack`) for `SIGSEGV`, `SIGABRT`, `SIGFPE`, `SIGILL`, and `SIGBUS`.
  - Dual callstack diagnostics combining async-signal-safe `execinfo` backtraces with demangled C++23 `std::stacktrace`.
- **Desktop CLI Argument Parser (`bgl::app::CliOptions`):**
  - Added `--help`, `--version`, `--formats`, `--asset`, `--width`, `--height`, `--log-level`, `--no-skybox`, `--no-hud`, `--no-bounds`, `--quadtree`, and `--test-crash [segv|abrt|fpe]`.
- **Minimal Web App Packaging (`scripts/package_web.py` & `package_web` CMake Target):**
  - Automated packaging of a self-contained ~4.27 MB distribution archive (`dist/bgl_web_app_minimal.zip`) with SHA-256 verification.
- **1 GB Megacity Stress-Test Benchmark:**
  - Verified multithreaded glTF 2.0 ingestion and Quadtree spatial indexing on a 1.00 GB / 5.25M triangle / 1,380 texture asset (~245 MB/s ingestion throughput).
- **Expanded GTest Unit Test Suite:**
  - Grew test coverage to 46 unit tests across 11 test suites (`TypesMathTest`, `CameraTest`, `MemoryPoolTest`, `AssetManagerTest`, `QuadtreeTest`, `RayPickerTest`, `GltfLoaderTest`, `TextureDecoderTest`, `TextRenderingTest`, `CrashHandlerTest`, `CommandLineTest`).

### Fixed
- **Batched Single-Draw 3D Wireframe AABB Rendering:**
  - Fixed WebGPU uniform buffer clobbering where multiple `wgpuQueueWriteBuffer` calls before command submission overwrote previous AABB transforms. All scene, primitive, and quadtree wireframes are now batched into a single dynamic vertex buffer (`512 KB`) and drawn in a single GPU draw call.
- **Quadtree Spatial Containment & Loose Bounds (`bgl::scene::Quadtree`):**
  - Fixed boundary leaks for geometry straddling quadrant dividers by enforcing strict `ContainsXZ` checks and maintaining `looseBounds_` per node, achieving **60% to 82% frustum culling ratios** in Sponza without visual popping.
- **Sponza Unit-Scale Transform & Courtyard Camera Framing:**
  - Fixed root node `0.008` scale transform propagation so Sponza spans its true world dimensions ($29.8\text{ m} \times 12.4\text{ m} \times 18.3\text{ m}$) with human eye-level courtyard camera framing.

---

## [0.6.7] - 2026-10-22

### Added
- **KTX & KTX2 Texture Support with Basis Universal Transcoding:**
  - Integrated `libktx` (`ktx/4.3.2`) via Conan 2.x to decode KTX1 and KTX2 containers and transcode UASTC / ETC1S supercompressed payloads to RGBA8 (`KTX_TTF_RGBA32`).
  - Added magic-byte sniffing (`\xABKTX 11\xBB` and `\xABKTX 20\xBB`), MIME routing (`image/ktx2`), and `.ktx`/`.ktx2` extension detection.
- **Multithreaded glTF Asset Ingestion (`bgl::scene::FastGltfLoader`):**
  - Parallelized texture decoding across hardware worker threads (`std::jthread` + `std::atomic<size_t>`) and parallelized mesh primitive attribute extraction.

---

## [0.6.6] - 2026-10-22

### Added
- **FreeType 2 & HarfBuzz Text Rendering Engine (`bgl::text`):**
  - Dynamic $1024\times 1024$ RGBA8 Shelf-Packing GPU Font Atlas (`FontAtlas`) powered by FreeType 2 (`freetype/2.13.2`).
  - Full Unicode text shaping and kerning (`TextShaper`) via HarfBuzz (`harfbuzz/8.3.0`).
  - Zero-dependency embedded fallback font (`LiberationMono-Regular.ttf` in `EmbeddedFont.cpp`).
  - Batched 2D alpha-blended WebGPU quad renderer (`TextRenderer`) compatible with 4× MSAA render passes.
- **In-Engine Debug Overlay HUD (`bgl::ui::DebugOverlay`):**
  - Real-time glassmorphism HUD displaying smoothed FPS, frame time (ms), active scene metrics, camera coordinates, Quadtree culling telemetry, and interactive hotkey states (`[O]` / `[F3]`).

### Changed
- **Memory Pool & PMR Optimizations:** Improved `MemoryPool` union storage alignment and `ScratchArena` reset semantics.

---

## [0.6.5] - 2026-10-22

### Added
- **Procedural Atmospheric Skybox (`bgl::gpu::Skybox`):**
  - Fullscreen Rayleigh-inspired zenith-to-horizon atmospheric scattering shader with solar disk, corona glow, and ground hemisphere bounce, rendered at far-plane depth (`1.0`).
- **3D Wireframe AABB Bounding Boxes (`[B]` & `[Q]`):**
  - Added Gold scene-root AABB, Cyan per-primitive AABBs, and Emerald green Quadtree partition wireframe visualizations, plus a live Spatial AABB Telemetry card in the Web UI.

---

## [0.6.4] - 2026-10-22

### Added
- **Sponza Atrium Default Benchmark Scene:**
  - Bundled `assets/Sponza.glb` (103 primitives, 69 textures) with automatic fallback to `assets/ToyCar.glb`.
- **4× Hardware MSAA & 16× Anisotropic Filtering:**
  - Enabled 4× multisample anti-aliasing on color and depth attachments and 16× anisotropic texture sampling across PBR materials.
- **Initial XZ-Plane Quadtree & Gribb-Hartmann Frustum Culling:**
  - Introduced `bgl::scene::Quadtree` and WebGPU `[0, 1]` clip-space frustum plane extraction (`Frustum::FromViewProjection`).

---

## [0.6.2] & [0.6.3] - 2026-10-21

### Added
- **CI/CD Pipeline & Reproducible Lockfile:**
  - Added GitHub Actions workflow and local pipeline verification scripts.
  - Unified English logging across all modules and updated deterministic `conan.lock`.

---

## [0.6.1] - 2026-10-20

### Added
- **Complete glTF 2.0 & KHR Material Extensions:**
  - Implemented Cook-Torrance GGX PBR shader with support for `KHR_materials_unlit`, `KHR_materials_clearcoat`, `KHR_materials_transmission`, `KHR_materials_ior`, `KHR_materials_sheen`, `KHR_materials_specular`, and `KHR_materials_emissive_strength`.
- **Interactive Web Scene Graph Tree & JSON Inspector:**
  - Added right-side collapsible hierarchy tree diagram, search filter, node property telemetry, and syntax-highlighted glTF JSON inspector.

---

## [0.6.0] - 2026-10-19

### Added
- **Initial Modular C++23 Architecture (`bgl`):**
  - Created shared library modules `bgl_core`, `bgl_gpu`, `bgl_audio`, `bgl_scene`, and `bgl_app` targeting both Linux amd64 (`wgpu-native` + SDL2) and WebAssembly (`Emscripten` + HTML5 WebGPU).
  - Integrated Conan 2.x package management (`fastgltf`, `glm`, `spdlog`, `miniaudio`, `libpng`, `libjpeg-turbo`, `libwebp`).
  - Implemented Möller-Trumbore 3D ray picking (`RayPicker`), orbital camera (`Camera`), and 3D spatial audio (`SoundEngine`).

