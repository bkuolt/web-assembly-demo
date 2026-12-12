/**
 * @file js/gltf_gpu_loader.js
 * @brief glTF 2.0 / GLB scene-graph ingestion, GPU mesh upload, skinning, and async texture streaming.
 */
import { BglLogger } from './logger.js';
import { BglState } from './state.js';
import { BglWasmBridge } from './wasm_bridge.js';
import {
  extractGlbBinChunk,
  createAccessorReaders,
  extractUvTransform,
  decodeEmbeddedBuffers
} from './gltf_accessors.js';
import { uploadPrimitiveTextures } from './texture_uploader.js';

export const BglGltfGpuLoader = {
  decodeEmbeddedBuffers,

    /**
     * Parses glTF nodes, skins, animations, meshes, materials, and textures into WebGPU buffers on `renderer`.
     * @param {Object} renderer
     * @param {Object} gltf
     * @param {ArrayBuffer|null} arrayBuffer
     * @param {string} modelName
     * @param {Object|string|null} opts
     */
    loadModel(renderer, gltf, arrayBuffer, modelName, opts = null) {
      if (!renderer.isActive || !renderer.device) return;
      const loadGen = (renderer._loadGeneration = (renderer._loadGeneration || 0) + 1);

      renderer.clearModelResources();
      if (!gltf || typeof gltf !== 'object') return;
      const loadOpts = (typeof opts === 'string') ? { baseUrl: opts } : (opts || {});
      renderer.baseAssetUrl = loadOpts.baseUrl || null;
      const externalBuffers = (loadOpts && loadOpts.externalBuffers) ? loadOpts.externalBuffers : {};

      const allocatedBuffers = [];
      const trackBuffer = (buf) => {
        if (buf) allocatedBuffers.push(buf);
        return buf;
      };

      try {
        const MAX_BUFFER_BYTES = 128 * 1024 * 1024;
        const binBuffer = extractGlbBinChunk(arrayBuffer);
        const embeddedBuffers = this.decodeEmbeddedBuffers(gltf, MAX_BUFFER_BYTES);
        const { getBufferViewData, getAccessorData, getAccessorAsFloat32 } = createAccessorReaders(
          gltf, arrayBuffer, binBuffer, embeddedBuffers, externalBuffers
        );

        const meshNodeIndices = new Map();
        if (gltf.nodes) {
          for (let i = 0; i < gltf.nodes.length; ++i) {
            const gn = gltf.nodes[i];
            renderer.nodes.push({
              name: gn.name || `Node_${i}`,
              translation: (Array.isArray(gn.translation) && gn.translation.length >= 3)
                ? [gn.translation[0], gn.translation[1], gn.translation[2]] : [0, 0, 0],
              rotation: (Array.isArray(gn.rotation) && gn.rotation.length >= 4)
                ? [gn.rotation[0], gn.rotation[1], gn.rotation[2], gn.rotation[3]] : [0, 0, 0, 1],
              scale: (Array.isArray(gn.scale) && gn.scale.length >= 3)
                ? [gn.scale[0], gn.scale[1], gn.scale[2]] : [1, 1, 1],
              matrix: (Array.isArray(gn.matrix) && gn.matrix.length === 16) ? new Float32Array(gn.matrix) : null,
              children: Array.isArray(gn.children) ? gn.children.slice() : [],
              mesh: gn.mesh,
              skin: gn.skin,
              localMatrix: renderer.mat4.create(),
              worldMatrix: renderer.mat4.create()
            });
            if (gn.mesh !== undefined) {
              if (!meshNodeIndices.has(gn.mesh)) meshNodeIndices.set(gn.mesh, []);
              meshNodeIndices.get(gn.mesh).push(i);
            }
          }

          const sceneIdx = Number.isInteger(gltf.scene) ? gltf.scene : 0;
          if (gltf.scenes && gltf.scenes[sceneIdx] && Array.isArray(gltf.scenes[sceneIdx].nodes)) {
            renderer.rootNodes = gltf.scenes[sceneIdx].nodes.slice();
          } else {
            const isChild = new Uint8Array(renderer.nodes.length);
            for (const node of renderer.nodes) {
              for (const cIdx of node.children) {
                if (Number.isInteger(cIdx) && cIdx >= 0 && cIdx < renderer.nodes.length) isChild[cIdx] = 1;
              }
            }
            for (let i = 0; i < renderer.nodes.length; ++i) {
              if (!isChild[i]) renderer.rootNodes.push(i);
            }
          }
          renderer.updateNodeHierarchy();
        }

        if (gltf.skins && renderer.skinBindGroupLayout) {
          for (let s = 0; s < gltf.skins.length; ++s) {
            const gs = gltf.skins[s];
            const joints = gs.joints ? gs.joints.slice() : [];
            const jointCount = Math.max(1, joints.length);
            const ibm = gs.inverseBindMatrices !== undefined ? getAccessorData(gs.inverseBindMatrices) : null;
            const inverseBindMatrices = new Float32Array(jointCount * 16);
            const jointMatricesData = new Float32Array(jointCount * 16);
            for (let j = 0; j < jointCount; ++j) {
              if (ibm && j * 16 + 16 <= ibm.length) {
                for (let k = 0; k < 16; ++k) inverseBindMatrices[j * 16 + k] = ibm[j * 16 + k];
              } else {
                inverseBindMatrices[j * 16 + 0] = 1; inverseBindMatrices[j * 16 + 5] = 1;
                inverseBindMatrices[j * 16 + 10] = 1; inverseBindMatrices[j * 16 + 15] = 1;
              }
              jointMatricesData[j * 16 + 0] = 1; jointMatricesData[j * 16 + 5] = 1;
              jointMatricesData[j * 16 + 10] = 1; jointMatricesData[j * 16 + 15] = 1;
            }

            const jointBuffer = trackBuffer(renderer.device.createBuffer({
              size: Math.max(64, jointCount * 64),
              usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST
            }));
            renderer.device.queue.writeBuffer(jointBuffer, 0, jointMatricesData);

            const bindGroup = renderer.device.createBindGroup({
              layout: renderer.skinBindGroupLayout,
              entries: [{ binding: 0, resource: { buffer: jointBuffer } }]
            });
            renderer.skins.push({
              name: gs.name || `Skin_${s}`,
              joints,
              jointCount,
              inverseBindMatrices,
              jointMatricesData,
              jointBuffer,
              bindGroup,
              meshNodeIdx: -1,
              nodeBindings: new Map()
            });
          }
        }

        if (gltf.animations) {
          for (let a = 0; a < gltf.animations.length; ++a) {
            const ga = gltf.animations[a];
            const samplers = [];
            let duration = 0.0;
            if (ga.samplers) {
              for (const gs of ga.samplers) {
                const input = getAccessorAsFloat32(gs.input) || new Float32Array(0);
                const output = getAccessorAsFloat32(gs.output) || new Float32Array(0);
                const accOut = (gs.output !== undefined && gltf.accessors) ? gltf.accessors[gs.output] : null;
                const stride = accOut
                  ? (accOut.type === 'SCALAR' ? 1 : accOut.type === 'VEC2' ? 2 : accOut.type === 'VEC3' ? 3 : 4)
                  : 3;
                if (input.length > 0) duration = Math.max(duration, input[input.length - 1]);
                samplers.push({ input, output, interpolation: gs.interpolation || 'LINEAR', stride });
              }
            }
            const channels = [];
            if (ga.channels) {
              for (const gc of ga.channels) {
                if (gc.target && gc.target.node !== undefined && gc.target.path) {
                  channels.push({ sampler: gc.sampler, targetNode: gc.target.node, path: gc.target.path });
                }
              }
            }
            renderer.animations.push({ name: ga.name || `Animation ${a}`, samplers, channels, duration });
          }
          if (renderer.animations.length > 0) {
            renderer.activeAnimationIndex = 0;
            renderer.animationTime = 0.0;
            BglLogger.log('Animation', `Loaded ${renderer.animations.length} glTF animation(s), ${renderer.skins.length} skin(s). Active: '${renderer.animations[0].name}' (${renderer.animations[0].duration.toFixed(2)}s)`);
          }
        }

        const minBound = [Infinity, Infinity, Infinity];
        const maxBound = [-Infinity, -Infinity, -Infinity];

        if (gltf.meshes) {
          gltf.meshes.forEach((mesh, meshIdx) => {
            if (!mesh.primitives) return;
            const nodeIdxList = meshNodeIndices.get(meshIdx) || [-1];

            for (const prim of mesh.primitives) {
              if (prim.mode !== undefined && prim.mode !== 4) {
                BglLogger.warn('WebGPU', `Skipping non-triangle primitive mode ${prim.mode}.`);
                continue;
              }
              if (!prim.attributes || prim.attributes.POSITION === undefined) continue;

              const posData = getAccessorData(prim.attributes.POSITION);
              if (!posData || posData.length < 3 || posData.length % 3 !== 0) continue;

              const normData = prim.attributes.NORMAL !== undefined ? getAccessorData(prim.attributes.NORMAL) : null;
              const uvData = prim.attributes.TEXCOORD_0 !== undefined ? getAccessorData(prim.attributes.TEXCOORD_0) : null;
              const tanData = prim.attributes.TANGENT !== undefined ? getAccessorData(prim.attributes.TANGENT) : null;
              const jointsData = prim.attributes.JOINTS_0 !== undefined ? getAccessorData(prim.attributes.JOINTS_0) : null;
              const weightsData = prim.attributes.WEIGHTS_0 !== undefined ? getAccessorAsFloat32(prim.attributes.WEIGHTS_0, true) : null;
              let indexData = prim.indices !== undefined ? getAccessorData(prim.indices) : null;

              const vertexCount = Math.floor(posData.length / 3);
              if (indexData) {
                let hasOob = false;
                for (let k = 0; k < indexData.length; ++k) {
                  if (indexData[k] >= vertexCount) { hasOob = true; break; }
                }
                if (hasOob) {
                  BglLogger.warn('glTF', 'Clamping out-of-bounds primitive index entries.');
                  const clamped = indexData instanceof Uint32Array ? new Uint32Array(indexData.length) : new Uint16Array(indexData.length);
                  for (let k = 0; k < indexData.length; ++k) clamped[k] = indexData[k] < vertexCount ? indexData[k] : 0;
                  indexData = clamped;
                }
              }

              for (const nIdx of nodeIdxList) {
                const worldMatrix = (nIdx >= 0 && renderer.nodes[nIdx]) ? renderer.nodes[nIdx].worldMatrix : renderer.mat4.create();
                for (let i = 0; i < posData.length; i += 3) {
                  const lx = posData[i];
                  const ly = posData[i + 1];
                  const lz = posData[i + 2];
                  if (!Number.isFinite(lx) || !Number.isFinite(ly) || !Number.isFinite(lz)) continue;
                  const wx = worldMatrix[0] * lx + worldMatrix[4] * ly + worldMatrix[8] * lz + worldMatrix[12];
                  const wy = worldMatrix[1] * lx + worldMatrix[5] * ly + worldMatrix[9] * lz + worldMatrix[13];
                  const wz = worldMatrix[2] * lx + worldMatrix[6] * ly + worldMatrix[10] * lz + worldMatrix[14];
                  minBound[0] = Math.min(minBound[0], wx); maxBound[0] = Math.max(maxBound[0], wx);
                  minBound[1] = Math.min(minBound[1], wy); maxBound[1] = Math.max(maxBound[1], wy);
                  minBound[2] = Math.min(minBound[2], wz); maxBound[2] = Math.max(maxBound[2], wz);
                }
              }

              const hasNormals = normData && normData.length >= vertexCount * 3;
              const hasUvs = uvData && uvData.length >= vertexCount * 2;
              const hasTangents = tanData && tanData.length >= vertexCount * 4;
              const primLocalMin = [Infinity, Infinity, Infinity];
              const primLocalMax = [-Infinity, -Infinity, -Infinity];
              const interleaved = new Float32Array(vertexCount * 12);
              for (let i = 0; i < vertexCount; ++i) {
                const base = i * 12;
                const pIdx = i * 3;
                const px = posData[pIdx + 0];
                const py = posData[pIdx + 1];
                const pz = posData[pIdx + 2];
                interleaved[base + 0] = px;
                interleaved[base + 1] = py;
                interleaved[base + 2] = pz;
                if (Number.isFinite(px) && Number.isFinite(py) && Number.isFinite(pz)) {
                  if (px < primLocalMin[0]) primLocalMin[0] = px;
                  if (py < primLocalMin[1]) primLocalMin[1] = py;
                  if (pz < primLocalMin[2]) primLocalMin[2] = pz;
                  if (px > primLocalMax[0]) primLocalMax[0] = px;
                  if (py > primLocalMax[1]) primLocalMax[1] = py;
                  if (pz > primLocalMax[2]) primLocalMax[2] = pz;
                }
                if (hasNormals) {
                  interleaved[base + 3] = normData[pIdx + 0];
                  interleaved[base + 4] = normData[pIdx + 1];
                  interleaved[base + 5] = normData[pIdx + 2];
                } else {
                  interleaved[base + 4] = 1.0;
                }
                if (hasUvs) {
                  const uIdx = i * 2;
                  interleaved[base + 6] = uvData[uIdx + 0];
                  interleaved[base + 7] = uvData[uIdx + 1];
                }
                if (hasTangents) {
                  const tIdx = i * 4;
                  interleaved[base + 8] = tanData[tIdx + 0];
                  interleaved[base + 9] = tanData[tIdx + 1];
                  interleaved[base + 10] = tanData[tIdx + 2];
                  interleaved[base + 11] = tanData[tIdx + 3];
                }
              }

              const vertexBuffer = trackBuffer(renderer.device.createBuffer({
                size: Math.max(48, interleaved.byteLength),
                usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST
              }));
              renderer.device.queue.writeBuffer(vertexBuffer, 0, interleaved);

              let skinVertexBuffer = null;
              if (jointsData && weightsData && renderer.skinnedPipeline) {
                const skinBytes = new ArrayBuffer(Math.max(32, vertexCount * 32));
                const skinU32 = new Uint32Array(skinBytes);
                const skinF32 = new Float32Array(skinBytes);
                for (let i = 0; i < vertexCount; ++i) {
                  const jIdx = i * 4;
                  const dBase = i * 8;
                  skinU32[dBase + 0] = jointsData[jIdx + 0] || 0;
                  skinU32[dBase + 1] = jointsData[jIdx + 1] || 0;
                  skinU32[dBase + 2] = jointsData[jIdx + 2] || 0;
                  skinU32[dBase + 3] = jointsData[jIdx + 3] || 0;
                  let w0 = weightsData[jIdx + 0] || 0;
                  let w1 = weightsData[jIdx + 1] || 0;
                  let w2 = weightsData[jIdx + 2] || 0;
                  let w3 = weightsData[jIdx + 3] || 0;
                  const wSum = w0 + w1 + w2 + w3;
                  if (wSum > 1e-6) {
                    const invW = 1.0 / wSum;
                    w0 *= invW; w1 *= invW; w2 *= invW; w3 *= invW;
                  } else {
                    w0 = 1.0; w1 = 0.0; w2 = 0.0; w3 = 0.0;
                  }
                  skinF32[dBase + 4] = w0;
                  skinF32[dBase + 5] = w1;
                  skinF32[dBase + 6] = w2;
                  skinF32[dBase + 7] = w3;
                }
                skinVertexBuffer = trackBuffer(renderer.device.createBuffer({
                  size: skinBytes.byteLength,
                  usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST
                }));
                renderer.device.queue.writeBuffer(skinVertexBuffer, 0, skinBytes);
              }

              let indexBuffer = null;
              let indexFormat = 'uint16';
              let indexCount = 0;
              let lodSlices = null;
              let localCenter = [0, 0, 0];
              let localRadius = 1.0;
              if (indexData && indexData.length >= 3) {
                const lodInfo = renderer.generateLodData(posData, hasNormals ? normData : null, indexData, vertexCount);
                const gpuIndexData = lodInfo.gpuIndexData;
                indexFormat = lodInfo.indexFormat;
                indexCount = lodInfo.indexCount;
                lodSlices = lodInfo.lodSlices;
                localCenter = lodInfo.localCenter;
                localRadius = lodInfo.localRadius;

                const rawByteLength = gpuIndexData.byteLength;
                const alignedByteLength = Math.max(4, Math.ceil(rawByteLength / 4) * 4);
                indexBuffer = trackBuffer(renderer.device.createBuffer({
                  size: alignedByteLength,
                  usage: GPUBufferUsage.INDEX | GPUBufferUsage.COPY_DST
                }));
                if (rawByteLength % 4 === 0) {
                  renderer.device.queue.writeBuffer(indexBuffer, 0, gpuIndexData);
                } else {
                  const paddedBytes = new Uint8Array(alignedByteLength);
                  paddedBytes.set(new Uint8Array(gpuIndexData.buffer, gpuIndexData.byteOffset, rawByteLength));
                  renderer.device.queue.writeBuffer(indexBuffer, 0, paddedBytes);
                }
              } else {
                const unindexedBounds = renderer.computePositionBounds(posData);
                localCenter = unindexedBounds.localCenter;
                localRadius = unindexedBounds.localRadius;
              }
              const hasValidIndices = !!(indexBuffer && indexCount >= 3);

              let baseColorFactor = [1.0, 1.0, 1.0, 1.0];
              let metallicFactor = 1.0;
              let roughnessFactor = 1.0;
              let normalScale = 1.0;
              let occlusionStrength = 1.0;
              let emissiveFactor = [0.0, 0.0, 0.0];
              let alphaCutoff = 0.5;
              let alphaMode = 0;
              let doubleSided = false;
              let baseUvTx = extractUvTransform(null);
              let mrUvTx = extractUvTransform(null);
              let normalUvTx = extractUvTransform(null);
              let occlusionUvTx = extractUvTransform(null);
              let emissiveUvTx = extractUvTransform(null);

              if (prim.material !== undefined && gltf.materials && gltf.materials[prim.material]) {
                const mat = gltf.materials[prim.material];
                if (mat.doubleSided) doubleSided = true;
                if (mat.alphaMode === 'MASK') alphaMode = 1;
                else if (mat.alphaMode === 'BLEND') alphaMode = 2;
                if (mat.alphaCutoff !== undefined) alphaCutoff = mat.alphaCutoff;
                if (mat.emissiveFactor) emissiveFactor = mat.emissiveFactor;

                if (mat.pbrMetallicRoughness) {
                  const pbr = mat.pbrMetallicRoughness;
                  if (pbr.baseColorFactor) baseColorFactor = pbr.baseColorFactor;
                  if (pbr.metallicFactor !== undefined) metallicFactor = pbr.metallicFactor;
                  if (pbr.roughnessFactor !== undefined) roughnessFactor = pbr.roughnessFactor;
                  if (pbr.baseColorTexture) baseUvTx = extractUvTransform(pbr.baseColorTexture);
                  if (pbr.metallicRoughnessTexture) mrUvTx = extractUvTransform(pbr.metallicRoughnessTexture);
                }
                if (mat.normalTexture) {
                  if (mat.normalTexture.scale !== undefined) normalScale = mat.normalTexture.scale;
                  normalUvTx = extractUvTransform(mat.normalTexture);
                }
                if (mat.occlusionTexture) {
                  if (mat.occlusionTexture.strength !== undefined) occlusionStrength = mat.occlusionTexture.strength;
                  occlusionUvTx = extractUvTransform(mat.occlusionTexture);
                }
                if (mat.emissiveTexture) {
                  emissiveUvTx = extractUvTransform(mat.emissiveTexture);
                }
              }

              const currentPrimRecords = [];
              for (const nIdx of nodeIdxList) {
                const nodeObj = (nIdx >= 0 && renderer.nodes[nIdx]) ? renderer.nodes[nIdx] : null;
                const worldMatrix = nodeObj ? nodeObj.worldMatrix : renderer.mat4.create();
                const skinIdx = (nodeObj && nodeObj.skin !== undefined && renderer.skins[nodeObj.skin]) ? nodeObj.skin : -1;
                const isSkinned = (skinIdx >= 0 && !!skinVertexBuffer);
                let skinBindGroup = null;
                if (isSkinned) {
                  const skin = renderer.skins[skinIdx];
                  if (skin.meshNodeIdx < 0) skin.meshNodeIdx = nIdx;
                  if (skin.nodeBindings.has(nIdx)) {
                    skinBindGroup = skin.nodeBindings.get(nIdx).bindGroup;
                  } else if (skin.nodeBindings.size === 0) {
                    skin.nodeBindings.set(nIdx, {
                      jointBuffer: skin.jointBuffer,
                      bindGroup: skin.bindGroup,
                      jointMatricesData: skin.jointMatricesData
                    });
                    skinBindGroup = skin.bindGroup;
                  } else {
                    const jCount = skin.jointCount || Math.max(1, skin.joints.length);
                    const nodeJointData = new Float32Array(jCount * 16);
                    nodeJointData.set(skin.jointMatricesData);
                    const nodeJointBuf = trackBuffer(renderer.device.createBuffer({
                      size: Math.max(64, jCount * 64),
                      usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST
                    }));
                    renderer.device.queue.writeBuffer(nodeJointBuf, 0, nodeJointData);
                    const nodeBg = renderer.device.createBindGroup({
                      layout: renderer.skinBindGroupLayout,
                      entries: [{ binding: 0, resource: { buffer: nodeJointBuf } }]
                    });
                    skin.nodeBindings.set(nIdx, {
                      jointBuffer: nodeJointBuf,
                      bindGroup: nodeBg,
                      jointMatricesData: nodeJointData
                    });
                    skinBindGroup = nodeBg;
                  }
                }

                const uniformBuffer = trackBuffer(renderer.device.createBuffer({
                  size: 512,
                  usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST
                }));

                const primRecord = {
                  vertexBuffer,
                  skinVertexBuffer: isSkinned ? skinVertexBuffer : null,
                  indexBuffer,
                  indexCount,
                  indexFormat,
                  lodSlices,
                  localMin: primLocalMin[0] <= primLocalMax[0] ? primLocalMin : null,
                  localMax: primLocalMin[0] <= primLocalMax[0] ? primLocalMax : null,
                  localCenter,
                  localRadius,
                  worldCenter: [0, 0, 0],
                  worldRadius: localRadius,
                  _camDistSq: 0,
                  normalMatrix: renderer.mat4.normalMatrix4(renderer.mat4.create(), worldMatrix),
                  worldMatrixVersion: -1,
                  vertexCount,
                  hasIndices: hasValidIndices,
                  uniformBuffer,
                  bindGroup: null,
                  baseColorFactor,
                  metallicFactor,
                  roughnessFactor,
                  normalScale,
                  occlusionStrength,
                  emissiveFactor,
                  alphaCutoff,
                  alphaMode,
                  doubleSided,
                  uvScale: baseUvTx.scale,
                  uvOffset: baseUvTx.offset,
                  uvTransforms: {
                    baseColor: baseUvTx,
                    mr: mrUvTx,
                    normal: normalUvTx,
                    occlusion: occlusionUvTx,
                    emissive: emissiveUvTx
                  },
                  materialIdx: prim.material !== undefined ? prim.material : -1,
                  flags: 0,
                  baseColorView: null,
                  mrView: null,
                  normalView: null,
                  emissiveView: null,
                  occlusionView: null,
                  modelMatrix: worldMatrix,
                  nodeIdx: nIdx,
                  skinIdx,
                  skinBindGroup,
                  isSkinned,
                  updateBindGroup: null
                };

                primRecord.updateBindGroup = () => {
                  const useMips = (renderer._mipmapsEnabled !== undefined)
                    ? renderer._mipmapsEnabled
                    : (typeof BglState === 'undefined' || BglState.isMipmapsActive !== false);
                  const activeSampler = (useMips || !renderer.defaultSamplerNoMip)
                    ? renderer.defaultSampler
                    : renderer.defaultSamplerNoMip;
                  primRecord.bindGroup = renderer.device.createBindGroup({
                    layout: renderer.bindGroupLayout,
                    entries: [
                      { binding: 0, resource: { buffer: primRecord.uniformBuffer } },
                      { binding: 1, resource: activeSampler },
                      { binding: 2, resource: primRecord.baseColorView || renderer.defaultWhiteTextureView },
                      { binding: 3, resource: primRecord.mrView || renderer.defaultMrTextureView },
                      { binding: 4, resource: primRecord.normalView || renderer.defaultNormalTextureView },
                      { binding: 5, resource: primRecord.emissiveView || renderer.defaultBlackTextureView },
                      { binding: 6, resource: primRecord.occlusionView || renderer.defaultWhiteTextureView }
                    ]
                  });
                };

                primRecord.updateBindGroup();
                currentPrimRecords.push(primRecord);
                renderer.primitives.push(primRecord);
              }

              if (prim.material !== undefined && gltf.materials && gltf.materials[prim.material]) {
                const mat = gltf.materials[prim.material];
                uploadPrimitiveTextures({ renderer, gltf, mat, currentPrimRecords, getBufferViewData, loadGen });
              }
            }
          });
        }

        if (minBound[0] <= maxBound[0]) {
          const cx = (minBound[0] + maxBound[0]) * 0.5;
          const cy = (minBound[1] + maxBound[1]) * 0.5;
          const cz = (minBound[2] + maxBound[2]) * 0.5;
          const dx = maxBound[0] - minBound[0];
          const dy = maxBound[1] - minBound[1];
          const dz = maxBound[2] - minBound[2];
          const radius = Math.max(Math.hypot(dx, dy, dz) * 0.5, 0.0001);

          const isSponza = /sponza/i.test(modelName || '') || (dx > 25.0 && dx < 32.0 && dy > 10.0 && dy < 15.0 && dz > 15.0 && dz < 22.0);
          if (isSponza) {
            renderer.camera.target = [cx, minBound[1] + dy * 0.25, cz];
            renderer.camera.distance = 7.2;
            renderer.camera.yaw = 1.5708;
            renderer.camera.pitch = 0.06;
          } else {
            renderer.camera.target = [cx, cy, cz];
            renderer.camera.distance = radius * 2.2;
          }
          renderer.camera.minDistance = Math.max(0.0001, radius * 0.02);
          renderer.camera.maxDistance = Math.max(10.0, radius * 35.0);
          renderer.camera.near = Math.max(0.0001, radius * 0.008);
          renderer.camera.far = Math.max(100.0, radius * 50.0);
          renderer.modelBounds = { center: [cx, cy, cz], radius, isSponza, minBound, maxBound };
          if (typeof BglWasmBridge !== 'undefined' && BglWasmBridge.call) {
            BglWasmBridge.call('bgl_set_scene_bounds', minBound[0], minBound[1], minBound[2], maxBound[0], maxBound[1], maxBound[2]);
          }
        }

        if (renderer.animations.length > 0 && renderer.activeAnimationIndex >= 0) {
          renderer.evaluateAnimation(renderer.activeAnimationIndex, 0.0);
        } else {
          renderer.updateNodeHierarchy();
        }
        renderer.updateSkinMatrices();
        renderer.rebuildSortedPrimitives();

        if (globalThis.BglControls && typeof globalThis.BglControls.updateAnimationDropdown === 'function') {
          globalThis.BglControls.updateAnimationDropdown();
        }
        BglLogger.log('WebGPU', `Loaded '${modelName}' into WebGPU rendering pipeline (${renderer.primitives.length} primitives, ${renderer.skins.length} skins, ${renderer.animations.length} animations).`);
      } catch (err) {
        for (let i = 0; i < allocatedBuffers.length; ++i) {
          if (allocatedBuffers[i] && typeof allocatedBuffers[i].destroy === 'function') {
            try { allocatedBuffers[i].destroy(); } catch (_) {}
          }
        }
        renderer.clearModelResources();
        throw err;
      }
    }
  };

globalThis.BglGltfGpuLoader = BglGltfGpuLoader;
