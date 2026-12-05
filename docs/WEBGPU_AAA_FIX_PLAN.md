# WebGPU AAA Critical Review, API/Modularity Roadmap & Low-Effort AI Playbook

**Zielsetzung:** Vollständiges, kompromisslos kritisches Architecture- & Code-Review des gesamten WebGPU-Stacks (`src/rhi/webgpu/`, `src/rhi/`, `src/gpu/`, `src/gpu/shaders/`, `src/ui/`, `src/engine/`, `web/js/`, `src/wasm/`, `tests/`, `.github/workflows/`, `Doxyfile`) sowie **57 atomare, deterministische Task Cards in 7 Waves** — zugeschnitten auf günstige AI-Modelle mit minimalem Context-Bedarf.

**Fokus-Achsen:**
1. **Correctness & Spec-Compliance** (WebGPU-Spec-Verstöße, UAF/Memory-Safety, Strict-Weak-Ordering UB, Sync-Hazards)
2. **API-Vereinfachung & Ergonomie** (`gpu::BufferHandle`-Kollision entfernen, 12-Param-Signaturen zu Structs bündeln, RAII-`FrameScope`, `EngineCore`/`Context` verschlanken)
3. **Testbarkeit, Testing & CI Hardening** (`RenderTestHarness`, echte GPU-Readbacks statt CPU-Loop-Checksums, alle WGSL-Shader mit Validation kompilieren, Headless-WebGPU + Lavapipe in CI)
4. **Modularität & Tier-3-Schuldenabbau** (`GpuScene`-Cache statt `src/gpu -> scene`, Dependency Injection statt Global-Singletons, SDL2-Abstraktion, `PipelineManager`-Zerlegung)
5. **Dokumentation** (`Doxyfile` Strict Mode auf öffentlichen Modulen, WGSL-Binding-Contract-Doku, ADRs, JSDoc + `checkJs` für `web/js/`)
6. **AAA Rendering Features & JS/WASM-Parität** (Hi-Z SSR, Histogram Auto-Exposure, 4-Cascade CSM, Indirect Draw + Culling, TAA, Clustered Forward+, `emdawnwebgpu`-Konvergenz)

---

## Teil 0: Empfohlene AI-Modell-Einstellungen & Routing (Kosten-/Qualitäts-Optimum)

Damit günstige Modelle die Cards ohne Endlosschleifen, Halluzinationen oder versehentliche Neben-Refaktorings abarbeiten, **muss jede Session nach diesem Profil konfiguriert werden**:

### 1. Modell-Stufen & API-Parameter

| Tier | Empfohlene Modelle (Beispiele) | Thinking / Reasoning | `temperature` | Wann einsetzen? |
| :--- | :--- | :--- | :---: | :--- |
| **Tier 1 (Ultra-Cheap)** | `Gemini 2.5 Flash-Lite`, `GPT-4o-mini`, `Claude Haiku` | **`off` / `minimal`** (`0–512` Tokens) | **`0.0`** | Isolierte 1–2-Datei-Fixes mit exaktem Rezept (`RHI-01..03`, `GPU-01`, `WGSL-06`, `CLEAN-04`, `TEST-02/09`, `DOC-01/03`) |
| **Tier 2 (Standard Cheap)** | `Gemini 2.5 Flash`, `Claude 3.5/4.5 Haiku/Flash`, `DeepSeek-V3`, `GPT-4.1-mini` | **`low`** (`1.000–3.000` Tokens) | **`0.0 – 0.1`** | Multi-File-RHI/GPU/Shader-Änderungen & Test-Umbauten (`RHI-04..08`, `GPU-02..08`, `WGSL-01..05/07`, `API-01..04`, `DOC-02/04`, `TEST-01/03..08/10`) |
| **Tier 3 (Focused Reasoning)** | `Gemini 2.5 Pro`, `Claude Sonnet`, `o4-mini (low/medium)` | **`medium`** (`4.000–8.000` Tokens) | **`0.0`** | Cross-Module-Schnitte, God-Class-Splits & komplexe Rendering-Features (`CLEAN-03`, `MOD-01..03`, `FEAT-01..08`) |

> **Wichtige Einstellungs-Regel:**
> - **`temperature = 0.0`** (oder max `0.1`) für alle C++/WGSL/JS-Code-Edits -> verhindert kreative Umbauten außerhalb der Task Card.
> - **1 Task Card = 1 frische Agent-Session / 1 Commit.** Keine 5 Cards in einem langen Kontext mischen (verhindert Context-Drift!).
> - **Kein unaufgefordertes Full-File-Reading:** Modell darf pro Card nur die unter `Target Files` angegebenen Zeilenbereiche per gezieltem `StartLine/EndLine` lesen.

### 2. Copy-Paste System-/Dispatch-Prompt für das günstige Modell

```text
Du bearbeitest exakt EINE Task Card aus docs/WEBGPU_AAA_FIX_PLAN.md: [<CARD-ID>].
Regeln:
1. Ändere AUSSCHLIESSLICH die in dieser Card unter "Target Files" genannten Dateien (+ explizit definierte neue Dateien).
2. Lies nur die angegebenen Zeilenbereiche bzw. via grep gefundene Signaturen — keine ganzen Dateien über 200 Zeilen laden.
3. Halte dich strikt an "Invariant" und "Exact Fix Recipe". Erfinde keine neuen Features oder Zusatz-Refaktorings.
4. Wenn eine Signatur im Code von der Card abweicht oder eine Abhängigkeit fehlt: STOPP sofort und melde den Block, statt zu raten.
5. Führe nach den Edits IMMER aus:
   - python3 scripts/check_layering.py
   - den "Verification Command" der Card
   - clang-format (falls C++ editiert wurde)
6. Beende die Aufgabe erst, wenn alle Checks mit Exit-Code 0 durchgelaufen sind.
```

---

## Teil 1: Unabhängiges Kritisches Review (AAA Scorecard)

Der aktuelle Code funktioniert für einfache Demo-Szenen auf Desktop, **ist aber weit entfernt von AAA-Produktionsreife**. Hauptursachen sind **Spec-Oberflächlichkeit, vermischte Ownership-APIs, fehlende Modul-Interfaces, untestbare Singletons und fehlende End-to-End-Verifikation**:

| Bereich | Note | Verifizierte Hauptmängel |
| --- | :---: | --- |
| **C++ RHI (`src/rhi/webgpu/`)** | **C-** | `WriteBuffer` überschreibt bis zu 3 trailing Bytes; `WriteTexture` ohne 256B `bytesPerRow`-Staging; **UAF** in `MapReadAsync` (roher `WGPUBuffer`); fehlende `ErrorScope`s bei Pipelines/BindGroups; `DeviceConfig` VSync/sRGB ignoriert; fehlende Indirect/Debug/Stencil-Commands; `BGL_PLATFORM_NATIVE` blockt Emscripten. |
| **API-Ergonomie & Ownership** | **D+** | **Namens-Kollision:** `bgl::gpu::BufferHandle` (`src/gpu/Handle.hpp:66`) ist owning `rhi::UniqueBuffer`, während `bgl::rhi::BufferHandle` non-owning ist!; 12-Param-Methoden in `Pipeline.hpp:131-189` (mit redundantem `viewProj` + `viewMatrix` + `projMatrix`); `Context.hpp` dupliziert 9 `DeviceCapabilities`-Wrapper und erzwingt manuelle Pass-Zeremonie. |
| **GPU Pipeline & Modularität** | **D+** | `std::sort` Strict-Weak-Ordering **UB** (`PipelineRender.cpp:537-548`); `EncodeGpuMipChain` submittet pro Mip einzeln; Offset-0 Uniform-Clobbering; 842L God-Class `PipelineManager`; 10x duplizierte DFS-Traversals; Tier-3-Schuld (`src/gpu -> scene/*` + Global-Singletons `ShaderManager::Instance()`, `MemoryTracker::Instance()`, `ThreadPool::Instance()`); `~EngineCore()` leakt SDL2-Window. |
| **WGSL Shader (`src/gpu/shaders/`)** | **D** | **GTAO** dämpft in `tonemap.wgsl:189-193` direktes Licht & Emissive; Linear-vs-sRGB-Bruch bei Grading & Dither (`tonemap.wgsl:347-364`, `ui.wgsl:104-115`); 14-Schritt-Fake-SSR; 64-Pixel-Grid-Auto-Exposure; `pbr.wgsl:634-636` sampelt blind 8 Texturen + vergisst `HasThicknessTex`; NPOT-Verlust in `mipgen.wgsl`; non-lineare NDC-Depth in `rt_denoise*.wgsl`. |
| **Browser WebGPU & WASM** | **F** | `web/js/renderer.js` (2.405 L) rendert nur 1x SDR, nutzt `rgba8unorm` (nicht-linear), zerstört Normal-Mips, sortiert Transparentes nicht, hat `device.lost`-Race; `wasm_bridge.cpp` ist abgekoppelt von `EngineCore` / `WebExports.cpp`. |
| **Testing, CI & Docs** | **F** | `test_golden_image.cpp:58-92` ist reine CPU-Checksum (`0xabff3006d207d800ULL`); `test_rendering_features.cpp` schaltet Validation aus & prüft 41/43 CPU-only; CI startet nie `--backend webgpu --headless` noch `compile_shaders_spirv.mjs`; `Doxyfile:129` hat `WARN_IF_UNDOCUMENTED = NO` und null WGSL-Binding-/JS-Contracts. |

---

## Teil 2: Globale Ausführungsregeln für AI-Workers

1. **Scope-Disziplin:** Ausschließlich `Target Files` anfassen. Keine stillen Umbenennungen über andere Module hinweg (außer explizit im Card-Rezept genannt).
2. **Layering-Invariante (`scripts/check_layering.py`):**
   - Keine `<webgpu/webgpu.h>`, `<vulkan/vulkan.h>` oder SDL-Header außerhalb von `src/rhi/` (bzw. `src/wasm/`, `apps/viewer/`, `src/engine/`).
   - Nach jedem Edit Pflicht: `python3 scripts/check_layering.py`.
3. **C++23 & Doxygen-Regeln (`AGENT_INSTRUCTIONS.md` & `Doxyfile`):**
   - Fallible APIs liefern `bgl::core::Result<T>` (`std::expected`).
   - Nicht-besitzende Views: `std::span<const T>`, `std::string_view`. Keine neuen `const_cast` oder besitzlose `const char*`.
   - Alle neuen/geänderten öffentlichen Klassen, Structs, Enums und Methoden bekommen knappe **englische Doxygen-Kommentare** (`/** @brief ... @param ... @return ... */`). `Doxyfile` hat `WARN_AS_ERROR = YES`, `WARN_NO_PARAMDOC = YES`!
4. **WGSL- & SPIR-V-Synchronität:**
   - Jede Struct-Änderung in `Uniforms.hpp` muss 1:1 in `common/uniforms.wgsl` gespiegelt + per `static_assert(sizeof(...) % 16 == 0)` geprüft sein.
5. **Zero-Cheating-Regel:** Niemals `GTEST_SKIP()`, `enableValidation = false` oder abgeschwächte Assertions einbauen.

---

## Teil 3: Atomare Task Cards (Waves 1 – 7)

### Wave 1 — RHI WebGPU Correctness, Safety & Modern Features

---

#### `[RHI-01]` `WriteBuffer` Partial-Tail-Corruption & Offset-Alignment Fix
- **Wave:** 1 | **Priority:** Critical | **Depends on:** None
- **AI Profile:** `Tier 1 (Flash-Lite / Mini)` | **Effort:** `minimal/low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/rhi/webgpu/WebGpuResources.cpp` (lines 191-207)
  - `tests/test_rhi.cpp`
- **Verified Defect:**
  `WebGpuBackend::WriteBuffer` prüft weder `offset % 4 == 0` noch schützt es nachfolgende Bytes: bei `tail > 0` wird auf `alignedLen + 4` aufgerundet, was bis zu **3 nachfolgende Bytes** im GPU-Buffer mit Zero-Padding überschreibt.
- **Invariant:**
  WebGPU verlangt `offset % 4 == 0` und `size % 4 == 0`. `WriteBuffer` prüft `offset % 4 == 0`; Buffer allozieren physisch `gpuSize = AlignUp4(desc.size)` bei logischer `rec->size = desc.size`. Partial-Tail (`tail > 0`) ist ausschließlich am Buffer-Ende (`offset + data.size() == rec->size`) erlaubt und schreibt in `[offset + alignedLen, offset + alignedLen + 4)`; ein unaligned Mid-Buffer-Write bricht mit `BGL_LOG_ERROR` ab ohne Nachbar-Daten zu überschreiben.
- **Exact Fix Recipe:**
  1. In `CreateBuffer` (`WebGpuResources.cpp`): runde `WGPUBufferDescriptor::size` auf `gpuSize = (desc.size + 3u) & ~uint64_t{3u}` auf; speichere `rec->size = desc.size` und `rec->gpuSize = gpuSize`.
  2. In `WriteBuffer` (`WebGpuResources.cpp:191-207`):
     - Prüfe `rec` gültig, `!data.empty()`, `offset + data.size() <= rec->size`, `(offset % 4u) == 0u`. Bei Verstoß `BGL_LOG_ERROR` + return.
     - Bei `tail == 0`: direkter `wgpuQueueWriteBuffer`.
     - Bei `tail > 0`: schreibe `alignedLen = (data.size() / 4u) * 4u` (falls `> 0`), prüfe dann `if (offset + data.size() != rec->size)` -> `BGL_LOG_ERROR("Unaligned mid-buffer WriteBuffer tail rejected")` + return; sonst schreibe 4-Byte-Temp `std::array<uint8_t, 4>{}` mit kopierten `tail` Bytes an `offset + alignedLen`.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*WriteBufferPartial*"`
- **Acceptance Criteria:** Unaligned Mid-Buffer-Write (`offset=0`, 3 Bytes) korrumpiert Byte `[3]`/`[4..11]` nicht; 6-Byte-End-Write + `MapReadAsync` liest exakt 6 Bytes.

---

#### `[RHI-02]` `WriteTexture` Automatisches 256-Byte Row-Pitch Staging
- **Wave:** 1 | **Priority:** Critical | **Depends on:** None
- **AI Profile:** `Tier 1 (Flash-Lite / Mini)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/rhi/webgpu/WebGpuResources.cpp` (lines 209-228)
  - `src/rhi/webgpu/WebGpuCommon.hpp`
  - `tests/test_rhi.cpp`
- **Verified Defect:**
  `WebGpuBackend::WriteTexture` leitet unaligned `layout.bytesPerRow` direkt an `wgpuQueueWriteTexture` weiter; WebGPU verlangt `bytesPerRow % 256 == 0` bei mehreren Rows/Slices (bricht u. a. `Skybox` `1x1x6`, Mipmaps `< 64 px` und `SpriteRenderer`).
- **Invariant:**
  Ist `(srcRowBytes % 256u) != 0u`, kopiert `WriteTexture` die Texturzeilen automatisch block-/slice-genau in einen 256-Byte-alignten Staging-Puffer und ruft `wgpuQueueWriteTexture` mit `bytesPerRow = AlignUp256(srcRowBytes)` auf.
- **Exact Fix Recipe:**
  1. Definiere Helper `FormatBlockInfo(TextureFormat)` (`blockW`, `blockH`, `bytesPerBlock`) unter Nutzung von `WebGpuTypes.cpp` bzw. lokal in `WebGpuResources.cpp`.
  2. Berechne `rowBlocks = (extent.height + blockH - 1u) / blockH`, `minRowBytes = ((extent.width + blockW - 1u) / blockW) * bytesPerBlock`, `srcRowBytes = layout.bytesPerRow > 0 ? layout.bytesPerRow : minRowBytes`, `srcRowsPerImage = layout.rowsPerImage > 0 ? layout.rowsPerImage : rowBlocks`.
  3. Wenn `(srcRowBytes % 256u) == 0u`: Zero-Copy `wgpuQueueWriteTexture`.
  4. Sonst (`(srcRowBytes % 256u) != 0u`): `dstRowBytes = (srcRowBytes + 255u) & ~255u`; kopiere Slice `z = 0..depthOrArrayLayers-1`, Row `y = 0..rowBlocks-1` (`minRowBytes` Bytes) mit Bounds-Check auf `data.size()` in Staging-Vector; übergebe `dstRowBytes`, `rowsPerImage = srcRowsPerImage`, `offset = 0`.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*WriteTextureUnaligned*"`
- **Acceptance Criteria:** `5x3x1` `RGBA8Unorm` + `1x1x6` Cubemap-Upload mit aktivierter Validation liefert exakt verifizierte Texel ohne Validation Errors.

---

#### `[RHI-03]` `MapReadAsync` Lifetime-UAF Fix & Alignment-Validation
- **Wave:** 1 | **Priority:** Critical | **Depends on:** None
- **AI Profile:** `Tier 1 (Flash-Lite / Mini)` | **Effort:** `minimal/low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/rhi/webgpu/WebGpuResources.cpp` (lines 230-266)
  - `tests/test_rhi.cpp`
- **Verified Defect:**
  `MapReadAsync` hält in `AsyncCtx` einen rohen `WGPUBuffer` ohne `wgpuBufferAddRef` -> **Use-After-Free** falls `DestroyBuffer`/`Shutdown` vor dem Callback läuft; außerdem fehlen `offset % 8 == 0` und `readSize % 4 == 0`.
- **Invariant:**
  `AsyncCtx` besitzt eine RAII-Retain-Referenz auf das `WGPUBuffer`-Objekt bis nach `wgpuBufferUnmap`; ungültige Offsets/Größen brechen sauber ab mit `callback(false, {})`.
- **Exact Fix Recipe:**
  1. Validiere in `MapReadAsync`: `rec`, `(rec->usage & BufferUsage::MapRead)`, `readSize = (size == 0) ? (rec->size - offset) : size`, `offset + readSize <= rec->size`, `(offset % 8u) == 0u`, `(readSize % 4u) == 0u`. Bei Fehler: `BGL_LOG_ERROR` + `callback(false, {})` + return.
  2. Retain `rec->buffer.Get()` mittels `wgpuBufferAddRef(rec->buffer.Get())` in `AsyncCtx` (mit RAII-Destruktor `if (buf) wgpuBufferRelease(buf);`).
  3. Im Callback: `std::unique_ptr<AsyncCtx> guard(ctx);` -> nach `GetConstMappedRange` zuerst `wgpuBufferUnmap(ctx->buf)`, erst danach zerstört `guard` die Referenz.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*MapReadAsyncDestroy*"`
- **Acceptance Criteria:** `MapReadAsync` -> sofortiges `DestroyBuffer` -> `PollEvents()` läuft unter ASan/UBSan mit 0 Fehlern; unaligned `offset = 4` liefert sauber `success = false`.

---

#### `[RHI-04]` Vollständige `ErrorScope`-Absicherung & Deterministisches `Poll`
- **Wave:** 1 | **Priority:** High | **Depends on:** None
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/rhi/webgpu/WebGpuCommon.hpp`
  - `src/rhi/webgpu/WebGpuResources.cpp` (lines 147-170)
  - `src/rhi/webgpu/WebGpuPipelines.cpp` (lines 138-347)
- **Verified Defect:**
  `CreateShader` pollt nach `wgpuDevicePopErrorScope` nur einmal ohne `done`-Loop; `CreateRenderPipeline`, `CreateComputePipeline` und `CreateBindGroup` besitzen gar keinen `ErrorScope`.
- **Invariant:**
  Jede Shader-, Pipeline- und BindGroup-Erzeugung läuft innerhalb `PushErrorScope(Validation)` + `PopValidationScopeBlocking` (`std::shared_ptr<PopState>` + Poll-Loop bis `done` oder Timeout) und gibt bei Validation-Error `std::unexpected` zurück.
- **Exact Fix Recipe:**
  1. Füge `ScopedErrorResult PopValidationScopeBlocking(WGPUDevice, uint32_t maxPolls = 1000)` in `WebGpuCommon.hpp`/`.cpp` hinzu (Heap-`shared_ptr<PopState>` an Callback übergeben).
  2. Umschließe `CreateShader`, `CreateRenderPipeline`, `CreateComputePipeline`, `CreateBindGroupLayout`, `CreateBindGroup` damit; bei `!res.ok` erstelltes Handle/Objekt freigeben und `std::unexpected` zurückgeben.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*ErrorScope*"`
- **Acceptance Criteria:** Defektes WGSL in `CreateShader` und inkonsistente Pipeline in `CreateRenderPipeline` liefern deterministisch `Error` (kein Crash, keine Leaks).

---

#### `[RHI-05]` `DeviceConfig` VSync/sRGB-Präferenz, Limits/Capabilities, Non-Spinning Poll & Device-Lost Recovery
- **Wave:** 1 | **Priority:** High | **Depends on:** None
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/rhi/Descriptors.hpp`
  - `src/rhi/Device.hpp`
  - `src/rhi/Backend.hpp`
  - `src/rhi/webgpu/WebGpuBackend.cpp` (lines 16-36, 117-119, 161-225, 245-267, 291-341, 367-378)
- **Verified Defect:**
  `SelectPresentMode` ignoriert VSync; `surfCaps.formats[0]` ignoriert sRGB; `ConfigureSurface` fehlt `CopySrc`; Request-Loops spinnen 100% CPU; `requiredLimits` bleiben auf Default-Minima; `deviceLostCallback`/`uncapturedErrorCallback` setzen keine abfragbaren Statusfelder; `AcquireNextSurfaceView` retried `Outdated`/`Lost` nicht.
- **Invariant:**
  `DeviceConfig` steuert `vsync`, `preferSrgbSurface`, `enableSurfaceCopySrc`; `DeviceCapabilities` exponiert reale Adapter/Device-Limits; `Device::IsDeviceLost()` & `GetUncapturedErrorCount()` sind atomar abfragbar; `AcquireNextSurfaceView` retried `Outdated`/`Lost` genau 1x nach Reconfigure.
- **Exact Fix Recipe:**
  1. Erweitere `DeviceConfig` (`bool vsync{true}; bool preferSrgbSurface{true}; bool enableSurfaceCopySrc{false};`) und `DeviceCapabilities` (`maxTextureDimension2D`, `maxComputeInvocationsPerWorkgroup`, `maxComputeWorkgroupSizeX`, `minUniformBufferOffsetAlignment`, `minStorageBufferOffsetAlignment`, `maxBindGroups`, `maxColorAttachments`, `maxBufferSize`).
  2. Ergänze in `IDeviceBackend` (`Backend.hpp`) + `Device` (`Device.hpp`) virtuelle Default-Methoden `IsDeviceLost() const noexcept { return false; }` und `GetUncapturedErrorCount() const noexcept { return 0; }` (Vulkan bleibt kompilierbar!).
  3. In `WebGpuBackend.cpp`: implementiere `vsync` PresentMode-Auswahl (`Fifo` vs `Mailbox/Immediate`), sRGB Format-Präferenz, optionales `CopySrc` Surface-Usage, `sleep_for(100us)` in Wait-Loops (nicht unter `BGL_PLATFORM_WASM`), `wgpuAdapterGetLimits` -> `requiredLimits` -> `capabilities_`, Atomics in Callbacks, 1x Re-Acquire in `AcquireNextSurfaceView`.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*Capabilities*:*DeviceLost*"`
- **Acceptance Criteria:** `Capabilities().maxTextureDimension2D >= 2048`, `IsDeviceLost() == false`, `GetUncapturedErrorCount() == 0` nach validem Renderpass.

---

#### `[RHI-06]` `ReplayRenderPass` Strict State Tracking, Stack Attachment Storage & Stencil Ops
- **Wave:** 1 | **Priority:** High | **Depends on:** None
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/rhi/Descriptors.hpp`
  - `src/rhi/webgpu/WebGpuCommand.cpp` (lines 64-230)
  - `src/rhi/webgpu/WebGpuTypes.cpp`
- **Verified Defect:**
  `ReplayRenderPass` überspringt fehlgeschlagene `SetRenderPipeline`/`SetBindGroup`/`SetVertexBuffer` still (`Draw` zeichnet dann mit falschem State), alloziert `std::vector` pro Pass und ignoriert Stencil-Ops; `CopyTextureTo*` hat keine Alignment-Checks.
- **Invariant:**
  `Draw`/`DrawIndexed` werden blockiert (`BGL_LOG_ERROR`), sobald Pipeline/BindGroup/VertexBuffer ungültig ist; Attachments liegen in `std::array<WGPURenderPassColorAttachment, 8>`; Stencil-Ops sind vollständig unterstützt.
- **Exact Fix Recipe:**
  1. Ergänze `TextureFormat::Depth24PlusStencil8`, `Depth32FloatStencil8`, `StencilOp`, `StencilFaceState` in `Descriptors.hpp` (und alle `switch(TextureFormat)` in `src/rhi/`!).
  2. In `WebGpuCommand.cpp`: ersetze Attachment-`std::vector` durch `std::array<WGPURenderPassColorAttachment, 8>`, tracke `pipelineValid`, setze `stencilLoadOp`/`stencilStoreOp` nur bei Stencil-Formaten (sonst `WGPULoadOp_Undefined` / `WGPUStoreOp_Undefined`!).
  3. Validiere Alignment in `CopyTextureToBuffer` (`bytesPerRow % 256 == 0`, `offset % 4 == 0`).
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*Stencil*"`
- **Acceptance Criteria:** Stencil-Mask-Test mit `Depth24PlusStencil8` besteht unter WebGPU Validation = ON.

---

#### `[RHI-07]` Moderne RHI `CommandList`-Erweiterung (Indirect, Viewport, StencilRef, DebugMarkers, ClearBuffer)
- **Wave:** 1 | **Priority:** High | **Depends on:** `[RHI-06]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/rhi/CommandList.hpp`
  - `src/rhi/webgpu/WebGpuCommand.cpp`
  - `src/rhi/vulkan/VulkanCommand.cpp`
- **Verified Defect:**
  `SetViewport`, `SetBlendConstant`, `SetStencilReference`, `DrawIndirect`, `DrawIndexedIndirect`, `DispatchIndirect`, `ClearBuffer` und Debug-Marker fehlen im `CommandEncoder`.
- **Invariant:**
  Alle genannten Kommandos sind trivial-kopierbare PMR-Commands in `CommandList.hpp` (Debug-Strings in Arena kopiert!) und werden sowohl in `WebGpuCommand.cpp` als auch in `VulkanCommand.cpp` (inkl. `-Wswitch`-Freiheit) ausgeführt.
- **Exact Fix Recipe:**
  1. Ergänze `CmdType` + POD-Structs (`CmdSetViewport`, `CmdSetBlendConstant`, `CmdSetStencilReference`, `CmdDrawIndirect`, `CmdDrawIndexedIndirect`, `CmdDispatchIndirect`, `CmdClearBuffer`, `CmdDebugGroup`) + Methoden in `CommandEncoder`/`RenderPassEncoder`/`ComputePassEncoder`.
  2. Implementiere die direkten `wgpu*`-Calls in `WebGpuCommand.cpp` (inkl. 4B-Alignment-Checks) und `vkCmd*`-Gegenstücke in `VulkanCommand.cpp`.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*IndirectDraw*"`
- **Acceptance Criteria:** Compute schreibt Indirect-Args -> `DrawIndirect` zeichnet verifiziertes Dreieck.

---

#### `[RHI-08]` RenderPipeline-Parität (`alphaToCoverage`, `unclippedDepth`, Pipeline `override` Constants)
- **Wave:** 1 | **Priority:** Medium | **Depends on:** `[RHI-04]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/rhi/Descriptors.hpp`
  - `src/rhi/webgpu/WebGpuPipelines.cpp`
  - `src/rhi/webgpu/WebGpuTypes.cpp`
- **Verified Defect:**
  `RenderPipelineDesc` fehlen `alphaToCoverageEnabled`, `unclippedDepth`, `stripIndexFormat` und Pipeline-Overridable Constants (`WGPUConstantEntry` für `@id(N) override` in WGSL).
- **Invariant:**
  `ShaderConstant { std::string_view key; double value; }` für Vertex/Fragment/Compute werden als `WGPUConstantEntry` übergeben; Pipeline-States mappen sauber auf `WGPURenderPipelineDescriptor`.
- **Exact Fix Recipe:**
  1. Erweitere `Descriptors.hpp` (`ShaderConstant`, `vertexConstants`, `fragmentConstants`, `computeConstants`, `alphaToCoverageEnabled`, `unclippedDepth`, `stripIndexFormat`).
  2. Mappe sie in `WebGpuPipelines.cpp` (mit null-terminiertem String-Buffer während des Creation-Calls; `unclippedDepth` nur wenn DepthClipControl unterstützt).
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*PipelineOverride*"`
- **Acceptance Criteria:** Shader mit `@id(0) override kScale: f32 = 1.0;` erzeugt bei `0.5` vs `0.25` unterschiedliche Readback-Werte.

---

### Wave 2 — GPU Pipeline Correctness, Synchronization & Memory Safety

---

#### `[GPU-01]` `PipelineRender` Strict-Weak-Ordering Sort UB Fix
- **Wave:** 2 | **Priority:** Critical | **Depends on:** None
- **AI Profile:** `Tier 1 (Flash-Lite / Mini)` | **Effort:** `minimal` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/PipelineRender.cpp` (lines 520-565)
  - `tests/test_rendering_features.cpp`
- **Verified Defect:**
  `std::abs(a.distance - b.distance) < 0.2f` verletzt die Transitivität von `std::sort` -> Undefined Behavior.
- **Invariant:**
  Sortierung nutzt diskretisierte 0.2m-Buckets `static_cast<int32_t>(std::floor(safeDist * 5.0f))` mit `std::isfinite`-Guard.
- **Exact Fix Recipe:**
  1. Ersetze `std::abs(...) < 0.2f` im Opaque-Sort durch Tupelvergleich `(bucket, pipelineKey, materialKey, meshKey, safeDist)`.
  2. Transparent-Sort: streng Back-to-Front `safeDistA > safeDistB` mit deterministischem Tie-Breaker.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*DrawSortStrictWeak*"`
- **Acceptance Criteria:** 500 `DrawItem`s inkl. `NaN`/`Inf` sortieren ohne UBSan-Fehler; `std::is_sorted == true`.

---

#### `[GPU-02]` `EncodeGpuMipChain` Batching in Einzel-Encoder & Deferred View Cleanup
- **Wave:** 2 | **Priority:** Critical | **Depends on:** `[RHI-01]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/PipelineEffects.cpp` (lines 1-100)
  - `src/gpu/PipelineScene.cpp` (around `PrepareScene` / `mipEnc`)
- **Verified Defect:**
  `EncodeGpuMipChain` ignoriert `encoder` (`(void)encoder;`), allokiert Views/BindGroups und submittet **pro Mip-Level einzeln**; `PrepareScene` submittet einen leeren `mipEnc`.
- **Invariant:**
  Alle Mip-Level zeichnen in den übergebenen `encoder` (null interne Submits!); transiente Views/BindGroups leben in einer Pending-Destroy-Liste bis nach `device.Submit(encoder)`.
- **Exact Fix Recipe:**
  1. Entferne `(void)encoder;` in `EncodeGpuMipChain`; nutze `encoder.BeginRenderPass(...)` pro Mip `1..mipCount-1`.
  2. Schiebe erzeugte `UniqueTextureView`/`UniqueBindGroup` in einen `pendingTransientCleanup`-Vektor, der direkt nach `Submit()` geleert wird.
  3. In `PipelineScene.cpp`: kein leerer `Submit()`, nur 1 Submit wenn Arbeit aufgezeichnet wurde.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*MipChain*"`
- **Acceptance Criteria:** `16x16` Textur -> 5 Mips in 1 Encoder -> Mip 4 Readback entspricht Durchschnitt aus Mip 0.

---

#### `[GPU-03]` Elimination von Offset-0 Mid-Frame Uniform-Clobbering (`DynamicUniformRing`)
- **Wave:** 2 | **Priority:** Critical | **Depends on:** None
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/Uniforms.hpp` (lines 170-221)
  - `src/gpu/AabbRenderer.cpp` (around line 287)
  - `src/gpu/GpuCuller.cpp` (around lines 339-341)
  - `src/gpu/SpriteRenderer.cpp` (around lines 585-587)
- **Verified Defect:**
  `DynamicUniformRing` nutzt `std::string_view label_` und kein `MemoryTracker`; `AabbRenderer`, `GpuCuller` und `SpriteRenderer` überschreiben mid-frame Offset 0 bei Mehrfach-Draws im selben CommandBuffer.
- **Invariant:**
  `DynamicUniformRing<T>` besitzt `std::string label_`, meldet Allocs an `MemoryTracker`, resettet Cursor nur bei `BeginFrame()`, und `AabbRenderer`/`GpuCuller`/`SpriteRenderer` nutzen `hasDynamicOffset = true` mit eindeutigen Frame-Slots.
- **Exact Fix Recipe:**
  1. `Uniforms.hpp`: `std::string_view label_` -> `std::string label_`, `BeginFrame()` Reset, `MemoryTracker::Instance().TrackBufferAlloc/Free`, alte überlaufene Buffer erst am Frame-Ende zerstören.
  2. In den 3 Renderern: `hasDynamicOffset = true` im BGL + Ring-Allocation + `[dynamicOffset]` bei `SetBindGroup`.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*DynamicOffset*:*Sprite*:*Aabb*"`
- **Acceptance Criteria:** 2 AABB/Sprite-Flushes im selben `CommandEncoder` rendern beide mit individuellen Uniforms.

---

#### `[GPU-04]` `EngineCore` RAII-Window-Cleanup, `Auto`-Vulkan-Flag & Empty Transparent Pass Skip
- **Wave:** 2 | **Priority:** High | **Depends on:** None
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/engine/EngineCore.cpp` (lines 28, 45, 249-255)
  - `src/engine/EngineCore.hpp`
  - `src/gpu/Context.cpp` (prüfen wegen Resolve!)
- **Verified Defect:**
  `~EngineCore() = default` leakt SDL2-Window; `Auto` setzt vorab `SDL_WINDOW_VULKAN`; `OpenTransparentPass()` läuft immer selbst bei `0` transparenten Draws.
- **Invariant:**
  `~EngineCore()` ruft idempotentes `Shutdown()` auf; `SDL_WINDOW_VULKAN` nur für Vulkan; `OpenTransparentPass()` entfällt bei `0` transparenten Items (MSAA-Resolve der Opaque-Szene dann sichergestellt!).
- **Exact Fix Recipe:**
  1. `~EngineCore() { Shutdown(); }`.
  2. Vor Window-Erstellung Backend auflösen (oder WebGPU ohne `SDL_WINDOW_VULKAN` anlegen).
  3. In `Context.cpp` sicherstellen, dass `SnapshotOpaqueToCopy` / Opaque-End auch ohne `OpenTransparentPass()` das `hdrResolveView_` sauber resolved; `OpenTransparentPass()` in `EngineCore.cpp` nur bei `HasTransparentDrawsThisFrame()`.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*EngineCore*"`
- **Acceptance Criteria:** ASan meldet 0 Window-/Context-Leaks bei Headless/Windowed Init->Destroy; 0 transparente Draws überspringen den Transparent Pass.

---

#### `[GPU-05]` `PostProcessPass` Generation-Validated View Cache & Conditional `ldrSceneTex_`
- **Wave:** 2 | **Priority:** High | **Depends on:** None
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/PostProcessPass.hpp`
  - `src/gpu/PostProcessPass.cpp`
  - `src/gpu/PostProcessPassTargets.cpp`
  - `src/gpu/PostProcessPassRender.cpp`
- **Verified Defect:**
  BindGroup-Cache keyed nicht auf `Handle::Pack()` (Generation!) + `targetEpoch_`; `ldrSceneTex_` wird auch ohne FXAA/Nachfolgepass alloziert.
- **Invariant:**
  Cache-Keys nutzen `.Pack()` + `targetEpoch_`; Resize inkrementiert `targetEpoch_` und zerstört alte BindGroups erst nach Submit; `ldrSceneTex_` entsteht lazy.
- **Exact Fix Recipe:**
  1. Definiere `TonemapCacheKey` mit `uint64_t` `handle.Pack()`-Feldern + `uint64_t epoch`.
  2. Bei `ResizeTargets()`: `++targetEpoch_`, alte BindGroups in Pending-Destroy verschieben.
  3. `ldrSceneTex_` nur anlegen wenn `fxaaEnabled || requiresLdrCopy`.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*PostProcessResize*"`
- **Acceptance Criteria:** 10x Resize-Render-Zyklus unter Validation = ON liefert 0 Errors.

---

#### `[GPU-06]` `RenderSelectionOutline` Depth-Test + `PipelineScene` Texture-Rollen & `HasThicknessTex`
- **Wave:** 2 | **Priority:** Medium | **Depends on:** `[RHI-06]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/PipelineEffects.cpp` (lines 419-431)
  - `src/gpu/PipelineScene.cpp` (lines 75-93)
  - `src/gpu/PipelineHelpers.hpp` (line 162)
  - `src/gpu/Uniforms.hpp` (line 38)
  - `src/gpu/shaders/pbr.wgsl`
- **Verified Defect:**
  Outline hat keinen Depth-Test (X-Ray); `ClassifySceneTextureRoles` ignoriert `clearcoat*`, `transmission`, `thickness`, `specular*`, `iridescence`, `anisotropy`; `HasThicknessTex` hat kein Texture-Binding.
- **Invariant:**
  Outline nutzt Scene-Depth (`CompareOp::LessEqual`, `depthWrite = false`); alle Material-Texturen sind sauber in sRGB (`baseColor`, `emissive`, `sheenColor`, `specularColor`) vs Linear klassifiziert; `HasThicknessTex` wird entweder innerhalb `<= 16` Sampled-Textures-Budget in `pbr.wgsl` gebunden oder Budget-konform gepackt.
- **Exact Fix Recipe:**
  1. Depth-Attachment an `RenderSelectionOutline` binden (`CompareOp::LessEqual`).
  2. `ClassifySceneTextureRoles` um alle KHR PBR-Next-Texturen erweitern.
  3. Fragment-Texture-Binding-Budget (`<= 16` über alle BindGroups in `pbr.wgsl`) prüfen; `thicknessTexture` einbinden falls Slot frei (sonst sauber auf Free-Slot/Channel mappen und Budget per Kommentar/Assert dokumentieren).
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*TextureRoles*"`
- **Acceptance Criteria:** `specularColorTexture` = sRGB, `clearcoatNormalTexture` / `thicknessTexture` = Linear; WGSL Validation = ON.

---

#### `[GPU-07]` `RayTracingScene` Animated/Skinned BLAS Support & `RayTracingPass` Uniform/Cache Fixes
- **Wave:** 2 | **Priority:** High | **Depends on:** `[GPU-02]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/RayTracingSceneBvh.cpp`
  - `src/gpu/RayTracingPass.cpp` (around line 447)
  - `src/gpu/RayTracingPassPipelines.cpp`
- **Verified Defect:**
  `RayTracingSceneBvh` nutzt nur Rest-Pose `baseVertices`; `RayTracingPass.cpp:447` übergibt `scene = nullptr`; BindGroups werden pro Frame neu gebaut.
- **Invariant:**
  Animierte/geskinnte Nodes refitten ihre deformierten Positionen vor BVH-Rebuild; `FillReflectionUniforms` bekommt den gültigen `scene*`.
- **Exact Fix Recipe:**
  1. Übergib gültigen `scene` Pointer in `RayTracingPass.cpp:447` (+ `if (!scene)` Guard).
  2. Refitte BLAS für Nodes mit `skin >= 0` oder aktiven Morph-Weights pro `(nodeIndex, primitiveIndex)`; statische Meshes nur bei Scene-Wechsel bauen.
  3. BindGroups pro Target-Epoch cachen.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*RayTracing*Skinned*"`
- **Acceptance Criteria:** Bewegtes 2-Bone-Dreieck wird im RT-Ray an der neuen Position getroffen, Rest-Pose verfehlt.

---

#### `[GPU-08]` `ShaderManager` Include-Integrity & Source-Error-Tracing
- **Wave:** 2 | **Priority:** High | **Depends on:** `[RHI-04]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/ShaderManager.hpp`
  - `src/gpu/ShaderManager.cpp` (lines 1-300, 480-719)
- **Verified Defect:**
  Disk- vs Embedded-Include-Pfade weichen ab und Include-Fehler versickern teils still; Naga-Fehlermeldungen sind schwer einer inkludierten Datei zuzuordnen.
- **Invariant:**
  Genau **eine** `PreprocessWithLookup`-Pipeline für Disk und `#embed`, Zyklus-Erkennung + Max-Depth 16 + `// --- BEGIN include: <path> ---` Marker + hartes `Result`-Fehler-Reporting.
- **Exact Fix Recipe:**
  1. Route Disk- und Embedded-Reads durch dieselbe `PreprocessWithLookup` Methode in `ShaderManager.cpp`.
  2. Gib bei fehlendem Include oder Zyklus (`visitedStack`) sofort `std::unexpected` mit vollem Include-Pfad zurück.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*ShaderManager*"`
- **Acceptance Criteria:** Zirkuläres `#include` und fehlendes `#include` schlagen mit klarem Fehler zurück, ohne Crash.

---

### Wave 3 — WGSL Shaders, Physically Based Accuracy & Post-Processing

---

#### `[WGSL-01]` GTAO nur auf Indirect Diffuse/Specular (`pbr.wgsl`), nicht auf Direct/Emissive (`tonemap.wgsl`)
- **Wave:** 3 | **Priority:** Critical | **Depends on:** `[GPU-05]`, `[WGSL-07]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/shaders/tonemap.wgsl` (lines 189-193)
  - `src/gpu/shaders/pbr.wgsl`
  - `src/gpu/PostProcessPassRender.cpp`
  - `src/gpu/PipelineRender.cpp`
- **Verified Defect:**
  `tonemap.wgsl:189-193` dämpft den gesamten HDR-Buffer (inkl. Sonnenlicht, Specular, Emissive) mit GTAO.
- **Invariant:**
  Opaque Depth Prepass -> GTAO (+ Blur) -> Opaque PBR Pass (`CompareOp::Equal`, `depthWrite = false`): `pbr.wgsl` multipliziert nur `diffuseIBL *= combinedAO` und `specularIBL *= specularAO`, während Direct Light & Emissive 100% unberührt bleiben. Fallback `1x1 white` falls GTAO aus.
- **Exact Fix Recipe:**
  1. Depth-Prepass vor GTAO ausführen; Opaque-Main-Pass auf `CompareOp::Equal` + `depthWrite = false` (mit `@invariant` ClipPos aus `[WGSL-07]`).
  2. `aoBlurredTex_` an `pbr.wgsl` binden; in `tonemap.wgsl:189-193` GTAO-Multiplikation komplett entfernen.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*Gtao*"`
- **Acceptance Criteria:** Emissive-Fläche `> 1.0` wird durch aktive GTAO nicht abgedunkelt, IBL-Ecke schon.

---

#### `[WGSL-02]` `tonemap.wgsl` & `ui.wgsl` Linear-vs-sRGB Color-Space-Konsistenz
- **Wave:** 3 | **Priority:** Critical | **Depends on:** `[RHI-05]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/shaders/tonemap.wgsl` (lines 347-364)
  - `src/ui/shaders/ui.wgsl` (lines 104-115)
  - `src/ui/UiGpu.cpp`
- **Verified Defect:**
  Grading & 8-Bit-Dither laufen in `tonemap.wgsl` vor dem `isSrgbSurface`-Switch (12x falsches Dithering auf `UnormSrgb`); `ui.wgsl` mischt lineares HDR-Backdrop unkorrigiert mit sRGB-Vertex-Farben.
- **Invariant:**
  Tonemapping/Grading im linearen Raum -> `srgbOut = linearToSrgb(mapped)` + 1-LSB-Dithering auf `srgbOut` -> `select(srgbOut, srgbToLinear(srgbOut), isSrgbSurface == 1u)`. `ui.wgsl` konvertiert `.rgb` Vertex-Farben via `srgbToLinear`, blendet linear und encodiert je nach `isSrgbSurface` (Alpha bleibt unangetastet!).
- **Exact Fix Recipe:**
  1. Dithering in `tonemap.wgsl:347-364` hinter `linearToSrgb` verschieben und für `isSrgbSurface == 1u` sauber zurückkonvertieren.
  2. `isSrgbSurface: u32` in `UiGpu.cpp` Uniform füllen und `ui.wgsl:104-115` linearisieren/encodieren.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*SrgbParity*"`
- **Acceptance Criteria:** Output auf `RGBA8Unorm` vs `RGBA8UnormSrgb` weicht maximal `<= 1` LSB ab.

---

#### `[WGSL-03]` 256-Bin Luminance-Histogramm Auto-Exposure (statt 64-Pixel-Grid)
- **Wave:** 3 | **Priority:** High | **Depends on:** `[GPU-05]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/shaders/auto_exposure.wgsl` (lines 14-48)
  - `src/gpu/shaders/auto_exposure_avg.wgsl` (neu)
  - `src/gpu/PostProcessPass.*`
- **Verified Defect:**
  Spärliches 8x8-Pixel-Grid (64 Pixel) flackert stark bei kleinen Lichtquellen.
- **Invariant:**
  Workgroup-Shared-256-Bin-Log-Luminanz-Histogramm + 2. Compute-Pass über Perzentile (`10%..95%`) und zeitliche Glättung (`1 - exp(-dt * speed)`).
- **Exact Fix Recipe:**
  1. `auto_exposure.wgsl` (`16x16`): `localHist[256]` + `atomicAdd` -> `globalHist[256]`.
  2. `auto_exposure_avg.wgsl` (`256x1x1`): Mittelung + Reset von `globalHist[i] = 0u` + `ExposureBuffer` (16B) Update (`deltaTime = 1.0` bei Frame 0).
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*AutoExposure*"`
- **Acceptance Criteria:** Bewegen eines `2x2` hellen Quads um 1 Pixel erzeugt keinen Belichtungssprung.

---

#### `[WGSL-04]` SSR Upgrade: Roughness-Aware Hi-Z Raymarch & Energy-Conserving Blend
- **Wave:** 3 | **Priority:** High | **Depends on:** `[WGSL-01]`
- **AI Profile:** `Tier 3 (Pro / Sonnet)` | **Effort:** `medium` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/shaders/tonemap.wgsl` (lines 196-278)
  - `src/gpu/shaders/hiz_downsample.wgsl` (neu)
  - `src/gpu/shaders/ssr.wgsl` (neu)
  - `src/gpu/PostProcessPass.*`
  - `src/gpu/PipelineRender.cpp`
- **Verified Defect:**
  14-Schritt-Linear-SSR ohne Roughness-Cutoff/Hi-Z bricht Energieerhaltung (`hdrColor += refl`).
- **Invariant:**
  Normal+Roughness MRT + Hi-Z Depth-Mip-Pyramide (`R32Float`) -> Hi-Z Raymarch mit Roughness-Jitter + Binary Refinement -> `mix(hdrColor, ssr.rgb, ssr.a * fresnel)`.
- **Exact Fix Recipe:**
  1. Zweites Color-Attachment (`RGBA8Unorm` o. `RGBA16F`: Normal + Roughness) am Opaque Pass + `hiz_downsample.wgsl`.
  2. Dediziertes `ssr.wgsl` mit `roughness > 0.55` Early-Out und 4-Schritt Binary Search; in `tonemap.wgsl` additiv durch energieerhaltendes `mix` ersetzen.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*Ssr*"`
- **Acceptance Criteria:** `roughness = 0.05` Boden spiegelt sauber; `roughness = 0.8` zeigt keine harten Mirror-Artefakte.

---

#### `[WGSL-05]` `pbr.wgsl` Conditional Sampling, Extension UVs & Uniform-Sharing
- **Wave:** 3 | **Priority:** High | **Depends on:** `[RHI-08]`, `[GPU-06]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/shaders/pbr.wgsl` (lines 634-636)
  - `src/gpu/shaders/common/uniforms.wgsl`
  - `src/gpu/shaders/common/rt_pass_uniforms.wgsl` (neu)
  - `src/gpu/shaders/rt_gbuffer.wgsl` (lines 3-15) + `rt_*.wgsl`
  - `scripts/compile_shaders_spirv.mjs`
- **Verified Defect:**
  Unbedingtes Sampling aller 8 Texturen in `pbr.wgsl:634-636`; Clearcoat/Transmission/Sheen teilen `uvBase`; `RtPassUniforms` 7x dupliziert; `SceneLightingMinUniforms` lokal in `rt_gbuffer.wgsl`; `binding_array` bricht Standard-WebGPU.
- **Invariant:**
  `textureSampleGrad` unter Flag-`if`s mit vorab berechneten `dpdx/dpdy`; eigene Extension-UV-Sets; exakt je 1 `uniforms.wgsl` und `rt_pass_uniforms.wgsl`; `*_bindless.wgsl` klar gated.
- **Exact Fix Recipe:**
  1. `uv0Ddx/dpdy` vor Branching berechnen + `textureSampleGrad` je optionaler Textur; `uvChannelMask` in `MaterialUniforms` (`Uniforms.hpp` + `uniforms.wgsl` + `static_assert`).
  2. `common/rt_pass_uniforms.wgsl` auslagern und in `rt_*.wgsl` inkludieren; `rt_gbuffer.wgsl` auf `common/uniforms.wgsl` umstellen.
- **Verification Command:**
  `python3 scripts/check_layering.py && ./build/tests/bgl_unit_tests --gtest_filter="*WgslCompilation*:*UniformLayouts*"`
- **Acceptance Criteria:** Alle Shader kompilieren mit Validation = ON; `MaterialUniforms` ABI `static_assert` grün.

---

#### `[WGSL-06]` `mipgen.wgsl` NPOT 3x3 Polyphase-Filter & Normal-Map Renormalization
- **Wave:** 3 | **Priority:** High | **Depends on:** `[RHI-08]`
- **AI Profile:** `Tier 1 (Flash-Lite / Mini)` | **Effort:** `minimal` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/shaders/mipgen.wgsl` (lines 11-34)
  - `src/gpu/PipelineEffects.cpp`
- **Verified Defect:**
  `mipgen.wgsl:11-34` verwirft bei ungeraden (NPOT) Maßen den rechten/unteren Randpixelstreifen.
- **Invariant:**
  Ungerade Achsen nutzen 3x3 gewichtete Polyphase-Taps (`w0 + w1 + w2 == 1.0`); `@id(0) override kIsNormalMap: bool = false;` renormalisiert Normals.
- **Exact Fix Recipe:**
  1. In `mipgen.wgsl`: `(srcSize.x & 1u) != 0u` -> 3 Taps mit Polyphase-Gewichten `dstSize.x - dst.x`, `dstSize.x`, `dst.x + 1` geteilt durch `srcSize.x` (Guard `srcSize == 1`).
  2. Bei `kIsNormalMap`: `[0,1] -> [-1,1]`, mitteln, `normalize()`, zurück nach `[0,1]`.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*NpotMip*"`
- **Acceptance Criteria:** `3x3` Textur mit Pixel `(2,2) = (1,1,1)` ergibt im Mip `1` (`1x1`) Wert `> 0.0`.

---

#### `[WGSL-07]` `rt_denoise*.wgsl` Linear-Depth Weights, Scaled Triangle `det` & `@invariant` ClipPos
- **Wave:** 3 | **Priority:** High | **Depends on:** `[WGSL-05]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/shaders/rt_denoise.wgsl` (lines 119, 166)
  - `src/gpu/shaders/rt_denoise_hdr.wgsl` (line 131)
  - `src/gpu/shaders/common/rt_traversal.wgsl`
  - `src/gpu/shaders/pbr.wgsl`, `shadow.wgsl`, `wireframe.wgsl`, `outline.wgsl`
- **Verified Defect:**
  NDC-Depth-Stopping `exp(-abs(dz) * 450)` bricht im Nah-/Fernbereich; `det < 1e-8` schneidet winzige Meshes ab; fehlendes `@invariant` auf `@builtin(position)`.
- **Invariant:**
  Bilateral-Filter nutzt relative View-Space Linear Depth (`invProj` rekonstruiert); `rt_traversal.wgsl` `EPSILON = 1e-11`; Vertex-Outputs tragen `@invariant`.
- **Exact Fix Recipe:**
  1. Linearisiere Depth in `rt_denoise*.wgsl` per `invProj` (`linZ = -pos.z / pos.w`), `relDz = abs(linCenter - linSample) / max(linCenter, 1e-3)`.
  2. Setze `det` Schwelle auf `1e-11`; ergänze `@invariant @builtin(position)`.
- **Verification Command:**
  `python3 scripts/check_layering.py && ./build/tests/bgl_unit_tests --gtest_filter="*RtDenoise*:*WgslCompilation*"`
- **Acceptance Criteria:** Edge-Test bei `z = 1m` und `z = 100m` erhält identisch scharfe Kanten.

---

### Wave 4 — Readability, Code Cleanliness & Modularity Refactoring

---

#### `[CLEAN-01]` Zentraler `SceneTraversal` Helper (Eliminiert 10x dupliziertes DFS + Heap `unordered_set`)
- **Wave:** 4 | **Priority:** High | **Depends on:** None
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/scene/SceneTraversal.hpp` (neu)
  - `src/gpu/PipelineHelpers.hpp`, `PipelineEffects.cpp`, `PipelineRender.cpp` (2x), `PipelineScene.cpp`, `ShadowPass.cpp`, `AabbRenderer.cpp`, `GpuCuller.cpp`, `RayTracingPass.cpp`, `RayTracingSceneBvh.cpp`
- **Verified Defect:**
  10 identische DFS-Schleifen allozieren jeden Frame ein `std::unordered_set<const SceneNode*>`.
- **Invariant:**
  Eine einzige iterative `bgl::scene::TraverseSceneNodes(scene, visitor, scratchVisited)` in `src/scene/SceneTraversal.hpp` mit O(1)-Vector-Visited-Markierung.
- **Exact Fix Recipe:**
  1. Implementiere `TraverseSceneNodes` mit explizitem `std::vector<uint32_t>` Stack + `std::vector<uint8_t>` Visited-Buffer + optionalem `bool`-Rückgabewert für Subtree-Pruning.
  2. Ersetze alle 10 DFS-Stellen und lösche die lokalen `visitedNodes`-Sets.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ctest --test-dir build --output-on-failure -E BrowserE2ETest`
- **Acceptance Criteria:** `grep -rn "visitedNodes" src/gpu/` liefert 0 Treffer; Zyklus-Graph-Test terminiert sauber.

---

#### `[CLEAN-02]` Einheitlicher `DrawBatchEncoder` & Instance-Packing Helper (Eliminiert 4x Draw-Loop)
- **Wave:** 4 | **Priority:** High | **Depends on:** `[CLEAN-01]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/DrawHelpers.hpp`
  - `src/gpu/PipelineRender.cpp`, `ShadowPass.cpp`, `PipelineEffects.cpp`, `RayTracingPass.cpp`
- **Verified Defect:**
  Instance-Batching & Primitive-Bind+Draw-Schleifen sind 4-fach kopiert.
- **Invariant:**
  `PackInstanceBatches` + `BindAndDrawPrimitive(pass, mesh, instanceCount, firstInstance, fullAttributes)` dienen einheitlich allen 4 Passes.
- **Exact Fix Recipe:**
  1. Extrahiere gemeinsame Batch-/Bind-Logik in `DrawHelpers.hpp`.
  2. Ersetze die 4 Kopien sukzessive mit Test-Lauf nach jedem File.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build --target bgl_unit_tests && ctest --test-dir build --output-on-failure -E BrowserE2ETest`
- **Acceptance Criteria:** Alle Render-, Shadow- und Outline-Tests grün; non-indexed und indexed Meshes nutzen selben Helper.

---

#### `[CLEAN-03]` Dekomposition des God-Objects `PipelineManager` (`Pipeline.hpp`, 842 Zeilen)
- **Wave:** 4 | **Priority:** High | **Depends on:** `[GPU-02]`, `[CLEAN-01]`, `[CLEAN-02]`
- **AI Profile:** `Tier 3 (Pro / Sonnet)` | **Effort:** `medium` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/Pipeline.hpp`, `Pipeline.cpp`, `PipelineRender.cpp`, `PipelineScene.cpp`, `PipelineEffects.cpp`, `PipelineIBL.cpp`
  - Neu: `src/gpu/MaterialLibrary.hpp/.cpp`, `IblBaker.hpp/.cpp`, `SelectionOutlinePass.hpp/.cpp`
  - `CMakeLists.txt`
- **Verified Defect:**
  `PipelineManager` bündelt ~75 Member und ~80+ Methoden in einer 842-Zeilen-God-Class.
- **Invariant:**
  `PipelineManager` (< 300 Zeilen) orchestriert die komponierten Submodule `MaterialLibrary`, `IblBaker`, `SelectionOutlinePass`, `ShadowPass`, `PostProcessPass`.
- **Exact Fix Recipe:**
  1. Schrittweise auslagern (nach jedem Sub-Modul kompilieren + testen!): erst `IblBaker`, dann `SelectionOutlinePass`, dann `MaterialLibrary`.
  2. Exakte `Shutdown()`-Reihenfolge beibehalten und neue `.cpp` in `CMakeLists.txt` (`bgl_gpu`) registrieren.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build && ctest --test-dir build --output-on-failure -E BrowserE2ETest`
- **Acceptance Criteria:** `wc -l src/gpu/Pipeline.hpp` `< 320`; `ctest` vollständig grün.

---

#### `[CLEAN-04]` Modernes C++23 API-Cleanup (`string_view`, `Result<void>`, Zero `const_cast`, `validateScope`)
- **Wave:** 4 | **Priority:** Medium | **Depends on:** None
- **AI Profile:** `Tier 1 (Flash-Lite / Mini)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/PostProcessPass.hpp` / `.cpp` (`GetColorGradingPresetName`)
  - `src/gpu/SpriteRenderer.cpp`, `AabbRenderer.cpp`, `GpuCuller.cpp`, `GpuRayPicker.cpp`
  - Alle `const_cast` Stellen in `src/gpu/`
- **Verified Defect:**
  `const char*` Getter, `const_cast<SceneNode*>`, inkonsistentes `validateScope` und stille `void`/`bool`-Init-Fehler in GPU-Renderern.
- **Invariant:**
  Null `const_cast` in `src/gpu/`; alle Name-Getter liefern `std::string_view`; GPU-Inits liefern `bgl::core::Result<void>`.
- **Exact Fix Recipe:**
  1. `GetColorGradingPresetName` -> `std::string_view` (+ Callsites in `apps/viewer/` prüfen).
  2. `const_cast` durch GPU-Frame-State-Vektoren ersetzen.
  3. `Initialize` in `SpriteRenderer`/`AabbRenderer`/`GpuCuller`/`GpuRayPicker` auf `bgl::core::Result<void>` umstellen.
- **Verification Command:**
  `! grep -rn "const_cast" src/gpu/ && python3 scripts/check_layering.py && cmake --build build`
- **Acceptance Criteria:** 0 `const_cast` in `src/gpu/`, warnungsfreier Build unter `-Wall -Wextra`.

---

#### `[CLEAN-05]` Async Pipeline Creation (`CreateRenderPipelineAsync`) & Typsicherer Variant-Key
- **Wave:** 4 | **Priority:** Medium | **Depends on:** `[RHI-04]`, `[RHI-08]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/rhi/Device.hpp`, `src/rhi/Backend.hpp`
  - `src/rhi/webgpu/WebGpuPipelines.cpp`
  - `src/gpu/PipelineHelpers.hpp`, `Pipeline.cpp`
- **Verified Defect:**
  Alle Pipelines blockieren den Main-Thread; Pipeline-Keys sind unübersichtlich.
- **Invariant:**
  `Device::CreateRenderPipelineAsync` nutzt `wgpuDeviceCreateRenderPipelineAsync` (Vulkan Default-Fallback synchron); `MaterialPipelineKey` ist kompakt und `operator== = default`.
- **Exact Fix Recipe:**
  1. Virtuelle Default-Methode in `IDeviceBackend` + Wrapper in `Device.hpp`.
  2. `WebGpuPipelines.cpp` mit `shared_ptr` Callback-Context implementieren.
  3. `struct MaterialPipelineKey` + `std::hash<MaterialPipelineKey>` in `PipelineHelpers.hpp`.
- **Verification Command:**
  `python3 scripts/check_layering.py && ./build/tests/bgl_unit_tests --gtest_filter="*CreateRenderPipelineAsync*"`
- **Acceptance Criteria:** Callback liefert gültiges `UniqueRenderPipeline` nach `Poll()`.

---

### Wave 5 — AAA Rendering Features & Browser WebGPU / WASM Unification

---

#### `[FEAT-01]` `GpuCuller` + `DrawIndexedIndirect` Verdrahtung (GPU Frustum + 2-Pass Hi-Z Occlusion Culling)
- **Wave:** 5 | **Priority:** High | **Depends on:** `[RHI-07]`, `[GPU-03]`, `[WGSL-04]`
- **AI Profile:** `Tier 3 (Pro / Sonnet)` | **Effort:** `medium` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/GpuCuller.hpp`, `src/gpu/GpuCuller.cpp`, `src/gpu/shaders/gpu_cull.wgsl`, `src/gpu/PipelineRender.cpp`
- **Verified Defect:**
  `GpuCuller` ist nicht an `DrawIndexedIndirect` im Haupt-Renderpfad verdrahtet.
- **Invariant:**
  `gpu_cull.wgsl` schreibt `DrawIndexedIndirectArgs` (`baseVertex: i32`!) in `Storage | Indirect`-Buffer; `PipelineRender` nutzt `encoder.DrawIndexedIndirect`.
- **Exact Fix Recipe:**
  1. `gpu_cull.wgsl` schreibt 20-Byte `DrawIndexedIndirectArgs` (`instanceCount = visible ? batchInstances : 0`) + optionalen Hi-Z-Test.
  2. `GpuCuller` Dispatch läuft vor `BeginRenderPass` im selben `CommandEncoder`.
- **Verification Command:**
  `python3 scripts/check_layering.py && ./build/tests/bgl_unit_tests --gtest_filter="*GpuCulling*"`
- **Acceptance Criteria:** Box hinter Kamera erhält `instanceCount == 0`; Pixel-Readback rendert nur sichtbare Box.

---

#### `[FEAT-02]` `GpuRayPicker` Async Non-Blocking Pick Result
- **Wave:** 5 | **Priority:** Medium | **Depends on:** `[RHI-03]`, `[GPU-03]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/GpuRayPicker.hpp`, `src/gpu/GpuRayPicker.cpp`, `src/gpu/shaders/gpu_ray_pick.wgsl`
- **Verified Defect:**
  `GpuRayPicker` nutzt keine doppel-gepufferten non-blocking `MapReadAsync`-Slots.
- **Invariant:**
  `RequestPick` nutzt 2 rotierende `CopyDst | MapRead` Staging-Buffer + `MapReadAsync` ohne Main-Thread-Stall.
- **Exact Fix Recipe:**
  1. Trenne Ergebnis-SSBO (`Storage | CopySrc`, 16B) von 2 Staging-Slots (`inFlight` Flag).
  2. Liefere Hit via `MapReadAsync` Callback im `PollEvents`-Zyklus.
- **Verification Command:**
  `python3 scripts/check_layering.py && ./build/tests/bgl_unit_tests --gtest_filter="*GpuRayPicker*"`
- **Acceptance Criteria:** Ray auf Dreieck bei `(0,0,-2)` liefert asynchron `hit == true, distance ~= 2.0f`.

---

#### `[FEAT-03]` 4-Cascade Shadow Maps (Texel-Snapped CSM) + PCF Filter Upgrade
- **Wave:** 5 | **Priority:** High | **Depends on:** `[WGSL-05]`, `[CLEAN-02]`
- **AI Profile:** `Tier 3 (Pro / Sonnet)` | **Effort:** `medium` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/ShadowPass.hpp`, `src/gpu/ShadowPass.cpp`, `src/gpu/Uniforms.hpp`, `src/gpu/shaders/common/uniforms.wgsl`, `src/gpu/shaders/shadow.wgsl`, `src/gpu/shaders/pbr.wgsl`
- **Verified Defect:**
  Einzelne statische Directional-Shadow-Map ohne Kaskaden und Texel-Snapping (Schatten-Shimmering).
- **Invariant:**
  4-Layer `2DArray` Shadow-Map, Practical Split (`lambda = 0.75`), Light-Space Texel-Snapping, 10% Cascade-Blend, 16-Tap Rotated Poisson PCF via `textureSampleCompareLevel`.
- **Exact Fix Recipe:**
  1. `ShadowPass` erstellt `arrayLayerCount = 4` + je Layer `TextureView` + 1 `D2Array`-View.
  2. `Uniforms.hpp` + `common/uniforms.wgsl` um `shadowCascadeMatrices[4]`, `shadowCascadeSplits`, `shadowTexelSize` erweitern.
- **Verification Command:**
  `python3 scripts/check_layering.py && ./build/tests/bgl_unit_tests --gtest_filter="*Shadow*:*UniformLayouts*"`
- **Acceptance Criteria:** Sub-Texel Kamera-Shift erzeugt kein Kanten-Flimmern; Objekte bei `z=2m` und `z=80m` scharf beschattet.

---

#### `[FEAT-04]` Temporal Anti-Aliasing (TAA) + Motion Vector Buffer
- **Wave:** 5 | **Priority:** High | **Depends on:** `[WGSL-02]`, `[WGSL-04]`
- **AI Profile:** `Tier 3 (Pro / Sonnet)` | **Effort:** `medium` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/PostProcessPass.*`, `src/gpu/Pipeline.cpp`, `PipelineRender.cpp`, `src/gpu/shaders/pbr.wgsl`, `src/gpu/shaders/taa.wgsl` (neu)
- **Verified Defect:**
  Kein TAA -> Specular-/Subpixel-Aliasing und Jitter-Noise bei Bewegung.
- **Invariant:**
  Halton(2,3) Subpixel-Jitter, `RG16Float` unjittered Motion Vectors (`prevClip - currClip`), `taa.wgsl` mit 3x3 Velocity-Dilation, Catmull-Rom History, YCoCg Variance-Clipping & Tonemap-Luma-Weighting.
- **Exact Fix Recipe:**
  1. `prevViewProj` + `prevModelMatrix` in Uniforms; Velocity-Output (`RG16Float`).
  2. `taa.wgsl` Ping-Pong History + Reset bei Resize/Camera-Cut.
- **Verification Command:**
  `python3 scripts/check_layering.py && ./build/tests/bgl_unit_tests --gtest_filter="*Taa*"`
- **Acceptance Criteria:** Temporale Frame-zu-Frame-Varianz auf Checkerboard bei Subpixel-Bewegung sinkt messbar.

---

#### `[FEAT-05]` GPU Compute Clustered Forward+ Lighting (128+ Punkt-/Spot-Lights)
- **Wave:** 5 | **Priority:** Medium | **Depends on:** `[WGSL-05]`
- **AI Profile:** `Tier 3 (Pro / Sonnet)` | **Effort:** `medium` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/ClusteredLighting.hpp/.cpp` (neu), `src/gpu/shaders/cluster_build.wgsl` (neu), `cluster_cull.wgsl` (neu), `pbr.wgsl`, `Uniforms.hpp`
- **Verified Defect:**
  `SceneLightingUniforms` ist hart auf 16 Lights begrenzt (`O(pixels * lights)`).
- **Invariant:**
  `16x9x24` View-Space Froxel-Cluster-Grid + `ReadOnly` Storage-Buffer für 256+ Lights.
- **Exact Fix Recipe:**
  1. `cluster_build.wgsl` (bei Proj/Resize) + `cluster_cull.wgsl` (pro Frame nach `ClearBuffer` auf `globalIndexCount`).
  2. `pbr.wgsl` loopt nur über `cluster.count`.
- **Verification Command:**
  `python3 scripts/check_layering.py && ./build/tests/bgl_unit_tests --gtest_filter="*Clustered*"`
- **Acceptance Criteria:** Szene mit 64 Point Lights beleuchtet mit allen 64 Lichtern korrekt.

---

#### `[FEAT-06]` GPU Compute Skinning & Morph-Target Pre-Pass
- **Wave:** 5 | **Priority:** Medium | **Depends on:** `[RHI-07]`, `[GPU-07]`
- **AI Profile:** `Tier 3 (Pro / Sonnet)` | **Effort:** `medium` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/shaders/skin_morph.wgsl` (neu), `src/gpu/SkinningPass.hpp/.cpp` (neu), `pbr.wgsl`, `shadow.wgsl`, `RayTracingSceneBvh.cpp`
- **Verified Defect:**
  Skinning/Morphing wird bis zu 7x pro Frame im Vertex-Shader wiederholt; RT nutzt Rest-Pose.
- **Invariant:**
  Einmaliges Compute-Skinning mit `cofactor3x3(M)` für Normals/Tangents in `deformedVertices` (`Vertex | Storage | CopySrc`); Raster + RT teilen denselben Stream.
- **Exact Fix Recipe:**
  1. `skin_morph.wgsl` schreibt deformierte Vertices; `Tangent.w` bleibt unverändert.
  2. `PipelineRender`, `ShadowPass` und `RayTracingScene` lesen `deformedVertices`.
- **Verification Command:**
  `python3 scripts/check_layering.py && ./build/tests/bgl_unit_tests --gtest_filter="*Skinning*"`
- **Acceptance Criteria:** Non-uniform skaliertes `(1,3,1)` Mesh hat senkrechte Normale & konsistente Shadow/Main/RT-Silhouetten.

---

#### `[FEAT-07]` Browser WebGPU Renderer (`web/js/renderer.js` & `shaders.js`) Reliability & PBR Fixes
- **Wave:** 5 | **Priority:** High | **Depends on:** None
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `medium` | **Temperature:** `0.0`
- **Target Files:**
  - `web/js/renderer.js`, `web/js/shaders.js`, `web/js/renderer/{textures.js,mipgen.js,resources.js,draw.js}` (neu), `web/app.js`
- **Verified Defect:**
  2.405L Monolith; `device.lost`-Race; `clearResources()` stoppt RAF/unconfigure nicht; per-Frame DOM-Layout-Read; `rgba8unorm` statt `srgb`; Normal-Mips unrenormalisiert; kein Transparent-Sort; Offset-0 UBO-Write pro Draw; kaputtes `toggleBBox()`.
- **Invariant:**
  Modulare ES-Module, `rgba8unorm-srgb` für Albedo/Emissive, Normal-Mip-Renormalisierung, Back-to-Front Transparent-Sort, Dynamic-Uniform-Ring, `ResizeObserver`, sauberes `clearResources()` + `device.lost`-Recovery.
- **Exact Fix Recipe:**
  1. `renderer.js` in ES-Module aufteilen (alte Exports für Tests kompatibel halten).
  2. `ResizeObserver` + `unconfigure()` + `_initToken` + `_loadGeneration`-Checks + `perDrawRingBuffer` + `.bin` URI Fetch + `toggleBBox()`.
- **Verification Command:**
  `node tests/test_webgpu_path.js && node tests/test_web_unit.js`
- **Acceptance Criteria:** Alle JS-Unit-Tests & Recorder-Assertions grün; keine Offset-0-Clobbers.

---

#### `[FEAT-08]` CMake `EMSCRIPTEN` (`emdawnwebgpu`) & WASM C++-RHI Unification
- **Wave:** 5 | **Priority:** Medium | **Depends on:** `[RHI-05]`
- **AI Profile:** `Tier 3 (Pro / Sonnet)` | **Effort:** `medium` | **Temperature:** `0.0`
- **Target Files:**
  - `CMakeLists.txt`, `src/wasm/wasm_bridge.cpp`, `apps/viewer/WebExports.cpp`, `src/rhi/webgpu/WebGpuBackend.cpp`
- **Verified Defect:**
  `EMSCRIPTEN`-Pfad in `CMakeLists.txt` linkt Vulkan-Sources; `WebGpuBackend.cpp` blockt `BGL_PLATFORM_WASM`; `wasm_bridge.cpp` ist ein isolierter Stub.
- **Invariant:**
  `if(EMSCRIPTEN)` baut `bgl_rhi` (nur `WebGpu*`) + `bgl_viewer_wasm` gegen `emdawnwebgpu` ohne Main-Thread-Busy-Wait.
- **Exact Fix Recipe:**
  1. `BGL_RHI_VULKAN_SOURCES` hinter `if(NOT EMSCRIPTEN)`; `bgl_viewer_wasm` Target anlegen.
  2. `#elif defined(BGL_PLATFORM_WASM)` Surface via `WGPUSurfaceSourceCanvasHTMLSelector` + Async-Init ohne Busy-Spin.
- **Verification Command:**
  `emcmake cmake -B build_wasm && cmake --build build_wasm --target bgl_viewer_wasm`
- **Acceptance Criteria:** WASM-Target linkt sauber ohne fehlende Symbole.

---

### Wave 6 — AAA Testing & CI Hardening

---

#### `[TEST-01]` Echter GPU-Golden-Image Visual Regression & Vulkan-vs-WebGPU Parity Test
- **Wave:** 6 | **Priority:** Critical | **Depends on:** `[RHI-02]`, `[RHI-03]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `tests/test_golden_image.cpp` (lines 58-92), `tests/helpers/GpuReadbackTestHelper.hpp` (neu)
- **Verified Defect:**
  `test_golden_image.cpp` ist eine reine CPU-Loop-Checksum (`0xabff3006d207d800ULL`) ohne GPU.
- **Invariant:**
  Headless `WebGpu` Device (Validation = ON) rendert echte Geometrie -> `CopyTextureToBuffer` -> `ReadBufferSync` -> ent-paddetes RGBA8 -> PSNR ≥ 38 dB / MAE ≤ 2 LSB + Vulkan-Parity (MAE ≤ 3/255).
- **Exact Fix Recipe:**
  1. `GpuReadbackTestHelper.hpp` mit `AlignUp256`-Entpadding und `ComputeMaeAndPsnr`.
  2. CPU-Loop in `test_golden_image.cpp` komplett durch echte GPU-Render-Readbacks ersetzen.
- **Verification Command:**
  `cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*GoldenImage*"`
- **Acceptance Criteria:** Clear-Color-Änderung um 0.1 lässt Test sofort fehlschlagen.

---

#### `[TEST-02]` Vollständige WGSL-Kompilations-Matrix (`Validation = ON` + Negative Tests)
- **Wave:** 6 | **Priority:** Critical | **Depends on:** `[RHI-04]`, `[GPU-08]`
- **AI Profile:** `Tier 1 (Flash-Lite / Mini)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `tests/test_wgsl_compilation.cpp` (neu), `CMakeLists.txt`
- **Verified Defect:**
  Nur 21/38 Shader werden per Substring-Suche geprüft; echte Naga/WebGPU-Compilation fehlt komplett.
- **Invariant:**
  Alle Nicht-`common/` `.wgsl` unter `src/gpu/shaders/` + `src/ui/shaders/ui.wgsl` kompilieren über `ShaderManager` + `CreateShader` mit `enableValidation = true`; defektes WGSL wird deterministisch abgelehnt.
- **Exact Fix Recipe:**
  1. Iteriere über alle `.wgsl` via `BGL_SOURCE_DIR`; `*_bindless.wgsl` per Capability-Check.
  2. Negativ-Test mit Syntax-/Typfehler.
- **Verification Command:**
  `cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*WgslCompilation*"`
- **Acceptance Criteria:** 100% der WGSL-Shader bestehen; eingebauter Tippfehler in beliebiger `.wgsl` macht Test rot.

---

#### `[TEST-03]` `test_rhi.cpp` AAA Expansion (`RuntimeAutoSelection` Fix + Feature-Coverage)
- **Wave:** 6 | **Priority:** Critical | **Depends on:** `[RHI-01]`..`[RHI-08]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `tests/test_rhi.cpp` (lines 1-428, insb. 404-428)
- **Verified Defect:**
  `RuntimeAutoSelectionAndEnvOverride` passt still bei Fehler; Render-Draws, Dynamic-Offsets, MSAA-Resolve, Timestamps fehlen.
- **Invariant:**
  Alle Core-RHI-Tests laufen mit `Validation = ON` und `0` Skips; `RuntimeAutoSelectionAndEnvOverride` asserted hart.
- **Exact Fix Recipe:**
  1. Entferne stumme Fehler-Toleranz in `RuntimeAutoSelectionAndEnvOverride`.
  2. Ergänze `WebGpuIndexedRenderPassReadback`, `WebGpuDynamicUniformOffsetBinding`, `WebGpuMsaa4xResolveTo1x`, `WebGpuTimestampQueryResolution`.
- **Verification Command:**
  `cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*Rhi*"`
- **Acceptance Criteria:** 0 Skips bei Core-Tests, 0 WebGPU Validation Errors.

---

#### `[TEST-04]` `test_rendering_features.cpp` Split & GPU-Readback statt CPU-Lambdas
- **Wave:** 6 | **Priority:** High | **Depends on:** `[TEST-01]`, `[GPU-01]`..`[GPU-06]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `medium` | **Temperature:** `0.0`
- **Target Files:**
  - `tests/test_rendering_features.cpp` -> Split in `test_gpu_culling_and_picking.cpp`, `test_pbr_and_postprocess.cpp`, `test_uniform_layouts.cpp`, `CMakeLists.txt`
- **Verified Defect:**
  2.571-Zeilen-Monolith mit 41/43 CPU-Tests und `enableValidation = false`.
- **Invariant:**
  Null `enableValidation = false`; ABI-Checks in `test_uniform_layouts.cpp`; Feature-Tests führen echte GPU-Passes + Readbacks aus.
- **Exact Fix Recipe:**
  1. Datei sauber in 3 fokussierte Test-Dateien aufteilen.
  2. CPU-Shader-Simulationen durch echte `ShaderManager` + GPU-Readbacks ersetzen.
- **Verification Command:**
  `cmake --build build --target bgl_unit_tests && ctest --test-dir build -R "UniformLayouts|GpuCulling|PbrAndPostProcess" --output-on-failure`
- **Acceptance Criteria:** Alle 3 Suiten grün unter Validation = ON.

---

#### `[TEST-05]` UI, Text & Sprite WebGPU Explicit Backend Coverage
- **Wave:** 6 | **Priority:** High | **Depends on:** `[RHI-02]`, `[WGSL-02]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `tests/test_text_rendering.cpp` (line 1370), `tests/test_sprites.cpp`
- **Verified Defect:**
  `test_text_rendering.cpp` hardcodiert Vulkan; `test_sprites.cpp` nutzt `Auto` (Vulkan auf Linux).
- **Invariant:**
  `TestWithParam<BackendType>` mit verpflichtendem `BackendType::WebGpu` + Pixel-Readback für Glyphen und NPOT-Sprites (`37x19`).
- **Verification Command:**
  `./build/tests/bgl_unit_tests --gtest_filter="*WebGpu*:*Sprite*:*Text*"`
- **Acceptance Criteria:** WebGPU-Instanzen von Text- und Sprite-Tests laufen ohne Skip und prüfen gerenderte Pixel.

---

#### `[TEST-06]` RayTracing WebGPU GPU-vs-CPU Parity & Bindless Matrix
- **Wave:** 6 | **Priority:** High | **Depends on:** `[GPU-07]`, `[WGSL-07]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `tests/test_ray_tracing.cpp`
- **Verified Defect:**
  Hardcodiert `useBindless = false` und vergleicht nie RT-Pixel mit `TraceRayCpu`.
- **Invariant:**
  GPU `rt_shadows`/`rt_gbuffer` Readback stimmt innerhalb Toleranz mit `TraceRayCpu` überein; Bindless getestet wenn `supportsBindlessTextures`.
- **Verification Command:**
  `./build/tests/bgl_unit_tests --gtest_filter="*RayTracing*"`
- **Acceptance Criteria:** Shadow-Blocker-Verschiebung verändert Readback deterministisch.

---

#### `[TEST-07]` `test_webgpu_path.js` & `test_web_unit.js` Echte Assertions statt Regex-Mocking
- **Wave:** 6 | **Priority:** Medium | **Depends on:** `[FEAT-07]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `tests/test_webgpu_path.js`, `tests/test_web_unit.js`
- **Verified Defect:**
  Prüft nur Regex auf Shader-Strings.
- **Invariant:**
  Mock-Recorder verifiziert `wroteOffsets` (`[0]`, `[256]`), `rgba8unorm-srgb` vs `rgba8unorm`, absteigenden Transparent-Sort und `clearResources() -> unconfigure()`.
- **Verification Command:**
  `node tests/test_webgpu_path.js && node tests/test_web_unit.js`
- **Acceptance Criteria:** Falsche Sort-Richtung bricht den Test sofort.

---

#### `[TEST-08]` CI Pipeline & `run_ci_locally.sh` Hardening
- **Wave:** 6 | **Priority:** Critical | **Depends on:** `[TEST-01]`, `[TEST-02]`, `[TEST-03]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `.github/workflows/ci.yml`, `scripts/run_ci_locally.sh`, `tests/test_browsers_e2e.py`
- **Verified Defect:**
  `run_ci_locally.sh` testet JS vor WASM-Rebuild; `ci.yml` führt nie `--backend webgpu --headless`, `compile_shaders_spirv.mjs` oder E2E-Pixel-Checks aus.
- **Invariant:**
  Build vor Test in `run_ci_locally.sh`; CI installiert `mesa-vulkan-drivers`, prüft `check_layering.py`, `compile_shaders_spirv.mjs`, `BGL_RHI_BACKEND=webgpu ctest` + Playwright E2E `--require-browser` mit Pixel-Check.
- **Verification Command:**
  `bash scripts/run_ci_locally.sh`
- **Acceptance Criteria:** Kaputte WGSL-Datei oder fehlgeschlagener WebGPU-Headless-Test lässt CI deterministisch rot werden.

---

#### `[TEST-09]` GPU Resource Leak, Handle-Generation & Frame-Churn Stress Test
- **Wave:** 6 | **Priority:** Medium | **Depends on:** `[RHI-03]`, `[GPU-05]`
- **AI Profile:** `Tier 1 (Flash-Lite / Mini)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `tests/test_resource_churn.cpp` (neu), `CMakeLists.txt`
- **Verified Defect:**
  Kein automatisierter 200-Frame-Churn-/Handle-Generation-Test unter ASan.
- **Invariant:**
  200 Zyklen Create/Write/Resize/Destroy + Stale-Handle-Zugriff: `0` Leaks, `0` UAF, `GetUncapturedErrorCount() == 0`.
- **Verification Command:**
  `./build/tests/bgl_unit_tests --gtest_filter="*ResourceChurn*"`
- **Acceptance Criteria:** ASan + UBSan melden 0 Leaks und 0 Errors.

---

### Wave 7 — API-Vereinfachung, Testbarkeit, Modularität & Dokumentation

---

#### `[API-01]` Beseitigung der `gpu::BufferHandle` vs `rhi::BufferHandle` Namens-Kollision (`src/gpu/Handle.hpp`)
- **Wave:** 7 | **Priority:** High | **Depends on:** None
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/Handle.hpp` (lines 1-80)
  - `src/gpu/*.hpp`, `src/gpu/*.cpp` (Nutzung von `bgl::gpu::BufferHandle` etc.)
- **Verified Defect:**
  `src/gpu/Handle.hpp:66-76` definiert `bgl::gpu::BufferHandle = rhi::UniqueBuffer` (owning RAII!), während `bgl::rhi::BufferHandle` (`src/rhi/Handles.hpp:72`) ein non-owning 64-Bit-Value-Handle ist — zwei gegensätzliche Ownership-Semantiken mit **exakt demselben Namen**. Außerdem enthält `src/gpu/Handle.hpp:20-64` ein generisches `Handle<T, Deleter>` Template neben `rhi::Unique<H>`.
- **Invariant:**
  In `bgl::gpu` heißen besitzende Handles eindeutig `OwnedBuffer`, `OwnedTexture`, `OwnedTextureView`, `OwnedSampler`, `OwnedBindGroup`, `OwnedBindGroupLayout`, `OwnedPipelineLayout`, `OwnedRenderPipeline`, `OwnedComputePipeline`, `OwnedShader`, `OwnedQuerySet` (oder direkt `rhi::Unique*`), und `rhi::*Handle` bezeichnet überall konsistent nur non-owning 64-Bit-Handles.
- **Exact Fix Recipe:**
  1. Führe `Owned*`-Aliase in `src/gpu/Handle.hpp` ein (und entferne ungenutztes `gpu::Handle<T, Deleter>` nach `grep`-Check).
  2. Ersetze die `BufferHandle`/`TextureHandle`/etc.-Member in `src/gpu/*.hpp` mechanisch durch `rhi::UniqueBuffer` / `OwnedBuffer` (und non-owning Parameter bleiben explizit `rhi::BufferHandle`).
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build && ctest --test-dir build --output-on-failure -E BrowserE2ETest`
- **Acceptance Criteria:** Keine doppelten `BufferHandle`/`TextureHandle`-Typnamen in `bgl::gpu` vs `bgl::rhi`; Build & Tests grün.

---

#### `[API-02]` Reduktion der 12-Parameter-Render-Signaturen auf `RenderViewParams` (`src/gpu/Pipeline.hpp`)
- **Wave:** 7 | **Priority:** High | **Depends on:** `[CLEAN-03]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/Pipeline.hpp` (lines 125-190)
  - `src/gpu/PipelineRender.cpp`, `src/gpu/PostProcessPass.*`, `src/gpu/RayTracingPass.*`, `src/engine/EngineCore.cpp`
- **Verified Defect:**
  `RenderScene`, `RenderOpaqueScene`, `PreparePostProcessPass` und `RenderRayTracingPrePass` nehmen 10–12 positionale Parameter entgegen (`viewProj`, `cameraPos`, `wireframe`, `spatialIndex`, `viewMatrix`, `projMatrix`, `viewportW`, `viewportH`, `zNear`, `zFar`) — `viewProj` wird redundant neben `viewMatrix` & `projMatrix` mitgeschleppt.
- **Invariant:**
  Ein einziger `struct FrameViewParams` (`viewMatrix`, `projMatrix`, `prevViewProj`, `cameraPos`, `viewportWidth`, `viewportHeight`, `zNear`, `zFar`, `deltaTime`, `elapsedTime`, mit Helper `ViewProj() const noexcept { return projMatrix * viewMatrix; }`) + `struct ScenePassOptions { bool wireframe{false}; const scene::Quadtree* spatialIndex{nullptr}; }` ersetzt alle 10–12-Param-Signaturen.
- **Exact Fix Recipe:**
  1. Definiere `FrameViewParams` & `ScenePassOptions` mit Doxygen-Kommentaren in `src/gpu/Uniforms.hpp` (oder `src/gpu/RenderParams.hpp`).
  2. Stelle `RenderOpaqueScene`, `RenderScene`, `PreparePostProcessPass`, `RenderTonemapPass`, `RenderRayTracingPrePass` auf `(pass/encoder, scene, view, options)` um und passe Aufrufe in `EngineCore.cpp` an.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build && ctest --test-dir build --output-on-failure -E BrowserE2ETest`
- **Acceptance Criteria:** Keine Methode in `Pipeline.hpp` hat > 5 Parameter.

---

#### `[API-03]` Vereinfachung von `gpu::Context` (`FrameScope` RAII-Guard & Capability-Cleanup)
- **Wave:** 7 | **Priority:** Medium | **Depends on:** `[GPU-04]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/gpu/Context.hpp` (lines 69-125), `src/gpu/Context.cpp`, `src/engine/EngineCore.cpp`
- **Verified Defect:**
  `Context.hpp:69-87` dupliziert 9 `Supports*()`/`GetMax*()`-Forwarder auf `device_.Capabilities()`, und die Frame-Zeremonie (`PrepareFrame` -> `BeginFrame` -> `SnapshotOpaqueToCopy` -> `OpenTransparentPass` -> `DiscardActiveSurfaceView`) ist fehleranfällig bei Early-Returns.
- **Invariant:**
  1. Capability-Abfragen laufen einheitlich über `ctx.Capabilities()` (`const rhi::DeviceCapabilities&`).
  2. Ein move-only RAII-Objekt `Context::FrameScope` (`BeginFrameScope()`) kümmert sich im Destruktor deterministisch um `End()` / `DiscardActiveSurfaceView()` bei Early-Exit, sodass kein Surface-View jemals geleakt wird.
- **Exact Fix Recipe:**
  1. Ersetze die 9 Forwarder durch `const rhi::DeviceCapabilities& Capabilities() const noexcept { return device_.Capabilities(); }` (Callsites via `grep` anpassen).
  2. Füge `class FrameScope` in `Context.hpp` hinzu und nutze es in `EngineCore::Render()`.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build && ctest --test-dir build --output-on-failure -E BrowserE2ETest`
- **Acceptance Criteria:** `Context.hpp` verliert die 9 redundanten Wrapper; Early-Return im Frame leakt keinen Surface-View.

---

#### `[API-04]` Ergonomie-Cleanup an `EngineCore` & `UiWidget`
- **Wave:** 7 | **Priority:** Medium | **Depends on:** None
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `src/engine/EngineCore.hpp` (lines 70-200)
  - `src/ui/UiContext.hpp` (lines 38-120)
- **Verified Defect:**
  `EngineCore.hpp` mischt 47+ Methoden (Sun/Time-of-Day, Selection, Camera-Cycling, Sprites, Scene-Metrics) direkt in der vererbten Runtime-Klasse; `UiWidget` besitzt ~60+ Methoden ohne Fluent-Chaining (`UiWidget&`).
- **Invariant:**
  1. Sun/Time-of-Day-State ist in `struct EnvironmentController` gekapselt (`EngineCore::Environment()`).
  2. `UiWidget` Setter geben `UiWidget&` (Fluent-API) zurück für kompakte deklarative UI-Konstruktion (`panel.AddButton(...).SetTooltip(...).SetTag(...)`).
- **Exact Fix Recipe:**
  1. Extrahiere `timeOfDay_`, `dayNightCycleActive_`, `sunAzimuth_`, `sunElevation_`, `sunDir_` in `EnvironmentController` (kleine Header-Klasse in `src/engine/EnvironmentController.hpp`).
  2. Ändere `void Set*(...)` auf `UiWidget` in `UiWidget& Set*(...) { ... return *this; }` (100% abwärtskompatibel für bestehende Aufrufer!).
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build && ctest --test-dir build --output-on-failure -E BrowserE2ETest`
- **Acceptance Criteria:** Bestehende UI-/Engine-Tests kompilieren und bestehen unverändert; Fluent-Chaining auf `UiWidget` funktioniert.

---

#### `[MOD-01]` Tier-3 Layering-Clean-Cut: `GpuScene` Cache in `src/gpu/` (Entkoppelt `src/gpu` von `src/scene`)
- **Wave:** 7 | **Priority:** High | **Depends on:** `[CLEAN-03]`, `[API-01]`
- **AI Profile:** `Tier 3 (Pro / Sonnet)` | **Effort:** `medium` | **Temperature:** `0.0`
- **Target Files:**
  - `docs/ENGINE_ARCHITECTURE_PLAN.md` (Tier-3 Debt #1)
  - `scripts/check_layering.py`
  - `src/gpu/GpuScene.hpp/.cpp` (neu)
  - `src/scene/Scene.hpp` (GPU-Handle-Felder entfernen)
  - `src/gpu/PipelineScene.cpp`, `MaterialLibrary.cpp`, `ShadowPass.cpp`, `RayTracingScene.cpp`
- **Verified Defect:**
  `src/gpu` inkludiert `scene/*` direkt und speichert GPU-Handles (`BufferHandle`, `TextureHandle`) innerhalb von `scene::Scene` / `MeshPrimitive`, wodurch `bgl_scene` nicht rein CPU-seitig testbar/wiederverwendbar ist.
- **Invariant:**
  `src/scene/` besitzt **null** RHI/GPU-Handles; `bgl::gpu::GpuScene` verwaltet eine `std::unordered_map` / flache ID-Tabelle von `SceneMeshId`/`MaterialId` auf GPU-Buffer & Texturen innerhalb `src/gpu/`.
- **Exact Fix Recipe:**
  1. Erstelle `GpuScene` in `src/gpu/GpuScene.hpp/.cpp` (`UploadScene(rhi::Device&, const scene::Scene&)`).
  2. Migriere `gpuVertexBuffer`, `gpuIndexBuffer`, `gpuMaterial` aus `scene::MeshPrimitive` in `GpuScene`.
  3. Aktualisiere `scripts/check_layering.py` nach Abschluss, um das Tier-3-Exception-Gate für `src/gpu -> scene` zu schließen (oder strikt auf `SceneData` DTO zu begrenzen).
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build && ctest --test-dir build --output-on-failure -E BrowserE2ETest`
- **Acceptance Criteria:** `src/scene/` kompiliert komplett ohne RHI-Header-Abhängigkeit.

---

#### `[MOD-02]` Tier-3 Dependency Injection: Global-Singletons (`ShaderManager`, `MemoryTracker`, `ThreadPool`) entkoppeln
- **Wave:** 7 | **Priority:** High | **Depends on:** `[CLEAN-03]`
- **AI Profile:** `Tier 3 (Pro / Sonnet)` | **Effort:** `medium` | **Temperature:** `0.0`
- **Target Files:**
  - `docs/ENGINE_ARCHITECTURE_PLAN.md` (Tier-3 Debt #3)
  - `src/gpu/ShaderManager.hpp`, `src/gpu/Pipeline.hpp`, `src/gpu/Skybox.hpp`, `src/gpu/PostProcessPass.hpp`
  - `src/engine/EngineImpl.cpp`
- **Verified Defect:**
  `ShaderManager::Instance()`, `MemoryTracker::Instance()` und `ThreadPool::Instance()` sind globale Singletons — parallele Unit-Tests mit unterschiedlichen Shader-Verzeichnissen oder isolierte Multi-Instance-Viewports kollidieren miteinander.
- **Invariant:**
  GPU-Subsysteme akzeptieren optionale Service-Referenzen (`ShaderManager* shaders = &ShaderManager::Instance()`, `core::MemoryTracker* tracker = &core::MemoryTracker::Instance()`) über einen `struct GpuServices` im Konstruktor/Init, sodass Tests eigene isolierte Instanzen injizieren können.
- **Exact Fix Recipe:**
  1. Definiere `struct GpuServices { ShaderManager* shaders{nullptr}; core::MemoryTracker* memory{nullptr}; core::ThreadPool* threads{nullptr}; };` (mit Default-Fallback auf `::Instance()` für Null-Migration).
  2. Leite `GpuServices` an `PipelineManager`, `Skybox`, `PostProcessPass`, `ShadowPass` durch.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build && ctest --test-dir build --output-on-failure -E BrowserE2ETest`
- **Acceptance Criteria:** Zwei parallele Tests mit unterschiedlichen `ShaderManager`-Instanzen laufen ohne Mutex-/Path-Kollision.

---

#### `[MOD-03]` Engine-Subsystem-Interfaces & SDL2-Abstraktion (`IWindowSurface`)
- **Wave:** 7 | **Priority:** Medium | **Depends on:** `[GPU-04]`, `[MOD-02]`
- **AI Profile:** `Tier 3 (Pro / Sonnet)` | **Effort:** `medium` | **Temperature:** `0.0`
- **Target Files:**
  - `src/engine/EngineCore.hpp`, `src/engine/EngineCore.cpp`
  - `src/engine/IWindowSurface.hpp` (neu)
  - `CMakeLists.txt`
- **Verified Defect:**
  `EngineCore` besitzt `SDL_Window* nativeWindow_` direkt, was headless C++-Integrationstests und alternative Windowing-Backends erschwert.
- **Invariant:**
  `EngineCore` nutzt `std::unique_ptr<IWindowSurface>` (`SdlWindowSurface` auf Desktop, `HeadlessWindowSurface` in Tests/CI ohne SDL2-Abhängigkeit).
- **Exact Fix Recipe:**
  1. Definiere `IWindowSurface` (`GetNativeHandle()`, `GetSize()`, `PollEvents()`, `SetTitle()`).
  2. Implementiere `HeadlessWindowSurface` (zero OS-Abhängigkeiten) und `SdlWindowSurface`.
- **Verification Command:**
  `python3 scripts/check_layering.py && cmake --build build && ./build/tests/bgl_unit_tests --gtest_filter="*EngineCore*"`
- **Acceptance Criteria:** `EngineCore` Headless-Tests laufen ohne SDL2-Display-Server (`DISPLAY=""`).

---

#### `[TEST-10]` Hermetische `RenderTestHarness` Fixture für schnelle CPU-/Mock- & Headless-GPU-Tests
- **Wave:** 7 | **Priority:** High | **Depends on:** `[TEST-01]`, `[MOD-02]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `tests/helpers/RenderTestHarness.hpp` (neu)
  - `tests/test_rhi.cpp`, `tests/test_pbr_and_postprocess.cpp`
- **Verified Defect:**
  Jeder neue GPU-Test wiederholt Device-Setup, Target-Creation, CommandEncoder-Submit und Readback-Boilerplate (~40–60 Zeilen pro Test).
- **Invariant:**
  `RenderTestHarness` kapselt Headless `WebGpu` Device (Validation = ON), Offscreen `RGBA8`/`RGBA16F` Targets, `ShaderManager` (mit isoliertem `GpuServices`), `SubmitAndReadbackRGBA8()` und `ExpectPixelNear()` in <= 5 Zeilen Test-Code.
- **Exact Fix Recipe:**
  1. Baue `RenderTestHarness` auf `GpuReadbackTestHelper.hpp` (`[TEST-01]`) auf.
  2. Migriere mind. 3 bestehende GPU-Tests auf `RenderTestHarness` als Referenz.
- **Verification Command:**
  `cmake --build build --target bgl_unit_tests && ./build/tests/bgl_unit_tests --gtest_filter="*GoldenImage*:*PbrAndPostProcess*"`
- **Acceptance Criteria:** Neue GPU-Tests benötigen < 15 Zeilen Setup-Boilerplate.

---

#### `[DOC-01]` Doxygen Strict Gate (`WARN_IF_UNDOCUMENTED = YES` auf Public SDK & RHI)
- **Wave:** 7 | **Priority:** High | **Depends on:** `[API-01]`, `[API-02]`
- **AI Profile:** `Tier 1 (Flash-Lite / Mini)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `Doxyfile` (lines 126-133)
  - `include/bgl/*.hpp`, `src/rhi/*.hpp` (fehlende `@brief`/`@param`/`@return` ergänzen)
  - `.github/workflows/ci.yml`
- **Verified Defect:**
  `Doxyfile:129` setzt `WARN_IF_UNDOCUMENTED = NO` — undokumentierte öffentliche APIs werden in CI (`ci.yml:298-315`) nicht gemeldet.
- **Invariant:**
  `Doxyfile` aktiviert `WARN_IF_UNDOCUMENTED = YES` (mit `WARN_AS_ERROR = YES`) für `include/bgl/` und `src/rhi/`; `doxygen Doxyfile` läuft mit **0 Warnings**.
- **Exact Fix Recipe:**
  1. Setze `WARN_IF_UNDOCUMENTED = YES` in `Doxyfile` (oder erstelle ein separates `Doxyfile.strict` für `include/bgl` + `src/rhi`, bis `src/gpu`/`src/ui` nachgezogen sind).
  2. Ergänze fehlende englische Doxygen-Kommentare in `include/bgl/*.hpp` und `src/rhi/*.hpp`, bis `doxygen` 0 Warnings meldet.
- **Verification Command:**
  `doxygen Doxyfile`
- **Acceptance Criteria:** `doxygen Doxyfile` Exit-Code `0` bei `WARN_IF_UNDOCUMENTED = YES` und `WARN_AS_ERROR = YES`.

---

#### `[DOC-02]` WGSL Shader Binding & Layout Contract Reference (`docs/WGSL_SHADER_CONTRACTS.md`)
- **Wave:** 7 | **Priority:** Medium | **Depends on:** `[WGSL-05]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `docs/WGSL_SHADER_CONTRACTS.md` (neu)
  - `Doxyfile` (`INPUT`-Liste erweitern)
- **Verified Defect:**
  `Doxyfile:31-32` schließt `src/gpu/shaders` & `src/ui/shaders` komplett aus; es existiert keine zentrale Doku der `@group(0..3)` / `@binding` Verträge, 16-Byte-Alignment-Regeln, sRGB-vs-Linear-Texturen oder MSAA-SampleCounts.
- **Invariant:**
  `docs/WGSL_SHADER_CONTRACTS.md` dokumentiert exakt alle BindGroup-Layouts (`Scene`, `Material`, `PerDraw`, `PostProcess`, `RayTracing`, `UI`), Texture-Budget (`<= 16` Sampled Textures), Color-Space-Regeln und `static_assert`-Pflichten, und wird in Doxygen HTML gerendert.
- **Exact Fix Recipe:**
  1. Erstelle `docs/WGSL_SHADER_CONTRACTS.md` mit Tabellen für alle `@group`/`@binding` Slots.
  2. Füge `docs/WGSL_SHADER_CONTRACTS.md` zu `Doxyfile` `INPUT` hinzu.
- **Verification Command:**
  `doxygen Doxyfile`
- **Acceptance Criteria:** `doxygen Doxyfile` rendert die Shader-Contracts-Seite ohne Broken Links.

---

#### `[DOC-03]` Architecture Decision Records (`docs/ADR/`) & Update `ARCHITECTURE.md` / `CHEATSHEET.md`
- **Wave:** 7 | **Priority:** Low | **Depends on:** `[MOD-01]`, `[FEAT-08]`
- **AI Profile:** `Tier 1 (Flash-Lite / Mini)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `docs/ADR/0001-rhi-generational-handles.md` (neu)
  - `docs/ADR/0002-color-space-and-depth-conventions.md` (neu)
  - `docs/ADR/0003-wasm-emdawnwebgpu-unification.md` (neu)
  - `docs/ARCHITECTURE.md`, `docs/CHEATSHEET.md`
- **Verified Defect:**
  Architekturentscheidungen (Warum generational Handles, warum Linear-Working-Space + sRGB-Surface-Switch, warum Dual-WASM-Abbau) sind nicht als ADRs festgehalten.
- **Invariant:**
  3 knappe, präzise ADRs (`Context`, `Decision`, `Consequences`) dokumentieren die Kern-Entscheidungen für neue Entwickler und AI-Agents.
- **Verification Command:**
  `doxygen Doxyfile`
- **Acceptance Criteria:** Alle 3 ADRs vorhanden und in `docs/ARCHITECTURE.md` verlinkt.

---

#### `[DOC-04]` Browser WebGPU JSDoc & TypeScript `checkJs` Type-Gate
- **Wave:** 7 | **Priority:** Medium | **Depends on:** `[FEAT-07]`
- **AI Profile:** `Tier 2 (Flash / Haiku)` | **Effort:** `low` | **Temperature:** `0.0`
- **Target Files:**
  - `web/js/tsconfig.json` (neu, `allowJs: true, checkJs: true, noEmit: true`)
  - `web/js/renderer.js`, `web/js/renderer/*.js`, `web/app.js`
  - `.github/workflows/ci.yml`
- **Verified Defect:**
  `web/js/` hat weder JSDoc-Typannotationen noch ein Type-Check-Gate — Typfehler in WebGPU-Deskriptoren fallen erst zur Laufzeit im Browser auf.
- **Invariant:**
  `npx tsc -p web/js/tsconfig.json` (mit `@webgpu/types`) prüft alle Browser-JS-Module statisch mit **0 Errors**.
- **Exact Fix Recipe:**
  1. Erstelle `web/js/tsconfig.json` (`checkJs: true`, `target: ES2022`).
  2. Ergänze JSDoc `@param`/`@returns`/`@type` in `web/js/renderer/*.js` und behebe gemeldete Typfehler.
- **Verification Command:**
  `npx tsc -p web/js/tsconfig.json`
- **Acceptance Criteria:** `tsc --noEmit` meldet 0 Fehler.

---

## Anhang: Optimale Abarbeitungs-Reihenfolge (7 Batches, 1 Card = 1 Commit)

1. **Sofort-Sicherheit (Basis):** `RHI-01` -> `RHI-02` -> `RHI-03` -> `RHI-04` -> `RHI-05`
2. **Erste echte Test-Mauer hochziehen:** `TEST-01` -> `TEST-02` -> `TEST-03` -> `TEST-08` -> `TEST-10`
3. **RHI- & GPU-Korrektheit:** `RHI-06` -> `RHI-07` -> `RHI-08` -> `GPU-01` -> `GPU-02` -> `GPU-03` -> `GPU-04` -> `GPU-05` -> `GPU-06` -> `GPU-07` -> `GPU-08`
4. **Physikalische Shader & Post-FX:** `WGSL-01` -> `WGSL-02` -> `WGSL-03` -> `WGSL-04` -> `WGSL-05` -> `WGSL-06` -> `WGSL-07`
5. **Cleanliness, API-Vereinfachung & Modularität:** `CLEAN-01` -> `CLEAN-02` -> `CLEAN-03` -> `CLEAN-04` -> `CLEAN-05` -> `API-01` -> `API-02` -> `API-03` -> `API-04` -> `MOD-01` -> `MOD-02` -> `MOD-03`
6. **AAA Rendering Features & JS/WASM:** `FEAT-01` -> `FEAT-02` -> `FEAT-03` -> `FEAT-04` -> `FEAT-05` -> `FEAT-06` -> `FEAT-07` -> `FEAT-08`
7. **Volle Regressionstiefe & Dokumentation:** `TEST-04` -> `TEST-05` -> `TEST-06` -> `TEST-07` -> `TEST-09` -> `DOC-01` -> `DOC-02` -> `DOC-03` -> `DOC-04`
