/**
 * @file test_web_unit.js
 * @brief Comprehensive Unit Test Suite for bgl-Engine Web Runtime (web/app.js).
 *
 * Exhaustively tests:
 * 1. Matrix & Vector Math (Identity, Multiply, Perspective, LookAt, Inverse-Transpose Normal Matrix, Degenerate Matrix Fallback)
 * 2. glTF 2.0 / GLB Container Parsing (Magic 0x46546C67, Header Lengths, Truncated Buffers, JSON Chunks, AABB Extents & Telemetry)
 * 3. Physically Based Rendering (PBR) & Cook-Torrance Math (GGX NDF, Smith Visibility, Schlick Fresnel, Tonemapping, sRGB Gamma)
 * 4. Cotangent Frame, Sculptural Bump Mapping & POM (Analytic 2x2 Solvers, glTF Tangent-Space Alignment, Self-Shadowing, Cavity Occlusion)
 * 5. WebGPU Uniform Buffer Layout & Memory Safety (std140 Alignment, 512-Byte Scratch Buffer, 80-Float Struct, Bit Flags Packing)
 * 6. Reactive State, Camera Controls & UI Handlers (Feature Toggles, Slider Clamping, Gimbal Lock Prevention, Pitch Bounds)
 */
const fs = require('fs');
const assert = require('assert');
const path = require('path');

// ============================================================================
// 1. Browser & WebGPU Mock Environment Setup
// ============================================================================
const mockCanvas = {
  clientWidth: 1280,
  clientHeight: 720,
  width: 1280,
  height: 720,
  eventListeners: {},
  addEventListener(event, fn) {
    this.eventListeners[event] = this.eventListeners[event] || [];
    this.eventListeners[event].push(fn);
  },
  getContext(type) {
    return {
      configure: () => {},
      getCurrentTexture: () => ({ createView: () => ({ id: 'mock-swapchain-view' }) })
    };
  }
};

const domElements = new Map();
function getOrCreateMockElement(id) {
  if (!domElements.has(id)) {
    domElements.set(id, {
      id,
      textContent: '',
      innerHTML: '',
      style: {},
      dataset: {},
      options: [],
      children: [],
      replaceChildren() { this.children = []; },
      classList: {
        classes: new Set(),
        add(c) { this.classes.add(c); },
        remove(c) { this.classes.delete(c); },
        toggle(c, force) {
          if (force === undefined) {
            if (this.classes.has(c)) this.classes.delete(c);
            else this.classes.add(c);
          } else if (force) {
            this.classes.add(c);
          } else {
            this.classes.delete(c);
          }
        },
        contains(c) { return this.classes.has(c); }
      },
      appendChild(child) {
        if (child) this.children.push(child);
        return child;
      },
      append(...nodes) {
        for (const n of nodes) {
          if (n !== null && n !== undefined) this.children.push(n);
        }
      },
      removeChild: () => {},
      addEventListener: () => {},
      removeEventListener: () => {},
      setAttribute: () => {},
      getAttribute: () => '',
      querySelector: () => null,
      querySelectorAll: () => []
    });
  }
  return domElements.get(id);
}

global.document = {
  getElementById: (id) => (id === 'canvas' ? mockCanvas : getOrCreateMockElement(id)),
  querySelector: () => null,
  querySelectorAll: () => [],
  createElement: (tag) => {
    const el = getOrCreateMockElement(`created-${tag}-${Math.random()}`);
    el.tagName = tag.toUpperCase();
    return el;
  },
  createTextNode: (text) => ({ nodeType: 3, textContent: String(text) }),
  addEventListener: () => {},
  readyState: 'loading' // Prevent automatic bootstrap execution during unit tests
};

global.window = {
  innerWidth: 1280,
  innerHeight: 720,
  devicePixelRatio: 2.0,
  isSecureContext: true,
  addEventListener: () => {},
  removeEventListener: () => {},
  document: global.document,
  location: { protocol: 'https:', host: 'localhost:8080', pathname: '/web/index.html', search: '' }
};

global.navigator = {
  userAgent: 'Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/130.0.0.0 Safari/537.36',
  gpu: {
    requestAdapter: async () => ({
      info: { vendor: 'NVIDIA Corporation', architecture: 'Ada Lovelace' },
      requestDevice: async () => ({
        queue: { writeBuffer: () => {}, writeTexture: () => {}, copyExternalImageToTexture: () => {}, submit: () => {} },
        createBuffer: (d) => ({ size: d.size, destroy: () => {} }),
        createTexture: (d) => ({ size: d.size, format: d.format, createView: () => ({}), destroy: () => {} }),
        createSampler: () => ({}),
        createBindGroupLayout: () => ({}),
        createPipelineLayout: () => ({}),
        createShaderModule: (d) => ({ code: d.code }),
        createRenderPipeline: (d) => d,
        createBindGroup: (d) => d
      }),
      getPreferredCanvasFormat: () => 'bgra8unorm'
    })
  }
};

global.performance = { now: () => 1000 };
global.requestAnimationFrame = (fn) => 1;
global.cancelAnimationFrame = (id) => {};
global.Blob = class { constructor(b, o) { this.bytes = b; this.opts = o; } };
global.createImageBitmap = async () => ({ width: 64, height: 64 });
global.caches = {
  open: async () => ({ match: async () => null, put: async () => {}, delete: async () => true, keys: async () => [] }),
  has: async () => false,
  delete: async () => true
};

global.GPUTextureUsage = { COPY_SRC: 1, COPY_DST: 2, TEXTURE_BINDING: 4, STORAGE_BINDING: 8, RENDER_ATTACHMENT: 16 };
global.GPUBufferUsage = { MAP_READ: 1, MAP_WRITE: 2, COPY_SRC: 4, COPY_DST: 8, INDEX: 16, VERTEX: 32, UNIFORM: 64, STORAGE: 128 };
global.GPUShaderStage = { VERTEX: 1, FRAGMENT: 2, COMPUTE: 4 };

(async () => {
// Load ES2022 modular web client entry point (populates globalThis/window hooks too)
await import('../web/app.js');
const {
  BglState,
  BglWebGpuRenderer,
  BglGltf,
  BglSceneTools,
  BglControls,
  BglWasmBridge,
  BglLogger,
  BglModelCache,
  mat4
} = {
  BglState: window.BglState,
  BglWebGpuRenderer: window.BglWebGpuRenderer,
  BglGltf: window.BglGltf,
  BglSceneTools: window.BglSceneTools || globalThis.BglSceneTools,
  BglControls: window.BglControls || globalThis.BglControls,
  BglWasmBridge: window.BglWasmBridge || globalThis.BglWasmBridge,
  BglLogger: window.BglLogger,
  BglModelCache: window.BglModelCache,
  mat4: window.BglWebGpuRenderer.mat4,
};

assert(BglState, 'window.BglState must be defined');
assert(BglWebGpuRenderer, 'window.BglWebGpuRenderer must be defined');
assert(BglGltf, 'window.BglGltf must be defined');
assert(mat4, 'BglWebGpuRenderer.mat4 must be defined');

// ============================================================================
// Test Suite Runner Infrastructure
// ============================================================================
let totalTests = 0;
let passedTests = 0;
let failedTests = 0;
const failures = [];

function suite(name, testFn) {
  console.log(`\n================================================================================`);
  console.log(` Suite: ${name}`);
  console.log(`================================================================================`);
  testFn();
}

function test(name, fn) {
  totalTests++;
  try {
    fn();
    passedTests++;
    console.log(`  ✓ ${name}`);
  } catch (err) {
    failedTests++;
    failures.push({ name, error: err });
    console.error(`  ✗ FAIL: ${name}`);
    console.error(`    ${err.message}`);
  }
}

function approxEq(a, b, eps = 1e-5) {
  return Math.abs(a - b) <= eps;
}


  async function asyncTest(name, fn) {
    totalTests++;
    try {
      await fn();
      passedTests++;
      console.log(`  ✓ ${name}`);
    } catch (err) {
      failedTests++;
      failures.push({ name, error: err });
      console.error(`  ✗ FAIL: ${name}`);
      console.error(`    ${err.message}`);
    }
  }

  const ctx = {
    suite, test, asyncTest, approxEq,
    BglState, BglWebGpuRenderer, BglGltf, BglSceneTools, BglControls, BglWasmBridge, BglLogger, BglModelCache, mat4,
  };

  await require('./web/suite_math_gltf_pbr.js')(ctx);
  require('./web/suite_state_weather_anim.js')(ctx);
  await require('./web/suite_lod_security_compat.js')(ctx);

  console.log(` UNIT TEST EXECUTION COMPLETE`);
  const passPct = totalTests > 0 ? Math.round((passedTests / totalTests) * 100) : 0;
  console.log(` Total Tests:  ${totalTests}`);
  console.log(` Passed Tests: ${passedTests} (${passPct}%)`);
  console.log(` Failed Tests: ${failedTests}`);
  console.log('================================================================================');

  if (failedTests > 0) {
    console.error('\nFailures Summary:');
    failures.forEach((f, idx) => {
      console.error(`  ${idx + 1}. ${f.name}`);
      console.error(`     ${f.error.stack || f.error.message}`);
    });
    process.exit(1);
  } else {
    console.log(`✓ All ${totalTests} web viewer unit tests PASSED successfully!\n`);
    process.exit(0);
  }
})();
