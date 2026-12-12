# bgl-Engine Web Viewer & 3D Runtime

Native browser WebGPU 3D scene viewer and glTF 2.0 Physically Based Rendering (PBR) runtime paired with `bgl_engine.wasm`. Targets WebGPU-enabled desktop and mobile browsers (Chrome, Edge, Firefox Nightly, Safari).

[![Live Demo](https://img.shields.io/badge/Demo-GitHub_Pages-15803d?style=flat)](https://bkuolt.github.io/web-assembly-demo/)
[![API Docs](https://img.shields.io/badge/Docs-Doxygen-0284c7?style=flat)](https://bkuolt.github.io/web-assembly-demo/docs/)
[![WebGPU](https://img.shields.io/badge/Pipeline-WebGPU_WGSL_PBR-0d9488?style=flat)](js/renderer.js)
[![Web Tests](https://img.shields.io/badge/Web_Unit_Tests-85_Passing-16a34a?style=flat)](../tests/test_web_unit.js)

![Sponza Atrium Rendered in bgl-Engine WebGPU PBR](../assets/sponza_screenshot.png)

---

## Table of Contents
1. [Architectural Overview](#architectural-overview)
2. [Physically Based Rendering (PBR) Shader Pipeline](#physically-based-rendering-pbr-shader-pipeline)
3. [Zero-Allocation Render Loop & Performance](#zero-allocation-render-loop--performance)
4. [Memory Lifecycle & VRAM Safety](#memory-lifecycle--vram-safety)
5. [glTF 2.0 / GLB Streaming & Ingestion](#gltf-20--glb-streaming--ingestion)
6. [Offline Model Cache & Network Streaming](#offline-model-cache--network-streaming)
7. [Input & Multi-Touch Gesture Controls](#input--multi-touch-gesture-controls)
8. [Cross-Browser & Hardware Compatibility](#cross-browser--hardware-compatibility)
9. [Automated Verification & Test Suites](#automated-verification--test-suites)

---

## Architectural Overview

> [!NOTE]
> The browser viewer runs an independent JavaScript/WebGPU renderer (`web/js/renderer.js` + `web/js/shaders.js`), while `bgl_engine.wasm` (`src/wasm/wasm_bridge.cpp`) handles state/camera synchronization and glTF header scanning. Toggles like Shadow `[M]`, SSAO `[G]`, Bloom `[Z]`, and Reflections `[R]` in the browser use fast analytic/heightmap approximations rather than the native desktop multi-pass pipelines. Full C++/WASM unification is tracked in [`docs/ADR/0003-wasm-emdawnwebgpu-unification.md`](../docs/ADR/0003-wasm-emdawnwebgpu-unification.md).

The web viewer client is architected as an event-driven, modular runtime without third-party web frameworks, keeping bundle overhead low and startup responsive.

```
                      +-----------------------------+
                      |        web/index.html       |
                      |   HUD Controls & Viewport   |
                      +--------------+--------------+
                                     |
                                     v
                      +-----------------------------+
                      |          web/app.js         |
                      | Application Runtime Manager |
                      +--------------+--------------+
                                     |
                                     v
                      +-----------------------------+
                      |      BglWebGpuRenderer      |
                      | - W3C WebGPU Device & Queue |
                      | - WGSL Cook-Torrance PBR    |
                      | - 7-Slot Texture Bind Groups|
                      | - 4-Byte Buffer Alignment   |
                      | - Zero-Allocation Loop      |
                      +--------------+--------------+
                                     ^
                                     |
                      +--------------+--------------+
                      |    Model Ingestion Layer    |
                      |  - BglGltf Parser & AABB    |
                      |  - BglNetwork Streamer      |
                      |  - BglModelCache (Offline)  |
                      +-----------------------------+
```

### Module Directory

| Module | File | Identifier | Description |
| :--- | :--- | :--- | :--- |
| **Logger** | `js/logger.js` | `BglLogger` | Categorized, color-badged console logger with millisecond timing. |
| **State & DOM Cache** | `js/state.js` | `BglState`, `BglUI` | Central reactive telemetry store and cached HUD DOM handles. |
| **Notifier** | `js/notifier.js` | `BglNotifier` | Floating toast notification system for errors, warnings, and feedback. |
| **Network & Cache** | `js/network.js` | `BglNetwork`, `BglModelCache`, `BglLoadingScreen` | Strict URL validation, `ReadableStream` downloader, `CacheStorage`, and progress overlay. |
| **Wasm & Scheduler** | `js/wasm_bridge.js` | `BglWasmBridge`, `BglFrameScheduler` | Unified `requestAnimationFrame` loop and `bgl_engine.wasm` streaming loader. |
| **Browser Compat** | `js/compat.js` | `BglCompat` | WebGPU/WASM capability probe and Chrome/Firefox setup modal. |
| **glTF Ingestion** | `js/gltf.js`, `js/gltf_accessors.js` | `BglGltf` | Binary GLB / JSON glTF parser, accessor readers, hierarchy tree, and AABB telemetry. |
| **Texture Uploader** | `js/texture_uploader.js` | `uploadPrimitiveTextures` | Async `createImageBitmap` decode, texture cache deduplication, and mipmap queuing. |
| **Math & UBO Layout** | `js/math.js`, `js/ubo_layout.js` | `BglWebGpuMath`, `UBO_F32_OFFSET` | Column-major 4x4 matrix/frustum math and 512-byte std140 UBO writer. |
| **WGSL Shaders** | `js/shaders.js`, `shaders/*.wgsl` | `BglWebGpuShaders` | Standalone WGSL sources (`shaders/pbr.wgsl`, `shaders/shadow.wgsl`) loaded via ES2022 top-level `await`. |
| **LOD Pyramid Tools** | `js/lod.js` | `BglLodTools` | 4-tier spatial vertex-clustering LOD generation & distance evaluator. |
| **Animation & Skinning** | `js/animation.js` | `BglAnimator` | Scene-graph traversal, `STEP`/`LINEAR`/`CUBICSPLINE` sampler & skinning uploads. |
| **WebGPU Pipelines** | `js/pipelines.js` | `BglWebGpuPipelines` | Default 1x1 textures, bind-group layouts, PBR/Shadow/Skybox/Mipmap pipelines & IBL cubemap. |
| **Scene & Picking** | `js/scene_tools.js` | `BglSceneTools` | Scene framing, glTF camera switching, 3D ray-AABB picking, and wireframe AABB overlay. |
| **glTF GPU Loader** | `js/gltf_gpu_loader.js` | `BglGltfGpuLoader` | Scene-graph GPU mesh/skin/material ingestion and resource lifecycle cleanup. |
| **WebGPU Engine** | `js/renderer.js` | `BglWebGpuRenderer` | Hardware WebGPU PBR/Shadow/Early-Z Skybox orchestrator and facade. |
| **Input & Controls** | `js/controls.js`, `js/camera_input.js` | `BglControls` | HUD toggles, sliders, pointer/touch orbit-pan-zoom, keyboard navigation, PS5/standard gamepad polling, and tree inspector sync. |

---

## Physically Based Rendering (PBR) Shader Pipeline

The renderer implements a fully conformant **glTF 2.0 Metallic-Roughness PBR pipeline** written in WebGPU Shading Language (WGSL):

### 1. Microfacet Specular BRDF (Cook-Torrance)
- **Normal Distribution Function ($D$)**: Trowbridge-Reitz GGX:
  $$D(\vec{h}) = \frac{\alpha^2}{\pi ((\vec{n}\cdot\vec{h})^2(\alpha^2 - 1) + 1)^2}, \quad \alpha = \text{roughness}^2$$
- **Masking-Shadowing Function ($Vis = \frac{G}{4(\vec{n}\cdot\vec{l})(\vec{n}\cdot\vec{v})}$)**: Smith Joint Masking-Shadowing:
  $$Vis = \frac{1}{\max(\text{ggxL} \cdot \text{ggxV}, 10^{-4})}, \quad \text{ggxX} = (\vec{n}\cdot\vec{x}) + \sqrt{\alpha^2 + (1 - \alpha^2)(\vec{n}\cdot\vec{x})^2}$$
- **Fresnel Reflectance ($F$)**: Schlick Fresnel approximation:
  $$F = F_0 + (1 - F_0)(1 - \vec{v}\cdot\vec{h})^5$$
  - Dielectric base reflectance: $F_0 = 0.04$
  - Metallic reflectance: $F_0 = \text{mix}(0.04, \text{baseColor.rgb}, \text{metallic})$
- **Energy Conservation**:
  $$k_S = F, \quad k_D = (1 - k_S)(1 - \text{metallic})$$
  $$\text{diffuseBRDF} = k_D \cdot \frac{\text{diffuseColor}}{\pi}$$

### 2. Multi-Texture PBR Bind Group (7 Bindings) & GPU Mipmap Pipeline
Each primitive binds a 7-resource bind group:
1. `Binding 0`: Uniform Buffer (512-byte aligned UBO).
2. `Binding 1`: 16× Anisotropic Repeat Sampler (`addressModeU: 'repeat'`, `addressModeV: 'repeat'`, `mipmapFilter: 'linear'`, `maxAnisotropy: 16`), matching glTF 2.0's default repeat wrapping mode (`10497`) for tiled architectural UV coordinates (such as Sponza's `[-27.8, 32.3]` range).
3. `Binding 2`: `baseColorTexture` (decoded to linear space via $2.2$ gamma exponent).
4. `Binding 3`: `metallicRoughnessTexture` (glTF 2.0 standard: green = roughness, blue = metallic).
5. `Binding 4`: `normalTexture` (MikkTSpace vertex tangent & screen-space cotangent normal mapping).
6. `Binding 5`: `emissiveTexture` (emissive surfaces with HDR contribution).
7. `Binding 6`: `occlusionTexture` (red = ambient occlusion cavity map).

**Hardware Mipmap Generation (`generateMipmaps` / `flushPendingMipmaps`):**
Every texture generates a full mip chain ($\lfloor\log_2(\max(W, H))\rfloor + 1$ levels down to $1\times 1$) on the GPU in a single batched command submission (`vs_mip` / `fs_mip` for color and material maps; `vs_mip` / `fs_mip_normal` with tangent-space vector renormalization $\text{normalize}(\text{rgb} \cdot 2 - 1)$ for normal maps), eliminating distant shimmering and preserving specular normal length under 16× anisotropic filtering. All fragment shader texture fetches use `textureSampleGrad` with precomputed uniform screen-space UV derivatives (`duv1 = dpdx(uv)`, `duv2 = dpdy(uv)`).

### 3. Tangent-Space Normal Perturbation & Parallax Occlusion Mapping (POM)
Tangent-space normal mapping and steep parallax relief:
- **48-Byte Interleaved Vertex Layout & MikkTSpace Tangents**:
  Packs `position` (`vec3<f32>`), `normal` (`vec3<f32>`), `uv` (`vec2<f32>`), and `tangent` (`vec4<f32>`) into a cache-coherent 48-byte stride. When glTF `TANGENT` attributes are present, `getTBN()` orthogonalizes $\vec{T}$ against $\vec{N}$ via Gram-Schmidt and computes $\vec{B} = \text{normalize}(\vec{N} \times \vec{T} \cdot \text{sign}(T_w))$, falling back to the analytic $2\times 2$ screen-space cotangent frame when vertex tangents are omitted:
  $$\begin{pmatrix} duv_{1,x} & duv_{1,y} \\ duv_{2,x} & duv_{2,y} \end{pmatrix} \begin{pmatrix} \vec{T} \\ \vec{B} \end{pmatrix} = \begin{pmatrix} \vec{dp}_1 \\ \vec{dp}_2 \end{pmatrix}$$
  $$\det = duv_{1,x} \cdot duv_{2,y} - duv_{1,y} \cdot duv_{2,x}$$
  $$\vec{T} = \frac{1}{\det}(\vec{dp}_1 \cdot duv_{2,y} - \vec{dp}_2 \cdot duv_{1,y}), \quad \vec{B} = \frac{1}{\det}(\vec{dp}_2 \cdot duv_{1,x} - \vec{dp}_1 \cdot duv_{2,x})$$
- **Atmospheric Weather (Rain, Snow, Fog, Smoke) & 24h Day/Night Cycle**:
  - **Rain (`[X]` / `[F4]`)**: Directional volumetric rain streaks, concentric tangent-space raindrop ripples, and wet surface glaze.
  - **Snow (`[Y]` / `[F5]`)**: Drifting volumetric snowflakes, upward-facing surface snow accumulation ($N_y > 0.2$), and solar crystal micro-sparkles.
  - **Fog (`[F6]`)**: Exponential distance and height mist with 3D FBM density waves and anisotropic Mie forward scattering.
  - **Smoke (`[F7]`)**: Rising 3-octave 3D FBM turbulent smoke plumes with warm ground-level ember glow.
  - **Day/Night Cycle (`[I]` / `[F8]`)**: Continuous 24-hour diurnal progression smoothly transitioning between noon daylight, warm golden-hour sunset/sunrise, and cool silver-blue moonlight.
- **glTF 2.0 Tangent-Space Alignment & Relief Scaling**:
  Corrects tangent space orientation ($+X = \text{right}, +Y = \text{up} = -\vec{B}$ in texture space) and scales by dynamic `bumpScale` ($0.0\times$ to $3.0\times$, default $1.5\times$):
  $$\vec{N}_{\text{tangent}} = \text{normalize}\left(\text{sample}_x \cdot s, \; -\text{sample}_y \cdot s, \; \text{sample}_z\right), \quad s = \text{normalScale} \cdot \text{bumpScale}$$
- **Steep Parallax Occlusion Mapping (POM) & UV Displacements**:
  Raymarches adaptive surface height layers ($8$ to $32$ layers depending on camera grazing angle) along the tangent-space view vector $\vec{V}_{\text{tangent}}$, shifting texture coordinates to reveal true 3D geometric depth.
- **Parallax Contact Self-Shadowing**:
  Raymarches from the displaced surface point along the tangent-space sun light vector $\vec{L}_{\text{tangent}}$, casting crisp contact micro-shadows into surface crevices.
- **Luminance & Cavity Surface Gradient Bump Fallback**:
  For glTF models without dedicated normal maps, derives spatial surface gradients $\nabla H = \left(\frac{\partial H}{\partial u}, \frac{\partial H}{\partial v}\right)$ from base color luminance and ambient occlusion cavity textures, providing tactile surface relief across all models.
- **Horizon Micro-Shadowing & Cavity Occlusion**:
  Attenuates lighting in deep crevices where $\vec{N}_{\text{geom}} \cdot \vec{N}_{\text{perturbed}}$ dips, while enhancing micro-roughness specular glints on bump ridges.

### 4. Dual-Lobe Directional Lighting & Ambient Specular Reflection
- **Sun Key Light**: Diurnal sun position computed from engine `timeOfDay` with warm solar radiance ($\vec{E}_{\text{sun}} = [2.5, 2.42, 2.30]$).
- **Sky Fill Light**: Cool directional secondary bounce ($\vec{E}_{\text{sky}} = [0.28, 0.36, 0.48]$).
- **Hemispheric Ambient Irradiance**: Direction-dependent dual-color irradiance gradient:
  $$\vec{E}_{\text{irr}} = \text{mix}(\vec{C}_{\text{ground}}, \vec{C}_{\text{sky}}, 0.5 \cdot n_y + 0.5) \cdot 0.9$$
- **Environment Specular Reflection**: Roughness-attenuated environment reflection based on reflection vector $\vec{R} = \text{reflect}(-\vec{V}, \vec{N})$ and roughness-dependent Fresnel:
  $$F_{\text{roughness}} = F_0 + (\max(1 - \text{roughness}, F_0) - F_0)(1 - \vec{N}\cdot\vec{V})^5$$
- **Texture Transforms**: Fully supports `KHR_texture_transform` with scale and offset.

### 5. HDR Tonemapping & sRGB Display Encoding
- **Khronos PBR Neutral Tonemapper**: Uses the official Khronos Group recommendation for glTF 2.0 PBR rendering, eliminating clipped highlights and preserving high-dynamic-range color saturation.
- **sRGB Transfer Curve & Surface Guard**: Output colors are mapped to standard sRGB space ($\gamma = 2.2$) on `unorm` swapchains and automatically bypass manual gamma encoding when the negotiated canvas format ends with `-srgb`.
- **AlphaMode & Dynamic Back-to-Front Sorting**: Supports `OPAQUE` (0), `MASK` (1) with `alphaCutoff` discarding, and `BLEND` (2) with zero-allocation per-frame back-to-front camera-distance sorting.
- **3D Wireframe AABB Diagnostic Overlay (`[B]`)**: Dedicated `line-list` pipeline (`vs_bbox` / `fs_bbox`) rendering warm-gold scene bounds and cyan per-primitive world AABBs transformed via Arvo's method without mutating solid mesh shading.

---

## Zero-Allocation Render Loop & Performance

To prevent garbage collection (GC) micro-stutters and guarantee steady 60 FPS / 120 FPS frame rates on high-refresh displays:

1. **Preallocated Scratch Matrices & Vectors**:
   `BglWebGpuRenderer.draw()` allocates 0 heap objects during rendering. Reusable typed array buffers are initialized once during setup:
   ```javascript
   // Preallocated scratch objects (web/js/renderer.js)
   _scratchEye: new Float32Array(3),
   _scratchLightDir: new Float32Array(3),
   _scratchProj: null,
   _scratchView: null,
   _scratchViewProj: null,
   _scratchNormalMat: new Float32Array(16),
   _scratchUboBuffer: new ArrayBuffer(512),
   _scratchUboF32: new Float32Array(this._scratchUboBuffer, 0, 72),
   _scratchUboU32: new Uint32Array(this._scratchUboBuffer, 288, 4),
   ```
2. **Direct Typed Array Views**:
   Uniform updates write directly into the preallocated `_scratchUboBuffer` via static `Float32Array` and `Uint32Array` views, eliminating intermediate JavaScript object wrappers.
3. **Zero-Copy Ingestion**:
   When glTF buffer views match component size and memory alignment (`stride === numComp * elemBytes`), typed arrays are created directly over the source `ArrayBuffer` without memory copies.

---

## Memory Lifecycle & VRAM Safety

To ensure long-running stability when switching between the `19` built-in preset models (`ToyCar`, `Sponza`, `RobotExpressive`, `Soldier`, plus 15 Khronos sample assets) and user-provided drag-and-drop files:

- **WebGPU Resource Cleanup**:
  Prior to loading a new scene, existing GPU buffers and textures are explicitly destroyed via the WebGPU API:
  ```javascript
  for (const prim of this.primitives) {
    if (prim.vertexBuffer && prim.vertexBuffer.destroy) prim.vertexBuffer.destroy();
    if (prim.indexBuffer && prim.indexBuffer.destroy) prim.indexBuffer.destroy();
    if (prim.uniformBuffer && prim.uniformBuffer.destroy) prim.uniformBuffer.destroy();
  }
  for (const entry of this.textureCache.values()) {
    if (entry.texture && entry.texture.destroy) entry.texture.destroy();
  }
  this.textureCache.clear();
  this.primitives = [];
  ```
- **Texture Cache Deduplication & Generation Guards**:
  glTF textures sharing source images are uploaded to the GPU only once and cached in `this.textureCache`, while async bitmap decode/error callbacks check `this._loadGeneration` so stale loads never evict newer scene entries. `clearResources()` also safely calls `context.unconfigure()` on teardown.

---

## glTF 2.0 / GLB Streaming & Ingestion

### Container Header Bounds & Security Validation

The binary parser (`BglGltf.extractJson`) rigorously validates input buffers to guard against corrupted or malicious files:
- **Header Length Check**: Requires $\ge 20$ bytes before reading chunk parameters.
- **Magic Identifier Check**: Verifies magic `0x46546C67` (`glTF`).
- **Chunk Type Check**: Enforces chunk 0 to be `0x4E4F534A` (`JSON`).
- **Chunk Payload Bounds**: Verifies `20 + chunkLength <= arrayBuffer.byteLength` to prevent array buffer overruns.
- **Strided Accessor Extraction**: Detects strided accessors and unpacks elements safely with `DataView` bounds validation.

### Dynamic Camera Framing

Upon model ingestion, the engine computes the global Axis-Aligned Bounding Box (AABB) across all transformed mesh primitives:
$$\vec{c} = \frac{\vec{min} + \vec{max}}{2}, \quad r = \frac{\|\vec{max} - \vec{min}\|}{2}$$
Camera parameters are dynamically configured:
- Target: $\vec{c}$
- Distance: $2.2 \cdot r$
- Near clipping plane: $\max(0.0001, 0.02 \cdot r)$
- Far clipping plane: $\max(100.0, 50.0 \cdot r)$

---

## Offline Model Cache & Network Streaming

### `BglModelCache` (CacheStorage API)
- Models fetched over the network are automatically cached in the browser's persistent `CacheStorage` (`bgl-gltf-models-v1`).
- Subsequent requests for the same URL execute with zero network delay (Cache HIT).
- An in-memory `Map` provides automatic fallback in environments where `window.caches` is restricted (e.g. data URLs or privacy modes).

- **Strict Content Security Policy & Delegated DOM Events (`web/index.html`, `web/app.js`)**: Enforces `script-src-attr 'none'`, `object-src 'none'`, `base-uri 'none'`, `form-action 'none'`, `no-referrer` policy, and explicit `data-action` / `data-change` / `data-input` allowlist dispatch without inline script handlers or HTML injection.
- **`BglNetwork` (Streaming Fetch & URL Policy)**: Uses `BglNetwork.validateAssetUrl` to enforce HTTPS/loopback origins, block embedded credentials or `file:`/`javascript:`/`data:image/svg+xml` payloads, bound downloads at `128 MiB` with `60s` `AbortController` timeouts, and stream chunks via `ReadableStream` with instantaneous throughput metrics ($\text{MB/s}$).

---

## Input & Multi-Touch Gesture Controls

| Control | Desktop Interaction | Mobile Touch Gesture |
| :--- | :--- | :--- |
| **Orbit (Yaw / Pitch)** | Left-click + drag | 1-finger drag |
| **Zoom (Distance)** | Mouse scroll wheel / `+` `-` keys | 2-finger pinch in / out |
| **Pan / Fly Move** | Right-click + drag / `WASD` + Arrows | 2-finger mid-point drag |
| **Focus Selection / Frame All** | Keyboard `F` / `Home` | HUD button |
| **Camera Bookmarks (9 Slots)** | `Ctrl+1..9` Save / `1..9` Recall | HUD bookmark slots |
| **Camera Mode & Turntable** | Keyboard `C` (Orbit/Fly) / `T` (Turntable) | HUD button |
| **PBR Toggles & Lighting** | `V` Bump, `P` POM, `L` Mipmaps, `M` Shadows, `R` Reflections, `U` AO, `G` SSAO, `Z` Bloom, `J` Lens Flare | Studio toggles |
| **Weather & Day/Night Cycle** | `X` Rain, `Y` Snow, `F6` Fog, `F7` Smoke, `I`/`F8` Day/Night Cycle | Studio toggles |
| **Debug Views, Bounds & LOD** | `B` AABB, `Q` Quadtree, `H` Occlusion, `K` Skybox, `F9`–`F12` LOD & Views, `;`/`'` LOD Bias | HUD buttons |
| **HUD & Scene Tree** | `O` / `F3` Debug HUD, `N` Scene Graph Panel | HUD button |

---

## Cross-Browser & Hardware Compatibility

| Platform / Browser | Native Backend | Shading Architecture | Verified Features |
| :--- | :---: | :---: | :--- |
| **Google Chrome (Desktop & Mobile)** | WebGPU (Dawn) | Cook-Torrance PBR (WGSL) | Full PBR, Turntable, Wireframe, CacheStorage |
| **Microsoft Edge (Desktop)** | WebGPU (Dawn) | Cook-Torrance PBR (WGSL) | Hardware acceleration, full HUD controls |
| **Mozilla Firefox (Desktop)** | WebGPU (wgpu) | Cook-Torrance PBR (WGSL) | 4-byte buffer alignment, universal WGSL |
| **Apple Safari (macOS / iOS)**| WebGPU (WebGPU API) | Cook-Torrance PBR (WGSL) | Touch gestures, responsive viewport |

> [!NOTE]
> The browser runtime uses the full native WebGPU Cook-Torrance PBR, Weather, Mipmap, POM, and Multi-Level LOD pipeline paired with `bgl_engine.wasm`. The desktop Compute-Shader 2-Level BVH Ray Tracing & Path Tracing suite is gated to `BGL_PLATFORM_NATIVE` (`wgpu-native`) because it leverages native storage/bindless adapter extensions (`128`-slot `binding_array`), while WebAssembly builds keep standard raster shadows, GTAO, and IBL.

---

## Automated Verification & Test Suites

The web runtime is verified by three complementary automated test suites:

### 1. Web Runtime Unit Tests (`tests/test_web_unit.js`, `tests/web/suite_*.js`)
Dedicated, high-speed unit test suite executing **85 isolated unit tests** across modular suites covering all algorithmic, mathematical, security, and parser components:
```bash
node tests/test_web_unit.js
```
- **Matrix Math**: 4x4 identity, multiplication associativity, perspective projection $[0, 1]$ depth mapping, lookAt view matrices, inverse-transpose normal matrices, and degenerate matrix fallbacks.
- **glTF 2.0 / GLB Parsing**: Magic header (`0x46546C67`), truncated buffer security, chunk length bounds checking, AABB extents and telemetry calculation.
- **PBR & Cook-Torrance**: GGX NDF, Smith Joint Masking-Shadowing, Schlick Fresnel, energy conservation, Khronos PBR Neutral tonemapping, and sRGB gamma transfer symmetry.
- **Cotangent Frame & POM**: Analytic $2\times 2$ cotangent system solving, glTF tangent space orientation, view-adaptive POM layer scaling ($8$ to $32$ layers), and contact self-shadowing.
- **WebGPU UBO Layout (std140)**: 16-byte alignment, 512-byte scratch buffer, flags bit packing, zero-allocation typed array views.
- **State & UI Handlers**: Feature toggles, slider numeric updates, camera pitch clamping $[-1.55, 1.55]$, zoom distance clamping, and structured logger.

### 2. WebGPU Pipeline Test (`tests/test_webgpu_path.js`)
Simulates standard W3C WebGPU device, command encoder, and WGSL pipelines:
```bash
node tests/test_webgpu_path.js
```
- Tests: Ingestion of `ToyCar.glb`, `Sponza.glb`, `RobotExpressive.glb`, and `Soldier.glb`, Cook-Torrance GGX functions, 7-slot PBR bind groups, 2048x2048 directional 3x3 PCF shadow pass (`shadowPipeline`), mipmapped 6-face environment cubemap IBL (`envCubemap`), procedural skybox (`skyboxPipeline`), normal-map mip renormalization (`mipmapNormalPipeline`), camera-dependent per-frame back-to-front `BLEND` draw ordering, `line-list` 3D AABB + XZ quadtree wireframe overlay (`bboxPipeline`), 4-byte index buffer alignment, 512-byte UBO layout, zero-allocation render loop, `bgl_engine.wasm` (`64` exports, `17,118` bytes) ABI/ray-AABB checks, and GPU buffer/context teardown.

### 3. Multi-Browser End-to-End Test (`tests/test_browsers_e2e.py`)
Controls real instances of **Google Chrome** (via Chrome DevTools Protocol) and **Mozilla Firefox** (via Marionette/geckodriver) over a local HTTP server:
```bash
python3 tests/test_browsers_e2e.py
```
- Tests: Real canvas frame rendering, WebGPU device initialization, glTF model parsing, Cook-Torrance PBR pipeline execution, and zero JavaScript runtime errors.
