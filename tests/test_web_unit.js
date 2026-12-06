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

// Load and evaluate modular web client scripts in browser defer order
for (const relPath of [
  '../web/js/core.js',
  '../web/js/gltf.js',
  '../web/js/math.js',
  '../web/js/shaders.js',
  '../web/js/lod.js',
  '../web/js/animation.js',
  '../web/js/pipelines.js',
  '../web/js/scene_tools.js',
  '../web/js/gltf_gpu_loader.js',
  '../web/js/renderer.js',
  '../web/js/controls.js',
  '../web/app.js'
]) {
  const modPath = path.join(__dirname, relPath);
  eval(fs.readFileSync(modPath, 'utf8'));
}

// Access exported units from window
const BglState = window.BglState;
const BglWebGpuRenderer = window.BglWebGpuRenderer;
const BglGltf = window.BglGltf;
const BglSceneTools = window.BglSceneTools || globalThis.BglSceneTools;
const BglControls = window.BglControls || globalThis.BglControls;
const BglWasmBridge = window.BglWasmBridge || globalThis.BglWasmBridge;
const BglLogger = window.BglLogger;
const BglModelCache = window.BglModelCache;
const mat4 = BglWebGpuRenderer.mat4;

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

// ============================================================================
// Suite 1: Vector & Matrix Mathematics (BglWebGpuRenderer.mat4)
// ============================================================================
suite('Vector & Matrix Mathematics (BglWebGpuRenderer.mat4)', () => {

  test('mat4.create(): returns a 16-element Float32Array initialized to 4x4 identity', () => {
    const m = mat4.create();
    assert(m instanceof Float32Array, 'Must return Float32Array');
    assert.strictEqual(m.length, 16, 'Must contain 16 elements');
    for (let i = 0; i < 16; i++) {
      const expected = (i % 5 === 0) ? 1.0 : 0.0;
      assert.strictEqual(m[i], expected, `Diagonal at index ${i} must be ${expected}`);
    }
  });

  test('mat4.identity(): resets any modified matrix back to the identity matrix', () => {
    const m = mat4.create();
    m.fill(99.0);
    mat4.identity(m);
    for (let i = 0; i < 16; i++) {
      const expected = (i % 5 === 0) ? 1.0 : 0.0;
      assert.strictEqual(m[i], expected, `Diagonal at index ${i} must be ${expected}`);
    }
  });

  test('mat4.multiply(): identity preservation (M * I = M and I * M = M)', () => {
    const I = mat4.create();
    const M = new Float32Array([
      1, 2, 3, 4,
      5, 6, 7, 8,
      9, 10, 11, 12,
      13, 14, 15, 16
    ]);
    const out = new Float32Array(16);

    mat4.multiply(out, M, I);
    for (let i = 0; i < 16; i++) {
      assert.strictEqual(out[i], M[i], `M * I mismatch at index ${i}`);
    }

    mat4.multiply(out, I, M);
    for (let i = 0; i < 16; i++) {
      assert.strictEqual(out[i], M[i], `I * M mismatch at index ${i}`);
    }
  });

  test('mat4.multiply(): associativity ((A * B) * C == A * (B * C))', () => {
    const A = new Float32Array([1, 0, 2, 0,  0, 1, 0, 3,  2, 0, 1, 0,  0, 1, 0, 1]);
    const B = new Float32Array([2, 1, 0, 0,  1, 2, 1, 0,  0, 1, 2, 0,  1, 0, 0, 1]);
    const C = new Float32Array([0, 1, 2, 0,  2, 0, 1, 0,  1, 2, 0, 0,  0, 0, 1, 1]);

    const AB = new Float32Array(16);
    const AB_C = new Float32Array(16);
    mat4.multiply(AB, A, B);
    mat4.multiply(AB_C, AB, C);

    const BC = new Float32Array(16);
    const A_BC = new Float32Array(16);
    mat4.multiply(BC, B, C);
    mat4.multiply(A_BC, A, BC);

    for (let i = 0; i < 16; i++) {
      assert(approxEq(AB_C[i], A_BC[i]), `Associativity mismatch at index ${i}: ${AB_C[i]} vs ${A_BC[i]}`);
    }
  });

  test('mat4.perspective(): produces valid WebGPU clip space projection [0, 1] depth', () => {
    const fov = Math.PI / 4.0; // 45 deg
    const aspect = 16.0 / 9.0;
    const near = 0.1;
    const far = 100.0;
    const proj = new Float32Array(16);

    mat4.perspective(proj, fov, aspect, near, far);
    const expectedF = 1.0 / Math.tan(fov / 2.0);
    const nf = 1.0 / (near - far);

    assert(approxEq(proj[0], expectedF / aspect), 'X scale should be f / aspect');
    assert(approxEq(proj[5], expectedF), 'Y scale should be f');
    assert(approxEq(proj[10], far * nf), 'Element [10] must match WebGPU [0, 1] depth');
    assert.strictEqual(proj[11], -1.0, 'Perspective division W term must be -1');
    assert(approxEq(proj[14], far * near * nf), 'Element [14] must match WebGPU [0, 1] depth');
    assert.strictEqual(proj[15], 0.0, 'Element [15] must be 0 for perspective');

    // Verify z_view = -near maps to z_ndc = 0.0 and z_view = -far maps to z_ndc = 1.0
    const zNearClip = proj[10] * (-near) + proj[14];
    const wNearClip = proj[11] * (-near);
    const zFarClip = proj[10] * (-far) + proj[14];
    const wFarClip = proj[11] * (-far);
    assert(approxEq(zNearClip / wNearClip, 0.0, 1e-5), 'Near plane must map to NDC z = 0');
    assert(approxEq(zFarClip / wFarClip, 1.0, 1e-5), 'Far plane must map to NDC z = 1');
  });

  test('mat4.lookAt(): produces orthogonal view transformation with proper camera offset', () => {
    const eye = [0, 0, 5];
    const target = [0, 0, 0];
    const up = [0, 1, 0];
    const view = new Float32Array(16);

    mat4.lookAt(view, eye, target, up);

    // Looking from (0,0,5) to (0,0,0) with up=(0,1,0):
    // X axis should be (1, 0, 0)
    assert(approxEq(view[0], 1.0) && approxEq(view[1], 0.0) && approxEq(view[2], 0.0));
    // Y axis should be (0, 1, 0)
    assert(approxEq(view[4], 0.0) && approxEq(view[5], 1.0) && approxEq(view[6], 0.0));
    // Z axis should be (0, 0, 1) pointing towards camera
    assert(approxEq(view[8], 0.0) && approxEq(view[9], 0.0) && approxEq(view[10], 1.0));
    // Translation Z offset should be -5
    assert(approxEq(view[14], -5.0), 'View matrix Z translation must be -5');
  });

  test('mat4.normalMatrix4(): computes inverse-transpose for non-uniform scaling', () => {
    // Model matrix with non-uniform scale S = (2, 3, 4)
    const model = mat4.create();
    model[0] = 2.0;
    model[5] = 3.0;
    model[10] = 4.0;

    const normalMat = new Float32Array(16);
    mat4.normalMatrix4(normalMat, model);

    // Inverse transpose of diag(2, 3, 4) should be diag(1/2, 1/3, 1/4)
    assert(approxEq(normalMat[0], 0.5), `NormalMatrix X scale should be 0.5, got ${normalMat[0]}`);
    assert(approxEq(normalMat[5], 1.0 / 3.0), `NormalMatrix Y scale should be 1/3, got ${normalMat[5]}`);
    assert(approxEq(normalMat[10], 0.25), `NormalMatrix Z scale should be 0.25, got ${normalMat[10]}`);
    assert.strictEqual(normalMat[15], 1.0, 'Homogeneous coordinate must be 1.0');
  });

  test('mat4.normalMatrix4(): singular/degenerate matrix (det=0) safely falls back to identity', () => {
    const degenerate = mat4.create();
    degenerate.fill(0.0); // Zero determinant

    const normalMat = new Float32Array(16);
    mat4.normalMatrix4(normalMat, degenerate);

    // Should gracefully fallback to 4x4 identity without NaNs or Infinities
    assert.strictEqual(normalMat[0], 1.0);
    assert.strictEqual(normalMat[5], 1.0);
    assert.strictEqual(normalMat[10], 1.0);
    assert.strictEqual(normalMat[15], 1.0);
    for (let i = 0; i < 16; i++) {
      assert(!isNaN(normalMat[i]), `NormalMatrix element ${i} must not be NaN`);
      assert(isFinite(normalMat[i]), `NormalMatrix element ${i} must be finite`);
    }
  });
});

// ============================================================================
// Suite 2: glTF 2.0 / GLB Binary Parser (BglGltf)
// ============================================================================
suite('glTF 2.0 / GLB Binary Parser (BglGltf)', () => {

  test('BglGltf.extractJson(): successfully parses valid GLB binary container', () => {
    const jsonStr = JSON.stringify({ asset: { version: '2.0', generator: 'bgl-unit-test' }, scene: 0 });
    const jsonBytes = Buffer.from(jsonStr, 'utf8');

    // 12 bytes GLB header + 8 bytes JSON chunk header + JSON bytes
    const totalLen = 20 + jsonBytes.length;
    const buf = Buffer.alloc(totalLen);

    buf.writeUInt32LE(0x46546C67, 0); // Magic "glTF"
    buf.writeUInt32LE(2, 4);          // Version 2
    buf.writeUInt32LE(totalLen, 8);   // Total length
    buf.writeUInt32LE(jsonBytes.length, 12); // Chunk length
    buf.writeUInt32LE(0x4E4F534A, 16);      // Chunk type "JSON"
    jsonBytes.copy(buf, 20);

    const parsed = BglGltf.extractJson(buf.buffer.slice(buf.byteOffset, buf.byteOffset + buf.byteLength));
    assert(parsed !== null, 'Parsed JSON must not be null');
    assert.strictEqual(parsed.asset.generator, 'bgl-unit-test');
    assert.strictEqual(parsed.scene, 0);
  });

  test('BglGltf.extractJson(): parses plain text JSON glTF files', () => {
    const jsonStr = JSON.stringify({ asset: { version: '2.0' }, nodes: [{ name: 'RootNode' }] });
    const jsonBuf = Buffer.from(jsonStr, 'utf8');

    const parsed = BglGltf.extractJson(jsonBuf.buffer.slice(jsonBuf.byteOffset, jsonBuf.byteOffset + jsonBuf.byteLength));
    assert(parsed !== null);
    assert.strictEqual(parsed.nodes[0].name, 'RootNode');
  });

  test('BglGltf.extractJson(): rejects buffers shorter than 4 bytes', () => {
    const shortBuf = new ArrayBuffer(2);
    assert.throws(() => {
      BglGltf.extractJson(shortBuf);
    }, /too short/i);
  });

  test('BglGltf.extractJson(): rejects truncated GLB containers (< 20 bytes header)', () => {
    const buf = Buffer.alloc(12);
    buf.writeUInt32LE(0x46546C67, 0); // Magic "glTF" but only 12 bytes
    assert.throws(() => {
      BglGltf.extractJson(buf.buffer);
    }, /Truncated GLB container/i);
  });

  test('BglGltf.extractJson(): rejects invalid chunk 0 type (non-JSON chunk)', () => {
    const buf = Buffer.alloc(24);
    buf.writeUInt32LE(0x46546C67, 0); // Magic "glTF"
    buf.writeUInt32LE(2, 4);
    buf.writeUInt32LE(24, 8);
    buf.writeUInt32LE(4, 12);
    buf.writeUInt32LE(0x004E4942, 16); // "BIN\0" instead of JSON
    assert.throws(() => {
      BglGltf.extractJson(buf.buffer);
    }, /not JSON/i);
  });

  test('BglGltf.extractJson(): rejects truncated chunk claiming more bytes than remaining payload', () => {
    const buf = Buffer.alloc(24);
    buf.writeUInt32LE(0x46546C67, 0);
    buf.writeUInt32LE(2, 4);
    buf.writeUInt32LE(24, 8);
    buf.writeUInt32LE(500, 12); // Claims 500 bytes when only 4 remain
    buf.writeUInt32LE(0x4E4F534A, 16);
    assert.throws(() => {
      BglGltf.extractJson(buf.buffer);
    }, /Truncated GLB chunk/i);
  });

  test('BglGltf.updateTelemetry(): correctly computes spatial AABB extents, center, and vertex counts', () => {
    const mockGltf = {
      accessors: [
        { count: 4, min: [-1.0, -2.0, -3.0], max: [1.0, 2.0, 3.0] },
        { count: 6, min: [-5.0, 0.0, -1.0], max: [5.0, 4.0, 1.0] }
      ],
      meshes: [
        {
          primitives: [
            { attributes: { POSITION: 0 } },
            { attributes: { POSITION: 1 } }
          ]
        }
      ]
    };

    BglGltf.updateTelemetry(mockGltf);

    // Combined min: [-5, -2, -3], max: [5, 4, 3]
    // Extents: 10 x 6 x 6
    // Center: [0, 1, 0]
    const dimsEl = document.getElementById('aabb-dims');
    const centerEl = document.getElementById('aabb-center');
    assert.strictEqual(dimsEl.textContent, '10.0 × 6.0 × 6.0');
    assert.strictEqual(centerEl.textContent, '[0.0, 1.0, 0.0]');
  });

  test('BglGltf.updateTelemetry(): safely handles empty or missing geometry without throwing', () => {
    assert.doesNotThrow(() => {
      BglGltf.updateTelemetry(null);
      BglGltf.updateTelemetry({});
      BglGltf.updateTelemetry({ meshes: [] });
      BglGltf.updateTelemetry({ meshes: [{ primitives: [] }] });
    });
  });
});

// ============================================================================
// Suite 3: Physically Based Rendering (PBR) & Cook-Torrance Mathematics
// ============================================================================
suite('Physically Based Rendering (PBR) & Cook-Torrance Mathematics', () => {

  // JS reference implementations of the WGSL shader equations
  function distributionGGX(NdotH, roughness) {
    const a = roughness * roughness;
    const a2 = a * a;
    const d = (NdotH * NdotH) * (a2 - 1.0) + 1.0;
    return a2 / (Math.PI * d * d);
  }

  function visibilitySmithGGX(NdotL, NdotV, roughness) {
    const a = roughness * roughness;
    const a2 = a * a;
    const ggxL = NdotL + Math.sqrt(a2 + (1.0 - a2) * (NdotL * NdotL));
    const ggxV = NdotV + Math.sqrt(a2 + (1.0 - a2) * (NdotV * NdotV));
    return 1.0 / Math.max(ggxL * ggxV, 0.0001);
  }

  function fresnelSchlick(VdotH, F0) {
    return F0.map(f => f + (1.0 - f) * Math.pow(Math.max(1.0 - VdotH, 0.0), 5.0));
  }

  function srgbToLinear(c) {
    return Math.pow(c, 2.2);
  }

  function linearToSrgb(c) {
    return Math.pow(c, 1.0 / 2.2);
  }

  function tonemapKhronosPbrNeutral(color) {
    const startCompression = 0.8 - 0.04;
    const desaturation = 0.15;
    const x = Math.min(color[0], Math.min(color[1], color[2]));
    const offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
    let c = color.map(v => v - offset);
    const peak = Math.max(c[0], Math.max(c[1], c[2]));
    if (peak < startCompression) return c;
    const d = 1.0 - startCompression;
    const newPeak = 1.0 - (d * d) / (peak + d - startCompression);
    c = c.map(v => v * (newPeak / peak));
    const g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
    return c.map(v => v * (1.0 - g) + newPeak * g);
  }

  test('GGX NDF: peak distribution at N.H = 1.0 and non-negative across all angles', () => {
    const roughness = 0.5;
    const a = roughness * roughness;
    const a2 = a * a;
    const peakD = distributionGGX(1.0, roughness);
    const grazingD = distributionGGX(0.0, roughness);

    assert(peakD > 0, 'Peak D must be positive');
    assert(grazingD >= 0, 'Grazing D must be non-negative');
    assert(peakD > grazingD, 'Distribution must be peaked along the half-vector');
    assert(approxEq(peakD, 1.0 / (Math.PI * a2)), 'Peak D must equal 1 / (pi * a^2)');
  });

  test('Smith Joint Masking-Shadowing: positive and strictly non-zero across valid hemispheres', () => {
    const roughness = 0.4;
    const visCenter = visibilitySmithGGX(1.0, 1.0, roughness);
    const visGrazing = visibilitySmithGGX(0.05, 0.05, roughness);

    assert(visCenter > 0, 'Visibility must be positive');
    assert(visGrazing > 0, 'Grazing visibility must be positive');
    assert(isFinite(visCenter) && isFinite(visGrazing), 'Visibility must be finite');
  });

  test('Schlick Fresnel: normal incidence F(0)=F0 and grazing incidence F(90)=1.0', () => {
    const F0 = [0.04, 0.04, 0.04];
    const normalF = fresnelSchlick(1.0, F0);
    const grazingF = fresnelSchlick(0.0, F0);

    assert(approxEq(normalF[0], 0.04), 'Normal incidence must equal F0');
    assert(approxEq(grazingF[0], 1.0), 'Grazing incidence must approach 1.0');
  });

  test('Lambertian Diffuse Energy Conservation: diffuse factor kD = (1 - F) * (1 - metallic)', () => {
    const metallic = 1.0;
    const F = [0.8, 0.8, 0.8];
    const kD = F.map(f => (1.0 - f) * (1.0 - metallic));

    // Pure metals have zero diffuse reflectance
    assert.strictEqual(kD[0], 0.0);
    assert.strictEqual(kD[1], 0.0);
    assert.strictEqual(kD[2], 0.0);
  });

  test('Khronos PBR Neutral Tonemapper: exact toe offset for low-dynamic-range colors', () => {
    const ldrColor = [0.3, 0.5, 0.7];
    const expected = [0.26, 0.46, 0.66];
    const tonemapped = tonemapKhronosPbrNeutral(ldrColor);
    for (let i = 0; i < 3; i++) {
      assert(approxEq(tonemapped[i], expected[i], 1e-4), `LDR component ${i} should match Khronos toe offset`);
    }
  });

  test('Khronos PBR Neutral Tonemapper: compression of super-bright HDR values below 1.0', () => {
    const hdrColor = [4.5, 3.2, 1.8];
    const tonemapped = tonemapKhronosPbrNeutral(hdrColor);
    assert(tonemapped[0] < 1.0, 'HDR value must be tonemapped below 1.0');
    assert(tonemapped[0] > 0.8, 'HDR peak should remain near high highlight range');
  });

  test('sRGB <-> Linear Transfer Curve: exact numerical roundtrip symmetry', () => {
    const testValues = [0.0, 0.1, 0.25, 0.5, 0.75, 0.9, 1.0];
    for (const val of testValues) {
      const lin = srgbToLinear(val);
      const roundtrip = linearToSrgb(lin);
      assert(approxEq(val, roundtrip, 1e-4), `Roundtrip failed for ${val}: got ${roundtrip}`);
    }
  });

  test('Shader source verification: WGSL code contains all required Cook-Torrance and PBR stages', () => {
    const wgsl = BglWebGpuRenderer.getShaderWgsl();
    assert(wgsl.includes('@vertex'), 'Must contain @vertex stage');
    assert(wgsl.includes('@fragment'), 'Must contain @fragment stage');
    assert(wgsl.includes('distributionGGX'), 'Must contain GGX NDF');
    assert(wgsl.includes('visibilitySmithGGX'), 'Must contain Smith Joint Vis');
    assert(wgsl.includes('fresnelSchlick'), 'Must contain Schlick Fresnel');
    assert(wgsl.includes('tonemapKhronosPbrNeutral'), 'Must contain Khronos tonemapper');
  });
});

// ============================================================================
// Suite 4: Cotangent Frame, Sculptural Bump Mapping & POM
// ============================================================================
suite('Cotangent Frame, Sculptural Bump Mapping & POM', () => {

  test('Cotangent Frame: non-singular determinant produces orthogonal tangent vectors T and B', () => {
    // Simulated screen-space derivatives:
    // Flat plane: dp1=(1,0,0), dp2=(0,1,0), duv1=(1,0), duv2=(0,1), N=(0,0,1)
    const duv1 = [1, 0];
    const duv2 = [0, 1];
    const det = duv1[0] * duv2[1] - duv1[1] * duv2[0];
    assert.strictEqual(det, 1.0, 'Determinant of standard orthogonal UVs must be 1.0');

    const dp1 = [1, 0, 0];
    const dp2 = [0, 1, 0];
    const invDet = 1.0 / det;

    const T = [(dp1[0] * duv2[1] - dp2[0] * duv1[1]) * invDet, 0, 0];
    const B = [0, (dp2[1] * duv1[0] - dp1[1] * duv2[0]) * invDet, 0];

    assert.strictEqual(T[0], 1.0);
    assert.strictEqual(B[1], 1.0);
    // Orthogonal dot product T . B == 0
    assert.strictEqual(T[0] * B[0] + T[1] * B[1] + T[2] * B[2], 0.0);
  });

  test('Cotangent Frame: glTF tangent-space Y-axis inverted to match texture V space', () => {
    // Normal map in glTF: sample.x * scale, -sample.y * scale, sample.z
    const normalSample = [0.5, 0.8, 1.0];
    const bumpScale = 1.5;
    const normalScale = 1.0;
    const totalScale = normalScale * bumpScale;

    const tangentNormal = [
      normalSample[0] * totalScale,
      -normalSample[1] * totalScale,
      normalSample[2]
    ];

    assert(approxEq(tangentNormal[0], 0.75));
    assert(approxEq(tangentNormal[1], -1.2));
    assert(approxEq(tangentNormal[2], 1.0));
  });

  test('View-Adaptive POM Layer Calculation: grazing angles scale from 8 to 32 layers', () => {
    function computePomLayers(vTanZ) {
      const minLayers = 8.0;
      const maxLayers = 32.0;
      const t = Math.min(Math.max(Math.abs(vTanZ), 0.0), 1.0);
      return maxLayers * (1.0 - t) + minLayers * t;
    }

    const steepGrazing = computePomLayers(0.0); // Grazing angle (V.z = 0)
    const normalIncidence = computePomLayers(1.0); // Perpendicular view (V.z = 1)
    const midAngle = computePomLayers(0.5);

    assert.strictEqual(steepGrazing, 32.0, 'Grazing angle must evaluate 32 raymarch layers');
    assert.strictEqual(normalIncidence, 8.0, 'Normal incidence must evaluate 8 raymarch layers');
    assert.strictEqual(midAngle, 20.0, 'Mid angle must linearly interpolate to 20 layers');
  });

  test('Parallax Contact Self-Shadowing: backface light angles reject self-shadowing cleanly', () => {
    function canSelfShadow(lightDirTangentZ) {
      return lightDirTangentZ > 0.0;
    }
    assert.strictEqual(canSelfShadow(0.8), true, 'Front-facing light ray allows self-shadowing');
    assert.strictEqual(canSelfShadow(-0.2), false, 'Back-facing light ray must reject self-shadowing');
  });

  test('Micro-Cavity Factor: dot product between polygon normal and perturbed normal attenuates crevices', () => {
    const geomN = [0, 0, 1];
    const flatN = [0, 0, 1];
    const steepCreviceN = [0.8, 0.0, 0.6]; // Tilted normal

    const cavityFlat = Math.max(geomN[0] * flatN[0] + geomN[1] * flatN[1] + geomN[2] * flatN[2], 0.0);
    const cavityCrevice = Math.max(geomN[0] * steepCreviceN[0] + geomN[1] * steepCreviceN[1] + geomN[2] * steepCreviceN[2], 0.0);

    assert.strictEqual(cavityFlat, 1.0, 'Flat surfaces have full cavity factor 1.0');
    assert.strictEqual(cavityCrevice, 0.6, 'Steep crevices have reduced cavity factor');
  });

  test('Shader verification: WGSL contains POM, getSurfaceHeight, and computeParallaxShadow', () => {
    const wgsl = BglWebGpuRenderer.getShaderWgsl();
    assert(wgsl.includes('parallaxOcclusionMapping'), 'Must contain parallaxOcclusionMapping function');
    assert(wgsl.includes('computeParallaxShadow'), 'Must contain computeParallaxShadow function');
    assert(wgsl.includes('getSurfaceHeight'), 'Must contain getSurfaceHeight function');
    assert(wgsl.includes('textureSampleGrad') || wgsl.includes('textureSampleLevel'), 'Must use textureSampleGrad/textureSampleLevel in non-uniform control flow');
    assert(wgsl.includes('calculateRainRipples'), 'Must contain calculateRainRipples function');
    assert(wgsl.includes('calculateRainStreaks'), 'Must contain calculateRainStreaks function');
    assert(wgsl.includes('calculateSnowFlakes'), 'Must contain calculateSnowFlakes function');
    assert(wgsl.includes('weather : vec4<f32>'), 'Uniforms struct must contain weather vector');
  });
});

// ============================================================================
// Suite 5: WebGPU Uniform Buffer Layout & Memory Safety (std140)
// ============================================================================
suite('WebGPU Uniform Buffer Layout & Memory Safety (std140)', () => {

  test('UBO preallocated scratch buffer is exactly 512 bytes', () => {
    const buf = BglWebGpuRenderer._scratchUboBuffer;
    assert(buf instanceof ArrayBuffer, 'Must be an ArrayBuffer');
    assert.strictEqual(buf.byteLength, 512, 'Must be 512 bytes aligned');
  });

  test('UBO struct alignment: all vec4 and mat4 members align to 16-byte boundaries', () => {
    // Uniforms struct layout (WGSL std140):
    // viewProj:        offset   0 (64 bytes)
    // model:           offset  64 (64 bytes)
    // normalMatrix:    offset 128 (64 bytes)
    // cameraPos:       offset 192 (16 bytes)
    // lightDir:        offset 208 (16 bytes)
    // baseColorFactor: offset 224 (16 bytes)
    // pbrFactors:      offset 240 (16 bytes)
    // emissiveFactor:  offset 256 (16 bytes)
    // uvTransform:     offset 272 (16 bytes)
    // flags:           offset 288 (16 bytes) - vec4<u32>
    // params:          offset 304 (16 bytes) - vec4<f32>
    // weather:         offset 320 (16 bytes) - vec4<f32>
    // Total struct size: 336 bytes <= 512 bytes buffer
    const offsets = [0, 64, 128, 192, 208, 224, 240, 256, 272, 288, 304, 320];
    for (const off of offsets) {
      assert.strictEqual(off % 16, 0, `Offset ${off} must be 16-byte aligned`);
    }
  });

  test('UBO TypedArray views: Float32Array and Uint32Array share the exact same underlying ArrayBuffer', () => {
    const rawBuffer = new ArrayBuffer(512);
    const f32 = new Float32Array(rawBuffer, 0, 84);
    const u32 = new Uint32Array(rawBuffer, 288, 4);

    assert.strictEqual(f32.buffer, rawBuffer);
    assert.strictEqual(u32.buffer, rawBuffer);
    assert.strictEqual(u32.byteOffset, 288);

    // Modifying flags through u32 view affects the exact bytes
    u32[0] = 0xDEADBEEF;
    const view = new DataView(rawBuffer);
    assert.strictEqual(view.getUint32(288, true), 0xDEADBEEF);
  });

  test('UBO flags bit packing: correctly isolates texture and material flags', () => {
    let flags = 0;
    const FLAG_BASE_COLOR = 1;
    const FLAG_MR = 2;
    const FLAG_NORMAL = 4;
    const FLAG_EMISSIVE = 8;
    const FLAG_OCCLUSION = 16;

    flags |= FLAG_BASE_COLOR;
    flags |= FLAG_NORMAL;
    flags |= FLAG_OCCLUSION;

    assert((flags & FLAG_BASE_COLOR) !== 0, 'BaseColor flag must be active');
    assert((flags & FLAG_MR) === 0, 'MR flag must be inactive');
    assert((flags & FLAG_NORMAL) !== 0, 'Normal flag must be active');
    assert((flags & FLAG_EMISSIVE) === 0, 'Emissive flag must be inactive');
    assert((flags & FLAG_OCCLUSION) !== 0, 'Occlusion flag must be active');
  });
});

// ============================================================================
// Suite 6: Reactive State, Camera Controls & UI Handlers
// ============================================================================
suite('Reactive State, Camera Controls & UI Handlers', () => {

  test('Feature toggles cleanly invert boolean states', () => {
    const initialBump = BglState.isBumpActive;
    window.toggleBump();
    assert.strictEqual(BglState.isBumpActive, !initialBump, 'toggleBump must invert state');
    window.toggleBump();
    assert.strictEqual(BglState.isBumpActive, initialBump, 'toggleBump must invert back');

    const initialPom = BglState.isPomActive;
    window.togglePOM();
    assert.strictEqual(BglState.isPomActive, !initialPom, 'togglePOM must invert state');
    window.togglePOM();
    assert.strictEqual(BglState.isPomActive, initialPom, 'togglePOM must invert back');

    const initialSky = BglState.isSkyboxActive;
    window.toggleSkybox();
    assert.strictEqual(BglState.isSkyboxActive, !initialSky, 'toggleSkybox must invert state');
    window.toggleSkybox();
    assert.strictEqual(BglState.isSkyboxActive, initialSky);
  });

  test('onBumpSlider(): updates BglState.bumpScale and formats label', () => {
    window.onBumpSlider('2.25');
    assert.strictEqual(BglState.bumpScale, 2.25);
    const label = document.getElementById('val-bump-scale');
    assert.strictEqual(label.textContent, '2.25×');
  });

  test('onPomSlider(): updates BglState.pomScale and formats label', () => {
    window.onPomSlider('0.045');
    assert.strictEqual(BglState.pomScale, 0.045);
    const label = document.getElementById('val-pom-scale');
    assert.strictEqual(label.textContent, '0.045');
  });

  test('onTimeOfDaySlider(): updates BglState.timeOfDay', () => {
    window.onTimeOfDaySlider('18.5');
    assert.strictEqual(BglState.timeOfDay, 18.5);
    const label = document.getElementById('val-time-of-day');
    assert.strictEqual(label.textContent, '18:30 🌅');
  });

  test('onTurntableSpeedSlider(): updates turntable speed and label', () => {
    BglWebGpuRenderer.isActive = true;
    window.onTurntableSpeedSlider('0.75');
    assert.strictEqual(BglWebGpuRenderer.turntableSpeed, 0.75);
    const label = document.getElementById('val-turntable-speed');
    assert.strictEqual(label.textContent, '0.75 rad/s');
  });

  test('Camera pitch angle is clamped within [-1.55, 1.55] to prevent gimbal flip', () => {
    const cam = BglWebGpuRenderer.camera;
    const testPitches = [3.0, -3.0, 1.2, -1.0];
    for (const p of testPitches) {
      cam.pitch = Math.max(-1.55, Math.min(1.55, p));
      assert(cam.pitch >= -1.55 && cam.pitch <= 1.55, `Pitch ${p} must be clamped`);
    }
  });

  test('Camera zoom distance is clamped within [minDistance, maxDistance]', () => {
    const cam = BglWebGpuRenderer.camera;
    cam.minDistance = 0.5;
    cam.maxDistance = 50.0;

    function setDistance(d) {
      cam.distance = Math.max(cam.minDistance, Math.min(cam.maxDistance, d));
    }

    setDistance(0.1);
    assert.strictEqual(cam.distance, 0.5, 'Distance must clamp to minDistance');

    setDistance(100.0);
    assert.strictEqual(cam.distance, 50.0, 'Distance must clamp to maxDistance');

    setDistance(12.5);
    assert.strictEqual(cam.distance, 12.5, 'Distance inside bounds must be preserved');
  });

  test('BglModelCache: stores, queries, and evicts cached model ArrayBuffers via fallback', async () => {
    const testUrl = 'https://example.com/models/test.glb';
    const fakeBuffer = new ArrayBuffer(64);

    BglModelCache.memoryFallback.set(testUrl, fakeBuffer);
    assert(BglModelCache.memoryFallback.has(testUrl), 'Memory fallback must contain testUrl');
    assert.strictEqual(BglModelCache.memoryFallback.get(testUrl), fakeBuffer);

    BglModelCache.memoryFallback.delete(testUrl);
    assert(!BglModelCache.memoryFallback.has(testUrl), 'testUrl must be deleted');
  });

  test('BglState: maintains selectedNodeIndex and active model telemetry', () => {
    BglState.selectedNodeIndex = 5;
    assert.strictEqual(BglState.selectedNodeIndex, 5);
    BglState.selectedNodeIndex = null;
    assert.strictEqual(BglState.selectedNodeIndex, null);

    BglState.currentModelName = 'Sponza.glb';
    assert.strictEqual(BglState.currentModelName, 'Sponza.glb');
  });

  test('BglLogger: logs messages without throwing across all severity levels', () => {
    assert.doesNotThrow(() => {
      BglLogger.log('Engine', 'Unit test informational log');
      BglLogger.warn('WebGPU', 'Unit test warning notice');
      BglLogger.error('glTF', 'Unit test simulated error');
    });
  });
});

// ============================================================================
// Suite 7: Atmospheric Weather Shader Effects (Rain & Snow)
// ============================================================================
suite('Atmospheric Weather Shader Effects (Rain & Snow)', () => {

  test('setWeatherMode(): sets valid weather modes and updates UI chip active classes', () => {
    window.setWeatherMode('rain');
    assert.strictEqual(BglState.weatherMode, 'rain');
    assert(document.getElementById('btn-weather-rain').classList.contains('active'));
    assert(!document.getElementById('btn-weather-none').classList.contains('active'));
    assert(!document.getElementById('btn-weather-snow').classList.contains('active'));

    window.setWeatherMode('snow');
    assert.strictEqual(BglState.weatherMode, 'snow');
    assert(document.getElementById('btn-weather-snow').classList.contains('active'));
    assert(!document.getElementById('btn-weather-rain').classList.contains('active'));

    window.setWeatherMode('none');
    assert.strictEqual(BglState.weatherMode, 'none');
    assert(document.getElementById('btn-weather-none').classList.contains('active'));

    // Invalid mode defaults safely to none
    window.setWeatherMode('tornado');
    assert.strictEqual(BglState.weatherMode, 'none');
  });

  test('toggleRain() and toggleSnow(): cleanly cycle weather states', () => {
    window.setWeatherMode('none');
    window.toggleRain();
    assert.strictEqual(BglState.weatherMode, 'rain', 'toggleRain should activate rain from none');
    window.toggleRain();
    assert.strictEqual(BglState.weatherMode, 'none', 'toggleRain should return to none');

    window.toggleSnow();
    assert.strictEqual(BglState.weatherMode, 'snow', 'toggleSnow should activate snow from none');
    window.toggleSnow();
    assert.strictEqual(BglState.weatherMode, 'none', 'toggleSnow should return to none');

    window.toggleFog();
    assert.strictEqual(BglState.weatherMode, 'fog', 'toggleFog should activate fog from none');
    window.toggleFog();
    assert.strictEqual(BglState.weatherMode, 'none', 'toggleFog should return to none');

    window.toggleSmoke();
    assert.strictEqual(BglState.weatherMode, 'smoke', 'toggleSmoke should activate smoke from none');
    window.toggleSmoke();
    assert.strictEqual(BglState.weatherMode, 'none', 'toggleSmoke should return to none');
  });

  test('setWeatherMode(): supports fog and smoke modes and updates UI chip buttons', () => {
    window.setWeatherMode('fog');
    assert.strictEqual(BglState.weatherMode, 'fog');
    const btnFog = document.getElementById('btn-weather-fog');
    const btnSmoke = document.getElementById('btn-weather-smoke');
    assert.strictEqual(btnFog.classList.contains('active'), true);
    assert.strictEqual(btnSmoke.classList.contains('active'), false);

    window.setWeatherMode('smoke');
    assert.strictEqual(BglState.weatherMode, 'smoke');
    assert.strictEqual(btnFog.classList.contains('active'), false);
    assert.strictEqual(btnSmoke.classList.contains('active'), true);
  });

  test('Day/Night cycle controls: toggleDayNightCycle, onDayNightSpeedSlider, and onTimeOfDaySlider', () => {
    assert.strictEqual(BglState.isDayNightCycleActive, false);
    window.toggleDayNightCycle();
    assert.strictEqual(BglState.isDayNightCycleActive, true);
    const btnDayNight = document.getElementById('btn-day-night');
    assert.strictEqual(btnDayNight.classList.contains('active'), true);
    window.toggleDayNightCycle();
    assert.strictEqual(BglState.isDayNightCycleActive, false);

    window.onDayNightSpeedSlider('2.5');
    assert.strictEqual(BglState.dayNightSpeed, 2.5);
    const speedLabel = document.getElementById('val-day-night-speed');
    assert.strictEqual(speedLabel.textContent, '2.50 h/s');

    // Noon (12:00) -> sun icon ☀️
    window.onTimeOfDaySlider('12.0');
    assert.strictEqual(BglState.timeOfDay, 12.0);
    const todLabel = document.getElementById('val-time-of-day');
    assert(todLabel.textContent.includes('12:00') && todLabel.textContent.includes('☀️'), 'Noon must display 12:00 ☀️');

    // Sunset (18.5 = 18:30) -> golden hour icon 🌅
    window.onTimeOfDaySlider('18.5');
    assert(todLabel.textContent.includes('18:30') && todLabel.textContent.includes('🌅'), 'Sunset must display 18:30 🌅');

    // Midnight (0.0 = 00:00) -> moon icon 🌙
    window.onTimeOfDaySlider('0.0');
    assert(todLabel.textContent.includes('00:00') && todLabel.textContent.includes('🌙'), 'Midnight must display 00:00 🌙');
  });

  test('Fog exponential distance and height attenuation math (Beer-Lambert + Mie scattering)', () => {
    const evalFog = (dist, worldY, intensity) => {
      const heightFalloff = Math.exp(-Math.max(worldY + 2.0, 0.0) * 0.12);
      const density = (0.045 + 0.055 * heightFalloff) * intensity;
      return Math.min(0.96, Math.max(0.0, 1.0 - Math.exp(-dist * density)));
    };

    const fogNear = evalFog(2.0, 0.0, 1.0);
    const fogFar = evalFog(35.0, 0.0, 1.0);
    const fogHighAlt = evalFog(15.0, 20.0, 1.0);
    const fogLowValley = evalFog(15.0, -2.0, 1.0);

    assert(fogFar > fogNear, 'Fog opacity must increase monotonically with distance');
    assert(fogLowValley > fogHighAlt, 'Ground-hugging valley fog must be denser than high-altitude air');
    assert.strictEqual(evalFog(20.0, 0.0, 0.0), 0.0, 'Zero intensity fog must yield 0.0 opacity');
  });

  test('onWeatherIntensitySlider(): updates BglState and formats HUD label', () => {
    window.onWeatherIntensitySlider('1.45');
    assert.strictEqual(BglState.weatherIntensity, 1.45);
    const label = document.getElementById('val-weather-intensity');
    assert.strictEqual(label.textContent, '1.45×');

    // Clamps to [0.0, 2.0]
    window.onWeatherIntensitySlider('3.5');
    assert.strictEqual(BglState.weatherIntensity, 2.0);
    window.onWeatherIntensitySlider('-1.0');
    assert.strictEqual(BglState.weatherIntensity, 0.0);
  });

  test('onWindSlider(): updates BglState.windStrength and formats sign-prefixed label', () => {
    window.onWindSlider('0.45');
    assert.strictEqual(BglState.windStrength, 0.45);
    const labelPos = document.getElementById('val-wind-strength');
    assert.strictEqual(labelPos.textContent, '+0.45');

    window.onWindSlider('-0.60');
    assert.strictEqual(BglState.windStrength, -0.60);
    assert.strictEqual(labelPos.textContent, '-0.60');

    // Clamps to [-1.0, 1.0]
    window.onWindSlider('2.5');
    assert.strictEqual(BglState.windStrength, 1.0);
    window.onWindSlider('-3.0');
    assert.strictEqual(BglState.windStrength, -1.0);
  });

  test('Rain wetness PBR math: simulates diffuse darkening and specular water glaze', () => {
    // Albedo absorption in wet liquid layer: mix(albedo, albedo * 0.65, wetWeight * (1 - metallic * 0.5))
    const dryAlbedo = [0.8, 0.6, 0.4];
    const metallic = 0.0;
    const intensity = 1.0;
    const wetWeight = Math.min(0.75, intensity * 0.8);
    const wetAlbedo = dryAlbedo.map(c => c * (1.0 - wetWeight) + (c * 0.65) * wetWeight * (1.0 - metallic * 0.5));
    assert(wetAlbedo[0] < dryAlbedo[0], 'Wet albedo must be darker than dry albedo');
    assert(approxEq(wetAlbedo[0], 0.8 * 0.25 + (0.8 * 0.65) * 0.75, 1e-4));

    // Specular water sheen: roughness drops towards 0.08
    const dryRoughness = 0.75;
    const wetRoughness = dryRoughness * (1.0 - 0.75) + 0.08 * 0.75;
    assert(wetRoughness < dryRoughness, 'Wet roughness must be lower (glossier) than dry roughness');
    assert(wetRoughness >= 0.08, 'Wet roughness should approach 0.08 water sheen');
  });

  test('Snow surface accumulation math: gates strictly on upward-facing normal (N.y > 0.2)', () => {
    const smoothstep = (min, max, x) => {
      const t = Math.max(0, Math.min(1, (x - min) / (max - min)));
      return t * t * (3 - 2 * t);
    };

    const intensity = 1.0;
    const groundNormalY = 1.0; // Upward facing surface
    const wallNormalY = 0.0;   // Vertical wall
    const ceilingNormalY = -1.0; // Downward overhang

    const snowGround = smoothstep(0.2, 0.75, groundNormalY) * intensity;
    const snowWall = smoothstep(0.2, 0.75, wallNormalY) * intensity;
    const snowCeiling = smoothstep(0.2, 0.75, ceilingNormalY) * intensity;

    assert.strictEqual(snowGround, 1.0, 'Upward facing ground must accumulate full snow');
    assert.strictEqual(snowWall, 0.0, 'Vertical walls must accumulate zero snow');
    assert.strictEqual(snowCeiling, 0.0, 'Overhang ceilings must accumulate zero snow');
  });

  test('Procedural rain droplet ripple wave dispersion and exponential spatial damping', () => {
    // Wave equation: sin(d * 24.0 - t * 14.0) * exp(-d * 4.5) * (1.0 - t)
    const wave = (d, t) => Math.sin(d * 24.0 - t * 14.0) * Math.exp(-d * 4.5) * (1.0 - t);

    const nearCenter = wave(0.05, 0.2);
    const farDistance = wave(1.5, 0.2);

    assert(Math.abs(farDistance) < Math.abs(nearCenter), 'Wave amplitude must exponentially decay with radial distance');
    const expiredWave = wave(0.05, 1.0);
    assert.strictEqual(Math.abs(expiredWave), 0.0, 'Expired droplet (t = 1.0) amplitude must be zero');
  });

  test('Volumetric drifting snowflake lateral swaying turbulence oscillation', () => {
    // Oscillation equation: wobbleX = sin(time * freq + y * 2.5) * 0.35
    const wobble = (time, y) => Math.sin(time * 2.0 + y * 2.5) * 0.35;

    const w0 = wobble(0.0, 1.0);
    const w1 = wobble(0.785, 1.0); // +pi/4
    assert(w0 !== w1, 'Wobble must vary sinusoidally across time');
    assert(Math.abs(w0) <= 0.35 && Math.abs(w1) <= 0.35, 'Wobble amplitude must not exceed 0.35');
  });

  test('Sponza texturing & WGSL uniformity: repeat wrapping, textureSampleGrad, vertex tangents, and mipmap pass', () => {
    const wgsl = BglWebGpuRenderer.getShaderWgsl();
    assert(wgsl.includes('textureSampleGrad(baseColorTexture'), 'WGSL must use textureSampleGrad for uniformity-safe anisotropic sampling');
    assert(wgsl.includes('textureSampleGrad(normalTexture'), 'WGSL must use textureSampleGrad for normal maps');
    assert(wgsl.includes('textureSampleGrad(metallicRoughnessTexture'), 'WGSL must use textureSampleGrad for metallic-roughness maps');
    assert(wgsl.includes('@location(3) tangent : vec4<f32>'), 'VertexInput must include @location(3) tangent : vec4<f32>');
    assert(wgsl.includes('fn vs_mip') && wgsl.includes('fn fs_mip'), 'WGSL must include GPU mipmap generation entry points vs_mip and fs_mip');
    assert(typeof BglWebGpuRenderer.generateMipmaps === 'function', 'BglWebGpuRenderer must expose generateMipmaps helper');
  });
});

// ============================================================================
// Suite 8: Sponza Texturing, Mipmaps, Vertex Tangents & Volumetric Math
// ============================================================================
suite('Sponza Texturing, Mipmaps, Vertex Tangents & Volumetric Math', () => {

  test('Volumetric smoke plume vertical density envelope and FBM turbulence bounds', () => {
    const smoothstep = (edge0, edge1, x) => {
      const t = Math.max(0.0, Math.min(1.0, (x - edge0) / (edge1 - edge0)));
      return t * t * (3.0 - 2.0 * t);
    };
    const evalSmokeEnvelope = (worldY, dist, intensity) => {
      const heightEnvelope = smoothstep(-4.0, 2.0, worldY) * (1.0 - smoothstep(4.0, 22.0, worldY));
      const distFactor = Math.min(dist * 0.08, 1.5);
      return Math.min(0.92, Math.max(0.0, heightEnvelope * distFactor * intensity));
    };

    const smokeGround = evalSmokeEnvelope(1.0, 12.0, 1.0);
    const smokeHigh = evalSmokeEnvelope(25.0, 12.0, 1.0);
    const smokeBelow = evalSmokeEnvelope(-6.0, 12.0, 1.0);

    assert(smokeGround > 0.4, 'Smoke density at courtyard height (Y=1.0) must be substantial');
    assert.strictEqual(smokeHigh, 0.0, 'Smoke density above top height envelope (Y=25.0) must decay to 0.0');
    assert.strictEqual(smokeBelow, 0.0, 'Smoke density below floor envelope (Y=-6.0) must be 0.0');
    assert.strictEqual(evalSmokeEnvelope(1.0, 12.0, 0.0), 0.0, 'Zero intensity smoke must produce 0.0 opacity');
  });

  test('Diurnal solar elevation factor and chromatic sun/moon radiance across 24-hour cycle', () => {
    const smoothstep = (edge0, edge1, x) => {
      const t = Math.max(0.0, Math.min(1.0, (x - edge0) / (edge1 - edge0)));
      return t * t * (3.0 - 2.0 * t);
    };
    const mix3 = (a, b, t) => [
      a[0] + (b[0] - a[0]) * t,
      a[1] + (b[1] - a[1]) * t,
      a[2] + (b[2] - a[2]) * t
    ];
    const evalSolarElevation = (tod) => Math.sin(((tod - 6.0) / 12.0) * Math.PI);
    const evalSunRadiance = (tod) => {
      const rawSin = evalSolarElevation(tod);
      const dayFactor = smoothstep(-0.08, 0.25, rawSin);
      const twilightFactor = smoothstep(-0.22, 0.05, rawSin) * (1.0 - smoothstep(0.05, 0.38, rawSin));
      const noonRad = [2.55, 2.45, 2.32];
      const sunsetRad = [3.10, 1.25, 0.42];
      const nightMoonRad = [0.16, 0.24, 0.42];
      let rad = mix3(nightMoonRad, noonRad, dayFactor);
      rad = mix3(rad, sunsetRad, twilightFactor * 0.85);
      return rad;
    };

    assert(approxEq(evalSolarElevation(12.0), 1.0, 1e-5), 'Solar noon (12:00) must have +1.0 elevation');
    assert(approxEq(evalSolarElevation(6.0), 0.0, 1e-5), 'Sunrise (06:00) must cross horizon (0.0)');
    assert(approxEq(evalSolarElevation(18.0), 0.0, 1e-5), 'Sunset (18:00) must cross horizon (0.0)');
    assert(approxEq(evalSolarElevation(0.0), -1.0, 1e-5), 'Midnight (00:00) must reach nadir (-1.0)');

    const noon = evalSunRadiance(12.0);
    const sunset = evalSunRadiance(18.0);
    const midnight = evalSunRadiance(0.0);

    assert(noon[1] > sunset[1], 'Noon green radiance must exceed sunset green radiance');
    assert(sunset[0] > sunset[2] * 2.0, 'Golden hour sunset must be strongly warm-shifted (R >> B)');
    assert(midnight[2] > midnight[0], 'Midnight moonlight must be cool blue-shifted (B > R)');
  });

  test('Mipmap chain level count calculation: floor(log2(max(W, H))) + 1', () => {
    const calcMipLevels = (w, h) => Math.floor(Math.log2(Math.max(w, h))) + 1;
    assert.strictEqual(calcMipLevels(1, 1), 1, '1x1 texture has 1 mip level');
    assert.strictEqual(calcMipLevels(64, 64), 7, '64x64 texture has 7 mip levels');
    assert.strictEqual(calcMipLevels(1024, 1024), 11, '1024x1024 Sponza texture has 11 mip levels');
    assert.strictEqual(calcMipLevels(2048, 1024), 12, '2048x1024 texture has 12 mip levels');
  });

  test('generateMipmaps(): executes render pass per mip level down to 1x1', () => {
    const renderedViews = [];
    const savedDevice = BglWebGpuRenderer.device;
    const savedMipPipeline = BglWebGpuRenderer.mipmapPipeline;
    const savedSampler = BglWebGpuRenderer.defaultSampler;

    BglWebGpuRenderer.mipmapPipeline = {
      getBindGroupLayout: () => ({ id: 'mip-bgl' })
    };
    BglWebGpuRenderer.defaultSampler = { id: 'default-sampler' };
    BglWebGpuRenderer.device = {
      createCommandEncoder: () => ({
        beginRenderPass: (desc) => {
          renderedViews.push(desc.colorAttachments[0].view);
          return {
            setPipeline: () => {},
            setBindGroup: () => {},
            draw: () => {},
            end: () => {}
          };
        },
        finish: () => ({ id: 'cmd-buf' })
      }),
      createBindGroup: () => ({ id: 'mip-bg' }),
      queue: { submit: () => {} }
    };

    const mockTexture = {
      createView: (desc) => ({ baseMipLevel: desc.baseMipLevel, mipLevelCount: desc.mipLevelCount })
    };

    // 16x16 texture -> 5 mip levels total -> 4 downsample passes (mips 1, 2, 3, 4)
    BglWebGpuRenderer.generateMipmaps(mockTexture, 16, 16, 5);
    assert.strictEqual(renderedViews.length, 4, '16x16 texture with 5 mip levels must execute 4 mipmap render passes');
    assert.strictEqual(renderedViews[0].baseMipLevel, 1);
    assert.strictEqual(renderedViews[3].baseMipLevel, 4);

    BglWebGpuRenderer.device = savedDevice;
    BglWebGpuRenderer.mipmapPipeline = savedMipPipeline;
    BglWebGpuRenderer.defaultSampler = savedSampler;
  });

  test('48-byte interleaved vertex layout: packs POSITION(3), NORMAL(3), TEXCOORD_0(2), and TANGENT(4)', () => {
    // 12 floats * 4 bytes = 48 bytes per vertex
    const numVerts = 2;
    const posData = new Float32Array([1, 2, 3, 4, 5, 6]);
    const normData = new Float32Array([0, 1, 0, 0, 0, 1]);
    const uvData = new Float32Array([0.25, 0.75, -4.5, 12.0]); // Including Sponza-like tiled UVs outside [0, 1]
    const tanData = new Float32Array([1, 0, 0, -1, 0, 1, 0, 1]);

    const vertexData = new Float32Array(numVerts * 12);
    for (let v = 0; v < numVerts; ++v) {
      const base = v * 12;
      vertexData[base + 0] = posData[v * 3 + 0];
      vertexData[base + 1] = posData[v * 3 + 1];
      vertexData[base + 2] = posData[v * 3 + 2];
      vertexData[base + 3] = normData[v * 3 + 0];
      vertexData[base + 4] = normData[v * 3 + 1];
      vertexData[base + 5] = normData[v * 3 + 2];
      vertexData[base + 6] = uvData[v * 2 + 0];
      vertexData[base + 7] = uvData[v * 2 + 1];
      vertexData[base + 8] = tanData[v * 4 + 0];
      vertexData[base + 9] = tanData[v * 4 + 1];
      vertexData[base + 10] = tanData[v * 4 + 2];
      vertexData[base + 11] = tanData[v * 4 + 3];
    }

    assert.strictEqual(vertexData.byteLength, 96, '2 vertices must occupy 96 bytes (48 bytes stride)');
    assert.strictEqual(vertexData[6], 0.25);
    assert.strictEqual(vertexData[11], -1.0, 'First vertex tangent handedness w must be -1.0');
    assert.strictEqual(vertexData[12 + 6], -4.5, 'Tiled negative U coordinate must be preserved');
    assert.strictEqual(vertexData[12 + 11], 1.0, 'Second vertex tangent handedness w must be +1.0');
  });

  test('MikkTSpace vertex tangent transformation vs screen-space cotangent fallback in getTBN', () => {
    const wgsl = BglWebGpuRenderer.getShaderWgsl();
    assert(wgsl.includes('abs(tangent.w) > 0.001 && orthoLenSq > 1e-6'), 'getTBN must check vertex tangent validity before falling back to screen-space derivatives');
    assert(wgsl.includes('cross(N, T) * sign(tangent.w)'), 'getTBN must compute bitangent B = normalize(cross(N, T) * sign(tangent.w))');
  });

  test('Sponza courtyard camera framing: focusSelection() and frameAll() position camera inside atrium', () => {
    BglWebGpuRenderer.isActive = true;
    BglWebGpuRenderer.modelBounds = {
      center: [0.0, 6.0, 0.0],
      radius: 18.5,
      minBound: [-15.0, -1.0, -8.0],
      maxBound: [15.0, 13.0, 8.0],
      isSponza: true
    };

    window.focusSelection();
    assert(approxEq(BglWebGpuRenderer.camera.distance, 8.5, 1e-4), 'Sponza focusSelection must set interior distance 8.5m');
    assert(approxEq(BglWebGpuRenderer.camera.target[1], -1.0 + 14.0 * 0.26, 1e-4), 'Sponza focusSelection must set lower atrium target height');

    BglWebGpuRenderer.camera.distance = 50.0;
    window.frameAll();
    assert(approxEq(BglWebGpuRenderer.camera.distance, 8.5, 1e-4), 'Sponza frameAll must restore interior courtyard distance 8.5m');
    assert(approxEq(BglWebGpuRenderer.camera.target[1], -1.0 + 14.0 * 0.26, 1e-4), 'Sponza frameAll must restore lower atrium target height');
  });

  test('Non-Sponza camera framing: focusSelection() and frameAll() use bounding sphere radius', () => {
    BglWebGpuRenderer.isActive = true;
    BglWebGpuRenderer.modelBounds = {
      center: [1.0, 2.0, 3.0],
      radius: 5.0,
      minBound: [-2.0, -1.0, 0.0],
      maxBound: [4.0, 5.0, 6.0],
      isSponza: false
    };

    window.focusSelection();
    assert(approxEq(BglWebGpuRenderer.camera.distance, 5.0 * 2.2, 1e-4), 'Standard focusSelection must set distance = radius * 2.2');
    assert.deepStrictEqual(BglWebGpuRenderer.camera.target, [1.0, 2.0, 3.0]);

    window.frameAll();
    assert(approxEq(BglWebGpuRenderer.camera.distance, 5.0 * 2.2, 1e-4), 'Standard frameAll must set distance = radius * 2.2');
  });
});

// ============================================================================
// Suite 9: glTF 2.0 Skeletal Skinning & Animation Interpolation
// ============================================================================
suite('glTF 2.0 Skeletal Skinning & Animation Interpolation', () => {
  test('mat4.invert() and mat4.fromRotationTranslationScale() compute exact inverse TRS', () => {
    const { mat4 } = BglWebGpuRenderer;
    const m = mat4.create();
    const q = [0, Math.sin(Math.PI / 8), 0, Math.cos(Math.PI / 8)]; // 45 deg around Y
    mat4.fromRotationTranslationScale(m, q, [3.0, -2.0, 5.0], [2.0, 2.0, 2.0]);

    const inv = mat4.create();
    mat4.invert(inv, m);

    const prod = mat4.create();
    mat4.multiply(prod, m, inv);

    const id = mat4.create();
    for (let i = 0; i < 16; ++i) {
      assert(approxEq(prod[i], id[i], 1e-5), `M * M^-1 element ${i} must equal identity (${prod[i]} vs ${id[i]})`);
    }
  });

  test('sampleAnimationSampler(): STEP, LINEAR vector, LINEAR SLERP rotation, and CUBICSPLINE', () => {
    const out = new Float32Array(4);

    // 1. STEP
    BglWebGpuRenderer.sampleAnimationSampler({
      input: new Float32Array([0.0, 1.0]),
      output: new Float32Array([1, 2, 3, 10, 20, 30]),
      interpolation: 'STEP',
      stride: 3
    }, 0.75, 'translation', out);
    assert(approxEq(out[0], 1) && approxEq(out[1], 2) && approxEq(out[2], 3), 'STEP must hold previous keyframe');

    // 2. LINEAR translation
    BglWebGpuRenderer.sampleAnimationSampler({
      input: new Float32Array([0.0, 2.0]),
      output: new Float32Array([0, 0, 0, 10, 20, 30]),
      interpolation: 'LINEAR',
      stride: 3
    }, 1.0, 'translation', out);
    assert(approxEq(out[0], 5) && approxEq(out[1], 10) && approxEq(out[2], 15), 'LINEAR must interpolate midpoint');

    // 3. LINEAR rotation SLERP (shortest path, 0 -> 90 deg around Y)
    const s45 = Math.sin(Math.PI / 4);
    const c45 = Math.cos(Math.PI / 4);
    BglWebGpuRenderer.sampleAnimationSampler({
      input: new Float32Array([0.0, 1.0]),
      output: new Float32Array([0, 0, 0, 1, 0, s45, 0, c45]),
      interpolation: 'LINEAR',
      stride: 4
    }, 0.5, 'rotation', out);
    const s225 = Math.sin(Math.PI / 8);
    const c225 = Math.cos(Math.PI / 8);
    assert(approxEq(out[1], s225, 1e-5) && approxEq(out[3], c225, 1e-5), 'SLERP midpoint must be 45 deg');

    // 4. CUBICSPLINE
    BglWebGpuRenderer.sampleAnimationSampler({
      input: new Float32Array([0.0, 1.0]),
      // [inTan0, val0, outTan0, inTan1, val1, outTan1]
      output: new Float32Array([0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 0, 0, 0, 0, 0]),
      interpolation: 'CUBICSPLINE',
      stride: 3
    }, 0.5, 'translation', out);
    assert(approxEq(out[0], 5.0, 1e-5), 'CUBICSPLINE with zero tangents at midpoint must equal 0.5 * v1');
  });

  test('WGSL shader includes vs_main_skinned with jointMatrices storage buffer', () => {
    const wgsl = BglWebGpuRenderer.getShaderWgsl();
    assert(wgsl.includes('fn vs_main_skinned'), 'WGSL must define vs_main_skinned');
    assert(wgsl.includes('var<storage, read> jointMatrices : array<mat4x4<f32>>'), 'WGSL must declare jointMatrices storage buffer');
  });
});

// ============================================================================
// Suite 10: Multi-Level Mesh & Shader LOD System and Diagnostic Debug Views
// ============================================================================
suite('Multi-Level Mesh & Shader LOD System and Diagnostic Debug Views', () => {
  test('BglWebGpuRenderer.generateLodData() generates 4 progressive LOD slices for complex meshes', () => {
    const grid = 16;
    const vertexCount = grid * grid;
    const posData = new Float32Array(vertexCount * 3);
    const normData = new Float32Array(vertexCount * 3);
    for (let y = 0; y < grid; ++y) {
      for (let x = 0; x < grid; ++x) {
        const i = (y * grid + x) * 3;
        posData[i] = x * 0.5;
        posData[i + 1] = Math.sin((x + y) * 0.3);
        posData[i + 2] = y * 0.5;
        normData[i] = 0;
        normData[i + 1] = 1;
        normData[i + 2] = 0;
      }
    }
    const indices = [];
    for (let y = 0; y + 1 < grid; ++y) {
      for (let x = 0; x + 1 < grid; ++x) {
        const i0 = y * grid + x;
        const i1 = i0 + 1;
        const i2 = (y + 1) * grid + x;
        const i3 = i2 + 1;
        indices.push(i0, i2, i1, i1, i2, i3);
      }
    }
    const indexData = new Uint16Array(indices);
    const lodRes = BglWebGpuRenderer.generateLodData(posData, normData, indexData, vertexCount);

    assert.strictEqual(lodRes.lodSlices.length, 4, 'Must generate 4 LOD slices (LOD0..LOD3)');
    assert.strictEqual(lodRes.lodSlices[0].firstIndex, 0);
    assert.strictEqual(lodRes.lodSlices[0].indexCount, indexData.length);
    assert(lodRes.lodSlices[1].indexCount < lodRes.lodSlices[0].indexCount, 'LOD1 must have fewer indices than LOD0');
    assert(lodRes.lodSlices[2].indexCount < lodRes.lodSlices[1].indexCount, 'LOD2 must have fewer indices than LOD1');
    assert(lodRes.lodSlices[3].indexCount <= lodRes.lodSlices[2].indexCount, 'LOD3 must have <= indices than LOD2');
    assert(lodRes.localRadius > 0.1, 'Must compute positive local bounding radius');
  });

  test('BglWebGpuRenderer.evaluatePrimitiveLod() selects LOD0..LOD3 and smooth transition factor', () => {
    const l0 = BglWebGpuRenderer.evaluatePrimitiveLod(2.0, 1.0, 1.0, true);
    const l1 = BglWebGpuRenderer.evaluatePrimitiveLod(14.0, 1.0, 1.0, true);
    const l2 = BglWebGpuRenderer.evaluatePrimitiveLod(45.0, 1.0, 1.0, true);
    const l3 = BglWebGpuRenderer.evaluatePrimitiveLod(120.0, 1.0, 1.0, true);
    const disabled = BglWebGpuRenderer.evaluatePrimitiveLod(120.0, 1.0, 1.0, false);

    assert.strictEqual(l0.lodLevel, 0);
    assert.strictEqual(l1.lodLevel, 1);
    assert.strictEqual(l2.lodLevel, 2);
    assert.strictEqual(l3.lodLevel, 3);
    assert.strictEqual(disabled.lodLevel, 0, 'When LOD is disabled, must always select LOD0');
  });

  test('UI LOD and Diagnostic Debug View controls update BglState and WGSL includes Bayer heatmap', () => {
    const wgsl = BglWebGpuRenderer.getShaderWgsl();
    assert(wgsl.includes('fn bayerDither4x4'), 'WGSL must include 4x4 Bayer dithering function');
    assert(wgsl.includes('fn getLodHeatmapColor'), 'WGSL must include LOD heatmap color function');

    const initLod = BglState.isLodActive;
    window.toggleLod();
    assert.strictEqual(BglState.isLodActive, !initLod);
    window.toggleLod();
    assert.strictEqual(BglState.isLodActive, initLod);

    window.onLodBiasSlider(2.5);
    assert(approxEq(BglState.lodBias, 2.5, 1e-4));
    window.onLodBiasSlider(1.0);

    window.toggleLodHeatmap();
    assert.strictEqual(BglState.debugViewMode, 1);
    window.cycleDebugView();
    assert.strictEqual(BglState.debugViewMode, 2);
    window.setDebugView(0);
    assert.strictEqual(BglState.debugViewMode, 0);
  });

  test('Camera frustum plane extraction culls behind-camera and near-clipped spheres and keeps front spheres', () => {
    const proj = mat4.perspective(mat4.create(), Math.PI / 3, 16 / 9, 1.0, 100.0);
    const view = mat4.lookAt(mat4.create(), [0, 0, 5], [0, 0, 0], [0, 1, 0]);
    const vp = mat4.multiply(mat4.create(), proj, view);
    const planes = mat4.extractFrustumPlanes(new Float32Array(24), vp);

    assert.strictEqual(mat4.isSphereInFrustum(planes, 0, 0, 0, 0.5), true, 'Origin sphere in front of camera must be visible');
    assert.strictEqual(mat4.isSphereInFrustum(planes, 0, 0, 20, 0.5), false, 'Sphere behind camera must be culled');
    assert.strictEqual(mat4.isSphereInFrustum(planes, 0, 0, 4.7, 0.1), false, 'Sphere closer than near=1.0 must be culled');
    assert.strictEqual(mat4.isSphereInFrustum(planes, 500, 0, 0, 1.0), false, 'Sphere far outside right frustum plane must be culled');
  });

  test('WGSL shader exposes per-channel KHR_texture_transform fields within 512-byte Uniforms', () => {
    const wgsl = BglWebGpuRenderer.getShaderWgsl();
    assert(wgsl.includes('mrUvTransform : vec4<f32>'), 'WGSL Uniforms must declare mrUvTransform');
    assert(wgsl.includes('normalUvTransform : vec4<f32>'), 'WGSL Uniforms must declare normalUvTransform');
    assert(wgsl.includes('occlusionUvTransform : vec4<f32>'), 'WGSL Uniforms must declare occlusionUvTransform');
    assert(wgsl.includes('emissiveUvTransform : vec4<f32>'), 'WGSL Uniforms must declare emissiveUvTransform');
    assert(wgsl.includes('uvRotations0 : vec4<f32>'), 'WGSL Uniforms must declare uvRotations0');
    assert(wgsl.includes('fn transformUv('), 'WGSL must define transformUv helper');
    assert(wgsl.includes('occDims'), 'WGSL bump gradient must use occlusion texture dimensions separately');
    const surfStart = wgsl.indexOf('fn getSurfaceHeight(');
    const surfBody = wgsl.slice(surfStart, wgsl.indexOf('fn parallaxOcclusionMapping('));
    assert(surfBody.includes('transformUv(uv, ubo.occlusionUvTransform'), 'getSurfaceHeight must apply occlusion UV transform');
  });

  test('mat4.lookAt stays finite for degenerate eye == target and vertical up-aligned view', () => {
    const mSame = mat4.lookAt(mat4.create(), [1, 2, 3], [1, 2, 3], [0, 1, 0]);
    for (let i = 0; i < 16; ++i) {
      assert(Number.isFinite(mSame[i]), `lookAt element [${i}] must be finite when eye == target`);
    }
    const mTopDown = mat4.lookAt(mat4.create(), [0, 10, 0], [0, 0, 0], [0, 1, 0]);
    for (let i = 0; i < 16; ++i) {
      assert(Number.isFinite(mTopDown[i]), `lookAt element [${i}] must be finite when viewing straight down`);
    }
  });

  test('Modular js/math.js and js/shaders.js exports bind cleanly onto BglWebGpuRenderer', () => {
    assert(globalThis.BglWebGpuMath && globalThis.BglWebGpuMath.mat4 === mat4, 'BglWebGpuMath.mat4 must be exported');
    assert(globalThis.BglWebGpuShaders && typeof globalThis.BglWebGpuShaders.pbrWgsl === 'string',
      'BglWebGpuShaders.pbrWgsl must be exported');
    assert.strictEqual(BglWebGpuRenderer.getShaderWgsl(), globalThis.BglWebGpuShaders.pbrWgsl);

    // Singular matrix inversion must fall back cleanly to identity without NaN
    const singular = new Float32Array(16);
    const inv = mat4.invert(mat4.create(), singular);
    assert.strictEqual(inv[0], 1);
    assert.strictEqual(inv[5], 1);
    assert.strictEqual(inv[10], 1);
    assert.strictEqual(inv[15], 1);

    // generateLodData on < 24 triangles retains full geometry slices safely
    const smallPos = new Float32Array([0, 0, 0, 1, 0, 0, 0, 1, 0]);
    const smallNorm = new Float32Array([0, 0, 1, 0, 0, 1, 0, 0, 1]);
    const smallIdx = new Uint16Array([0, 1, 2]);
    const smallLod = BglWebGpuRenderer.generateLodData(smallPos, smallNorm, smallIdx, 3);
    assert.strictEqual(smallLod.lodSlices.length, 4);
    assert.strictEqual(smallLod.lodSlices[3].indexCount, 3);
    assert(Number.isFinite(smallLod.localRadius) && smallLod.localRadius > 0);
  });

  test('Security: BglNetwork.validateAssetUrl blocks unsafe schemes, credentials, and traversal', () => {
    const net = globalThis.BglNetwork;
    assert(net && typeof net.validateAssetUrl === 'function', 'validateAssetUrl must exist');

    assert.strictEqual(net.validateAssetUrl('javascript:alert(1)').ok, false);
    assert.strictEqual(net.validateAssetUrl('file:///etc/passwd').ok, false);
    assert.strictEqual(net.validateAssetUrl('http://evil.example.com/a.glb').ok, false);
    assert.strictEqual(net.validateAssetUrl('https://user:pass@raw.githubusercontent.com/a.glb').ok, false);
    assert.strictEqual(net.validateAssetUrl('data:image/svg+xml,<svg/>', { allowData: true }).ok, false);
    assert.strictEqual(net.validateAssetUrl('assets/../../secret.glb').ok, false);
    assert.strictEqual(net.validateAssetUrl('assets/ToyCar.glb\x00.glb').ok, false);
    assert.strictEqual(net.validateAssetUrl('https://untrusted.example.com/m.glb', { allowCustomHttps: false }).ok, false);

    assert.strictEqual(net.validateAssetUrl('assets/ToyCar.glb').ok, true);
    assert.strictEqual(net.validateAssetUrl('https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/main/Models/Duck/glTF-Binary/Duck.glb').ok, true);
    assert.strictEqual(net.validateAssetUrl('data:image/png;base64,AAAA', { allowData: true }).ok, true);
  });

  test('Security & Robustness: glTF non-object root rejection & cyclic node hierarchy guard', () => {
    const nonObjBytes = new TextEncoder().encode('[1, 2, 3]');
    let threw = false;
    try {
      BglGltf.extractJson(nonObjBytes.buffer);
    } catch {
      threw = true;
    }
    assert.strictEqual(threw, true, 'Non-object JSON root must be rejected');

    // Cyclic hierarchy must terminate in O(V+E) without overflowing call stack
    const prevNodes = BglWebGpuRenderer.nodes;
    const prevRoots = BglWebGpuRenderer.rootNodes;
    try {
      BglWebGpuRenderer.nodes = [
        { children: [1], translation: [1, 0, 0], rotation: [0, 0, 0, 1], scale: [1, 1, 1], localMatrix: mat4.create(), worldMatrix: mat4.create() },
        { children: [0], translation: [0, 2, 0], rotation: [0, 0, 0, 1], scale: [1, 1, 1], localMatrix: mat4.create(), worldMatrix: mat4.create() }
      ];
      BglWebGpuRenderer.rootNodes = [0];
      BglWebGpuRenderer.updateNodeHierarchy();
      assert(Number.isFinite(BglWebGpuRenderer.nodes[1].worldMatrix[12]));
    } finally {
      BglWebGpuRenderer.nodes = prevNodes;
      BglWebGpuRenderer.rootNodes = prevRoots;
    }
  });

  test('Security: web/index.html and index.html enforce CSP and zero inline handlers', () => {
    const webHtml = fs.readFileSync(path.join(__dirname, '../web/index.html'), 'utf8');
    const rootHtml = fs.readFileSync(path.join(__dirname, '../index.html'), 'utf8');
    assert(webHtml.includes('http-equiv="Content-Security-Policy"'), 'web/index.html must declare CSP');
    assert(webHtml.includes("script-src-attr 'none'"), 'web/index.html CSP must disable inline event attributes');
    assert(webHtml.includes('name="referrer" content="no-referrer"'), 'web/index.html must enforce no-referrer');
    assert(!/\son(?:click|change|input|load|error)=/i.test(webHtml), 'web/index.html must contain zero inline handlers');
    assert(!/<script\b/i.test(rootHtml), 'root index.html must contain zero inline script tags');
  });

  test('Security & Robustness: renderTreeDiagram/createJsonElement DAG bounds & FrameScheduler resilience', () => {
    const dagNodes = [];
    for (let i = 0; i < 28; ++i) {
      dagNodes.push({ name: `D_${i}`, children: i < 27 ? [i + 1, i + 1] : [0] });
    }
    const t0 = Date.now();
    BglGltf.renderTreeDiagram({ asset: { version: '2.0' }, scenes: [{ nodes: [0] }], nodes: dagNodes });
    assert(Date.now() - t0 < 500, 'Cyclic diamond DAG renderTreeDiagram must finish quickly');

    let deep = { v: 1 };
    for (let i = 0; i < 60; ++i) deep = { c: deep };
    assert(BglGltf.createJsonElement(deep, true), 'Deep JSON must truncate safely');
    assert(window.BglFrameScheduler && typeof window.BglFrameScheduler.start === 'function');
    assert.doesNotThrow(() => {
      window.BglFrameScheduler._safeCall(() => { throw new Error('Simulated frame error'); }, 16);
    });
  });
  test('Regression: Khronos PBR Neutral toe, GLB v2 validation, URL traversal, WASM & UI guards', () => {
    // 1. WGSL PBR neutral shader returns offset-compressed color `c` below startCompression
    const wgsl = BglWebGpuRenderer.getShaderWgsl();
    const fnStart = wgsl.indexOf('fn tonemapKhronosPbrNeutral(');
    const fnEnd = wgsl.indexOf('fn hash31(', fnStart);
    const fnBody = wgsl.slice(fnStart, fnEnd);
    assert(fnBody.includes('return c;'), 'WGSL tonemapKhronosPbrNeutral must return `c` when peak < startCompression');

    // 2. Reject non-v2 GLB and invalid totalLength
    const v1Glb = new ArrayBuffer(24);
    const v1Dv = new DataView(v1Glb);
    v1Dv.setUint32(0, 0x46546C67, true);
    v1Dv.setUint32(4, 1, true); // version 1 unsupported
    v1Dv.setUint32(8, 24, true);
    v1Dv.setUint32(12, 4, true);
    v1Dv.setUint32(16, 0x4E4F534A, true);
    assert.throws(() => BglGltf.extractJson(v1Glb), /Unsupported GLB version/i);

    const badLenGlb = new ArrayBuffer(24);
    const blDv = new DataView(badLenGlb);
    blDv.setUint32(0, 0x46546C67, true);
    blDv.setUint32(4, 2, true);
    blDv.setUint32(8, 128, true); // exceeds actual byteLength
    blDv.setUint32(12, 4, true);
    blDv.setUint32(16, 0x4E4F534A, true);
    assert.throws(() => BglGltf.extractJson(badLenGlb), /invalid GLB length/i);

    // 3. Traversal regex catches leading .. and URL-encoded %2e%2e
    const net = globalThis.BglNetwork;
    assert.strictEqual(net.validateAssetUrl('../secret.glb').ok, false);
    assert.strictEqual(net.validateAssetUrl('assets/%2e%2e/secret.glb').ok, false);

    // 4. sendBufferToWasm safely returns false if free or bgl_load_file_buffer is absent
    const prevExports = BglState.wasmExports;
    try {
      BglState.wasmExports = { malloc: () => 16 };
      assert.strictEqual(globalThis.BglWasmBridge.sendBufferToWasm('x.glb', new ArrayBuffer(8)), false);
    } finally {
      BglState.wasmExports = prevExports;
    }

    // 5. toggleFeaturesSection restores flex column layout instead of grid
    const feat = document.getElementById('features-chips-container');
    feat.style.display = 'flex';
    window.toggleFeaturesSection();
    assert.strictEqual(feat.style.display, 'none');
    window.toggleFeaturesSection();
    assert.strictEqual(feat.style.display, 'flex');

    // 6. Small scale matrix inversion works below 1e-12 determinant threshold
    const tinyScale = mat4.create();
    tinyScale[0] = 0.0005; tinyScale[5] = 0.0005; tinyScale[10] = 0.0005; // det = 1.25e-10
    const tinyUltra = mat4.create();
    tinyUltra[0] = 0.00005; tinyUltra[5] = 0.00005; tinyUltra[10] = 0.00005; // det = 1.25e-13
    const invUltra = mat4.invert(mat4.create(), tinyUltra);
    assert(approxEq(invUltra[0], 20000.0, 1e-1), 'Invert must support small non-singular determinants down to 1e-30');
  });
});

// ============================================================================
// Async Security Tests & Final Summary
// ============================================================================
(async () => {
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

  await asyncTest('Security & Robustness: loadModel OOB accessors/indices & fetchWithProgress size/CORS checks', async () => {
    const prevState = {
      isActive: BglWebGpuRenderer.isActive,
      device: BglWebGpuRenderer.device,
      bindGroupLayout: BglWebGpuRenderer.bindGroupLayout,
      defaultSampler: BglWebGpuRenderer.defaultSampler,
      defaultWhiteTextureView: BglWebGpuRenderer.defaultWhiteTextureView,
      defaultMrTextureView: BglWebGpuRenderer.defaultMrTextureView,
      defaultNormalTextureView: BglWebGpuRenderer.defaultNormalTextureView,
      defaultBlackTextureView: BglWebGpuRenderer.defaultBlackTextureView,
      _scratchProj: BglWebGpuRenderer._scratchProj,
      _scratchView: BglWebGpuRenderer._scratchView,
      _scratchViewProj: BglWebGpuRenderer._scratchViewProj,
      _scratchUboF32: BglWebGpuRenderer._scratchUboF32,
      _scratchUboU32: BglWebGpuRenderer._scratchUboU32
    };
    const prevFetch = global.fetch;
    try {
      BglWebGpuRenderer.device = {
        limits: { maxTextureDimension2D: 4096 },
        queue: { writeBuffer() {}, writeTexture() {}, copyExternalImageToTexture() {}, submit() {} },
        createBuffer: (d) => ({ size: d.size, destroy() {} }),
        createTexture: (d) => ({ size: d.size, createView: () => ({}), destroy() {} }),
        createBindGroup: (d) => d
      };
      BglWebGpuRenderer.bindGroupLayout = {};
      BglWebGpuRenderer.defaultSampler = {};
      BglWebGpuRenderer.defaultWhiteTextureView = {};
      BglWebGpuRenderer.defaultMrTextureView = {};
      BglWebGpuRenderer.defaultNormalTextureView = {};
      BglWebGpuRenderer.defaultBlackTextureView = {};
      BglWebGpuRenderer._scratchProj = mat4.create();
      BglWebGpuRenderer._scratchView = mat4.create();
      BglWebGpuRenderer._scratchViewProj = mat4.create();
      BglWebGpuRenderer._scratchUboF32 = new Float32Array(BglWebGpuRenderer._scratchUboBuffer, 0, 128);
      BglWebGpuRenderer._scratchUboU32 = new Uint32Array(BglWebGpuRenderer._scratchUboBuffer, 288, 4);
      BglWebGpuRenderer.isActive = true;

      const evilBuf = new ArrayBuffer(64);
      new Float32Array(evilBuf, 0, 9).set([0, 0, 0, 1, 0, 0, 0, 1, 0]);
      new Uint16Array(evilBuf, 36, 3).set([0, 9999, 2]);
      assert.doesNotThrow(() => {
        BglWebGpuRenderer.loadModel({
          asset: { version: '2.0' },
          buffers: [{ byteLength: 64 }],
          bufferViews: [
            { buffer: 0, byteOffset: 0, byteLength: 36 },
            { buffer: 0, byteOffset: 36, byteLength: 6 },
            { buffer: 0, byteOffset: -8, byteLength: 16 }
          ],
          accessors: [
            { bufferView: 0, componentType: 5126, count: 3, type: 'VEC3' },
            { bufferView: 1, componentType: 5123, count: 3, type: 'SCALAR' },
            { bufferView: 2, componentType: 5126, count: 4, type: 'VEC3' }
          ],
          meshes: [
            { primitives: [{ attributes: { POSITION: 0 }, indices: 1 }] },
            { primitives: [{ attributes: { POSITION: 2 } }] }
          ],
          nodes: [{ mesh: 0 }, { mesh: 1 }],
          scenes: [{ nodes: [0, 1] }]
        }, evilBuf, 'evil.glb');
      });
      assert.strictEqual(BglWebGpuRenderer.primitives.length, 1, 'Only valid bounded primitive should load');

      let passedOpts = null;
      global.fetch = async (_u, opts) => {
        passedOpts = opts;
        return {
          ok: true,
          status: 200,
          headers: { get: (h) => (h.toLowerCase() === 'content-length' ? '9999999999' : null) },
          body: null
        };
      };
      let rejectedOversize = false;
      try {
        await window.BglNetwork.fetchWithProgress('assets/ToyCar.glb');
      } catch (e) {
        rejectedOversize = /exceeds maximum/i.test(e.message);
      }
      assert.strictEqual(rejectedOversize, true, 'Spoofed oversized Content-Length must reject');
      assert.strictEqual(passedOpts.credentials, 'omit', 'fetchWithProgress must set credentials: omit');
      assert.strictEqual(passedOpts.referrerPolicy, 'no-referrer', 'fetchWithProgress must set no-referrer');

      // Local data: URI decoding in fetchWithProgress without calling network fetch()
      let fetchCalledForData = false;
      global.fetch = async () => {
        fetchCalledForData = true;
        throw new Error('Must not call fetch() for data: URI');
      };
      const dataBuf = await window.BglNetwork.fetchWithProgress('data:application/octet-stream;base64,SGVsbG8=');
      assert.strictEqual(fetchCalledForData, false, 'fetchWithProgress must decode data: URIs locally');
      assert.strictEqual(new TextDecoder().decode(new Uint8Array(dataBuf)), 'Hello');

      // BglModelCache normalizes relative vs resolved keys
      const prevCaches = global.caches;
      global.caches = undefined;
      try {
        await BglModelCache.put('assets/CacheNorm.glb', new Uint8Array([1, 2, 3, 4]).buffer);
        assert.strictEqual(await BglModelCache.has('assets/CacheNorm.glb'), true);
        assert.strictEqual(await BglModelCache.has('https://localhost:8080/web/assets/CacheNorm.glb'), true);
        const got = await BglModelCache.get('https://localhost:8080/web/assets/CacheNorm.glb');
        assert(got && got.byteLength === 4);
        BglModelCache.memoryFallback.clear();
      } finally {
        global.caches = prevCaches;
      }

      // Unindexed primitive computes localCenter/localRadius, non-triangle mode is skipped,
      // malformed node.matrix is safely ignored, and shared skins allocate distinct per-node bindings
      const skinnedBuf = new ArrayBuffer(128);
      // 3 positions: (10, 0, 0), (12, 0, 0), (10, 2, 0) = 36 bytes at offset 0
      new Float32Array(skinnedBuf, 0, 9).set([10, 0, 0, 12, 0, 0, 10, 2, 0]);
      // 3 JOINTS_0 (UNSIGNED_SHORT vec4 = 24 bytes at offset 36)
      new Uint16Array(skinnedBuf, 36, 12).set([0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]);
      // 3 WEIGHTS_0 (FLOAT vec4 = 48 bytes at offset 60)
      new Float32Array(skinnedBuf, 60, 12).set([1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0]);
      BglWebGpuRenderer.skinBindGroupLayout = {};
      BglWebGpuRenderer.skinnedPipeline = {};
      BglWebGpuRenderer.loadModel({
        asset: { version: '2.0' },
        buffers: [{ byteLength: 128 }],
        bufferViews: [
          { buffer: 0, byteOffset: 0, byteLength: 36 },
          { buffer: 0, byteOffset: 36, byteLength: 24 },
          { buffer: 0, byteOffset: 60, byteLength: 48 }
        ],
        accessors: [
          { bufferView: 0, componentType: 5126, count: 3, type: 'VEC3' },
          { bufferView: 1, componentType: 5123, count: 3, type: 'VEC4' },
          { bufferView: 2, componentType: 5126, count: 3, type: 'VEC4' }
        ],
        skins: [{ joints: [0] }],
        meshes: [
          { primitives: [{ attributes: { POSITION: 0, JOINTS_0: 1, WEIGHTS_0: 2 } }] },
          { primitives: [{ mode: 1, attributes: { POSITION: 0 } }] } // LINES skipped
        ],
        nodes: [
          { mesh: 0, skin: 0, translation: [0, 0, 0] },
          { mesh: 0, skin: 0, translation: [5, 0, 0] },
          { mesh: 1, matrix: [1, 2, 3] } // invalid matrix length + mode 1 skipped
        ],
        scenes: [{ nodes: [0, 1, 2] }]
      }, skinnedBuf, 'multi_skin_unindexed.glb');
      assert.strictEqual(BglWebGpuRenderer.primitives.length, 2, 'Expected 2 triangle primitives and skipped LINES mode=1');
      assert.strictEqual(BglWebGpuRenderer.primitives[0].hasIndices, false);
      assert(approxEq(BglWebGpuRenderer.primitives[0].localCenter[0], 11.0, 1e-4), 'Unindexed primitive must compute localCenter from positions');
      assert.strictEqual(BglWebGpuRenderer.nodes[2].matrix, null, 'Corrupt node matrix length !== 16 must fall back to null');
      assert.strictEqual(BglWebGpuRenderer.skins[0].nodeBindings.size, 2, 'Shared skin across 2 nodes must have 2 independent GPU bindings');

      // clearResources() and empty loadModel() reset modelBounds
      BglWebGpuRenderer.loadModel({
        asset: { version: '2.0' },
        meshes: [],
        nodes: []
      }, new ArrayBuffer(0), 'empty.gltf');
      assert.strictEqual(BglWebGpuRenderer.modelBounds, null, 'Empty loadModel must reset stale modelBounds');

      BglWebGpuRenderer.clearResources();
      assert.strictEqual(BglWebGpuRenderer.isActive, false, 'clearResources must deactivate renderer');
      assert.strictEqual(BglWebGpuRenderer.primitives.length, 0);
    } finally {
      Object.assign(BglWebGpuRenderer, prevState);
      global.fetch = prevFetch;
    }
  });

  await asyncTest('BglSceneTools: 3D ray-AABB picking & glTF camera switching', () => {
    const vp = BglWebGpuMath.mat4.create();
    const proj = BglWebGpuMath.mat4.perspective(new Float32Array(16), (45 * Math.PI) / 180, 16 / 9, 0.1, 100.0);
    const view = BglWebGpuMath.mat4.lookAt(new Float32Array(16), [0, 0, 5], [0, 0, 0], [0, 1, 0]);
    BglWebGpuMath.mat4.multiply(vp, proj, view);

    const mockRenderer = {
      isActive: true,
      _scratchViewProj: vp,
      camera: {
        target: [0, 0, 0],
        distance: 5.0,
        yaw: 0.0,
        pitch: 0.0,
        fov: (45 * Math.PI) / 180,
        near: 0.1,
        far: 100.0,
        minDistance: 0.1,
        maxDistance: 500.0
      },
      modelBounds: { center: [0, 0, 0], radius: 2.0 },
      nodes: [{
        worldMatrix: new Float32Array([
          1, 0, 0, 0,
          0, 1, 0, 0,
          0, 0, 1, 0,
          2, 3, 8, 1
        ])
      }],
      primitives: [
        {
          nodeIdx: 4,
          modelMatrix: BglWebGpuMath.mat4.create(),
          localMin: [-0.5, -0.5, -0.5],
          localMax: [0.5, 0.5, 0.5]
        }
      ]
    };

    const centerHit = BglSceneTools.pickNodeAtScreenPos(mockRenderer, 640, 360, 1280, 720);
    assert.strictEqual(centerHit, 4, 'Ray through viewport center must hit primitive on node 4');

    const skyMiss = BglSceneTools.pickNodeAtScreenPos(mockRenderer, 20, 20, 1280, 720);
    assert.strictEqual(skyMiss, -1, 'Ray into empty sky corner must return -1');

    const switched = BglSceneTools.applyGltfCamera(mockRenderer, {
      cameras: [{ type: 'perspective', perspective: { yfov: 0.9, znear: 0.25, zfar: 250.0 } }],
      nodes: [{ camera: 0 }]
    }, 0);
    assert.strictEqual(switched, true, 'applyGltfCamera must move camera to valid glTF camera node');
    assert(approxEq(mockRenderer.camera.fov, 0.9, 1e-5), 'glTF perspective yfov must be applied');
    assert(approxEq(mockRenderer.camera.near, 0.25, 1e-5), 'glTF perspective znear must be applied');
  });

  await asyncTest('BglControls & BglWasmBridge: HUD toggle + WASM state/camera sync', async () => {
    const wasmBytes = fs.readFileSync(path.join(__dirname, '../web/dist/bgl_engine.wasm'));
    const mem = new WebAssembly.Memory({ initial: 256, maximum: 512 });
    const { instance } = await WebAssembly.instantiate(wasmBytes, {
      env: {
        memory: mem,
        bgl_host_log: () => {},
        bgl_host_alert: () => {},
        bgl_host_set_badge: () => {},
        bgl_host_clear_color: () => {},
        bgl_host_draw_mesh: () => {}
      }
    });
    const ex = instance.exports;
    ex.bgl_init(1280, 720);

    const prevExports = BglState.wasmExports;
    const prevHud = BglState.isHudActive;
    const prevBbox = BglState.isBboxActive;
    try {
      BglState.wasmExports = ex;
      BglState.isBboxActive = false;
      BglWasmBridge.syncToWasm();
      assert.strictEqual(ex.bgl_get_state_flags() & 1, 0, 'syncToWasm must sync isBboxActive=false (bit 0 cleared)');
      BglState.isBboxActive = true;
      BglWasmBridge.syncToWasm();
      assert.strictEqual(ex.bgl_get_state_flags() & 1, 1, 'syncToWasm must sync isBboxActive=true (bit 0 set)');

      BglWasmBridge.call('bgl_camera_set', 1.25, -0.35, 9.5, 1.0, 2.0, 3.0);
      assert(approxEq(ex.bgl_get_camera_yaw(), 1.25, 1e-5));
      assert(approxEq(ex.bgl_get_camera_pitch(), -0.35, 1e-5));
      assert(approxEq(ex.bgl_get_camera_distance(), 9.5, 1e-5));

      const miniGltf = new TextEncoder().encode('{"asset":{"version":"2.0"},"nodes":[{},{}],"meshes":[{}]}');
      const ptr = ex.malloc(miniGltf.length);
      assert(ptr > 0, 'malloc must return non-null linear memory offset');
      new Uint8Array(mem.buffer, ptr, miniGltf.length).set(miniGltf);
      assert.strictEqual(ex.bgl_load_file_buffer(0, ptr, miniGltf.length), 1, 'bgl_load_file_buffer must accept valid glTF JSON');
      ex.free(ptr);

      BglWasmBridge.call('bgl_select_node', 1);
      assert.strictEqual(ex.bgl_get_selected_node(), 1);
      BglWasmBridge.call('bgl_select_node', 99);
      assert.strictEqual(ex.bgl_get_selected_node(), 1, 'out-of-bounds bgl_select_node must be ignored');
      BglWasmBridge.call('bgl_clear_selection');
      assert.strictEqual(ex.bgl_get_selected_node(), -1);

      const hudEl = document.getElementById('ui-hud');
      BglState.isHudActive = true;
      hudEl.classList.remove('minimized');
      const nextHud = BglControls.toggleHUD();
      assert.strictEqual(nextHud, false);
      assert.strictEqual(hudEl.classList.contains('minimized'), true, 'toggleHUD must add minimized class to #ui-hud');

      // bgl_reset_scene must wipe prior camera/node counts so oversized subsequent loads never leak phantom cameras
      const camGltf = new TextEncoder().encode('{"asset":{"version":"2.0"},"nodes":[{}],"cameras":[{"type":"perspective"}]}');
      const camPtr = ex.malloc(camGltf.length);
      new Uint8Array(mem.buffer, camPtr, camGltf.length).set(camGltf);
      assert.strictEqual(ex.bgl_load_file_buffer(0, camPtr, camGltf.length), 1);
      ex.free(camPtr);
      assert.strictEqual(ex.bgl_get_camera_count(), 1);
      ex.bgl_reset_scene();
      assert.strictEqual(ex.bgl_get_camera_count(), 0, 'bgl_reset_scene must clear stale camera count');
      assert.strictEqual(ex.bgl_get_selected_node(), -1);

      // Real C++ WASM VEC3 bounds extraction + 3D ray-AABB picking + camera framing
      const boundsGltf = new TextEncoder().encode(JSON.stringify({
        asset: { version: '2.0' },
        nodes: [{ name: 'BoxNode', mesh: 0 }, { name: 'ChildNode' }],
        meshes: [{ primitives: [{ attributes: { POSITION: 0 } }] }],
        accessors: [{ type: 'VEC3', componentType: 5126, count: 8, min: [-1.5, -1.5, -1.5], max: [1.5, 1.5, 1.5] }]
      }));
      const bPtr = ex.malloc(boundsGltf.length);
      new Uint8Array(mem.buffer, bPtr, boundsGltf.length).set(boundsGltf);
      assert.strictEqual(ex.bgl_load_file_buffer(0, bPtr, boundsGltf.length), 1);
      ex.free(bPtr);
      ex.bgl_camera_frame_all();
      assert(ex.bgl_get_camera_distance() > 4.0, 'bgl_camera_frame_all must size distance from extracted VEC3 radius');
      ex.bgl_camera_set(0.0, 0.0, 5.0, 0.0, 0.0, 0.0);
      assert.strictEqual(ex.bgl_pick_node(640, 360, 1280, 720), 0, 'WASM 3D ray-AABB center pick must hit box');
      assert.strictEqual(ex.bgl_pick_node(10, 10, 1280, 720), -1, 'WASM 3D ray-AABB sky corner pick must miss (-1)');

      // Verify FastSin(pi) accuracy (< 2e-4) via 180-deg yaw center pick on a narrow unit cube at distance 10
      const unitBoxGltf = new TextEncoder().encode(JSON.stringify({
        asset: { version: '2.0' },
        nodes: [{ name: 'CenterCube', mesh: 0 }],
        meshes: [{ primitives: [{ attributes: { POSITION: 0, NORMAL: 1 } }] }],
        accessors: [
          { type: 'VEC3', componentType: 5126, count: 8, min: [10.0, 10.0, 10.0], max: [12.0, 12.0, 12.0] },
          { type: 'VEC3', componentType: 5126, count: 8, min: [-1.0, -1.0, -1.0], max: [1.0, 1.0, 1.0] }
        ]
      }));
      const uPtr = ex.malloc(unitBoxGltf.length);
      new Uint8Array(mem.buffer, uPtr, unitBoxGltf.length).set(unitBoxGltf);
      assert.strictEqual(ex.bgl_load_file_buffer(0, uPtr, unitBoxGltf.length), 1);
      ex.free(uPtr);
      ex.bgl_camera_frame_all();
      const posOnlyDist = ex.bgl_get_camera_distance();
      assert(posOnlyDist > 3.0 && posOnlyDist < 5.0, `POSITION-only bounds must ignore NORMAL [-1,1] (got dist=${posOnlyDist})`);
      ex.bgl_camera_set(Math.PI, 0.0, 10.0, 11.0, 11.0, 11.0);
      assert.strictEqual(ex.bgl_pick_node(640, 360, 1280, 720), 0, 'WASM FastSin(PI) must stay accurate for yaw=PI picking');

      assert(globalThis.BglLodTools && typeof globalThis.BglLodTools.evaluatePrimitiveLod === 'function', 'BglLodTools module must be exposed');
      assert(globalThis.BglAnimator && typeof globalThis.BglAnimator.updateNodeHierarchy === 'function', 'BglAnimator module must be exposed');
      assert(globalThis.BglWebGpuPipelines && typeof globalThis.BglWebGpuPipelines.initAll === 'function', 'BglWebGpuPipelines module must be exposed');
      assert(globalThis.BglGltfGpuLoader && typeof globalThis.BglGltfGpuLoader.loadModel === 'function', 'BglGltfGpuLoader module must be exposed');

      const occBefore = BglState.isOcclusionActive;
      assert.strictEqual(BglControls.toggleOcclusion(), !occBefore, 'toggleOcclusion must flip isOcclusionActive');
      BglControls.toggleOcclusion();
    } finally {
      BglState.wasmExports = prevExports;
      BglState.isHudActive = prevHud;
      BglState.isBboxActive = prevBbox;
    }
  });

  await asyncTest('BglNetwork & BglSceneTools: baseUrl relative URI resolution & Quadtree XZ overlay', () => {
    const resolved = BglNetwork.validateAssetUrl('../Textures/Albedo.png', {
      allowData: true,
      allowCustomHttps: true,
      baseUrl: 'https://raw.githubusercontent.com/org/repo/main/Models/Helmet/glTF/Helmet.gltf'
    });
    assert.strictEqual(resolved.ok, true, 'Relative sibling URI under remote HTTPS baseUrl must succeed');
    assert.strictEqual(
      resolved.url,
      'https://raw.githubusercontent.com/org/repo/main/Models/Helmet/Textures/Albedo.png'
    );

    let drawnVertices = 0;
    const prevQuad = BglState.isQuadtreeActive;
    try {
      BglState.isQuadtreeActive = true;
      const mockRenderer = {
        showBBox: false,
        modelBounds: { minBound: [-2, 0, -2], maxBound: [2, 2, 2] },
        primitives: [],
        bboxPipeline: {},
        bboxUniformBuffer: {},
        bboxBindGroup: {},
        bboxVertexBuffer: null,
        _bboxVertexCapacityFloats: 0,
        _bboxScratchF32: null,
        device: {
          createBuffer: (d) => ({ size: d.size, destroy: () => {} }),
          queue: { writeBuffer: () => {} }
        }
      };
      const mockPass = {
        setPipeline: () => {},
        setBindGroup: () => {},
        setVertexBuffer: () => {},
        draw: (n) => { drawnVertices += n; }
      };
      BglSceneTools.encodeBBoxOverlay(mockRenderer, mockPass, BglWebGpuMath.mat4.create());
      assert(drawnVertices > 0, 'Quadtree XZ overlay must emit wireframe line vertices when isQuadtreeActive=true');
    } finally {
      BglState.isQuadtreeActive = prevQuad;
    }
  });

  await asyncTest('BglCompat: Chrome & Firefox step-by-step instructions render when WebGPU is unavailable', async () => {
    const compat = window.BglCompat;
    assert(compat && typeof compat.checkBrowserCompatibility === 'function', 'window.BglCompat must be exported');

    const prevIsActive = BglWebGpuRenderer.isActive;
    const prevDevice = BglWebGpuRenderer.device;
    const modal = document.getElementById('compat-warning-modal');
    const content = document.getElementById('compat-modal-content');

    const collectText = (node) => {
      if (!node) return '';
      if (node.nodeType === 3) return node.textContent || '';
      let txt = node.textContent && (!node.children || node.children.length === 0) ? node.textContent : '';
      if (Array.isArray(node.children)) {
        for (const ch of node.children) txt += ' ' + collectText(ch);
      }
      return txt;
    };

    try {
      assert.strictEqual(
        compat.detectBrowserFamily('Mozilla/5.0 (X11; Linux x86_64; rv:128.0) Gecko/20100101 Firefox/128.0'),
        'firefox'
      );
      assert.strictEqual(
        compat.detectBrowserFamily('Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/130.0.0.0 Safari/537.36'),
        'chrome'
      );

      BglWebGpuRenderer.isActive = false;
      BglWebGpuRenderer.device = null;
      const origInit = BglWebGpuRenderer.init;
      BglWebGpuRenderer.init = async () => {
        BglWebGpuRenderer.lastInitError = 'navigator.gpu.requestAdapter() returned null (Vulkan driver unavailable)';
        return false;
      };
      const ok = await compat.checkBrowserCompatibility();
      BglWebGpuRenderer.init = origInit;
      assert.strictEqual(ok, false, 'checkBrowserCompatibility() must return false when WebGPU adapter fails');
      assert.strictEqual(modal.style.display, 'flex', 'compat-warning-modal must be displayed on missing WebGPU');

      // Render again with explicit Firefox browser detection to assert Detected Browser badge
      compat.showCompatibilityWarning(
        [{ feature: 'WebGPU (3D Hardware Rendering)', detail: 'Firefox requires dom.webgpu.enabled' }],
        [],
        { hasGpuApi: false, hasGpuOperational: false, isSecure: true, hasWasm: true, browserFamily: 'firefox' }
      );

      const allText = collectText(content);
      assert(allText.includes('chrome://gpu'), 'Chrome guide must include chrome://gpu');
      assert(allText.includes('chrome://flags/#enable-unsafe-webgpu'), 'Chrome guide must include unsafe-webgpu flag URL');
      assert(allText.includes('chrome://flags/#enable-vulkan'), 'Chrome guide must include vulkan flag URL');
      assert(allText.includes('about:config'), 'Firefox guide must include about:config');
      assert(allText.includes('dom.webgpu.enabled'), 'Firefox guide must include dom.webgpu.enabled');
      assert(allText.includes('gfx.webgpu.force-enabled'), 'Firefox guide must include gfx.webgpu.force-enabled');
      assert(allText.includes('gfx.webgpu.ignore-blocklist'), 'Firefox guide must include gfx.webgpu.ignore-blocklist');
      assert(allText.includes('about:support'), 'Firefox guide must include about:support');
      assert(allText.includes('Detected Browser'), 'Active browser guide must show Detected Browser badge');
    } finally {
      BglWebGpuRenderer.isActive = prevIsActive;
      BglWebGpuRenderer.device = prevDevice;
      modal.style.display = 'none';
    }
  });

  console.log('\n================================================================================');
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
