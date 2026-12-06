/**
 * @file js/lod.js
 * @brief Automatic 4-tier Spatial-Grid Vertex Clustering LOD generation and distance/screen-space hysteresis evaluator.
 */
(() => {
  'use strict';

  const BglLodTools = {
    /**
     * Computes tight local AABB metrics over finite vertices of a POSITION Float32 array.
     * @param {Float32Array} posData
     * @returns {{minX: number, minY: number, minZ: number, maxX: number, maxY: number, maxZ: number, extX: number, extY: number, extZ: number, localCenter: number[], localRadius: number}}
     */
    computePositionBounds(posData) {
      let minX = Infinity;
      let minY = Infinity;
      let minZ = Infinity;
      let maxX = -Infinity;
      let maxY = -Infinity;
      let maxZ = -Infinity;
      for (let i = 0; i < posData.length; i += 3) {
        const x = posData[i];
        const y = posData[i + 1];
        const z = posData[i + 2];
        if (!Number.isFinite(x) || !Number.isFinite(y) || !Number.isFinite(z)) continue;
        if (x < minX) minX = x;
        if (x > maxX) maxX = x;
        if (y < minY) minY = y;
        if (y > maxY) maxY = y;
        if (z < minZ) minZ = z;
        if (z > maxZ) maxZ = z;
      }
      const localCenter = [
        Number.isFinite(minX) ? (minX + maxX) * 0.5 : 0.0,
        Number.isFinite(minY) ? (minY + maxY) * 0.5 : 0.0,
        Number.isFinite(minZ) ? (minZ + maxZ) * 0.5 : 0.0
      ];
      const extX = Number.isFinite(maxX - minX) ? (maxX - minX) : 1.0;
      const extY = Number.isFinite(maxY - minY) ? (maxY - minY) : 1.0;
      const extZ = Number.isFinite(maxZ - minZ) ? (maxZ - minZ) : 1.0;
      const localRadius = Math.max(Math.hypot(extX, extY, extZ) * 0.5, 0.05);
      return { minX, minY, minZ, maxX, maxY, maxZ, extX, extY, extZ, localCenter, localRadius };
    },

    /**
     * Generates a 4-tier triangle-preserving index pyramid (LOD0..LOD3) via octant-aware spatial clustering
     * with geometric stride-decimation fallback.
     * @param {Float32Array} posData
     * @param {Float32Array|null} normData
     * @param {Uint8Array|Uint16Array|Uint32Array} indexData
     * @param {number} vertexCount
     * @returns {{gpuIndexData: Uint16Array|Uint32Array, indexFormat: 'uint16'|'uint32', indexCount: number, lodSlices: Array<{firstIndex: number, indexCount: number}>, localCenter: number[], localRadius: number}}
     */
    generateLodData(posData, normData, indexData, vertexCount) {
      let baseIndices = indexData;
      let indexFormat = 'uint16';
      if (indexData instanceof Uint8Array) {
        baseIndices = new Uint16Array(indexData);
      } else if (indexData instanceof Uint32Array) {
        indexFormat = 'uint32';
      }
      const baseCount = baseIndices.length;
      const triCount = Math.floor(baseCount / 3);
      const { minX, minY, minZ, extX, extY, extZ, localCenter, localRadius } = this.computePositionBounds(posData);

      if (triCount < 24 || vertexCount < 12) {
        const slice0 = { firstIndex: 0, indexCount: baseCount };
        return {
          gpuIndexData: baseIndices,
          indexFormat,
          indexCount: baseCount,
          lodSlices: [slice0, slice0, slice0, slice0],
          localCenter,
          localRadius
        };
      }

      const invExtX = extX > 1e-6 ? 1.0 / extX : 0.0;
      const invExtY = extY > 1e-6 ? 1.0 / extY : 0.0;
      const invExtZ = extZ > 1e-6 ? 1.0 / extZ : 0.0;

      const buildLodLevel = (gridRes, targetRatio) => {
        const targetTris = Math.max(8, Math.floor(triCount * targetRatio));
        const clusterMap = new Map();
        const remap = new Uint32Array(vertexCount);
        for (let v = 0; v < vertexCount; ++v) {
          const pIdx = v * 3;
          const nx = Math.max(0.0, Math.min(1.0, (posData[pIdx] - minX) * invExtX));
          const ny = Math.max(0.0, Math.min(1.0, (posData[pIdx + 1] - minY) * invExtY));
          const nz = Math.max(0.0, Math.min(1.0, (posData[pIdx + 2] - minZ) * invExtZ));
          const gx = Math.min(gridRes - 1, Math.floor(nx * gridRes));
          const gy = Math.min(gridRes - 1, Math.floor(ny * gridRes));
          const gz = Math.min(gridRes - 1, Math.floor(nz * gridRes));
          let oct = 0;
          if (normData && pIdx + 2 < normData.length) {
            oct = (normData[pIdx] >= 0 ? 1 : 0) | (normData[pIdx + 1] >= 0 ? 2 : 0) | (normData[pIdx + 2] >= 0 ? 4 : 0);
          }
          const key = ((gx * gridRes + gy) * gridRes + gz) * 8 + oct;
          let rep = clusterMap.get(key);
          if (rep === undefined) {
            rep = v;
            clusterMap.set(key, v);
          }
          remap[v] = rep;
        }

        const out = [];
        for (let t = 0; t < triCount; ++t) {
          const i0 = remap[baseIndices[t * 3]];
          const i1 = remap[baseIndices[t * 3 + 1]];
          const i2 = remap[baseIndices[t * 3 + 2]];
          if (i0 !== i1 && i1 !== i2 && i2 !== i0) {
            out.push(i0, i1, i2);
          }
        }

        const clusteredTris = Math.floor(out.length / 3);
        if (clusteredTris >= 6 && clusteredTris <= Math.floor(targetTris * 1.35)) {
          return out;
        }

        const stepOut = [];
        const step = Math.max(1.0, triCount / targetTris);
        for (let f = 0.0; Math.floor(f) < triCount && stepOut.length / 3 < targetTris; f += step) {
          const t = Math.floor(f);
          stepOut.push(baseIndices[t * 3], baseIndices[t * 3 + 1], baseIndices[t * 3 + 2]);
        }
        return stepOut.length >= 9 ? stepOut : Array.from(baseIndices);
      };

      const lod1Arr = buildLodLevel(28, 0.55);
      const lod2Arr = buildLodLevel(16, 0.30);
      const lod3Arr = buildLodLevel(9, 0.15);

      const totalLen = baseCount + lod1Arr.length + lod2Arr.length + lod3Arr.length;
      const TypedArr = indexFormat === 'uint32' ? Uint32Array : Uint16Array;
      const gpuIndexData = new TypedArr(totalLen);
      gpuIndexData.set(baseIndices, 0);
      let offset = baseCount;
      const lodSlices = [{ firstIndex: 0, indexCount: baseCount }];
      for (const arr of [lod1Arr, lod2Arr, lod3Arr]) {
        gpuIndexData.set(arr, offset);
        lodSlices.push({ firstIndex: offset, indexCount: arr.length });
        offset += arr.length;
      }

      return {
        gpuIndexData,
        indexFormat,
        indexCount: baseCount,
        lodSlices,
        localCenter,
        localRadius
      };
    },

    /**
     * Evaluates LOD tier (0..3) and dithering crossfade transition factor from camera distance and primitive radius.
     * @param {number} dist
     * @param {number} radius
     * @param {number} lodBias
     * @param {boolean} isLodActive
     * @returns {{lodLevel: number, lodTransition: number}}
     */
    evaluatePrimitiveLod(dist, radius, lodBias = 1.0, isLodActive = true) {
      if (!isLodActive) {
        return { lodLevel: 0, lodTransition: 0.0 };
      }
      const safeRadius = Math.max(radius || 1.0, 0.05);
      const clampedBias = Math.max(0.25, Math.min(4.0, lodBias || 1.0));
      const metric = (Math.max(0.0, dist) / safeRadius) * clampedBias;

      const thresholds = [8.0, 25.0, 85.0];
      let prev = 0.0;
      for (let lvl = 0; lvl < thresholds.length; ++lvl) {
        const th = thresholds[lvl];
        if (metric < th) {
          const band = (th - prev) * 0.25;
          const tr = metric > (th - band) ? (metric - (th - band)) / band : 0.0;
          return { lodLevel: lvl, lodTransition: Math.max(0.0, Math.min(1.0, tr)) };
        }
        prev = th;
      }
      return { lodLevel: 3, lodTransition: 0.0 };
    }
  };

  globalThis.BglLodTools = BglLodTools;
})();
