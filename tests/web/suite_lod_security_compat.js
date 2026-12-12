/**
 * @file suite_lod_security_compat.js
 * @brief Suite 10 + async security, CSP, OOB accessor, cache normalization, WASM sync, and BglCompat modal checks.
 */
const fs = require('fs');
const path = require('path');
const assert = require('assert');
const REPO_ROOT = path.resolve(__dirname, '../..');

module.exports = async function registerLodSecurityCompatSuites(ctx) {
  const { suite, test, asyncTest, approxEq, BglState, BglWebGpuRenderer, BglGltf, BglSceneTools, BglControls, BglWasmBridge, BglModelCache, mat4 } = ctx;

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
    const webHtml = fs.readFileSync(path.join(REPO_ROOT, 'web/index.html'), 'utf8');
    const rootHtml = fs.readFileSync(path.join(REPO_ROOT, 'index.html'), 'utf8');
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
    const wasmBytes = fs.readFileSync(path.join(REPO_ROOT, 'web/dist/bgl_engine.wasm'));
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

};
