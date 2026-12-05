# bgl-Engine AAA Feature Roadmap & Module Architecture Report

**Stand:** 2026-12-05 | **Basis:** Commit `50f1738` (`RHI-01..08`, `TEST-01..03`, `SceneTraversal`, `Owned*`-Handles, `WGSL_SHADER_CONTRACTS.md`, `ADR 0001..0003`)

Dieses Dokument beschreibt die vollständige **AAA-Feature-Roadmap** für die Gesamt-App (`bgl_viewer` & Web-Viewer) sowie jedes einzelne Engine-Modul (`bgl_rhi`, `bgl_gpu`, `bgl_scene`, `bgl_ui`, `bgl_engine`, `bgl_audio`, `web/js` & `wasm`, `tests` & `CI`). Jedes Feature enthält Architektur-Spezifikation, Ziel-Dateien, Abhängigkeiten und messbare Akzeptanzkriterien.

---

## 1. Gesamt-App (`apps/viewer/` & `web/`)

### 1.1 Live-Material- & PostFX-Inspector
- **Ziel:** Echtzeit-Debugging und Feintuning von PBR-Materialien (`baseColor`, `metallic`, `roughness`, `clearcoat`, `transmission`, `ior`, `sheen`) sowie Post-Processing-Parametern (Tonemapper: Khronos PBR Neutral / AgX / ACES, Exposure, Bloom-Threshold, Vignette, Film Grain) direkt im Studio-UI.
- **Technik:** Dirty-Flag-Synchronisation auf `MaterialUniforms` (256B Stride) mit `WriteBuffer` ohne Pipeline-Rebuild; Export als JSON-Preset oder `.glb`-Patch.
- **Akzeptanzkriterium:** Parameter-Änderung im UI wirkt innerhalb von 1 Frame ohne Frame-Drop oder Pipeline-Stutter.

### 1.2 GPU-Profiler & Render-Pass-Visualizer
- **Ziel:** Sichtbarkeit über GPU-Framezeit pro Pass (`DepthPrepass`, `ShadowCSM`, `OpaquePBR`, `GTAO`, `SSR`, `TAA`, `Bloom`, `Tonemap`) sowie Debug-View-Modi (Lit, Albedo, WorldNormals, MetallicRoughness, Overdraw, MotionVectors).
- **Technik:** Ringpuffer aus `rhi::QuerySet` (Timestamp) + `ResolveQuerySet` -> `MapReadAsync` mit `timestampPeriodNs` Umrechnung.
- **Akzeptanzkriterium:** `< 0.1 ms` CPU-Overhead; 0 Main-Thread-Stalls durch asynchrone Readbacks.

### 1.3 Turntable- & High-Res-Screenshot-Studio
- **Ziel:** Deterministische 4K/8K-Offscreen-Renders über TAA-Supersampling + automatische Kamera-Turntable-Presets und `KHR_materials_variants`-Umschaltung.
- **Technik:** `RenderTestHarness`-ähnlicher Offscreen-Target-Pfad mit `CopyTextureToBuffer` -> PNG/EXR-Export.

---

## 2. Modul `bgl_rhi` (`src/rhi/`)

| Feature | Beschreibung | Priorität |
| :--- | :--- | :---: |
| **Render Bundles (`WGPURenderBundle`)** | Einmaliges Aufzeichnen statischer Draw-Calls in ein `RenderBundle`, Replay in `O(1)` pro Frame. | Hoch |
| **Async Timestamp- & Occlusion-Ring** | `QueryRing<N=3>` kapselt `QuerySet` + `MapReadAsync` für non-blocking GPU-Timings & Occlusion-Queries. | Hoch |
| **Subgroup- & Compute-Atomics-Flags** | `DeviceCapabilities::supportsSubgroups` sauber in `WebGpuBackend` & `VulkanBackend` verdrahten. | Mittel |
| **Bindless-Fallback-Policy** | Klare Trennung zwischen Standard-WebGPU (`<= 16` Sampled Textures) und Native-Bindless (`binding_array`). | Hoch |

---

## 3. Modul `bgl_gpu` (`src/gpu/` & `src/gpu/shaders/`)

### 3.1 4-Cascade Shadow Maps (Texel-Snapped CSM)
- **Problem:** Einzelne Shadow-Map flimmert bei Kamerabewegung und ist im Nahbereich pixelig.
- **Lösung:** `Depth32Float` `2DArray` (4 Layer), Practical Split (`lambda = 0.75`), Light-Space Texel-Snapping, 10% Cascade-Blend und 16-Tap Rotated Poisson PCF via `textureSampleCompareLevel`.

### 3.2 Temporal Anti-Aliasing (TAA) + Motion Vector Buffer
- **Problem:** Specular-Aliasing und Subpixel-Flimmern bei Bewegung.
- **Lösung:** Halton(2,3) Subpixel-Jitter, `RG16Float` unjittered Motion Vectors (`prevClip - currClip`), `taa.wgsl` mit 3x3 Velocity-Dilation, Catmull-Rom History-Sampling, YCoCg Variance-Clipping und Tonemap-Luma-Weighting.

### 3.3 256-Bin Luminanz-Histogramm Auto-Exposure
- **Problem:** Bisheriges 8x8-Pixel-Grid (64 Pixel) flackert bei kleinen Lichtern.
- **Lösung:** `auto_exposure.wgsl` (`16x16` Workgroup-Shared `localHist[256]`) -> `auto_exposure_avg.wgsl` (`256x1x1` Perzentil-Mittelung + zeitliche Glättung `1 - exp(-dt * speed)`).

### 3.4 Roughness-Aware Hi-Z SSR & Physikalisch korrektes GTAO
- **Lösung:** Opaque Depth-Prepass -> `hiz_downsample.wgsl` + `GTAO` -> Opaque PBR (`CompareOp::Equal`, GTAO moduliert nur `diffuseIBL` & `specularIBL` in `pbr.wgsl`) -> `ssr.wgsl` (Hi-Z Raymarch + Binary Refinement + energieerhaltendes `mix`).

### 3.5 GPU-Driven Rendering (`DrawIndexedIndirect` + Clustered Forward+)
- **Lösung:** `GpuCuller` schreibt `DrawIndexedIndirectArgs` (`baseVertex: i32`) in `Storage | Indirect`-Buffer; `cluster_build.wgsl` + `cluster_cull.wgsl` (`16x9x24` Froxel-Grid) für 256+ dynamische Lichter.

### 3.6 GPU Compute Skinning & Morphing
- **Lösung:** `skin_morph.wgsl` berechnet deformierte Vertices + `cofactor3x3(M)`-Normalen einmal pro Frame in `deformedVertices` (`Vertex | Storage | CopySrc`), gemeinsam genutzt von Depth, CSM, PBR und Raytracing-BVH.

---

## 4. Modul `bgl_scene` (`src/scene/`)

1. **Reine CPU-Entkopplung (`GpuScene`):** Auslagerung aller GPU-Handles (`BufferHandle`, `TextureHandle`) aus `scene::MeshPrimitive` in `bgl::gpu::GpuScene`, sodass `bgl_scene` komplett ohne RHI/GPU kompiliert und getestet werden kann.
2. **Async Texture- & Mesh-Streaming:** Hintergrund-Transcoding von KTX2/BasisU-Mipmaps via `ThreadPool` + progressive Upload-Queue.
3. **Animation-Blending & IK-Hooks:** Cross-Fade-Blending zwischen `AnimationClip`s und optionale Two-Bone-IK-Solver-Hooks vor dem Compute-Skinning.

---

## 5. Modul `bgl_ui` (`src/ui/`)

1. **Dirty-Rect- & Batch-Caching:** Nur geänderte UI-Subtrees bauen ihre SDF-Quad-Buffer neu.
2. **Fluent-Builder-API (`UiWidget&`):** Verkettbare Setter (`panel.AddButton(...).SetTooltip(...).SetTag(...)`) für kompakten Studio-UI-Code.
3. **Neue Studio-Widgets:** Kurven-/Gradient-Editor (Color-Grading), Dockable Split-Panes und DPI-aware Font-Atlas-Regeneration.

---

## 6. Modul `bgl_engine` (`src/engine/`) & `bgl_audio` (`src/audio/`)

1. **`IWindowSurface`-Abstraktion:** Entkopplung von `SDL_Window*` (`SdlWindowSurface` vs `HeadlessWindowSurface`) für schnelle, display-freie Integrationstests.
2. **`GpuServices` Dependency Injection:** Ablösung globaler Singletons (`ShaderManager::Instance()`, `MemoryTracker::Instance()`, `ThreadPool::Instance()`) für parallele Multi-Viewport-Instanzen.
3. **Spatial Audio Occlusion:** Kopplung von `RayPicker`-/Quadtree-Sichtlinienprüfungen an `SoundEngine`-Lowpass-Filter und Gain-Dämpfung.

---

## 7. Browser WebGPU (`web/js/`) & WASM (`src/wasm/`)

1. **Modulare ES-Architektur + `checkJs` Type-Gate:** Zerlegung von `web/js/renderer.js` in `textures.js`, `mipgen.js`, `resources.js`, `draw.js` + JSDoc-Typprüfung via `tsc --noEmit`.
2. **WASM/Native-Konvergenz (`emdawnwebgpu`):** Einheitlicher C++23-WebGPU-Pfad über `CMakeLists.txt` (`if(EMSCRIPTEN)`) und `apps/viewer/WebExports.cpp` statt isoliertem `wasm_bridge.cpp`-Stub.

---

## 8. Testing & CI (`tests/`, `.github/workflows/`)

1. **`RenderTestHarness` (`tests/helpers/RenderTestHarness.hpp`):** Kompakte Offscreen-WebGPU-Fixture (< 15 Zeilen pro Test) mit `Validation = ON` und `ReadbackTextureRGBA8`.
2. **Echte GPU-Regression & Parity:** `GoldenImageTest`, `WgslCompilationTest` (100% Shader-Coverage), `IndirectDraw`-Readback-Tests und 200-Frame-ASan-Churn-Tests.
3. **CI-Hardening:** `mesa-vulkan-drivers` (Lavapipe), `BGL_RHI_BACKEND=webgpu ctest`, `compile_shaders_spirv.mjs` und Playwright E2E mit Pixel-Assertions.
