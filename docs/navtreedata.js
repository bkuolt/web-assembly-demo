/*
 @licstart  The following is the entire license notice for the JavaScript code in this file.

 The MIT License (MIT)

 Copyright (C) 1997-2020 by Dimitri van Heesch

 Permission is hereby granted, free of charge, to any person obtaining a copy of this software
 and associated documentation files (the "Software"), to deal in the Software without restriction,
 including without limitation the rights to use, copy, modify, merge, publish, distribute,
 sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is
 furnished to do so, subject to the following conditions:

 The above copyright notice and this permission notice shall be included in all copies or
 substantial portions of the Software.

 THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING
 BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
 NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM,
 DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

 @licend  The above is the entire license notice for the JavaScript code in this file
*/
var NAVTREE =
[
  [ "bgl Engine", "index.html", [
    [ "bgl Engine (v1.5.0)", "index.html", "index" ],
    [ "bgl Engine Architecture", "md_docs_2ARCHITECTURE.html", [
      [ "Module Layers", "md_docs_2ARCHITECTURE.html#module-layers", null ],
      [ "Layering Rules", "md_docs_2ARCHITECTURE.html#layering-rules", null ],
      [ "File Responsibilities", "md_docs_2ARCHITECTURE.html#file-responsibilities", null ],
      [ "Reference Specifications &amp; Architecture Decision Records", "md_docs_2ARCHITECTURE.html#reference-specifications--architecture-decision-records", null ]
    ] ],
    [ "Getting Started with bgl Engine", "md_docs_2GETTING__STARTED.html", [
      [ "1. Prerequisites &amp; Build", "md_docs_2GETTING__STARTED.html#autotoc_md1-prerequisites--build", null ],
      [ "2. Run the Samples", "md_docs_2GETTING__STARTED.html#autotoc_md2-run-the-samples", null ],
      [ "3. Use bgl Engine in Your Own Project", "md_docs_2GETTING__STARTED.html#autotoc_md3-use-bgl-engine-in-your-own-project", null ],
      [ "4. Add a New Sample", "md_docs_2GETTING__STARTED.html#autotoc_md4-add-a-new-sample", null ]
    ] ],
    [ "bgl Engine Cheatsheet", "md_docs_2CHEATSHEET.html", [
      [ "App Lifecycle", "md_docs_2CHEATSHEET.html#app-lifecycle", null ],
      [ "Common Calls", "md_docs_2CHEATSHEET.html#common-calls", null ]
    ] ],
    [ "WGSL Shader Binding &amp; Layout Contracts", "md_docs_2WGSL__SHADER__CONTRACTS.html", [
      [ "1. Global Alignment &amp; ABI Rules", "md_docs_2WGSL__SHADER__CONTRACTS.html#autotoc_md1-global-alignment--abi-rules", null ],
      [ "2. Primary Forward+ PBR Bind Group Layout (<span class=\"tt\">pbr.wgsl</span>)", "md_docs_2WGSL__SHADER__CONTRACTS.html#autotoc_md2-primary-forward-pbr-bind-group-layout-pbrwgsl", null ],
      [ "3. Auxiliary Pass Contracts", "md_docs_2WGSL__SHADER__CONTRACTS.html#autotoc_md3-auxiliary-pass-contracts", null ],
      [ "4. Color-Space &amp; Depth Conventions", "md_docs_2WGSL__SHADER__CONTRACTS.html#autotoc_md4-color-space--depth-conventions", null ],
      [ "5. Browser Client WGSL Contract (<span class=\"tt\">web/js/shaders.js</span>)", "md_docs_2WGSL__SHADER__CONTRACTS.html#autotoc_md5-browser-client-wgsl-contract-webjsshadersjs", null ]
    ] ],
    [ "bgl-Engine AAA Feature Roadmap &amp; Module Architecture Report", "md_docs_2ROADMAP.html", [
      [ "1. Application Layer (<span class=\"tt\">apps/viewer/</span> &amp; <span class=\"tt\">web/</span>)", "md_docs_2ROADMAP.html#autotoc_md1-application-layer-appsviewer--web", [
        [ "1.1 Live Material &amp; Post-FX Inspector", "md_docs_2ROADMAP.html#autotoc_md11-live-material--post-fx-inspector", null ],
        [ "1.2 GPU Pass Profiler &amp; Diagnostic Views", "md_docs_2ROADMAP.html#autotoc_md12-gpu-pass-profiler--diagnostic-views", null ],
        [ "1.3 High-Resolution Offscreen Capture &amp; Material Variants", "md_docs_2ROADMAP.html#autotoc_md13-high-resolution-offscreen-capture--material-variants", null ]
      ] ],
      [ "2. <span class=\"tt\">bgl_rhi</span> Module (<span class=\"tt\">src/rhi/</span>)", "md_docs_2ROADMAP.html#autotoc_md2-bgl_rhi-module-srcrhi", null ],
      [ "3. <span class=\"tt\">bgl_gpu</span> Module (<span class=\"tt\">src/gpu/</span> &amp; <span class=\"tt\">src/gpu/shaders/</span>)", "md_docs_2ROADMAP.html#autotoc_md3-bgl_gpu-module-srcgpu--srcgpushaders", [
        [ "3.1 4-Cascade Shadow Maps (Texel-Snapped CSM)", "md_docs_2ROADMAP.html#autotoc_md31-4-cascade-shadow-maps-texel-snapped-csm", null ],
        [ "3.2 Temporal Anti-Aliasing (TAA) &amp; Motion Vectors", "md_docs_2ROADMAP.html#autotoc_md32-temporal-anti-aliasing-taa--motion-vectors", null ],
        [ "3.3 256-Bin Luminance Histogram Auto-Exposure", "md_docs_2ROADMAP.html#autotoc_md33-256-bin-luminance-histogram-auto-exposure", null ],
        [ "3.4 Roughness-Aware Hi-Z SSR &amp; Ambient-Only GTAO", "md_docs_2ROADMAP.html#autotoc_md34-roughness-aware-hi-z-ssr--ambient-only-gtao", null ],
        [ "3.5 GPU-Driven Indirect Culling &amp; Compute Skinning", "md_docs_2ROADMAP.html#autotoc_md35-gpu-driven-indirect-culling--compute-skinning", null ]
      ] ],
      [ "4. <span class=\"tt\">bgl_scene</span> Module (<span class=\"tt\">src/scene/</span>)", "md_docs_2ROADMAP.html#autotoc_md4-bgl_scene-module-srcscene", null ],
      [ "5. <span class=\"tt\">bgl_ui</span> Module (<span class=\"tt\">src/ui/</span>)", "md_docs_2ROADMAP.html#autotoc_md5-bgl_ui-module-srcui", null ],
      [ "6. <span class=\"tt\">bgl_engine</span> (<span class=\"tt\">src/engine/</span>) &amp; <span class=\"tt\">bgl_audio</span> (<span class=\"tt\">src/audio/</span>)", "md_docs_2ROADMAP.html#autotoc_md6-bgl_engine-srcengine--bgl_audio-srcaudio", null ],
      [ "7. Browser WebGPU (<span class=\"tt\">web/js/</span>) &amp; WebAssembly (<span class=\"tt\">src/wasm/</span>)", "md_docs_2ROADMAP.html#autotoc_md7-browser-webgpu-webjs--webassembly-srcwasm", null ],
      [ "8. Testing &amp; CI (<span class=\"tt\">tests/</span>, <span class=\"tt\">.github/workflows/</span>)", "md_docs_2ROADMAP.html#autotoc_md8-testing--ci-tests-githubworkflows", null ]
    ] ],
    [ "ADR 0001: Generational 64-Bit RHI Handles &amp; RAII Ownership", "md_docs_2ADR_20001-rhi-generational-handles.html", null ],
    [ "ADR 0002: Linear HDR Working Space &amp; sRGB Surface Parity", "md_docs_2ADR_20002-color-space-and-depth-conventions.html", null ],
    [ "ADR 0003: WASM &amp; Native WebGPU Unification via <span class=\"tt\">emdawnwebgpu</span>", "md_docs_2ADR_20003-wasm-emdawnwebgpu-unification.html", null ],
    [ "Changelog", "md_CHANGELOG.html", [
      [ "[Unreleased]", "md_CHANGELOG.html#unreleased", [
        [ "WebAssembly, WebGPU RHI &amp; Browser Modularization Pass", "md_CHANGELOG.html#webassembly-webgpu-rhi--browser-modularization-pass", null ]
      ] ],
      [ "[1.5.0] - 2026-12-06", "md_CHANGELOG.html#autotoc_md150---2026-12-06", [
        [ "Runtime Hardening, Subsystem Modularization &amp; Documentation Consolidation", "md_CHANGELOG.html#runtime-hardening-subsystem-modularization--documentation-consolidation", null ]
      ] ],
      [ "[1.4.1] - 2026-12-06", "md_CHANGELOG.html#autotoc_md141---2026-12-06", [
        [ "WebGPU &amp; Vulkan RHI Hardening, Unified Scene Traversal, Browser WebGPU Fixes &amp; Parity Verification", "md_CHANGELOG.html#webgpu--vulkan-rhi-hardening-unified-scene-traversal-browser-webgpu-fixes--parity-verification", null ]
      ] ],
      [ "[1.4.0] - 2026-12-05", "md_CHANGELOG.html#autotoc_md140---2026-12-05", [
        [ "Retained-Mode SDF UI (<span class=\"tt\">UiContext</span>, <span class=\"tt\">UiWidget</span>), Hardened WASM Binary &amp; Documentation Alignment", "md_CHANGELOG.html#retained-mode-sdf-ui-uicontext-uiwidget-hardened-wasm-binary--documentation-alignment", null ]
      ] ],
      [ "[1.3.0] - 2026-11-29", "md_CHANGELOG.html#autotoc_md130---2026-11-29", [
        [ "C++23 Render Hardware Interface (<span class=\"tt\">bgl::rhi</span>) &amp; Runtime Vulkan 1.3 / WebGPU Backends", "md_CHANGELOG.html#c23-render-hardware-interface-bglrhi--runtime-vulkan-13--webgpu-backends", null ]
      ] ],
      [ "[1.2.0] - 2026-11-22", "md_CHANGELOG.html#autotoc_md120---2026-11-22", [
        [ "Comprehensive Security Hardening, Web CSP &amp; Compliance, CI Sanitizers &amp; Expanded Verification", "md_CHANGELOG.html#comprehensive-security-hardening-web-csp--compliance-ci-sanitizers--expanded-verification", null ]
      ] ],
      [ "[1.1.0] - 2026-11-22", "md_CHANGELOG.html#autotoc_md110---2026-11-22", [
        [ "Modularity, Security Hardening, Documentation &amp; Test Coverage (<span class=\"tt\">src/</span>, <span class=\"tt\">apps/viewer/</span>, <span class=\"tt\">web/</span>, <span class=\"tt\">tests/</span>, <span class=\"tt\">.github/</span>, <span class=\"tt\">docs/</span>)", "md_CHANGELOG.html#modularity-security-hardening-documentation--test-coverage-src-appsviewer-web-tests-github-docs", null ],
        [ "Desktop Compute-Shader Ray Tracing, Bindless Texture Arrays &amp; Progressive Path Tracer (<span class=\"tt\">src/gpu/</span>, <span class=\"tt\">src/engine/</span>, <span class=\"tt\">apps/viewer/</span>, <span class=\"tt\">include/bgl/</span>, <span class=\"tt\">tests/test_ray_tracing.cpp</span>)", "md_CHANGELOG.html#desktop-compute-shader-ray-tracing-bindless-texture-arrays--progressive-path-tracer-srcgpu-srcengine-appsviewer-includebgl-teststest_ray_tracingcpp", null ],
        [ "Simplified Table-Driven Viewer CLI (<span class=\"tt\">apps/viewer/ApplicationConfig.hpp</span>, <span class=\"tt\">CommandLine.*</span>, <span class=\"tt\">main.cpp</span>)", "md_CHANGELOG.html#simplified-table-driven-viewer-cli-appsviewerapplicationconfighpp-commandline-maincpp", null ],
        [ "Sprites, Animated Sprites &amp; 3D Billboards (<span class=\"tt\">include/bgl/Sprite.hpp</span>, <span class=\"tt\">src/core/Sprite.*</span>, <span class=\"tt\">src/gpu/SpriteRenderer.*</span>, <span class=\"tt\">src/gpu/shaders/sprite.wgsl</span>, <span class=\"tt\">samples/03_sprites_and_billboards/</span>)", "md_CHANGELOG.html#sprites-animated-sprites--3d-billboards-includebglspritehpp-srccoresprite-srcgpuspriterenderer-srcgpushadersspritewgsl-samples03_sprites_and_billboards", null ],
        [ "Simplified UI API, Optional Hover Effects, Modals &amp; Cross-Platform Font Discovery (<span class=\"tt\">include/bgl/</span>, <span class=\"tt\">src/text/</span>, <span class=\"tt\">src/ui/</span>, <span class=\"tt\">src/engine/</span>, <span class=\"tt\">apps/viewer/</span>)", "md_CHANGELOG.html#simplified-ui-api-optional-hover-effects-modals--cross-platform-font-discovery-includebgl-srctext-srcui-srcengine-appsviewer", null ],
        [ "Engine Architecture &amp; Public SDK (<span class=\"tt\">include/bgl/</span>, <span class=\"tt\">src/engine/</span>, <span class=\"tt\">apps/viewer/</span>, <span class=\"tt\">samples/</span>)", "md_CHANGELOG.html#engine-architecture--public-sdk-includebgl-srcengine-appsviewer-samples", null ],
        [ "Custom UI Studio Upgrade, Advanced Post-Processing Suite &amp; Physically Based Shader Extensions", "md_CHANGELOG.html#custom-ui-studio-upgrade-advanced-post-processing-suite--physically-based-shader-extensions", null ]
      ] ],
      [ "[1.0.0] - 2026-11-16", "md_CHANGELOG.html#autotoc_md100---2026-11-16", [
        [ "Official 1.0.0 Release — Production Hardening, RAII Uniformity &amp; Architecture Polish", "md_CHANGELOG.html#official-100-release--production-hardening-raii-uniformity--architecture-polish", null ]
      ] ],
      [ "[0.9.18] - 2026-11-16", "md_CHANGELOG.html#autotoc_md0918---2026-11-16", [
        [ "Modular WGSL Shader Pipeline, Transparent/Transmission Pass, Hardware GPU Instancing &amp; Quality Hardening", "md_CHANGELOG.html#modular-wgsl-shader-pipeline-transparenttransmission-pass-hardware-gpu-instancing--quality-hardening", null ]
      ] ],
      [ "[0.9.17] - 2026-11-15", "md_CHANGELOG.html#autotoc_md0917---2026-11-15", [
        [ "Architecture Hardening, GPU Skinning/Morphs/Mipmaps, Dynamic Per-Draw Ring &amp; Performance Optimizations", "md_CHANGELOG.html#architecture-hardening-gpu-skinningmorphsmipmaps-dynamic-per-draw-ring--performance-optimizations", null ]
      ] ],
      [ "[0.9.16] - 2026-11-15", "md_CHANGELOG.html#autotoc_md0916---2026-11-15", [
        [ "End-to-End Multi-Level Mesh &amp; Shader LOD System, Screen-Space Error (SSE), Bayer Dithered Cross-Fading &amp; Diagnostic Render Views", "md_CHANGELOG.html#end-to-end-multi-level-mesh--shader-lod-system-screen-space-error-sse-bayer-dithered-cross-fading--diagnostic-render-views", null ]
      ] ],
      [ "[0.9.15] - 2026-11-01", "md_CHANGELOG.html#autotoc_md0915---2026-11-01", [
        [ "Atmospheric Weather Simulation (Rain, Snow, Fog, Smoke), Dynamic Day/Night Cycle &amp; Sponza WebGPU Texturing", "md_CHANGELOG.html#atmospheric-weather-simulation-rain-snow-fog-smoke-dynamic-daynight-cycle--sponza-webgpu-texturing", null ]
      ] ],
      [ "[0.9.14] - 2026-11-01", "md_CHANGELOG.html#autotoc_md0914---2026-11-01", [
        [ "Photorealistic Cook-Torrance glTF 2.0 PBR Shading &amp; Pure WebGPU Migration", "md_CHANGELOG.html#photorealistic-cook-torrance-gltf-20-pbr-shading--pure-webgpu-migration", null ]
      ] ],
      [ "[0.9.13] - 2026-10-31", "md_CHANGELOG.html#autotoc_md0913---2026-10-31", [
        [ "Production Optimization, Cross-Browser WebGPU Hardening &amp; Conan 2.x Lock", "md_CHANGELOG.html#production-optimization-cross-browser-webgpu-hardening--conan-2x-lock", null ]
      ] ],
      [ "[0.9.12] - 2026-10-31", "md_CHANGELOG.html#autotoc_md0912---2026-10-31", [
        [ "Native WebGPU Browser Implementation &amp; Dual-Backend Architecture", "md_CHANGELOG.html#native-webgpu-browser-implementation--dual-backend-architecture", null ]
      ] ],
      [ "[0.9.11] - 2026-10-31", "md_CHANGELOG.html#autotoc_md0911---2026-10-31", [
        [ "Production Readiness, Universal Cross-Platform Web Rendering, Link Audit &amp; Engine Polish", "md_CHANGELOG.html#production-readiness-universal-cross-platform-web-rendering-link-audit--engine-polish", null ]
      ] ],
      [ "[0.9.10] - 2026-10-25", "md_CHANGELOG.html#autotoc_md0910---2026-10-25", [
        [ "glTF-Sample-Assets Dropdown Integration &amp; Browser CacheStorage", "md_CHANGELOG.html#gltf-sample-assets-dropdown-integration--browser-cachestorage", null ]
      ] ],
      [ "[0.9.9] - 2026-10-25", "md_CHANGELOG.html#autotoc_md099---2026-10-25", null ],
      [ "[0.9.8] - 2026-10-25", "md_CHANGELOG.html#autotoc_md098---2026-10-25", [
        [ "Shared Mesh Primitive Access Synchronization &amp; Shadow Pass Uint16 Index Format", "md_CHANGELOG.html#shared-mesh-primitive-access-synchronization--shadow-pass-uint16-index-format", null ]
      ] ],
      [ "[0.9.7] - 2026-10-25", "md_CHANGELOG.html#autotoc_md097---2026-10-25", [
        [ "ThreadPool Re-entrancy, Work-Stealing Wait &amp; WebGPU Index Buffer 4-Byte Alignment", "md_CHANGELOG.html#threadpool-re-entrancy-work-stealing-wait--webgpu-index-buffer-4-byte-alignment", null ]
      ] ],
      [ "[0.9.6] - 2026-10-25", "md_CHANGELOG.html#autotoc_md096---2026-10-25", [
        [ "CI/CD Robustness &amp; GitHub Pages Staging Stabilization", "md_CHANGELOG.html#cicd-robustness--github-pages-staging-stabilization", null ]
      ] ],
      [ "[0.9.5] - 2026-10-25", "md_CHANGELOG.html#autotoc_md095---2026-10-25", [
        [ "Documentation Synchronization, Master Architecture Specifications &amp; Release Hardening", "md_CHANGELOG.html#documentation-synchronization-master-architecture-specifications--release-hardening", null ]
      ] ],
      [ "[0.9.4] - 2026-10-25", "md_CHANGELOG.html#autotoc_md094---2026-10-25", [
        [ "Thread Pool, Mesh Sharing, Front-to-Back Sorting, Content Hashing, Golden Image Tests &amp; Emscripten CI", "md_CHANGELOG.html#thread-pool-mesh-sharing-front-to-back-sorting-content-hashing-golden-image-tests--emscripten-ci", null ]
      ] ],
      [ "[0.9.3] - 2026-10-25", "md_CHANGELOG.html#autotoc_md093---2026-10-25", [
        [ "GPU Compute Offloading, RAM/VRAM Telemetry, PS5 DualSense Controller &amp; Architectural Modularization", "md_CHANGELOG.html#gpu-compute-offloading-ramvram-telemetry-ps5-dualsense-controller--architectural-modularization", null ]
      ] ],
      [ "[0.9.2] - 2026-10-25", "md_CHANGELOG.html#autotoc_md092---2026-10-25", [
        [ "Click-Picking &amp; Outline, Focus [F], Fly/WASD Camera, glTF Cameras, Touch, Gamepad &amp; Diurnal Sun", "md_CHANGELOG.html#click-picking--outline-focus-f-flywasd-camera-gltf-cameras-touch-gamepad--diurnal-sun", null ]
      ] ],
      [ "[0.9.1] - 2026-10-25", "md_CHANGELOG.html#autotoc_md091---2026-10-25", [
        [ "Alpha-Tested Shadows, SSAO, Emissive Bloom, True Transmission &amp; Native Compressed Textures", "md_CHANGELOG.html#alpha-tested-shadows-ssao-emissive-bloom-true-transmission--native-compressed-textures", null ]
      ] ],
      [ "[0.9.0] - 2026-10-25", "md_CHANGELOG.html#autotoc_md090---2026-10-25", [
        [ "Parallax Occlusion Mapping, Multi-Bounce AO, Sun Lens Flares &amp; Keyboard Navigation", "md_CHANGELOG.html#parallax-occlusion-mapping-multi-bounce-ao-sun-lens-flares--keyboard-navigation", null ]
      ] ],
      [ "[0.8.9] - 2026-10-24", "md_CHANGELOG.html#autotoc_md089---2026-10-24", [
        [ "Major Test Suite Expansion &amp; Hardening (129 Passing Tests)", "md_CHANGELOG.html#major-test-suite-expansion--hardening-129-passing-tests", null ]
      ] ],
      [ "[0.8.8] - 2026-10-24", "md_CHANGELOG.html#autotoc_md088---2026-10-24", [
        [ "Optimized Web App &amp; Client Runtime", "md_CHANGELOG.html#optimized-web-app--client-runtime", null ]
      ] ],
      [ "[0.8.7] - 2026-10-24", "md_CHANGELOG.html#autotoc_md087---2026-10-24", [
        [ "Added &amp; Hardened", "md_CHANGELOG.html#added--hardened", null ],
        [ "Documentation &amp; Versioning", "md_CHANGELOG.html#documentation--versioning", null ]
      ] ],
      [ "[0.8.6] - 2026-10-24", "md_CHANGELOG.html#autotoc_md086---2026-10-24", [
        [ "Refactoring &amp; Resource Hygiene", "md_CHANGELOG.html#refactoring--resource-hygiene", null ],
        [ "Added &amp; Expanded Tests (81 Passing Tests)", "md_CHANGELOG.html#added--expanded-tests-81-passing-tests", null ],
        [ "Documentation &amp; Versioning", "md_CHANGELOG.html#documentation--versioning-1", null ]
      ] ],
      [ "[0.8.5] - 2026-10-24", "md_CHANGELOG.html#autotoc_md085---2026-10-24", [
        [ "Added &amp; Improved", "md_CHANGELOG.html#added--improved", null ]
      ] ],
      [ "[0.8.4] - 2026-10-24", "md_CHANGELOG.html#autotoc_md084---2026-10-24", [
        [ "Added &amp; Expanded Tests (76 Passing Tests)", "md_CHANGELOG.html#added--expanded-tests-76-passing-tests", null ],
        [ "Documentation &amp; Build", "md_CHANGELOG.html#documentation--build", null ]
      ] ],
      [ "[0.8.3] - 2026-10-24", "md_CHANGELOG.html#autotoc_md083---2026-10-24", [
        [ "Security &amp; Hardening", "md_CHANGELOG.html#security--hardening", null ],
        [ "Improvements &amp; Documentation", "md_CHANGELOG.html#improvements--documentation", null ]
      ] ],
      [ "[0.8.2] - 2026-10-24", "md_CHANGELOG.html#autotoc_md082---2026-10-24", [
        [ "Added", "md_CHANGELOG.html#added", null ]
      ] ],
      [ "[0.8.1] - 2026-10-24", "md_CHANGELOG.html#autotoc_md081---2026-10-24", [
        [ "Added", "md_CHANGELOG.html#added-1", null ]
      ] ],
      [ "[0.8.0] - 2026-10-24", "md_CHANGELOG.html#autotoc_md080---2026-10-24", [
        [ "Added", "md_CHANGELOG.html#added-2", null ],
        [ "Fixed", "md_CHANGELOG.html#fixed", null ]
      ] ],
      [ "[0.7.2] - 2026-10-22", "md_CHANGELOG.html#autotoc_md072---2026-10-22", [
        [ "Fixed", "md_CHANGELOG.html#fixed-1", null ],
        [ "Changed", "md_CHANGELOG.html#changed", null ]
      ] ],
      [ "[0.7.1] - 2026-10-22", "md_CHANGELOG.html#autotoc_md071---2026-10-22", [
        [ "Changed", "md_CHANGELOG.html#changed-1", null ]
      ] ],
      [ "[0.7.0] - 2026-10-22", "md_CHANGELOG.html#autotoc_md070---2026-10-22", [
        [ "Added", "md_CHANGELOG.html#added-3", null ],
        [ "Changed", "md_CHANGELOG.html#changed-2", null ]
      ] ],
      [ "[0.6.8] - 2026-10-22", "md_CHANGELOG.html#autotoc_md068---2026-10-22", [
        [ "Added", "md_CHANGELOG.html#added-4", null ],
        [ "Fixed", "md_CHANGELOG.html#fixed-2", null ]
      ] ],
      [ "[0.6.7] - 2026-10-22", "md_CHANGELOG.html#autotoc_md067---2026-10-22", [
        [ "Added", "md_CHANGELOG.html#added-5", null ]
      ] ],
      [ "[0.6.6] - 2026-10-22", "md_CHANGELOG.html#autotoc_md066---2026-10-22", [
        [ "Added", "md_CHANGELOG.html#added-6", null ],
        [ "Changed", "md_CHANGELOG.html#changed-3", null ]
      ] ],
      [ "[0.6.5] - 2026-10-22", "md_CHANGELOG.html#autotoc_md065---2026-10-22", [
        [ "Added", "md_CHANGELOG.html#added-7", null ]
      ] ],
      [ "[0.6.4] - 2026-10-22", "md_CHANGELOG.html#autotoc_md064---2026-10-22", [
        [ "Added", "md_CHANGELOG.html#added-8", null ]
      ] ],
      [ "[0.6.2] &amp; [0.6.3] - 2026-10-21", "md_CHANGELOG.html#autotoc_md062--063---2026-10-21", [
        [ "Added", "md_CHANGELOG.html#added-9", null ]
      ] ],
      [ "[0.6.1] - 2026-10-20", "md_CHANGELOG.html#autotoc_md061---2026-10-20", [
        [ "Added", "md_CHANGELOG.html#added-10", null ]
      ] ],
      [ "[0.6.0] - 2026-10-19", "md_CHANGELOG.html#autotoc_md060---2026-10-19", [
        [ "Added", "md_CHANGELOG.html#added-11", null ]
      ] ]
    ] ],
    [ "Master Specification &amp; Architecture Guide (bgl-Engine)", "md_AGENT__INSTRUCTIONS.html", [
      [ "1. Core Architectural Directives", "md_AGENT__INSTRUCTIONS.html#autotoc_md1-core-architectural-directives", null ],
      [ "2. Conan 2.x Dependency Management", "md_AGENT__INSTRUCTIONS.html#autotoc_md2-conan-2x-dependency-management", null ],
      [ "3. RHI Material &amp; Rendering Pipeline", "md_AGENT__INSTRUCTIONS.html#autotoc_md3-rhi-material--rendering-pipeline", null ],
      [ "4. Interactive Controls &amp; Hotkeys", "md_AGENT__INSTRUCTIONS.html#autotoc_md4-interactive-controls--hotkeys", null ],
      [ "5. Web Client Runtime Architecture (<span class=\"tt\">web/js/</span>, <span class=\"tt\">web/app.js</span>)", "md_AGENT__INSTRUCTIONS.html#autotoc_md5-web-client-runtime-architecture-webjs-webappjs", null ]
    ] ],
    [ "Topics", "topics.html", "topics" ],
    [ "Namespaces", "namespaces.html", [
      [ "Namespace List", "namespaces.html", "namespaces_dup" ],
      [ "Namespace Members", "namespacemembers.html", [
        [ "All", "namespacemembers.html", "namespacemembers_dup" ],
        [ "Functions", "namespacemembers_func.html", null ],
        [ "Variables", "namespacemembers_vars.html", null ],
        [ "Typedefs", "namespacemembers_type.html", null ],
        [ "Enumerations", "namespacemembers_enum.html", null ]
      ] ]
    ] ],
    [ "Concepts", "concepts.html", "concepts" ],
    [ "Classes", "annotated.html", [
      [ "Class List", "annotated.html", "annotated_dup" ],
      [ "Class Index", "classes.html", null ],
      [ "Class Hierarchy", "hierarchy.html", "hierarchy" ],
      [ "Class Members", "functions.html", [
        [ "All", "functions.html", "functions_dup" ],
        [ "Functions", "functions_func.html", "functions_func" ],
        [ "Variables", "functions_vars.html", "functions_vars" ],
        [ "Typedefs", "functions_type.html", null ],
        [ "Related Symbols", "functions_rela.html", null ]
      ] ]
    ] ],
    [ "Files", "files.html", [
      [ "File List", "files.html", "files_dup" ],
      [ "File Members", "globals.html", [
        [ "All", "globals.html", null ],
        [ "Functions", "globals_func.html", null ],
        [ "Variables", "globals_vars.html", null ],
        [ "Typedefs", "globals_type.html", null ],
        [ "Macros", "globals_defs.html", null ]
      ] ]
    ] ]
  ] ]
];

var NAVTREEINDEX =
[
"AabbRenderer_8cpp.html",
"classSpritesAndBillboardsSample.html#a532f6667961e6d0eecc2191d415b9399",
"classbgl_1_1app_1_1Application.html#a3b17dcfeb9a69a97a363f490bc69adfb",
"classbgl_1_1app_1_1Application.html#ae75c9165ea8ff4e67cc778998304ba51",
"classbgl_1_1core_1_1Gamepad.html#a224cf08b1f21168ae4f4d613d1d1010d",
"classbgl_1_1engine_1_1EngineCore.html#a07329cd7da0f1bc3f75380c19bdb1170",
"classbgl_1_1engine_1_1InputState.html#ae578de108322d8d41331f1cd2c9b6351",
"classbgl_1_1gpu_1_1DynamicUniformRing.html#a366bfc19cfc8ab6f17b5f80b6c5ec89b",
"classbgl_1_1gpu_1_1PipelineManager.html#a19c6e4abb06468b7ecfac61c31e5eb62",
"classbgl_1_1gpu_1_1PipelineManager.html#a6d318ec4f2429056e0306c49e4a114b2",
"classbgl_1_1gpu_1_1PipelineManager.html#acf147b2f24e3d33191396a54cf6b3daa",
"classbgl_1_1gpu_1_1PostProcessPass.html#a6f82a5ef20a0bcf57b40979224aa7640",
"classbgl_1_1gpu_1_1RayTracingPass.html#a093965ee2bbd24c36515cf80f54fa81a",
"classbgl_1_1gpu_1_1RayTracingPass.html#ae5cf715efbf0baf838245c7ba7843d5a",
"classbgl_1_1gpu_1_1ShadowPass.html#ab6cfc4c1fb9c70d9fc276e63cc4f410f",
"classbgl_1_1gui_1_1Widget.html#a37d174020bc8adf6cf1438b4bc7d5d0f",
"classbgl_1_1rhi_1_1Device.html#a5a68ae7fcad6fbed021babc470cb84d8",
"classbgl_1_1rhi_1_1Unique.html#ae33342a895b8a970611b1e431e1b1a28",
"classbgl_1_1ui_1_1UiContext.html#a00e87de02d798bc98cd095967ba15497",
"classbgl_1_1ui_1_1UiContext.html#a7d0fee8d48efdb9df4552695b6d961b0",
"classbgl_1_1ui_1_1UiWidget.html#a20816cc1cf3b671a63fa7bc81a30e14f",
"classbgl_1_1ui_1_1font_1_1FontAtlas.html#a7fc1a3f6b0589cb7cb078714912bc617",
"index.html#desktop-controls",
"namespacebgl.html#a7d4c48a119b88ef59ddd5d31e10f6cf8ae93f994f01c537c4e2f7d8528c3eb5e9",
"namespacebgl_1_1gui.html#a8a4ade22e81bbd69abaa050bb868a834",
"namespacebgl_1_1scene.html#a2359348700578ab860475a3f2b3d298faef29f33be104de46a467e837d46afeca",
"structbgl_1_1Engine_1_1Impl.html#a435880a56ab43b5dffa486044be5801d",
"structbgl_1_1app_1_1Application_1_1HudTelemetryStats.html#a6cea89f68df25ebebed8fc1df892eb23",
"structbgl_1_1core_1_1GamepadState.html#ac5f6993931ed96ac8d181ecc53686827",
"structbgl_1_1gpu_1_1FrameView.html#acdf4f975be44e55135662845d618aa7f",
"structbgl_1_1gpu_1_1RayTracingPass_1_1GbufDraw.html",
"structbgl_1_1gpu_1_1SpriteRenderer_1_1DrawBatch.html",
"structbgl_1_1gui_1_1GroupDesc.html",
"structbgl_1_1gui_1_1TextInputDesc.html#ae0c4e1cfd79cb3b68a6da2fb584cb351",
"structbgl_1_1rhi_1_1BlendState.html#a29547a8fc60fcd9d57c0f52bbe254e00",
"structbgl_1_1rhi_1_1RenderPipelineDesc.html#a33e5f4ceecac13bb07232063c3d02b38",
"structbgl_1_1rhi_1_1cmd_1_1DrawIndirect.html#a3af8728e735116f6867f0072323b98e4",
"structbgl_1_1scene_1_1Material.html#a93df15d0043ce903e485cd8fda907135",
"structbgl_1_1scene_1_1Skin.html#a01936ffb6d03293caaf2910be82cb4d6",
"structbgl_1_1ui_1_1ColorPickerDesc.html#a5dde30b16440692523883b685864ebef",
"structbgl_1_1ui_1_1LoadingScreenDesc.html",
"structbgl_1_1ui_1_1ProgressDesc.html#a05022fe183b6ac8cf53656ea89b4c5c9",
"structbgl_1_1ui_1_1TextStyle.html#a608db5d2d7f7db9080a0a6821d13032f",
"structbgl_1_1ui_1_1UiContext_1_1QueuedToast.html",
"structbgl_1_1ui_1_1UiVertex.html#aa2bfbb2f79428fcf60ed0f1252a5fe87",
"wasm__bridge_8cpp.html#a586ac07ba46d7f2d66ea1d28aa8f5083"
];

var SYNCONMSG = 'click to disable panel synchronization';
var SYNCOFFMSG = 'click to enable panel synchronization';
var LISTOFALLMEMBERS = 'List of all members';