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
    [ "bgl Engine (v1.4.1)", "index.html", "index" ],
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
      [ "4. Color-Space &amp; Depth Conventions", "md_docs_2WGSL__SHADER__CONTRACTS.html#autotoc_md4-color-space--depth-conventions", null ]
    ] ],
    [ "bgl-Engine AAA Feature Roadmap &amp; Module Architecture Report", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html", [
      [ "1. Application Layer (<span class=\"tt\">apps/viewer/</span> &amp; <span class=\"tt\">web/</span>)", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md1-application-layer-appsviewer--web", [
        [ "1.1 Live Material &amp; Post-FX Inspector", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md11-live-material--post-fx-inspector", null ],
        [ "1.2 GPU Pass Profiler &amp; Diagnostic Views", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md12-gpu-pass-profiler--diagnostic-views", null ],
        [ "1.3 High-Resolution Offscreen Capture &amp; Material Variants", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md13-high-resolution-offscreen-capture--material-variants", null ]
      ] ],
      [ "2. <span class=\"tt\">bgl_rhi</span> Module (<span class=\"tt\">src/rhi/</span>)", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md2-bgl_rhi-module-srcrhi", null ],
      [ "3. <span class=\"tt\">bgl_gpu</span> Module (<span class=\"tt\">src/gpu/</span> &amp; <span class=\"tt\">src/gpu/shaders/</span>)", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md3-bgl_gpu-module-srcgpu--srcgpushaders", [
        [ "3.1 4-Cascade Shadow Maps (Texel-Snapped CSM)", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md31-4-cascade-shadow-maps-texel-snapped-csm", null ],
        [ "3.2 Temporal Anti-Aliasing (TAA) &amp; Motion Vectors", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md32-temporal-anti-aliasing-taa--motion-vectors", null ],
        [ "3.3 256-Bin Luminance Histogram Auto-Exposure", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md33-256-bin-luminance-histogram-auto-exposure", null ],
        [ "3.4 Roughness-Aware Hi-Z SSR &amp; Ambient-Only GTAO", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md34-roughness-aware-hi-z-ssr--ambient-only-gtao", null ],
        [ "3.5 GPU-Driven Indirect Culling &amp; Compute Skinning", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md35-gpu-driven-indirect-culling--compute-skinning", null ]
      ] ],
      [ "4. <span class=\"tt\">bgl_scene</span> Module (<span class=\"tt\">src/scene/</span>)", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md4-bgl_scene-module-srcscene", null ],
      [ "5. <span class=\"tt\">bgl_ui</span> Module (<span class=\"tt\">src/ui/</span>)", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md5-bgl_ui-module-srcui", null ],
      [ "6. <span class=\"tt\">bgl_engine</span> (<span class=\"tt\">src/engine/</span>) &amp; <span class=\"tt\">bgl_audio</span> (<span class=\"tt\">src/audio/</span>)", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md6-bgl_engine-srcengine--bgl_audio-srcaudio", null ],
      [ "7. Browser WebGPU (<span class=\"tt\">web/js/</span>) &amp; WebAssembly (<span class=\"tt\">src/wasm/</span>)", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md7-browser-webgpu-webjs--webassembly-srcwasm", null ],
      [ "8. Testing &amp; CI (<span class=\"tt\">tests/</span>, <span class=\"tt\">.github/workflows/</span>)", "md_docs_2AAA__FEATURE__ROADMAP__REPORT.html#autotoc_md8-testing--ci-tests-githubworkflows", null ]
    ] ],
    [ "ADR 0001: Generational 64-Bit RHI Handles &amp; RAII Ownership", "md_docs_2ADR_20001-rhi-generational-handles.html", null ],
    [ "ADR 0002: Linear HDR Working Space &amp; sRGB Surface Parity", "md_docs_2ADR_20002-color-space-and-depth-conventions.html", null ],
    [ "ADR 0003: WASM &amp; Native WebGPU Unification via <span class=\"tt\">emdawnwebgpu</span>", "md_docs_2ADR_20003-wasm-emdawnwebgpu-unification.html", null ],
    [ "Changelog", "md_CHANGELOG.html", [
      [ "[Unreleased]", "md_CHANGELOG.html#unreleased", null ],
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
    [ "Feature Roadmap &amp; Physics Integration Analysis for <span class=\"tt\">bgl-Engine</span>", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html", [
      [ "Table of Contents", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#table-of-contents-1", null ],
      [ "Part I — High-Impact New Features &amp; Architectural Upgrades", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#part-i--high-impact-new-features--architectural-upgrades", [
        [ "A. Architecture Convergence &amp; Completing Partially Wired Core Subsystems (Priority 1)", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#a-architecture-convergence--completing-partially-wired-core-subsystems-priority-1", [
          [ "A1. True C++23 -&gt; WASM/WebGPU Convergence Replacing the Dual-Engine Split", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#a1-true-c23---wasmwebgpu-convergence-replacing-the-dual-engine-split", null ],
          [ "A2. GPU-Driven <span class=\"tt\">DrawIndexedIndirect</span>, Wired <span class=\"tt\">GpuCuller</span>/<span class=\"tt\">GpuRayPicker</span> &amp; <span class=\"tt\">ScratchArena</span>", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#a2-gpu-driven-drawindexedindirect-wired-gpucullergpuraypicker--scratcharena", null ],
          [ "A3. Split-Pass <span class=\"tt\">AlphaMode::Blend</span> &amp; <span class=\"tt\">opaqueColorCopyTexture_</span> (Core Implemented)", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#a3-split-pass-alphamodeblend--opaquecolorcopytexture_-core-implemented", null ]
        ] ],
        [ "B. Graphics &amp; Rendering Pipeline Upgrades", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#b-graphics--rendering-pipeline-upgrades", [
          [ "B1. True Depth/Normal GTAO + Dual-Kawase/Mip HDR Bloom + SSR", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#b1-true-depthnormal-gtao--dual-kawasemip-hdr-bloom--ssr", null ],
          [ "B2. Cascaded Shadow Maps (CSM) + Spot/Point Light Shadow Atlas + PCSS", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#b2-cascaded-shadow-maps-csm--spotpoint-light-shadow-atlas--pcss", null ],
          [ "B3. Full Reverse-Z (<span class=\"tt\">[1, 0]</span>) &amp; Temporal Anti-Aliasing (TAA) / SMAA", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#b3-full-reverse-z-1-0--temporal-anti-aliasing-taa--smaa", null ],
          [ "B4. GPU Compute Particle System &amp; Froxel Volumetric Fog", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#b4-gpu-compute-particle-system--froxel-volumetric-fog", null ]
        ] ],
        [ "C. Asset Pipeline, Geometry, glTF Completeness &amp; Spatial/Animation", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#c-asset-pipeline-geometry-gltf-completeness--spatialanimation", [
          [ "C1. Closing Verified glTF 2.0/2.1, Material &amp; Texture Decoder Gaps", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#c1-closing-verified-gltf-2021-material--texture-decoder-gaps", null ],
          [ "C2. Quadric Error Metric (QEM) Simplifier &amp; Compute Morph Baking (&gt;8 Targets)", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#c2-quadric-error-metric-qem-simplifier--compute-morph-baking-8-targets", null ],
          [ "C3. Dynamic 3D BVH + 2-Pass GPU Hi-Z Occlusion Culling", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#c3-dynamic-3d-bvh--2-pass-gpu-hi-z-occlusion-culling", null ],
          [ "C4. Animation Crossfade Blending, State Machine &amp; Inverse Kinematics (IK)", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#c4-animation-crossfade-blending-state-machine--inverse-kinematics-ik", null ]
        ] ],
        [ "D. Editor UX, Interaction, Audio &amp; Developer Tooling", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#d-editor-ux-interaction-audio--developer-tooling", [
          [ "D1. Expanding <span class=\"tt\">ImmediateUI</span>, 3D Transform Gizmos, Scene Inspector &amp; GLB Export", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#d1-expanding-immediateui-3d-transform-gizmos-scene-inspector--glb-export", null ],
          [ "D2. Modular WGSL Pipeline, Live Hot-Reload (Implemented) &amp; Render-Pass Inspector", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#d2-modular-wgsl-pipeline-live-hot-reload-implemented--render-pass-inspector", null ],
          [ "D3. Embedded <span class=\"tt\">KHR_audio</span> Memory Decoding &amp; WebAudio Backend", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#d3-embedded-khr_audio-memory-decoding--webaudio-backend", null ]
        ] ],
        [ "E. Quality Assurance, Profiling &amp; CI/CD", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#e-quality-assurance-profiling--cicd", [
          [ "E1. Real Headless GPU Golden Images, Timestamp Queries &amp; Full Engine WASM CI", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#e1-real-headless-gpu-golden-images-timestamp-queries--full-engine-wasm-ci", null ]
        ] ]
      ] ],
      [ "Part II — Physics Engine: Feasibility &amp; Integration Blueprint", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#part-ii--physics-engine-feasibility--integration-blueprint", [
        [ "1. Executive Assessment: Should a Physics Engine Be Added?", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#autotoc_md1-executive-assessment-should-a-physics-engine-be-added", null ],
        [ "2. Selecting the Right Physics Engine", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#autotoc_md2-selecting-the-right-physics-engine", null ],
        [ "3. Integration Architecture in <span class=\"tt\">bgl-Engine</span>", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#autotoc_md3-integration-architecture-in-bgl-engine", [
          [ "3.1 Build, Conan &amp; Module Dependencies (<span class=\"tt\">libbgl_physics</span>)", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#autotoc_md31-build-conan--module-dependencies-libbgl_physics", null ],
          [ "3.2 <span class=\"tt\">bgl::physics</span> Interface, <span class=\"tt\">ThreadPool</span> &amp; Arena Integration", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#autotoc_md32-bglphysics-interface-threadpool--arena-integration", null ],
          [ "3.3 Fixed-Timestep Accumulator in Frame Loop", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#autotoc_md33-fixed-timestep-accumulator-in-frame-loop", null ],
          [ "3.4 Data Synchronization Across <span class=\"tt\">Scene</span>, <span class=\"tt\">Camera</span>, <span class=\"tt\">AabbRenderer</span> &amp; <span class=\"tt\">SoundEngine</span>", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#autotoc_md34-data-synchronization-across-scene-camera-aabbrenderer--soundengine", null ]
        ] ]
      ] ],
      [ "Part III — Prioritized Implementation Roadmap (Waves 1–4)", "md_docs_2FEATURE__AND__PHYSICS__REPORT.html#part-iii--prioritized-implementation-roadmap-waves-14", null ]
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
"classbgl_1_1app_1_1Application.html#a41aa2cbfb2841bcdc1c07a0c1d41e2ca",
"classbgl_1_1app_1_1Application.html#af071449ccf1c4f82846171707e5caebd",
"classbgl_1_1core_1_1MemoryPool.html",
"classbgl_1_1engine_1_1EngineCore.html#a25cb528fbc09c449017b9fb2cb4a8525",
"classbgl_1_1gpu_1_1AabbRenderer.html#a5dbca9857589966275b955515f520467",
"classbgl_1_1gpu_1_1GpuCuller.html#a20095a3148821f566ffc2aee9f7de6d6",
"classbgl_1_1gpu_1_1PipelineManager.html#a1ffe1e30c36c30135f357cf63a190f4a",
"classbgl_1_1gpu_1_1PipelineManager.html#a761ee9fb1826fbeaa8403ab969148439",
"classbgl_1_1gpu_1_1PipelineManager.html#ad751882ba8a12fe2d80121885724cbc7",
"classbgl_1_1gpu_1_1PostProcessPass.html#a8793121657cbac15e3cda42d42add225",
"classbgl_1_1gpu_1_1RayTracingPass.html#a2aef8148d4e79ce3bcdc1d67e9fa3fb6",
"classbgl_1_1gpu_1_1RayTracingPass.html#af6efcad255103d5af265690065142ccc",
"classbgl_1_1gpu_1_1ShadowPass.html#af2ebf671f6ca6e50a60d3eefec46ca67",
"classbgl_1_1gui_1_1Widget.html#a5baec57e8ad7fe96db0a81df884a3244",
"classbgl_1_1rhi_1_1Device.html#a9f15d1d0a7d0b6514b581845d379b1c0",
"classbgl_1_1scene_1_1AssetManager.html#a9a573ac07306c6b9da4eb89c434524bd",
"classbgl_1_1ui_1_1UiContext.html#a0e44c6cb6c8448709bd5378f2eb8aad1",
"classbgl_1_1ui_1_1UiContext.html#a904668ba32684a849be313d14c51fcbe",
"classbgl_1_1ui_1_1UiWidget.html#a61177ad06fae57a774e136d2755e3e33",
"classbgl_1_1ui_1_1font_1_1FontAtlas.html#ada6ffd33185bec7364379cfb977f1527",
"md_CHANGELOG.html#atmospheric-weather-simulation-rain-snow-fog-smoke-dynamic-daynight-cycle--sponza-webgpu-texturing",
"namespacebgl.html#a84bfcdfd23de36e04bfb948d1ac61172",
"namespacebgl_1_1gui.html#ac1818542dcf1358dd1c334bdf573f441",
"namespacebgl_1_1scene.html#ad679fbe8aa4dd201e5b0fa1864f9882fabc050383dcd36a2e1f9481e562332cfa",
"structbgl_1_1Engine_1_1Impl.html#ad60949a61eee95f801d83c9135bd249f",
"structbgl_1_1app_1_1Application_1_1HudTelemetryStats.html#adfe954de4996ae7c98a5003cb054f89e",
"structbgl_1_1core_1_1NetworkFetcher_1_1ScopedAllowLoopbackHttpForTests.html#a2397e305330970ef57be7c75dbfb2ea0",
"structbgl_1_1gpu_1_1MaterialUniforms.html#a2a7025bb347834264f32f9c6c007a372",
"structbgl_1_1gpu_1_1RtCpuHit.html#a21413c97e81961245b8dbc1c9b939181",
"structbgl_1_1gpu_1_1VertexAndInstanceLayoutStorage.html#a3197a3b97b2af7545e7ed8be69704d62",
"structbgl_1_1gui_1_1MessageBoxDesc.html#a390a909729ab8dba12db8d805f107a57",
"structbgl_1_1gui_1_1TreeNodeDesc.html#a74e77b91f23a308241af721981414b7a",
"structbgl_1_1rhi_1_1DeviceCapabilities.html#a1157d957519ae25fd3808551a85e5197",
"structbgl_1_1rhi_1_1SlotPool_1_1Slot.html",
"structbgl_1_1rhi_1_1cmd_1_1SetStencilReference.html#a7b9259a56f4038bfdef9bfdd6fe348ca",
"structbgl_1_1scene_1_1MeshPrimitive.html#a47548a025c1b3e245e1ed3d6ddc6f5ff",
"structbgl_1_1scene_1_1TextureGpuResource.html#a544d00a3b03ea719b51670b453e31c05",
"structbgl_1_1ui_1_1ContextMenuState.html#a4fca8581be19ff20a32b4a601561d225",
"structbgl_1_1ui_1_1OptionDesc.html#a881df0fe6e27de1c6f6ab58becd76d8a",
"structbgl_1_1ui_1_1SliderData.html#a4d5c38b2b185a9df89c12dc5bba9607b",
"structbgl_1_1ui_1_1TreeNodeData.html",
"structbgl_1_1ui_1_1UiInputState.html#a47265ac4deb515e7f330749377c854b4",
"structbgl_1_1ui_1_1WidgetStyle.html#ae0e8028274fb058aa0a721107abacc29"
];

var SYNCONMSG = 'click to disable panel synchronization';
var SYNCOFFMSG = 'click to enable panel synchronization';
var LISTOFALLMEMBERS = 'List of all members';