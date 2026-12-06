/**
 * @file js/pipelines.js
 * @brief WebGPU default resources, bind-group layouts, PBR/Shadow/Skybox/BBox/Mipmap pipelines, cubemap IBL, and mip batching.
 */
(() => {
  'use strict';

  function createDefault1x1Texture(device, rgba) {
    const tex = device.createTexture({
      size: [1, 1, 1],
      format: 'rgba8unorm',
      usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_DST
    });
    device.queue.writeTexture(
      { texture: tex },
      new Uint8Array(rgba),
      { bytesPerRow: 4, rowsPerImage: 1 },
      [1, 1, 1]
    );
    return { texture: tex, view: tex.createView() };
  }

  const BglWebGpuPipelines = {
    /**
     * Generates a 6-face 5-mip directional sky/sun/ground reflection cubemap on `renderer.envCubemapTexture`.
     * @param {Object} renderer
     */
    createEnvironmentCubemap(renderer) {
      const mipLevels = 5;
      renderer.envCubemapTexture = renderer.device.createTexture({
        size: [64, 64, 6],
        mipLevelCount: mipLevels,
        format: 'rgba8unorm',
        usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_DST
      });
      const dirs = [
        (u, v) => [1, -v, -u],
        (u, v) => [-1, -v, u],
        (u, v) => [u, 1, v],
        (u, v) => [u, -1, -v],
        (u, v) => [u, -v, 1],
        (u, v) => [-u, -v, -1]
      ];
      const sunX = 0.45;
      const sunY = 0.72;
      const sunZ = 0.52;
      const sunLen = Math.hypot(sunX, sunY, sunZ);
      const sx = sunX / sunLen;
      const sy = sunY / sunLen;
      const sz = sunZ / sunLen;

      for (let m = 0; m < mipLevels; ++m) {
        const dim = 64 >> m;
        const sunExp = Math.max(2.0, 48.0 / Math.pow(3.2, m));
        const buf = new Uint8Array(dim * dim * 4);
        for (let f = 0; f < 6; ++f) {
          const mapDir = dirs[f];
          for (let y = 0; y < dim; ++y) {
            const v = ((y + 0.5) / dim) * 2.0 - 1.0;
            for (let x = 0; x < dim; ++x) {
              const u = ((x + 0.5) / dim) * 2.0 - 1.0;
              const raw = mapDir(u, v);
              const invL = 1.0 / Math.hypot(raw[0], raw[1], raw[2]);
              const dx = raw[0] * invL;
              const dy = raw[1] * invL;
              const dz = raw[2] * invL;

              let r;
              let g;
              let b;
              if (dy >= 0.0) {
                const t = Math.pow(dy, 0.55);
                r = 0.48 * (1 - t) + 0.14 * t;
                g = 0.64 * (1 - t) + 0.34 * t;
                b = 0.88 * (1 - t) + 0.72 * t;
              } else {
                const t = Math.pow(-dy, 0.65);
                r = 0.34 * (1 - t) + 0.09 * t;
                g = 0.32 * (1 - t) + 0.08 * t;
                b = 0.30 * (1 - t) + 0.08 * t;
              }
              const sDot = Math.max(0.0, dx * sx + dy * sy + dz * sz);
              const lobe = Math.pow(sDot, sunExp) * (1.2 / (1.0 + m * 0.45));
              r = Math.min(1.0, r + lobe * 1.0);
              g = Math.min(1.0, g + lobe * 0.92);
              b = Math.min(1.0, b + lobe * 0.75);

              const idx = (y * dim + x) * 4;
              buf[idx] = Math.round(Math.pow(r, 1 / 2.2) * 255);
              buf[idx + 1] = Math.round(Math.pow(g, 1 / 2.2) * 255);
              buf[idx + 2] = Math.round(Math.pow(b, 1 / 2.2) * 255);
              buf[idx + 3] = 255;
            }
          }
          renderer.device.queue.writeTexture(
            { texture: renderer.envCubemapTexture, mipLevel: m, origin: { x: 0, y: 0, z: f } },
            buf,
            { bytesPerRow: dim * 4, rowsPerImage: dim },
            [dim, dim, 1]
          );
        }
      }
      renderer.envCubemapView = renderer.envCubemapTexture.createView({
        dimension: 'cube',
        mipLevelCount: mipLevels,
        baseArrayLayer: 0,
        arrayLayerCount: 6
      });
    },

    /**
     * Initializes default textures, samplers, bind-group layouts, and all render pipelines on `renderer`.
     * @param {Object} renderer
     */
    initAll(renderer) {
      const device = renderer.device;

      const white = createDefault1x1Texture(device, [255, 255, 255, 255]);
      renderer.defaultWhiteTexture = white.texture;
      renderer.defaultWhiteTextureView = white.view;

      const mr = createDefault1x1Texture(device, [255, 255, 255, 255]);
      renderer.defaultMrTexture = mr.texture;
      renderer.defaultMrTextureView = mr.view;

      const norm = createDefault1x1Texture(device, [128, 128, 255, 255]);
      renderer.defaultNormalTexture = norm.texture;
      renderer.defaultNormalTextureView = norm.view;

      const black = createDefault1x1Texture(device, [0, 0, 0, 255]);
      renderer.defaultBlackTexture = black.texture;
      renderer.defaultBlackTextureView = black.view;

      renderer.defaultSampler = device.createSampler({
        addressModeU: 'repeat',
        addressModeV: 'repeat',
        addressModeW: 'repeat',
        magFilter: 'linear',
        minFilter: 'linear',
        mipmapFilter: 'linear',
        maxAnisotropy: 16
      });

      renderer.defaultSamplerNoMip = device.createSampler({
        addressModeU: 'repeat',
        addressModeV: 'repeat',
        addressModeW: 'repeat',
        magFilter: 'linear',
        minFilter: 'linear',
        mipmapFilter: 'nearest',
        maxAnisotropy: 1
      });

      renderer.mipmapSampler = device.createSampler({
        addressModeU: 'clamp-to-edge',
        addressModeV: 'clamp-to-edge',
        magFilter: 'linear',
        minFilter: 'linear'
      });

      renderer.bindGroupLayout = device.createBindGroupLayout({
        entries: [
          { binding: 0, visibility: GPUShaderStage.VERTEX | GPUShaderStage.FRAGMENT, buffer: { type: 'uniform' } },
          { binding: 1, visibility: GPUShaderStage.FRAGMENT, sampler: { type: 'filtering' } },
          { binding: 2, visibility: GPUShaderStage.FRAGMENT, texture: { sampleType: 'float', viewDimension: '2d' } },
          { binding: 3, visibility: GPUShaderStage.FRAGMENT, texture: { sampleType: 'float', viewDimension: '2d' } },
          { binding: 4, visibility: GPUShaderStage.FRAGMENT, texture: { sampleType: 'float', viewDimension: '2d' } },
          { binding: 5, visibility: GPUShaderStage.FRAGMENT, texture: { sampleType: 'float', viewDimension: '2d' } },
          { binding: 6, visibility: GPUShaderStage.FRAGMENT, texture: { sampleType: 'float', viewDimension: '2d' } }
        ]
      });

      renderer.emptyBindGroupLayout = device.createBindGroupLayout({ entries: [] });
      renderer.emptyBindGroup = device.createBindGroup({ layout: renderer.emptyBindGroupLayout, entries: [] });

      renderer.shadowCompareSampler = device.createSampler({
        addressModeU: 'clamp-to-edge',
        addressModeV: 'clamp-to-edge',
        magFilter: 'linear',
        minFilter: 'linear',
        compare: 'less'
      });

      renderer.shadowDepthTexture = device.createTexture({
        size: [2048, 2048, 1],
        format: 'depth32float',
        usage: GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.TEXTURE_BINDING
      });
      renderer.shadowDepthTextureView = renderer.shadowDepthTexture.createView();

      this.createEnvironmentCubemap(renderer);

      renderer.shadowUniformBindGroupLayout = device.createBindGroupLayout({
        entries: [
          { binding: 0, visibility: GPUShaderStage.VERTEX | GPUShaderStage.FRAGMENT, buffer: { type: 'uniform' } }
        ]
      });
      renderer.envUniformBuffer = device.createBuffer({
        size: 256,
        usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST
      });
      renderer.shadowUniformBindGroup = device.createBindGroup({
        layout: renderer.shadowUniformBindGroupLayout,
        entries: [{ binding: 0, resource: { buffer: renderer.envUniformBuffer } }]
      });

      renderer.envBindGroupLayout = device.createBindGroupLayout({
        entries: [
          { binding: 0, visibility: GPUShaderStage.VERTEX | GPUShaderStage.FRAGMENT, buffer: { type: 'uniform' } },
          { binding: 1, visibility: GPUShaderStage.FRAGMENT, texture: { sampleType: 'depth', viewDimension: '2d' } },
          { binding: 2, visibility: GPUShaderStage.FRAGMENT, sampler: { type: 'comparison' } },
          { binding: 3, visibility: GPUShaderStage.FRAGMENT, texture: { sampleType: 'float', viewDimension: 'cube' } }
        ]
      });
      renderer.envBindGroup = device.createBindGroup({
        layout: renderer.envBindGroupLayout,
        entries: [
          { binding: 0, resource: { buffer: renderer.envUniformBuffer } },
          { binding: 1, resource: renderer.shadowDepthTextureView },
          { binding: 2, resource: renderer.shadowCompareSampler },
          { binding: 3, resource: renderer.envCubemapView }
        ]
      });
      renderer._scratchEnvUboF32 = new Float32Array(20);
      renderer._scratchLightProj = renderer.mat4.create();
      renderer._scratchLightView = renderer.mat4.create();
      renderer._scratchLightVP = renderer.mat4.create();
      renderer._scratchLightEye = [0, 0, 0];

      const shaderModule = device.createShaderModule({ code: renderer.getShaderWgsl() });
      const shadowShaderModule = device.createShaderModule({ code: renderer.getShadowWgsl() });

      const vertexBufferLayout = {
        arrayStride: 48,
        attributes: [
          { shaderLocation: 0, offset: 0, format: 'float32x3' },
          { shaderLocation: 1, offset: 12, format: 'float32x3' },
          { shaderLocation: 2, offset: 24, format: 'float32x2' },
          { shaderLocation: 3, offset: 32, format: 'float32x4' }
        ]
      };
      const skinVertexBufferLayout = {
        arrayStride: 32,
        attributes: [
          { shaderLocation: 4, offset: 0, format: 'uint32x4' },
          { shaderLocation: 5, offset: 16, format: 'float32x4' }
        ]
      };

      renderer.skinBindGroupLayout = device.createBindGroupLayout({
        entries: [
          { binding: 0, visibility: GPUShaderStage.VERTEX, buffer: { type: 'read-only-storage' } }
        ]
      });

      renderer.pipelineLayout = device.createPipelineLayout({
        bindGroupLayouts: [renderer.bindGroupLayout, renderer.emptyBindGroupLayout, renderer.envBindGroupLayout]
      });
      renderer.skinnedPipelineLayout = device.createPipelineLayout({
        bindGroupLayouts: [renderer.bindGroupLayout, renderer.skinBindGroupLayout, renderer.envBindGroupLayout]
      });
      renderer.shadowPipelineLayout = device.createPipelineLayout({
        bindGroupLayouts: [renderer.bindGroupLayout, renderer.emptyBindGroupLayout, renderer.shadowUniformBindGroupLayout]
      });
      renderer.shadowSkinnedPipelineLayout = device.createPipelineLayout({
        bindGroupLayouts: [renderer.bindGroupLayout, renderer.skinBindGroupLayout, renderer.shadowUniformBindGroupLayout]
      });

      const transparentBlend = {
        color: { srcFactor: 'src-alpha', dstFactor: 'one-minus-src-alpha', operation: 'add' },
        alpha: { srcFactor: 'one', dstFactor: 'one-minus-src-alpha', operation: 'add' }
      };
      const createScenePipeline = (layout, vertexEntry, buffers, cullMode, isTransparent) => device.createRenderPipeline({
        layout,
        vertex: { module: shaderModule, entryPoint: vertexEntry, buffers },
        fragment: {
          module: shaderModule,
          entryPoint: 'fs_main',
          targets: [isTransparent ? { format: renderer.format, blend: transparentBlend } : { format: renderer.format }]
        },
        primitive: { topology: 'triangle-list', cullMode },
        depthStencil: { format: 'depth24plus', depthWriteEnabled: !isTransparent, depthCompare: 'less' }
      });

      renderer.pipeline = createScenePipeline(renderer.pipelineLayout, 'vs_main', [vertexBufferLayout], 'back', false);
      renderer.pipelineDoubleSided = createScenePipeline(renderer.pipelineLayout, 'vs_main', [vertexBufferLayout], 'none', false);
      renderer.skinnedPipeline = createScenePipeline(
        renderer.skinnedPipelineLayout, 'vs_main_skinned', [vertexBufferLayout, skinVertexBufferLayout], 'back', false
      );
      renderer.skinnedPipelineDoubleSided = createScenePipeline(
        renderer.skinnedPipelineLayout, 'vs_main_skinned', [vertexBufferLayout, skinVertexBufferLayout], 'none', false
      );
      renderer.transparentPipeline = createScenePipeline(renderer.pipelineLayout, 'vs_main', [vertexBufferLayout], 'back', true);
      renderer.transparentPipelineDoubleSided = createScenePipeline(
        renderer.pipelineLayout, 'vs_main', [vertexBufferLayout], 'none', true
      );
      renderer.transparentSkinnedPipeline = createScenePipeline(
        renderer.skinnedPipelineLayout, 'vs_main_skinned', [vertexBufferLayout, skinVertexBufferLayout], 'back', true
      );
      renderer.transparentSkinnedPipelineDoubleSided = createScenePipeline(
        renderer.skinnedPipelineLayout, 'vs_main_skinned', [vertexBufferLayout, skinVertexBufferLayout], 'none', true
      );

      const createShadowPipeline = (layout, vertexEntry, buffers, cullMode, useMask) => {
        const desc = {
          layout,
          vertex: { module: shadowShaderModule, entryPoint: vertexEntry, buffers },
          primitive: { topology: 'triangle-list', cullMode },
          depthStencil: { format: 'depth32float', depthWriteEnabled: true, depthCompare: 'less', depthBias: 2, depthBiasSlopeScale: 1.5 }
        };
        if (useMask) {
          desc.fragment = { module: shadowShaderModule, entryPoint: 'fs_shadow_mask', targets: [] };
        }
        return device.createRenderPipeline(desc);
      };

      renderer.shadowPipeline = createShadowPipeline(
        renderer.shadowPipelineLayout, 'vs_shadow', [vertexBufferLayout], 'back', false
      );
      renderer.shadowPipelineDoubleSided = createShadowPipeline(
        renderer.shadowPipelineLayout, 'vs_shadow', [vertexBufferLayout], 'none', false
      );
      renderer.shadowSkinnedPipeline = createShadowPipeline(
        renderer.shadowSkinnedPipelineLayout, 'vs_shadow_skinned', [vertexBufferLayout, skinVertexBufferLayout], 'back', false
      );
      renderer.shadowSkinnedPipelineDoubleSided = createShadowPipeline(
        renderer.shadowSkinnedPipelineLayout, 'vs_shadow_skinned', [vertexBufferLayout, skinVertexBufferLayout], 'none', false
      );
      renderer.shadowMaskPipeline = createShadowPipeline(
        renderer.shadowPipelineLayout, 'vs_shadow_mask', [vertexBufferLayout], 'back', true
      );
      renderer.shadowMaskDoubleSidedPipeline = createShadowPipeline(
        renderer.shadowPipelineLayout, 'vs_shadow_mask', [vertexBufferLayout], 'none', true
      );
      renderer.shadowMaskSkinnedPipeline = createShadowPipeline(
        renderer.shadowSkinnedPipelineLayout, 'vs_shadow_mask_skinned', [vertexBufferLayout, skinVertexBufferLayout], 'back', true
      );
      renderer.shadowMaskSkinnedDoubleSidedPipeline = createShadowPipeline(
        renderer.shadowSkinnedPipelineLayout, 'vs_shadow_mask_skinned', [vertexBufferLayout, skinVertexBufferLayout], 'none', true
      );

      renderer.mipmapBindGroupLayout = device.createBindGroupLayout({
        entries: [
          { binding: 1, visibility: GPUShaderStage.FRAGMENT, sampler: { type: 'filtering' } },
          { binding: 2, visibility: GPUShaderStage.FRAGMENT, texture: { sampleType: 'float', viewDimension: '2d' } }
        ]
      });
      renderer.mipmapPipelineLayout = device.createPipelineLayout({ bindGroupLayouts: [renderer.mipmapBindGroupLayout] });
      const createMipPipeline = (entry) => device.createRenderPipeline({
        layout: renderer.mipmapPipelineLayout,
        vertex: { module: shaderModule, entryPoint: 'vs_mip' },
        fragment: { module: shaderModule, entryPoint: entry, targets: [{ format: 'rgba8unorm' }] },
        primitive: { topology: 'triangle-list' }
      });
      renderer.mipmapPipeline = createMipPipeline('fs_mip');
      renderer.mipmapNormalPipeline = createMipPipeline('fs_mip_normal');
      renderer.mipmapSrgbPipeline = createMipPipeline('fs_mip_srgb');

      renderer.skyboxBindGroupLayout = device.createBindGroupLayout({
        entries: [{ binding: 0, visibility: GPUShaderStage.VERTEX | GPUShaderStage.FRAGMENT, buffer: { type: 'uniform' } }]
      });
      renderer.skyboxPipelineLayout = device.createPipelineLayout({ bindGroupLayouts: [renderer.skyboxBindGroupLayout] });
      renderer.skyboxPipeline = device.createRenderPipeline({
        layout: renderer.skyboxPipelineLayout,
        vertex: { module: shaderModule, entryPoint: 'vs_skybox' },
        fragment: { module: shaderModule, entryPoint: 'fs_skybox', targets: [{ format: renderer.format }] },
        primitive: { topology: 'triangle-list' },
        depthStencil: { format: 'depth24plus', depthWriteEnabled: false, depthCompare: 'less-equal' }
      });
      renderer.skyboxUniformBuffer = device.createBuffer({
        size: 512,
        usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST
      });
      renderer.skyboxBindGroup = device.createBindGroup({
        layout: renderer.skyboxBindGroupLayout,
        entries: [{ binding: 0, resource: { buffer: renderer.skyboxUniformBuffer } }]
      });
      renderer._scratchSkyUboBuffer = new ArrayBuffer(512);
      renderer._scratchSkyUboF32 = new Float32Array(renderer._scratchSkyUboBuffer, 0, 128);
      renderer._scratchSkyUboU32 = new Uint32Array(renderer._scratchSkyUboBuffer, 288, 4);
      renderer._scratchSkyInvVP = renderer.mat4.create();

      renderer.bboxBindGroupLayout = device.createBindGroupLayout({
        entries: [{ binding: 0, visibility: GPUShaderStage.VERTEX, buffer: { type: 'uniform' } }]
      });
      renderer.bboxPipelineLayout = device.createPipelineLayout({ bindGroupLayouts: [renderer.bboxBindGroupLayout] });
      renderer.bboxPipeline = device.createRenderPipeline({
        layout: renderer.bboxPipelineLayout,
        vertex: {
          module: shaderModule,
          entryPoint: 'vs_bbox',
          buffers: [{
            arrayStride: 28,
            attributes: [
              { shaderLocation: 0, offset: 0, format: 'float32x3' },
              { shaderLocation: 1, offset: 12, format: 'float32x4' }
            ]
          }]
        },
        fragment: {
          module: shaderModule,
          entryPoint: 'fs_bbox',
          targets: [{ format: renderer.format, blend: transparentBlend }]
        },
        primitive: { topology: 'line-list' },
        depthStencil: { format: 'depth24plus', depthWriteEnabled: false, depthCompare: 'less-equal' }
      });
      renderer.bboxUniformBuffer = device.createBuffer({
        size: 512,
        usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST
      });
      renderer.bboxBindGroup = device.createBindGroup({
        layout: renderer.bboxBindGroupLayout,
        entries: [{ binding: 0, resource: { buffer: renderer.bboxUniformBuffer } }]
      });
      renderer.bboxVertexBuffer = null;
      renderer._bboxVertexCapacityFloats = 0;
      renderer._bboxScratchF32 = new Float32Array(4096 * 7);
    },

    /**
     * Resolves mipmap pipeline from boolean (`isNormalMap`) or string (`'normal'`, `'srgb'`, `'linear'`).
     * @param {Object} renderer
     * @param {boolean|string} mipMode
     * @returns {GPURenderPipeline}
     */
    _resolveMipPipeline(renderer, mipMode) {
      if ((mipMode === true || mipMode === 'normal') && renderer.mipmapNormalPipeline) {
        return renderer.mipmapNormalPipeline;
      }
      if (mipMode === 'srgb' && renderer.mipmapSrgbPipeline) {
        return renderer.mipmapSrgbPipeline;
      }
      return renderer.mipmapPipeline;
    },

    encodeMipmapPasses(renderer, encoder, gpuTex, mipLevelCount, mipMode = false) {
      const activePipeline = this._resolveMipPipeline(renderer, mipMode);
      for (let mip = 1; mip < mipLevelCount; ++mip) {
        const srcView = gpuTex.createView({ baseMipLevel: mip - 1, mipLevelCount: 1 });
        const dstView = gpuTex.createView({ baseMipLevel: mip, mipLevelCount: 1 });
        const bindGroup = renderer.device.createBindGroup({
          layout: renderer.mipmapBindGroupLayout,
          entries: [
            { binding: 1, resource: renderer.mipmapSampler || renderer.defaultSampler },
            { binding: 2, resource: srcView }
          ]
        });
        const pass = encoder.beginRenderPass({
          colorAttachments: [{
            view: dstView,
            clearValue: { r: 0, g: 0, b: 0, a: 1 },
            loadOp: 'clear',
            storeOp: 'store'
          }]
        });
        pass.setPipeline(activePipeline);
        pass.setBindGroup(0, bindGroup);
        pass.draw(3);
        pass.end();
      }
    },

    queueMipmapGeneration(renderer, gpuTex, width, height, mipLevelCount, mipMode = false) {
      if (!renderer.device || !renderer.mipmapPipeline || mipLevelCount <= 1 || typeof renderer.device.createCommandEncoder !== 'function') return;
      if (!renderer._pendingMipmaps) renderer._pendingMipmaps = [];
      renderer._pendingMipmaps.push({ gpuTex, mipLevelCount, mipMode });
      if (!renderer._mipBatchScheduled) {
        renderer._mipBatchScheduled = true;
        const schedule = typeof queueMicrotask === 'function' ? queueMicrotask : (fn) => Promise.resolve().then(fn);
        schedule(() => this.flushPendingMipmaps(renderer));
      }
    },

    flushPendingMipmaps(renderer) {
      renderer._mipBatchScheduled = false;
      if (!renderer._pendingMipmaps || renderer._pendingMipmaps.length === 0) return;
      if (!renderer.device || !renderer.mipmapPipeline || typeof renderer.device.createCommandEncoder !== 'function') {
        renderer._pendingMipmaps.length = 0;
        return;
      }
      const batch = renderer._pendingMipmaps.splice(0, renderer._pendingMipmaps.length);
      try {
        const encoder = renderer.device.createCommandEncoder();
        for (let i = 0; i < batch.length; ++i) {
          this.encodeMipmapPasses(renderer, encoder, batch[i].gpuTex, batch[i].mipLevelCount, batch[i].mipMode);
        }
        renderer.device.queue.submit([encoder.finish()]);
      } catch (mipErr) {
        BglLogger.warn('WebGPU', 'Batched mipmap generation notice:', mipErr);
      }
    },

    generateMipmaps(renderer, gpuTex, width, height, mipLevelCount, mipMode = false) {
      if (!renderer.device || !renderer.mipmapPipeline || mipLevelCount <= 1 || typeof renderer.device.createCommandEncoder !== 'function') return;
      try {
        const encoder = renderer.device.createCommandEncoder();
        this.encodeMipmapPasses(renderer, encoder, gpuTex, mipLevelCount, mipMode);
        renderer.device.queue.submit([encoder.finish()]);
      } catch (mipErr) {
        BglLogger.warn('WebGPU', 'Mipmap generation notice:', mipErr);
      }
    }
  };

  globalThis.BglWebGpuPipelines = BglWebGpuPipelines;
})();
