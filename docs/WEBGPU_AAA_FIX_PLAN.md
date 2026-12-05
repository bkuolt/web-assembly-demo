# WebGPU & RHI Critical Review, Remediation Playbook & Modularity Plan

> [!NOTE]
> **Remediation Status (`v1.4.0+`):** All critical RHI safety fixes (`WriteBuffer` 4-byte tail guard, `WriteTexture` 256-byte row-pitch staging, `MapReadAsync` buffer ref-counting, validation-gated error scopes, `DepthClipControl` negotiation, `ClearBuffer`, `DrawIndirect` / `DrawIndexedIndirect`, VSync/sRGB surface honors), GPU pipeline fixes (batched single-submit `EncodeGpuMipChain`, monotonic sRGB/normal texture classification, 16-slot dynamic-offset `AabbRenderer`, in-band `GpuCuller` counter clear, strict-weak-ordering `NaN`-safe sort, `SceneTraversal.hpp` unification with zero `const_cast` in `src/gpu/`, 3x3 polyphase NPOT `mipgen.wgsl`, sRGB-dither parity in `tonemap.wgsl`, punctual lights wired into RT reflections), browser WebGPU fixes (`fs_mip_normal`, per-frame back-to-front `BLEND` sort, `line-list` 3D AABB overlay, sRGB canvas guard, `_loadGeneration` cache safety), and GPU readback/parity tests (`RenderTestHarness`, `GoldenImageTest` WebGPU vs. Vulkan parity, `WgslCompilationTest`) are implemented and verified. Remaining long-horizon feature items are tracked in [`AAA_FEATURE_ROADMAP_REPORT.md`](AAA_FEATURE_ROADMAP_REPORT.md).

---

## 1. Review Scope & Quality Axes

This engineering review audited the complete rendering stack (`src/rhi/`, `src/rhi/webgpu/`, `src/rhi/vulkan/`, `src/gpu/`, `src/gpu/shaders/`, `src/scene/`, `src/ui/`, `src/engine/`, `web/js/`, `src/wasm/`, `tests/`, and `Doxyfile`) across six axes:

1. **Specification Compliance & Memory Safety:** W3C WebGPU / `wgpu-native` alignment contracts, async callback lifetimes, strict-weak-ordering invariants, and render/compute synchronization.
2. **API Ergonomics & Ownership Clarity:** Explicit distinction between non-owning 64-bit generational `rhi::Handle<Tag>` values and RAII `rhi::Unique<H>` (`gpu::Owned*`) wrappers ([ADR 0001](ADR/0001-rhi-generational-handles.md)).
3. **Hermetic GPU Verification:** Real offscreen GPU rendering and `RGBA8` readback parity across both **WebGPU** and **Vulkan 1.3** (`RenderTestHarness`, `GoldenImageTest`, `WgslCompilationTest`).
4. **Code Uniformity & Modularity:** Shared iterative scene-graph traversal (`SceneTraversal.hpp`), zero `const_cast` in `src/gpu/`, strict module layering (`scripts/check_layering.py`), and `clang-format` / `clang-tidy` enforcement.
5. **Documentation & Shader Contracts:** Normative WGSL/SPIR-V binding contracts ([`WGSL_SHADER_CONTRACTS.md`](WGSL_SHADER_CONTRACTS.md)), Architecture Decision Records ([`docs/ADR/`](ADR/0001-rhi-generational-handles.md)), and warning-free Doxygen builds (`WARN_AS_ERROR = YES`).
6. **Browser WebGPU & Native Parity:** Normal-map mip renormalization, per-frame transparent sorting, 3D AABB wireframe overlays, sRGB swapchain safety, and future `emdawnwebgpu` convergence ([ADR 0003](ADR/0003-wasm-emdawnwebgpu-unification.md)).

---

## 2. Completed Remediation Summary by Wave

### Wave 1 — WebGPU RHI Correctness, Lifetimes & Commands (`src/rhi/`)
- **`[RHI-01]` Tail-Safe `WriteBuffer`:** Physical buffer size rounds up to 4 bytes while preserving logical size; unaligned mid-buffer tails are rejected without clobbering adjacent GPU bytes (`WebGpuResources.cpp`, `test_rhi.cpp`).
- **`[RHI-02]` Automatic 256-Byte `WriteTexture` Row Staging:** Repacks tight rows into a 256-byte-aligned staging buffer whenever `bytesPerRow % 256 != 0` across multi-row or multi-slice uploads (`WebGpuResources.cpp`).
- **`[RHI-03]` Ref-Counted `MapReadAsync`:** Retains `wgpuBufferAddRef` for the duration of asynchronous mapping callbacks so destroying the RHI handle before callback completion cannot trigger use-after-free (`WebGpuResources.cpp`).
- **`[RHI-04]` Validation-Gated Error Scopes & Feature Negotiation:** Pushes/pops `WGPUErrorScope_Validation` around pipeline and bind-group creation when `enableValidation_` is active (eliminating synchronous GPU stalls during normal scene loads while keeping 100% validation in tests and `--validation`), and negotiates `WGPUFeatureName_DepthClipControl` before enabling `unclippedDepth` (`WebGpuBackend.cpp`, `WebGpuPipelines.cpp`).
- **`[RHI-05]` Surface Configuration Fidelity:** Honors `DeviceConfig::vsync` (`Fifo` vs. `Immediate`/`Mailbox`) and `preferSrgbSurface` (`WebGpuBackend.cpp`).
- **`[RHI-06..08]` Extended RHI Command Stream:** Added `ClearBuffer`, `DrawIndirect`, `DrawIndexedIndirect`, stencil reference/blend constant commands, debug groups/markers, and pipeline override constants across `CommandList.hpp`, `WebGpuCommand.cpp`, and `VulkanCommand.cpp`.

### Wave 2 — GPU Pipeline, Shader & Traversal Fixes (`src/gpu/`, `src/scene/`)
- **`[GPU-01]` NaN-Safe Strict-Weak-Ordering Sort:** Sanitizes non-finite distances prior to `std::sort` and enforces irreflexive, transitive opaque/transparent comparator ordering (`PipelineRender.cpp`, `test_rendering_features.cpp`).
- **`[GPU-02]` Single-Submission `EncodeGpuMipChain`:** Encodes all `mipLevels - 1` passes into one `CommandEncoder` while keeping transient mip views and bind groups alive until submission (`PipelineEffects.cpp`).
- **`[GPU-03]` Dynamic-Offset `AabbRenderer` Ring:** Replaced single-slot uniform overwrites with a 16-slot, 256-byte dynamic-offset uniform buffer (`AabbRenderer.hpp/.cpp`, `test_golden_image.cpp`).
- **`[GPU-04]` Monotonic Texture Role Classification:** Preserves `isSrgbTexture` and `isNormalTexture` flags when multiple material slots share a texture index, including `clearcoat`, `transmission`, `specular`, and `thickness` maps (`PipelineScene.cpp`).
- **`[GPU-05]` In-Band `GpuCuller` Counter Reset & RT Punctual Lights:** Uses `encoder.ClearBuffer` instead of out-of-band queue writes in `GpuCuller::Dispatch` (`GpuCuller.cpp`) and forwards active `scene::Scene` punctual lights into post-opaque RT reflections (`RayTracingPass.cpp`, `EngineCore.cpp`).
- **`[GPU-06]` Unified Iterative `SceneTraversal` & Zero `const_cast`:** Consolidated all scene-graph walks onto `SceneTraversal.hpp` (`TraverseNodeSubtree`, `TraverseSceneNodes`, `TraverseSceneNodesMutable`, `TraverseSceneTransforms`) and eliminated every `const_cast` in `src/gpu/`.
- **`[WGSL-01..03]` Shader & SPIR-V Parity:** Added 3x3 polyphase NPOT downsampling in `mipgen.wgsl`, sRGB-space triangular dithering parity in `tonemap.wgsl`, and recompiled/validated all 32 `.spv` binaries with `spirv-val --target-env vulkan1.3`.

### Wave 3 — Browser WebGPU Client Hardening (`web/js/`, `web/app.js`)
- **`[WEB-01]` Normal-Map Mip Renormalization:** Added `fs_mip_normal` (`shaders.js`) and `mipmapNormalPipeline` (`renderer.js`) so normal-map mip chains renormalize `(rgb * 2 - 1)` instead of attenuating vector length.
- **`[WEB-02]` Zero-Allocation Per-Frame Back-to-Front `BLEND` Sort:** Pre-partitions opaque and transparent primitives on model load and sorts `alphaMode === 2` primitives back-to-front per frame in-place with zero heap allocations (`renderer.js`).
- **`[WEB-03]` Dedicated 3D AABB Wireframe Overlay:** Added `vs_bbox` / `fs_bbox` (`line-list` topology) rendering gold scene AABBs and cyan primitive AABBs via `showBBox`, decoupling `toggleBBox()` (`web/app.js`) from `wireframe`.
- **`[WEB-04]` Lifecycle, sRGB Surface & Async Cache Safety:** Deduplicated concurrent `init()` via `_initPromise`, added `context.unconfigure()` on teardown, guarded `-srgb` canvas formats against double gamma encoding, removed duplicate OOB index scans, and guarded all async `textureCache.delete(imgIdx)` callbacks with `_loadGeneration === loadGen`.

### Wave 4 — Automated GPU & Web Verification (`tests/`)
- **`RenderTestHarness` & `GpuReadbackTestHelper`:** Reusable headless offscreen RHI fixture with `RGBA8` readback and MAE/PSNR metrics (`tests/helpers/`).
- **`GoldenImageTest`:** Real offscreen WebGPU golden triangle readback, pixel-level **WebGPU vs. Vulkan 1.3 render parity** (`MAE <= 3.0`, `PSNR >= 38.0 dB`, 0 skips), and multi-flush `AabbRenderer` dynamic uniform isolation on both backends (`tests/test_golden_image.cpp`).
- **`WgslCompilationTest` & `RhiTest`:** 100% WGSL preprocessing/compilation coverage (`tests/test_wgsl_compilation.cpp`) plus `WriteBuffer` partial-tail, 256B `WriteTexture`, ref-counted `MapReadAsync`, override constants, and `DrawIndexedIndirect` + `ClearBuffer` tests (`tests/test_rhi.cpp`).
- **Expanded Browser WebGPU Pipeline Tests:** Step 14 in `tests/test_webgpu_path.js` verifies camera-dependent back-to-front transparent draw order reversal, `mipmapNormalPipeline` selection, `line-list` `bboxPipeline` overlay isolation, and `context.unconfigure()` teardown.

---

## 3. Recommended Low-Cost AI Execution Profile (For Follow-Up Roadmap Tasks)

When dispatching follow-up roadmap items from [`AAA_FEATURE_ROADMAP_REPORT.md`](AAA_FEATURE_ROADMAP_REPORT.md) to lightweight AI coding agents:

| Task Complexity | Recommended Model Tier | Reasoning Effort | `temperature` | Typical Scope |
| :--- | :--- | :---: | :---: | :--- |
| **Tier 1 (Atomic)** | Flash-Lite / Haiku / Mini | `minimal` / `low` | `0.0` | 1–2 files with explicit signatures and a single GTest filter |
| **Tier 2 (Subsystem)** | Flash / Sonnet / Standard | `low` / `medium` | `0.0` | Multi-file RHI, shader + `.spv` rebuild, or JS module extraction |
| **Tier 3 (Architectural)** | Pro / High-Reasoning | `medium` / `high` | `0.0` | Cross-module decoupling (`GpuScene`, `IWindowSurface`, CSM, TAA) |

Mandatory verification gate after every task:
1. `python3 scripts/check_layering.py`
2. `NAGA_WASM_PATH=... node scripts/compile_shaders_spirv.mjs` (whenever `.wgsl` changes)
3. `find src apps include samples tests \( -name "*.cpp" -o -name "*.hpp" \) -print0 | xargs -0 clang-format --dry-run -Werror`
4. `ctest --test-dir build --output-on-failure -E BrowserE2ETest`
5. `doxygen Doxyfile`
