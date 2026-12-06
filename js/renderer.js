/**
 * @file js/renderer.js
 * @brief Hardware WebGPU PBR/POM/SSAO/Shadow/Animation orchestrator and public facade.
 */
(() => {
  'use strict';

  /**
   * @typedef {Object} WebGpuPrimitiveRecord
   * @property {GPUBuffer} vertexBuffer - 48-byte interleaved vertex buffer [pos(3), norm(3), uv(2), tan(4)]
   * @property {GPUBuffer|null} skinVertexBuffer - Optional 32-byte skinning buffer [joints(u32x4), weights(f32x4)]
   * @property {GPUBuffer|null} indexBuffer - 4-byte aligned multi-LOD index buffer (uint16/uint32)
   * @property {number} indexCount - LOD0 index count
   * @property {'uint16'|'uint32'} indexFormat - WebGPU index buffer format
   * @property {number} vertexCount - Vertex count
   * @property {boolean} hasIndices - Whether primitive uses indexed drawing
   * @property {GPUBuffer} uniformBuffer - 512-byte uniform buffer
   * @property {GPUBindGroup|null} bindGroup - 7-entry PBR bind group [ubo, sampler, base, mr, norm, emissive, occ]
   * @property {number[]} baseColorFactor - RGBA base color multiplier [r, g, b, a]
   * @property {boolean} doubleSided - Whether backface culling is disabled
   * @property {Float32Array} modelMatrix - 4x4 world transform matrix
   */

  const BglWebGpuRenderer = {
    adapter: null,
    device: null,
    context: null,
    canvas: null,
    format: null,
    pipeline: null,
    pipelineDoubleSided: null,
    depthTexture: null,
    depthTextureView: null,
    defaultWhiteTexture: null,
    defaultWhiteTextureView: null,
    defaultMrTexture: null,
    defaultMrTextureView: null,
    defaultNormalTexture: null,
    defaultNormalTextureView: null,
    defaultBlackTexture: null,
    defaultBlackTextureView: null,
    defaultSampler: null,
    bindGroupLayout: null,
    pipelineLayout: null,
    skinBindGroupLayout: null,
    skinnedPipelineLayout: null,
    skinnedPipeline: null,
    skinnedPipelineDoubleSided: null,
    isActive: false,
    primitives: [],
    nodes: [],
    rootNodes: [],
    skins: [],
    animations: [],
    activeAnimationIndex: -1,
    animationTime: 0.0,
    animationPlaying: true,
    animationSpeed: 1.0,
    textureCache: new Map(),

    // Preallocated scratch objects for zero-allocation 60/120 FPS rendering
    _scratchEye: new Float32Array(3),
    _scratchLightDir: new Float32Array(3),
    _scratchProj: null,
    _scratchView: null,
    _scratchViewProj: null,
    _scratchNormalMat: new Float32Array(16),
    _scratchInvMat: new Float32Array(16),
    _scratchJointMat: new Float32Array(16),
    _scratchSampleVal: new Float32Array(4),
    _scratchUboBuffer: new ArrayBuffer(512),
    _scratchUboF32: null,
    _scratchUboU32: null,

    camera: {
      target: [0.0, 0.0, 0.0],
      distance: 3.5,
      yaw: 0.45,
      pitch: 0.35,
      fov: (45 * Math.PI) / 180,
      near: 0.05,
      far: 500.0,
      minDistance: 0.0001,
      maxDistance: 1000.0
    },

    isDragging: false,
    lastMouseX: 0,
    lastMouseY: 0,
    dragButton: 0,
    wireframe: false,
    showBBox: false,
    turntable: false,
    turntableSpeed: 0.35,
    lastFrameTime: performance.now(),
    modelBounds: null,
    _initPromise: null,
    lastInitError: null,
    _eventsAbort: null,
    _frameCounter: 0,

    mat4: globalThis.BglWebGpuMath.mat4,

    getShaderWgsl() {
      const sh = globalThis.BglWebGpuShaders;
      if (!sh || !sh.pbrWgsl) {
        throw new Error('BglWebGpuShaders.pbrWgsl is not loaded');
      }
      return sh.pbrWgsl;
    },

    getShadowWgsl() {
      const sh = globalThis.BglWebGpuShaders;
      if (!sh || !sh.shadowWgsl) {
        throw new Error('BglWebGpuShaders.shadowWgsl is not loaded');
      }
      return sh.shadowWgsl;
    },

    async init() {
      if (this.isActive && this.device) return true;
      if (this._initPromise) return this._initPromise;
      this._initPromise = this._initImpl();
      try {
        return await this._initPromise;
      } finally {
        this._initPromise = null;
      }
    },

    async _initImpl() {
      if (this.isActive && this.device) return true;
      this.lastInitError = null;
      this.canvas = document.getElementById('canvas');
      if (!this.canvas || !navigator.gpu) {
        if (!this.canvas) {
          this.lastInitError = 'WebGPU canvas element (#canvas) was not found in the DOM.';
        } else {
          this.lastInitError = 'navigator.gpu is unavailable in this browser (WebGPU API is disabled or unsupported).';
          BglLogger.warn('WebGPU', this.lastInitError);
        }
        return false;
      }

      try {
        this.adapter = await navigator.gpu.requestAdapter({ powerPreference: 'high-performance' });
        if (!this.adapter) {
          this.lastInitError = 'navigator.gpu.requestAdapter() returned null (no compatible GPU adapter or Vulkan/D3D12/Metal backend available).';
          BglLogger.warn('WebGPU', this.lastInitError);
          return false;
        }
        this.device = await this.adapter.requestDevice();
        if (!this.device) {
          this.lastInitError = 'adapter.requestDevice() returned null.';
          BglLogger.warn('WebGPU', this.lastInitError);
          return false;
        }

        if (this.device.lost) {
          this.device.lost.then((info) => {
            BglLogger.error('WebGPU', `Device lost: ${info.reason || 'Unknown'} - ${info.message || ''}`);
            if (typeof BglNotifier !== 'undefined' && BglNotifier.error) {
              BglNotifier.error('WebGPU Context Lost', `The GPU device was lost (${info.reason || 'unknown'}).`);
            }
            this.isActive = false;
            if (this._pendingMipmaps) this._pendingMipmaps.length = 0;
            this.clearResources();
          });
        }
        if (typeof this.device.addEventListener === 'function') {
          this.device.addEventListener('uncapturederror', (ev) => {
            const msg = ev && ev.error && ev.error.message ? ev.error.message : String(ev && ev.error ? ev.error : 'Uncaptured GPU error');
            BglLogger.error('WebGPU', msg);
          });
        }

        if (this.adapter.info) {
          window.cachedGpuInfo = this.adapter.info;
          BglLogger.log('WebGPU', `Acquired GPU Adapter: ${this.adapter.info.vendor || 'Unknown'} - ${this.adapter.info.architecture || ''} (${this.adapter.info.description || ''})`);
        } else {
          BglLogger.log('WebGPU', 'Acquired compatible WebGPU hardware adapter.');
        }

        this.context = this.canvas.getContext('webgpu');
        if (!this.context) {
          this.lastInitError = 'canvas.getContext("webgpu") returned null.';
          BglLogger.warn('WebGPU', this.lastInitError);
          return false;
        }

        this.format = navigator.gpu.getPreferredCanvasFormat();
        this.context.configure({ device: this.device, format: this.format, alphaMode: 'opaque' });

        globalThis.BglWebGpuPipelines.initAll(this);

        this._scratchProj = this.mat4.create();
        this._scratchView = this.mat4.create();
        this._scratchViewProj = this.mat4.create();
        this._scratchUboF32 = new Float32Array(this._scratchUboBuffer, 0, 128);
        this._scratchUboU32 = new Uint32Array(this._scratchUboBuffer, 288, 4);
        this._scratchFrustum = new Float32Array(24);
        this._pendingMipmaps = [];
        this._mipBatchScheduled = false;
        this._hierarchyVersion = 0;
        this._lastDomTelemetryMs = 0;
        this._sortedPrimitives = [];
        this._opaquePrimitives = [];
        this._transparentPrimitives = [];
        this._frameDrawOrder = [];

        this.isActive = true;
        this.initEvents();
        this.startLoop();
        BglLogger.log('WebGPU', 'Native WebGPU rendering pipeline initialized successfully.');

        if (typeof BglState !== 'undefined' && BglState.currentGltf && BglState.currentModelBuffer) {
          BglLogger.log('WebGPU', `Immediately loading pre-parsed model '${BglState.currentModelName}' into WebGPU.`);
          this.loadModel(BglState.currentGltf, BglState.currentModelBuffer, BglState.currentModelName);
        }
        this.lastInitError = null;
        return true;
      } catch (err) {
        this.lastInitError = (err && err.message) ? err.message : String(err || 'Unknown WebGPU initialization error');
        BglLogger.warn('WebGPU', 'Failed to initialize WebGPU renderer:', err);
        this.clearResources();
        return false;
      }
    },

    initEvents() {
      if (this._eventsInitialized) return;
      this._eventsInitialized = true;
      const canvas = this.canvas;
      if (!canvas) return;

      const ac = typeof AbortController === 'function' ? new AbortController() : null;
      this._eventsAbort = ac;
      const baseOpt = ac ? { signal: ac.signal } : undefined;
      const activeTouchOpt = ac ? { passive: false, signal: ac.signal } : { passive: false };

      canvas.addEventListener('contextmenu', (e) => e.preventDefault(), baseOpt);
      canvas.addEventListener('mousedown', (e) => {
        if (!this.isActive) return;
        this.isDragging = true;
        this.lastMouseX = e.clientX;
        this.lastMouseY = e.clientY;
        this.dragButton = e.button;
      }, baseOpt);

      window.addEventListener('mousemove', (e) => {
        if (!this.isActive || !this.isDragging) return;
        const dx = e.clientX - this.lastMouseX;
        const dy = e.clientY - this.lastMouseY;
        this.lastMouseX = e.clientX;
        this.lastMouseY = e.clientY;

        if (this.dragButton === 0) {
          this.camera.yaw += dx * 0.006;
          this.camera.pitch = Math.max(-1.45, Math.min(1.45, this.camera.pitch - dy * 0.006));
        } else if (this.dragButton === 2) {
          const factor = this.camera.distance * 0.0015;
          const cosY = Math.cos(this.camera.yaw);
          const sinY = Math.sin(this.camera.yaw);
          this.camera.target[0] -= (cosY * dx) * factor;
          this.camera.target[1] += dy * factor;
          this.camera.target[2] -= (sinY * dx) * factor;
        }
        this._syncCameraToWasm();
      }, baseOpt);

      window.addEventListener('mouseup', () => {
        if (this.isActive) this.isDragging = false;
      }, baseOpt);

      canvas.addEventListener('wheel', (e) => {
        if (!this.isActive) return;
        e.preventDefault();
        const factor = e.deltaY > 0 ? 1.1 : 0.9;
        this.camera.distance = Math.max(this.camera.minDistance, Math.min(this.camera.maxDistance, this.camera.distance * factor));
        this._syncCameraToWasm();
      }, activeTouchOpt);

      let touchLastPos = { x: 0, y: 0 };
      let touchStartDist = 0;
      let touchLastMid = { x: 0, y: 0 };

      canvas.addEventListener('touchstart', (e) => {
        if (!this.isActive) return;
        if (e.touches.length === 1) {
          touchLastPos = { x: e.touches[0].clientX, y: e.touches[0].clientY };
        } else if (e.touches.length === 2) {
          touchStartDist = Math.hypot(
            e.touches[0].clientX - e.touches[1].clientX,
            e.touches[0].clientY - e.touches[1].clientY
          );
          touchLastMid = {
            x: (e.touches[0].clientX + e.touches[1].clientX) * 0.5,
            y: (e.touches[0].clientY + e.touches[1].clientY) * 0.5
          };
        }
      }, activeTouchOpt);

      canvas.addEventListener('touchmove', (e) => {
        if (!this.isActive) return;
        e.preventDefault();
        if (e.touches.length === 1) {
          const dx = e.touches[0].clientX - touchLastPos.x;
          const dy = e.touches[0].clientY - touchLastPos.y;
          touchLastPos = { x: e.touches[0].clientX, y: e.touches[0].clientY };
          this.camera.yaw += dx * 0.006;
          this.camera.pitch = Math.max(-1.45, Math.min(1.45, this.camera.pitch - dy * 0.006));
        } else if (e.touches.length === 2) {
          const curDist = Math.hypot(
            e.touches[0].clientX - e.touches[1].clientX,
            e.touches[0].clientY - e.touches[1].clientY
          );
          const deltaDist = curDist - touchStartDist;
          touchStartDist = curDist;
          if (Math.abs(deltaDist) > 0.5) {
            const factor = deltaDist > 0 ? 0.96 : 1.04;
            this.camera.distance = Math.max(this.camera.minDistance, Math.min(this.camera.maxDistance, this.camera.distance * factor));
          }
          const curMid = {
            x: (e.touches[0].clientX + e.touches[1].clientX) * 0.5,
            y: (e.touches[0].clientY + e.touches[1].clientY) * 0.5
          };
          const dMidX = curMid.x - touchLastMid.x;
          const dMidY = curMid.y - touchLastMid.y;
          touchLastMid = curMid;
          const factor = this.camera.distance * 0.0015;
          const cosY = Math.cos(this.camera.yaw);
          const sinY = Math.sin(this.camera.yaw);
          this.camera.target[0] -= (cosY * dMidX) * factor;
          this.camera.target[1] += dMidY * factor;
          this.camera.target[2] -= (sinY * dMidX) * factor;
        }
        this._syncCameraToWasm();
      }, activeTouchOpt);
    },

    _syncCameraToWasm() {
      if (typeof BglWasmBridge !== 'undefined' && BglWasmBridge.call) {
        const c = this.camera;
        BglWasmBridge.call('bgl_camera_set', c.yaw, c.pitch, c.distance, c.target[0], c.target[1], c.target[2]);
      }
    },

    _createEnvironmentCubemap() {
      return globalThis.BglWebGpuPipelines.createEnvironmentCubemap(this);
    },

    setMipmapsEnabled(enabled) {
      this._mipmapsEnabled = Boolean(enabled);
      for (let i = 0; i < this.primitives.length; ++i) {
        if (this.primitives[i] && typeof this.primitives[i].updateBindGroup === 'function') {
          this.primitives[i].updateBindGroup();
        }
      }
    },

    computePositionBounds(posData) {
      return globalThis.BglLodTools.computePositionBounds(posData);
    },

    generateLodData(posData, normData, indexData, vertexCount) {
      return globalThis.BglLodTools.generateLodData(posData, normData, indexData, vertexCount);
    },

    evaluatePrimitiveLod(dist, radius, lodBias = 1.0, isLodActive = true) {
      return globalThis.BglLodTools.evaluatePrimitiveLod(dist, radius, lodBias, isLodActive);
    },

    clearModelResources() {
      for (const prim of this.primitives) {
        if (prim.vertexBuffer && prim.vertexBuffer.destroy) prim.vertexBuffer.destroy();
        if (prim.skinVertexBuffer && prim.skinVertexBuffer.destroy) prim.skinVertexBuffer.destroy();
        if (prim.indexBuffer && prim.indexBuffer.destroy) prim.indexBuffer.destroy();
        if (prim.uniformBuffer && prim.uniformBuffer.destroy) prim.uniformBuffer.destroy();
      }
      for (const skin of this.skins) {
        if (skin.nodeBindings && typeof skin.nodeBindings.values === 'function') {
          for (const nb of skin.nodeBindings.values()) {
            if (nb.jointBuffer && nb.jointBuffer !== skin.jointBuffer && nb.jointBuffer.destroy) {
              nb.jointBuffer.destroy();
            }
          }
        }
        if (skin.jointBuffer && skin.jointBuffer.destroy) skin.jointBuffer.destroy();
      }
      for (const entry of this.textureCache.values()) {
        if (entry.texture && entry.texture.destroy) entry.texture.destroy();
      }
      this.textureCache.clear();
      this.primitives = [];
      this._sortedPrimitives = [];
      this._opaquePrimitives = [];
      this._transparentPrimitives = [];
      this._frameDrawOrder = [];
      this._pendingMipmaps = [];
      this._mipBatchScheduled = false;
      this.nodes = [];
      this.rootNodes = [];
      this.skins = [];
      this.animations = [];
      this.activeAnimationIndex = -1;
      this.animationTime = 0.0;
      this._hierarchyVersion = 0;
      this.modelBounds = null;
      this.baseAssetUrl = null;
    },

    clearResources() {
      this._loadGeneration = (this._loadGeneration || 0) + 1;
      if (this._eventsAbort) {
        this._eventsAbort.abort();
        this._eventsAbort = null;
      }
      this._eventsInitialized = false;
      this.clearModelResources();

      const destroyable = [
        'depthTexture', 'defaultWhiteTexture', 'defaultMrTexture', 'defaultNormalTexture',
        'defaultBlackTexture', 'bboxUniformBuffer', 'bboxVertexBuffer', 'skyboxUniformBuffer',
        'envUniformBuffer', 'shadowDepthTexture', 'envCubemapTexture'
      ];
      for (const key of destroyable) {
        if (this[key] && this[key].destroy) this[key].destroy();
        this[key] = null;
      }

      const nullRefs = [
        'depthTextureView', 'defaultWhiteTextureView', 'defaultMrTextureView', 'defaultNormalTextureView',
        'defaultBlackTextureView', 'defaultSampler', 'defaultSamplerNoMip', 'mipmapSampler',
        'bindGroupLayout', 'pipelineLayout', 'skinBindGroupLayout', 'skinnedPipelineLayout',
        'pipeline', 'pipelineDoubleSided', 'skinnedPipeline', 'skinnedPipelineDoubleSided',
        'transparentPipeline', 'transparentPipelineDoubleSided', 'transparentSkinnedPipeline',
        'transparentSkinnedPipelineDoubleSided', 'mipmapBindGroupLayout', 'mipmapPipelineLayout',
        'mipmapPipeline', 'mipmapNormalPipeline', 'mipmapSrgbPipeline', 'emptyBindGroupLayout',
        'emptyBindGroup', 'shadowCompareSampler', 'shadowDepthTextureView', 'envCubemapView',
        'shadowUniformBindGroupLayout', 'shadowUniformBindGroup', 'shadowPipelineLayout',
        'shadowSkinnedPipelineLayout', 'shadowPipeline', 'shadowPipelineDoubleSided',
        'shadowSkinnedPipeline', 'shadowSkinnedPipelineDoubleSided', 'shadowMaskPipeline',
        'shadowMaskDoubleSidedPipeline', 'shadowMaskSkinnedPipeline', 'shadowMaskSkinnedDoubleSidedPipeline',
        'envBindGroupLayout', 'envBindGroup', '_scratchEnvUboF32', '_scratchLightProj',
        '_scratchLightView', '_scratchLightVP', '_scratchLightEye', 'skyboxBindGroupLayout',
        'skyboxPipelineLayout', 'skyboxPipeline', 'skyboxBindGroup', '_scratchSkyUboBuffer',
        '_scratchSkyUboF32', '_scratchSkyUboU32', '_scratchSkyInvVP', 'bboxBindGroupLayout',
        'bboxPipelineLayout', 'bboxPipeline', 'bboxBindGroup', '_bboxScratchF32'
      ];
      for (const key of nullRefs) this[key] = null;
      this._bboxVertexCapacityFloats = 0;

      if (this.context && typeof this.context.unconfigure === 'function') {
        try { this.context.unconfigure(); } catch (_) {}
      }
      this.device = null;
      this.context = null;
      this.adapter = null;
      this.isActive = false;
    },

    decodeEmbeddedBuffers(gltf, maxBufferBytes) {
      return globalThis.BglGltfGpuLoader.decodeEmbeddedBuffers(gltf, maxBufferBytes);
    },

    loadModel(gltf, arrayBuffer, modelName, opts = null) {
      return globalThis.BglGltfGpuLoader.loadModel(this, gltf, arrayBuffer, modelName, opts);
    },

    rebuildSortedPrimitives() {
      return globalThis.BglAnimator.rebuildSortedPrimitives(this);
    },

    updateNodeHierarchy() {
      return globalThis.BglAnimator.updateNodeHierarchy(this);
    },

    sampleAnimationSampler(sampler, time, pathOrOut, out) {
      return globalThis.BglAnimator.sampleAnimationSampler(sampler, time, pathOrOut, out, this);
    },

    evaluateAnimation(animIndex, time) {
      return globalThis.BglAnimator.evaluateAnimation(this, animIndex, time);
    },

    updateSkinMatrices() {
      return globalThis.BglAnimator.updateSkinMatrices(this);
    },

    setAnimation(animIndex) {
      return globalThis.BglAnimator.setAnimation(this, animIndex);
    },

    setAnimationPlaying(playing) {
      return globalThis.BglAnimator.setAnimationPlaying(this, playing);
    },

    encodeMipmapPasses(encoder, gpuTex, mipLevelCount, mipMode = false) {
      return globalThis.BglWebGpuPipelines.encodeMipmapPasses(this, encoder, gpuTex, mipLevelCount, mipMode);
    },

    queueMipmapGeneration(gpuTex, width, height, mipLevelCount, mipMode = false) {
      return globalThis.BglWebGpuPipelines.queueMipmapGeneration(this, gpuTex, width, height, mipLevelCount, mipMode);
    },

    flushPendingMipmaps() {
      return globalThis.BglWebGpuPipelines.flushPendingMipmaps(this);
    },

    generateMipmaps(gpuTex, width, height, mipLevelCount, mipMode = false) {
      return globalThis.BglWebGpuPipelines.generateMipmaps(this, gpuTex, width, height, mipLevelCount, mipMode);
    },

    encodeBBoxOverlay(pass, viewProj) {
      const tools = globalThis.BglSceneTools;
      if (!tools || typeof tools.encodeBBoxOverlay !== 'function') return;
      return tools.encodeBBoxOverlay(this, pass, viewProj);
    },

    stepFrame(time) {
      if (!this.isActive || !this.device || !this.context) return;
      const dt = this.lastFrameTime ? Math.max(0.0, Math.min((time - this.lastFrameTime) * 0.001, 0.1)) : (1.0 / 60.0);
      this.lastFrameTime = time;
      if (this.turntable) {
        this.camera.yaw += this.turntableSpeed * dt;
      }
      this.draw();
    },

    startLoop() {
      if (typeof BglFrameScheduler !== 'undefined' && BglFrameScheduler.registerRenderer) {
        BglFrameScheduler.registerRenderer((time) => this.stepFrame(time));
        return;
      }
      const render = (time) => {
        if (!this.isActive || !this.device || !this.context) return;
        this.stepFrame(time);
        requestAnimationFrame(render);
      };
      requestAnimationFrame(render);
    },

    _updatePrimWorldState(prim, hierarchyVer) {
      if (prim.worldMatrixVersion !== hierarchyVer || !prim.normalMatrix || !prim.worldCenter) {
        const m = prim.modelMatrix;
        if (!prim.normalMatrix) prim.normalMatrix = this.mat4.create();
        if (!prim.worldCenter) prim.worldCenter = [0, 0, 0];
        this.mat4.normalMatrix4(prim.normalMatrix, m);
        const lc = prim.localCenter || [0, 0, 0];
        prim.worldCenter[0] = m[0] * lc[0] + m[4] * lc[1] + m[8] * lc[2] + m[12];
        prim.worldCenter[1] = m[1] * lc[0] + m[5] * lc[1] + m[9] * lc[2] + m[13];
        prim.worldCenter[2] = m[2] * lc[0] + m[6] * lc[1] + m[10] * lc[2] + m[14];
        const sx = Math.hypot(m[0], m[1], m[2]);
        const sy = Math.hypot(m[4], m[5], m[6]);
        const sz = Math.hypot(m[8], m[9], m[10]);
        prim.worldRadius = (prim.localRadius || 1.0) * Math.max(sx, sy, sz, 0.001);
        prim.worldMatrixVersion = hierarchyVer;
      }
    },

    _writePrimUniformBuffer(prim, uboBuffer, uboF32, uboU32, activeLod, lodTransition, debugViewMode, lodBias, isSrgbSurface) {
      if (prim._uboFrameId === this._frameCounter) return;
      prim._uboFrameId = this._frameCounter;

      uboF32.set(prim.modelMatrix, 16);
      uboF32.set(prim.normalMatrix, 32);
      uboF32[56] = prim.baseColorFactor[0];
      uboF32[57] = prim.baseColorFactor[1];
      uboF32[58] = prim.baseColorFactor[2];
      uboF32[59] = prim.baseColorFactor[3];
      uboF32[60] = prim.metallicFactor;
      uboF32[61] = prim.roughnessFactor;
      uboF32[62] = prim.normalScale;
      uboF32[63] = prim.occlusionStrength;
      uboF32[64] = prim.emissiveFactor[0];
      uboF32[65] = prim.emissiveFactor[1];
      uboF32[66] = prim.emissiveFactor[2];
      uboF32[67] = prim.alphaCutoff;

      const uvTxs = prim.uvTransforms;
      const baseScale = uvTxs ? uvTxs.baseColor.scale : (prim.uvScale || [1, 1]);
      const baseOff = uvTxs ? uvTxs.baseColor.offset : (prim.uvOffset || [0, 0]);
      uboF32[68] = baseScale[0];
      uboF32[69] = baseScale[1];
      uboF32[70] = baseOff[0];
      uboF32[71] = baseOff[1];

      uboU32[0] = prim.flags;
      uboU32[1] = (this.wireframe ? 1 : 0) | (isSrgbSurface ? 2 : 0);
      uboU32[2] = prim.doubleSided ? 1 : 0;
      uboU32[3] = prim.alphaMode;

      uboF32[84] = activeLod;
      uboF32[85] = lodTransition;
      uboF32[86] = debugViewMode;
      uboF32[87] = lodBias;

      const mr = uvTxs ? uvTxs.mr : null;
      const nm = uvTxs ? uvTxs.normal : null;
      const oc = uvTxs ? uvTxs.occlusion : null;
      const em = uvTxs ? uvTxs.emissive : null;

      uboF32[88] = mr ? mr.scale[0] : 1.0;  uboF32[89] = mr ? mr.scale[1] : 1.0;
      uboF32[90] = mr ? mr.offset[0] : 0.0; uboF32[91] = mr ? mr.offset[1] : 0.0;
      uboF32[92] = nm ? nm.scale[0] : 1.0;  uboF32[93] = nm ? nm.scale[1] : 1.0;
      uboF32[94] = nm ? nm.offset[0] : 0.0; uboF32[95] = nm ? nm.offset[1] : 0.0;
      uboF32[96] = oc ? oc.scale[0] : 1.0;  uboF32[97] = oc ? oc.scale[1] : 1.0;
      uboF32[98] = oc ? oc.offset[0] : 0.0; uboF32[99] = oc ? oc.offset[1] : 0.0;
      uboF32[100] = em ? em.scale[0] : 1.0; uboF32[101] = em ? em.scale[1] : 1.0;
      uboF32[102] = em ? em.offset[0] : 0.0; uboF32[103] = em ? em.offset[1] : 0.0;

      uboF32[104] = uvTxs ? uvTxs.baseColor.rotation : 0.0;
      uboF32[105] = mr ? mr.rotation : 0.0;
      uboF32[106] = nm ? nm.rotation : 0.0;
      uboF32[107] = oc ? oc.rotation : 0.0;
      uboF32[108] = em ? em.rotation : 0.0;
      const aoActive = (typeof BglState === 'undefined' || BglState.isAOActive !== false);
      const aoInt = (typeof BglState !== 'undefined' && BglState.aoIntensity !== undefined) ? BglState.aoIntensity : 1.0;
      uboF32[109] = aoActive ? aoInt : 0.0;
      uboF32[110] = (typeof BglState === 'undefined' || BglState.isReflectionsActive !== false) ? 1.0 : 0.0;
      uboF32[111] = (typeof BglState === 'undefined' || BglState.isShadowsActive !== false) ? 1.0 : 0.0;

      this.device.queue.writeBuffer(prim.uniformBuffer, 0, uboBuffer);
    },

    draw() {
      if (!this.isActive || !this.device || !this.context) return;

      this.flushPendingMipmaps();
      this._frameCounter = (this._frameCounter + 1) | 0;

      const dpr = Math.min(window.devicePixelRatio || 1, 2);
      const maxDim = (this.device.limits && this.device.limits.maxTextureDimension2D) ? this.device.limits.maxTextureDimension2D : 8192;
      const w = Math.max(1, Math.min(maxDim, Math.round((this.canvas.clientWidth || window.innerWidth) * dpr)));
      const h = Math.max(1, Math.min(maxDim, Math.round((this.canvas.clientHeight || window.innerHeight) * dpr)));

      if (this.canvas.width !== w || this.canvas.height !== h || !this.depthTexture) {
        this.canvas.width = w;
        this.canvas.height = h;
        if (this.depthTexture) this.depthTexture.destroy();
        this.depthTexture = this.device.createTexture({
          size: [w, h, 1],
          format: 'depth24plus',
          usage: GPUTextureUsage.RENDER_ATTACHMENT
        });
        this.depthTextureView = this.depthTexture.createView();
        this.context.configure({ device: this.device, format: this.format, alphaMode: 'opaque' });
      }

      let currentTexture;
      try {
        currentTexture = this.context.getCurrentTexture();
      } catch (_) {
        return;
      }

      const nowMs = performance.now();
      const dtSec = this._lastDrawMs ? Math.max(0.0, Math.min((nowMs - this._lastDrawMs) * 0.001, 0.1)) : (1.0 / 60.0);
      this._lastDrawMs = nowMs;
      const shouldUpdateDom = !this._lastDomTelemetryMs || (nowMs - this._lastDomTelemetryMs) >= 200;
      if (shouldUpdateDom) this._lastDomTelemetryMs = nowMs;
      const uiCache = (typeof BglUI !== 'undefined') ? BglUI : null;

      if (this.animations.length > 0 && this.activeAnimationIndex >= 0 && this.animationPlaying) {
        const anim = this.animations[this.activeAnimationIndex];
        if (anim && anim.duration > 0.0) {
          this.animationTime = (this.animationTime + dtSec * this.animationSpeed) % anim.duration;
          this.evaluateAnimation(this.activeAnimationIndex, this.animationTime);
          this.updateSkinMatrices();
        }
      }

      if (typeof BglState !== 'undefined' && BglState.isDayNightCycleActive) {
        const speed = (BglState.dayNightSpeed !== undefined) ? BglState.dayNightSpeed : 1.0;
        let nextTod = ((BglState.timeOfDay !== undefined ? BglState.timeOfDay : 14.0) + speed * dtSec) % 24.0;
        if (nextTod < 0.0) nextTod += 24.0;
        BglState.timeOfDay = nextTod;
        if (shouldUpdateDom) {
          const sliderTod = uiCache ? uiCache.sliderTimeOfDay : document.getElementById('slider-time-of-day');
          if (sliderTod) sliderTod.value = nextTod.toFixed(2);
          const labelTod = uiCache ? uiCache.valTimeOfDay : document.getElementById('val-time-of-day');
          if (labelTod) {
            const hrs = Math.floor(nextTod) % 24;
            const mins = Math.floor((nextTod - Math.floor(nextTod)) * 60) % 60;
            const icon = (nextTod >= 7.0 && nextTod < 17.5) ? '☀️' : ((nextTod >= 5.5 && nextTod < 19.5) ? '🌅' : '🌙');
            labelTod.textContent = `${String(hrs).padStart(2, '0')}:${String(mins).padStart(2, '0')} ${icon}`;
          }
        }
      }

      const tod = (typeof BglState !== 'undefined' && BglState.timeOfDay !== undefined) ? BglState.timeOfDay : 14.0;
      const solarElev = -Math.cos((tod / 24.0) * 2.0 * Math.PI);
      const dayBlend = Math.max(0.0, Math.min(1.0, (solarElev + 0.15) / 0.85));
      const skyboxOn = (typeof BglState === 'undefined' || BglState.isSkyboxActive !== false);
      let clearR = skyboxOn ? (0.015 + 0.045 * dayBlend) : 0.024;
      let clearG = skyboxOn ? (0.022 + 0.068 * dayBlend) : 0.028;
      let clearB = skyboxOn ? (0.045 + 0.120 * dayBlend) : 0.036;

      const wModeStr = (typeof BglState !== 'undefined' && BglState.weatherMode) ? BglState.weatherMode : 'none';
      const weatherIntensity = (typeof BglState !== 'undefined' && BglState.weatherIntensity !== undefined) ? BglState.weatherIntensity : 1.0;
      if (wModeStr === 'fog' && weatherIntensity > 0.001) {
        const fogMix = Math.min(weatherIntensity * 0.65, 0.85);
        clearR = clearR * (1.0 - fogMix) + (0.42 * dayBlend + 0.06) * fogMix;
        clearG = clearG * (1.0 - fogMix) + (0.48 * dayBlend + 0.08) * fogMix;
        clearB = clearB * (1.0 - fogMix) + (0.55 * dayBlend + 0.12) * fogMix;
      } else if (wModeStr === 'smoke' && weatherIntensity > 0.001) {
        const smokeMix = Math.min(weatherIntensity * 0.70, 0.88);
        clearR = clearR * (1.0 - smokeMix) + 0.12 * smokeMix;
        clearG = clearG * (1.0 - smokeMix) + 0.12 * smokeMix;
        clearB = clearB * (1.0 - smokeMix) + 0.14 * smokeMix;
      }

      const cy = Math.cos(this.camera.yaw);
      const sy = Math.sin(this.camera.yaw);
      const cp = Math.cos(this.camera.pitch);
      const sp = Math.sin(this.camera.pitch);

      const eye = this._scratchEye;
      eye[0] = this.camera.target[0] + this.camera.distance * cp * sy;
      eye[1] = this.camera.target[1] + this.camera.distance * sp;
      eye[2] = this.camera.target[2] + this.camera.distance * cp * cy;

      const proj = this._scratchProj;
      this.mat4.perspective(proj, this.camera.fov, w / Math.max(1, h), this.camera.near, this.camera.far);
      const view = this._scratchView;
      this.mat4.lookAt(view, eye, this.camera.target, [0, 1, 0]);
      const viewProj = this._scratchViewProj;
      this.mat4.multiply(viewProj, proj, view);

      const frustum = this._scratchFrustum || (this._scratchFrustum = new Float32Array(24));
      this.mat4.extractFrustumPlanes(frustum, viewProj);

      // Smooth horizon elevation blend between nocturnal moon and diurnal sun
      const sunW = Math.max(0.0, Math.min(1.0, (solarElev + 0.10) / 0.20));
      const smoothSunW = sunW * sunW * (3.0 - 2.0 * sunW);
      const activeElevSin = Math.max(-solarElev * 0.75, 0.15) * (1.0 - smoothSunW) + Math.max(solarElev, 0.12) * smoothSunW;
      const activeElevCos = Math.sqrt(Math.max(0.0, 1.0 - activeElevSin * activeElevSin));
      const azimuth = (tod / 24.0) * 2.0 * Math.PI;
      const lightDir = this._scratchLightDir;
      lightDir[0] = activeElevCos * Math.sin(azimuth);
      lightDir[1] = activeElevSin;
      lightDir[2] = activeElevCos * Math.cos(azimuth);

      if (typeof BglState !== 'undefined' && BglState.isAutoLodActive && BglState.isLodActive) {
        if (dtSec > 0.0185) {
          BglState.lodBias = Math.min(4.0, (BglState.lodBias || 1.0) + dtSec * 0.45);
        } else if (dtSec < 0.0155) {
          BglState.lodBias = Math.max(0.5, (BglState.lodBias || 1.0) - dtSec * 0.25);
        }
        if (shouldUpdateDom) {
          const sliderLod = uiCache ? uiCache.sliderLodBias : document.getElementById('slider-lod-bias');
          if (sliderLod) sliderLod.value = BglState.lodBias.toFixed(2);
          const labelLod = uiCache ? uiCache.valLodBias : document.getElementById('val-lod-bias');
          if (labelLod) labelLod.textContent = `${BglState.lodBias.toFixed(2)}×`;
        }
      }

      const isLodActive = (typeof BglState !== 'undefined' && BglState.isLodActive !== undefined) ? BglState.isLodActive : true;
      const lodBias = (typeof BglState !== 'undefined' && BglState.lodBias !== undefined) ? BglState.lodBias : 1.0;
      const debugViewMode = (typeof BglState !== 'undefined' && BglState.debugViewMode !== undefined) ? BglState.debugViewMode : 0;
      const bumpScaleVal = (typeof BglState !== 'undefined' && BglState.bumpScale !== undefined) ? BglState.bumpScale : 1.5;
      const pomScaleVal = (typeof BglState !== 'undefined' && BglState.pomScale !== undefined) ? BglState.pomScale : 0.035;
      const isPomVal = (typeof BglState !== 'undefined' && BglState.isPomActive) ? 1.0 : 0.0;
      const isBumpVal = (typeof BglState !== 'undefined' && BglState.isBumpActive !== undefined) ? (BglState.isBumpActive ? 1.0 : 0.0) : 1.0;
      const weatherMode = wModeStr === 'rain' ? 1.0 : (wModeStr === 'snow' ? 2.0 : (wModeStr === 'fog' ? 3.0 : (wModeStr === 'smoke' ? 4.0 : 0.0)));
      const windStrength = (typeof BglState !== 'undefined' && BglState.windStrength !== undefined) ? BglState.windStrength : 0.3;
      const timeSec = nowMs * 0.001;
      const ssaoStrength = (typeof BglState === 'undefined' || BglState.isSsaoActive !== false)
        ? ((typeof BglState !== 'undefined' && BglState.ssaoIntensity !== undefined) ? BglState.ssaoIntensity : 0.75) : 0.0;
      const bloomBoost = (typeof BglState === 'undefined' || BglState.isBloomActive !== false)
        ? ((typeof BglState !== 'undefined' && BglState.bloomIntensity !== undefined) ? BglState.bloomIntensity : 0.65) : 0.0;
      const flareStrength = (typeof BglState === 'undefined' || BglState.isFlareActive !== false)
        ? ((typeof BglState !== 'undefined' && BglState.flareIntensity !== undefined) ? BglState.flareIntensity : 0.75) : 0.0;

      const uboBuffer = this._scratchUboBuffer;
      const uboF32 = this._scratchUboF32;
      const uboU32 = this._scratchUboU32;
      const isSrgbSurface = typeof this.format === 'string' && this.format.endsWith('-srgb');
      const hierarchyVer = this._hierarchyVersion || 0;

      uboF32.set(viewProj, 0);
      uboF32[48] = eye[0]; uboF32[49] = eye[1]; uboF32[50] = eye[2]; uboF32[51] = 1.0;
      uboF32[52] = lightDir[0]; uboF32[53] = lightDir[1]; uboF32[54] = lightDir[2]; uboF32[55] = solarElev;
      uboF32[76] = bumpScaleVal; uboF32[77] = pomScaleVal; uboF32[78] = isPomVal; uboF32[79] = isBumpVal;
      uboF32[80] = weatherMode; uboF32[81] = weatherIntensity; uboF32[82] = windStrength; uboF32[83] = timeSec;
      uboF32[112] = ssaoStrength; uboF32[113] = bloomBoost; uboF32[114] = flareStrength; uboF32[115] = 0.0;

      const shadowsOn = (typeof BglState === 'undefined' || BglState.isShadowsActive !== false);
      if (this.envUniformBuffer && this._scratchEnvUboF32 && this._scratchLightVP && this._scratchLightProj && this._scratchLightView) {
        const mb = this.modelBounds;
        const scCenter = mb ? mb.center : this.camera.target;
        const scRad = mb ? Math.max(mb.radius, 0.25) : 5.0;
        const ext = scRad * 1.45;
        const lDist = scRad * 3.0;
        const lEye = this._scratchLightEye || (this._scratchLightEye = [0, 0, 0]);
        lEye[0] = scCenter[0] + lightDir[0] * lDist;
        lEye[1] = scCenter[1] + lightDir[1] * lDist;
        lEye[2] = scCenter[2] + lightDir[2] * lDist;
        const lightUp = Math.abs(lightDir[1]) > 0.96 ? [0, 0, -1] : [0, 1, 0];
        this.mat4.lookAt(this._scratchLightView, lEye, scCenter, lightUp);

        const texelWorld = (2.0 * ext) / 2048.0;
        const snapDx = (Math.round(this._scratchLightView[12] / texelWorld) * texelWorld) - this._scratchLightView[12];
        const snapDy = (Math.round(this._scratchLightView[13] / texelWorld) * texelWorld) - this._scratchLightView[13];
        this.mat4.ortho(this._scratchLightProj, -ext - snapDx, ext - snapDx, -ext - snapDy, ext - snapDy, scRad * 0.1, scRad * 6.5);
        this.mat4.multiply(this._scratchLightVP, this._scratchLightProj, this._scratchLightView);

        const envF32 = this._scratchEnvUboF32;
        envF32.set(this._scratchLightVP, 0);
        envF32[16] = (shadowsOn && this.shadowPipeline) ? 1.0 : 0.0;
        envF32[17] = 1.0 / 2048.0;
        envF32[18] = 0.0004;
        envF32[19] = Math.max(0.0008, scRad * 0.002);
        this.device.queue.writeBuffer(this.envUniformBuffer, 0, envF32);
      }

      const commandEncoder = this.device.createCommandEncoder();

      if (shadowsOn && this.shadowPipeline && this.shadowDepthTextureView && this.shadowUniformBindGroup && this.primitives.length > 0) {
        const shadowPass = commandEncoder.beginRenderPass({
          colorAttachments: [],
          depthStencilAttachment: {
            view: this.shadowDepthTextureView,
            depthClearValue: 1.0,
            depthLoadOp: 'clear',
            depthStoreOp: 'store'
          }
        });
        let sLastPipe = null;
        let sLastBg0 = null;
        let sLastBg1 = null;
        let sLastVb0 = null;
        let sLastVb1 = null;
        let sLastIb = null;
        let sLastIbFmt = null;
        shadowPass.setBindGroup(2, this.shadowUniformBindGroup);

        for (let i = 0; i < this.primitives.length; ++i) {
          const prim = this.primitives[i];
          if (prim.alphaMode === 2) continue;
          this._updatePrimWorldState(prim, hierarchyVer);
          const distToCam = Math.hypot(eye[0] - prim.worldCenter[0], eye[1] - prim.worldCenter[1], eye[2] - prim.worldCenter[2]);
          const lodEval = this.evaluatePrimitiveLod(distToCam, prim.worldRadius, lodBias, isLodActive);
          const activeLod = prim.isSkinned ? 0 : lodEval.lodLevel;
          this._writePrimUniformBuffer(prim, uboBuffer, uboF32, uboU32, activeLod, lodEval.lodTransition, debugViewMode, lodBias, isSrgbSurface);

          const isSkinnedShadow = !!(prim.isSkinned && prim.skinIdx >= 0 && this.skins[prim.skinIdx] && this.shadowSkinnedPipeline);
          const isMask = (prim.alphaMode === 1) && !!this.shadowMaskPipeline;
          let sPipe;
          if (isMask) {
            sPipe = isSkinnedShadow
              ? (prim.doubleSided ? this.shadowMaskSkinnedDoubleSidedPipeline : this.shadowMaskSkinnedPipeline)
              : (prim.doubleSided ? this.shadowMaskDoubleSidedPipeline : this.shadowMaskPipeline);
          } else {
            sPipe = isSkinnedShadow
              ? (prim.doubleSided ? this.shadowSkinnedPipelineDoubleSided : this.shadowSkinnedPipeline)
              : (prim.doubleSided ? this.shadowPipelineDoubleSided : this.shadowPipeline);
          }
          if (sPipe !== sLastPipe) { shadowPass.setPipeline(sPipe); sLastPipe = sPipe; }
          if (prim.bindGroup !== sLastBg0) { shadowPass.setBindGroup(0, prim.bindGroup); sLastBg0 = prim.bindGroup; }
          if (isSkinnedShadow) {
            const skinBg = prim.skinBindGroup || this.skins[prim.skinIdx].bindGroup;
            if (skinBg !== sLastBg1) { shadowPass.setBindGroup(1, skinBg); sLastBg1 = skinBg; }
          } else if (this.emptyBindGroup && sLastBg1 !== this.emptyBindGroup) {
            shadowPass.setBindGroup(1, this.emptyBindGroup); sLastBg1 = this.emptyBindGroup;
          }
          if (prim.vertexBuffer !== sLastVb0) { shadowPass.setVertexBuffer(0, prim.vertexBuffer); sLastVb0 = prim.vertexBuffer; }
          if (isSkinnedShadow && prim.skinVertexBuffer !== sLastVb1) {
            shadowPass.setVertexBuffer(1, prim.skinVertexBuffer); sLastVb1 = prim.skinVertexBuffer;
          }
          if (prim.hasIndices) {
            if (prim.indexBuffer !== sLastIb || prim.indexFormat !== sLastIbFmt) {
              shadowPass.setIndexBuffer(prim.indexBuffer, prim.indexFormat);
              sLastIb = prim.indexBuffer; sLastIbFmt = prim.indexFormat;
            }
            shadowPass.drawIndexed(prim.indexCount);
          } else {
            shadowPass.draw(prim.vertexCount);
          }
        }
        shadowPass.end();
      }

      const pass = commandEncoder.beginRenderPass({
        colorAttachments: [{
          view: currentTexture.createView(),
          clearValue: { r: clearR, g: clearG, b: clearB, a: 1.0 },
          loadOp: 'clear',
          storeOp: 'store'
        }],
        depthStencilAttachment: {
          view: this.depthTextureView,
          depthClearValue: 1.0,
          depthLoadOp: 'clear',
          depthStoreOp: 'store'
        }
      });
      if (this.envBindGroup) pass.setBindGroup(2, this.envBindGroup);

      let frameRenderedTris = 0;
      let frameTotalTris = 0;
      const frameLodCounts = [0, 0, 0, 0];

      const opaques = this._opaquePrimitives;
      const transparents = this._transparentPrimitives;
      if (opaques && transparents && (opaques.length + transparents.length === this.primitives.length) && transparents.length > 0) {
        for (let t = 0; t < transparents.length; ++t) {
          const tp = transparents[t];
          this._updatePrimWorldState(tp, hierarchyVer);
          const dx = eye[0] - tp.worldCenter[0];
          const dy = eye[1] - tp.worldCenter[1];
          const dz = eye[2] - tp.worldCenter[2];
          const dSq = dx * dx + dy * dy + dz * dz;
          tp._camDistSq = Number.isFinite(dSq) ? dSq : 0;
        }
        for (let t = 1; t < transparents.length; ++t) {
          const key = transparents[t];
          const keyDist = key._camDistSq;
          const keyMat = key.materialIdx || 0;
          let j = t - 1;
          while (j >= 0) {
            const prev = transparents[j];
            if (prev._camDistSq > keyDist || (prev._camDistSq === keyDist && (prev.materialIdx || 0) <= keyMat)) break;
            transparents[j + 1] = prev;
            --j;
          }
          transparents[j + 1] = key;
        }
      }

      const occlusionOn = (typeof BglState === 'undefined' || BglState.isOcclusionActive !== false);
      const pxPerUnit = (h * 0.5) / Math.max(0.01, Math.tan(this.camera.fov * 0.5));
      let lastPipeline = null;
      let lastBg0 = null;
      let lastBg1 = null;
      let lastVb0 = null;
      let lastVb1 = null;
      let lastIb = null;
      let lastIbFmt = null;

      const drawPrimitiveBatch = (list) => {
        for (let i = 0; i < list.length; ++i) {
          const prim = list[i];
          this._updatePrimWorldState(prim, hierarchyVer);
          const wc = prim.worldCenter;
          const worldRadius = prim.worldRadius;
          frameTotalTris += prim.hasIndices ? Math.floor(prim.indexCount / 3) : Math.floor(prim.vertexCount / 3);

          if (!prim.isSkinned && !this.mat4.isSphereInFrustum(frustum, wc[0], wc[1], wc[2], worldRadius)) continue;
          const distToCam = Math.hypot(eye[0] - wc[0], eye[1] - wc[1], eye[2] - wc[2]);
          if (occlusionOn && isLodActive && distToCam > worldRadius * 1.5) {
            if (((worldRadius / Math.max(distToCam, 0.001)) * pxPerUnit) < 0.75) continue;
          }

          const lodEval = this.evaluatePrimitiveLod(distToCam, worldRadius, lodBias, isLodActive);
          const activeLod = prim.isSkinned ? 0 : lodEval.lodLevel;
          frameLodCounts[activeLod] = (frameLodCounts[activeLod] || 0) + 1;
          this._writePrimUniformBuffer(prim, uboBuffer, uboF32, uboU32, activeLod, lodEval.lodTransition, debugViewMode, lodBias, isSrgbSurface);

          const isSkinnedDraw = !!(prim.isSkinned && prim.skinIdx >= 0 && this.skins[prim.skinIdx] && this.skinnedPipeline);
          const isTransparent = prim.alphaMode === 2;
          const pipe = isSkinnedDraw
            ? (isTransparent
                ? (prim.doubleSided ? this.transparentSkinnedPipelineDoubleSided : this.transparentSkinnedPipeline)
                : (prim.doubleSided ? this.skinnedPipelineDoubleSided : this.skinnedPipeline))
            : (isTransparent
                ? (prim.doubleSided ? this.transparentPipelineDoubleSided : this.transparentPipeline)
                : (prim.doubleSided ? this.pipelineDoubleSided : this.pipeline));

          if (pipe !== lastPipeline) { pass.setPipeline(pipe); lastPipeline = pipe; }
          if (prim.bindGroup !== lastBg0) { pass.setBindGroup(0, prim.bindGroup); lastBg0 = prim.bindGroup; }
          if (isSkinnedDraw) {
            const skinBg = prim.skinBindGroup || this.skins[prim.skinIdx].bindGroup;
            if (skinBg !== lastBg1) { pass.setBindGroup(1, skinBg); lastBg1 = skinBg; }
          } else if (this.emptyBindGroup && lastBg1 !== this.emptyBindGroup) {
            pass.setBindGroup(1, this.emptyBindGroup); lastBg1 = this.emptyBindGroup;
          }
          if (prim.vertexBuffer !== lastVb0) { pass.setVertexBuffer(0, prim.vertexBuffer); lastVb0 = prim.vertexBuffer; }
          if (isSkinnedDraw && prim.skinVertexBuffer !== lastVb1) {
            pass.setVertexBuffer(1, prim.skinVertexBuffer); lastVb1 = prim.skinVertexBuffer;
          }

          if (prim.hasIndices) {
            if (prim.indexBuffer !== lastIb || prim.indexFormat !== lastIbFmt) {
              pass.setIndexBuffer(prim.indexBuffer, prim.indexFormat);
              lastIb = prim.indexBuffer; lastIbFmt = prim.indexFormat;
            }
            const slice = (prim.lodSlices && prim.lodSlices[activeLod])
              ? prim.lodSlices[activeLod]
              : { firstIndex: 0, indexCount: prim.indexCount };
            frameRenderedTris += Math.floor(slice.indexCount / 3);
            if (slice.firstIndex > 0) pass.drawIndexed(slice.indexCount, 1, slice.firstIndex, 0, 0);
            else pass.drawIndexed(slice.indexCount);
          } else {
            frameRenderedTris += Math.floor(prim.vertexCount / 3);
            pass.draw(prim.vertexCount);
          }
        }
      };

      const hasSplitLists = opaques && transparents && (opaques.length + transparents.length === this.primitives.length);
      if (hasSplitLists) {
        drawPrimitiveBatch(opaques);
      } else {
        drawPrimitiveBatch(this.primitives);
      }

      // Render atmospheric skybox AFTER opaque geometry (Early-Z) and BEFORE alpha-blended meshes
      if (skyboxOn && this.skyboxPipeline && this.skyboxUniformBuffer && this.skyboxBindGroup &&
          this._scratchSkyUboF32 && this._scratchSkyInvVP && debugViewMode === 0) {
        this.mat4.invert(this._scratchSkyInvVP, viewProj);
        const skyF32 = this._scratchSkyUboF32;
        skyF32.set(this._scratchSkyInvVP, 16);
        skyF32[48] = eye[0]; skyF32[49] = eye[1]; skyF32[50] = eye[2]; skyF32[51] = 1.0;
        skyF32[52] = lightDir[0]; skyF32[53] = lightDir[1]; skyF32[54] = lightDir[2]; skyF32[55] = solarElev;
        skyF32[80] = weatherMode; skyF32[81] = weatherIntensity; skyF32[82] = windStrength; skyF32[83] = timeSec;
        skyF32[114] = flareStrength;
        this._scratchSkyUboU32[1] = isSrgbSurface ? 2 : 0;
        this.device.queue.writeBuffer(this.skyboxUniformBuffer, 0, this._scratchSkyUboBuffer);
        pass.setPipeline(this.skyboxPipeline);
        pass.setBindGroup(0, this.skyboxBindGroup);
        pass.draw(3);
        lastPipeline = null;
        lastBg0 = null;
      }

      if (hasSplitLists && transparents.length > 0) {
        drawPrimitiveBatch(transparents);
      }

      if (typeof BglState !== 'undefined') {
        BglState.renderedTriangles = frameRenderedTris;
        BglState.totalTriangles = frameTotalTris;
        BglState.lodCounts = frameLodCounts;
        if (shouldUpdateDom) {
          const elLod = (uiCache && uiCache.elLodTelemetry) || document.getElementById('lod-telemetry');
          if (elLod) {
            if (frameTotalTris > 0) {
              const savedPct = Math.max(0, Math.round(((frameTotalTris - frameRenderedTris) / frameTotalTris) * 100));
              elLod.textContent = `${frameRenderedTris.toLocaleString()} / ${frameTotalTris.toLocaleString()} Tris (-${savedPct}%) [L0:${frameLodCounts[0]} L1:${frameLodCounts[1]} L2:${frameLodCounts[2]} L3:${frameLodCounts[3]}]`;
            } else {
              elLod.textContent = '--';
            }
          }
        }
      }

      if (this.showBBox || (typeof BglState !== 'undefined' && BglState.isQuadtreeActive)) {
        this.encodeBBoxOverlay(pass, viewProj);
      }

      pass.end();
      this.device.queue.submit([commandEncoder.finish()]);
    }
  };

  globalThis.BglWebGpuRenderer = BglWebGpuRenderer;
})();
