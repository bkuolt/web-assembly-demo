/**
 * @file js/scene_tools.js
 * @brief Scene framing, glTF camera switching, 3D ray-AABB picking, and wireframe AABB overlay helpers.
 */
(() => {
  'use strict';

  const { BglWebGpuMath } = globalThis;

  /**
   * Transform a local AABB `[lMin, lMax]` by column-major 4x4 matrix `m` into `outMin`/`outMax`.
   * @param {ArrayLike<number>} m
   * @param {ArrayLike<number>} lMin
   * @param {ArrayLike<number>} lMax
   * @param {Float32Array} outMin
   * @param {Float32Array} outMax
   */
  function transformLocalAabb(m, lMin, lMax, outMin, outMax) {
    let wMinX = m[12], wMinY = m[13], wMinZ = m[14];
    let wMaxX = wMinX, wMaxY = wMinY, wMaxZ = wMinZ;
    for (let c = 0; c < 3; ++c) {
      const col = c * 4;
      const a0 = m[col] * lMin[c], b0 = m[col] * lMax[c];
      wMinX += a0 < b0 ? a0 : b0; wMaxX += a0 < b0 ? b0 : a0;
      const a1 = m[col + 1] * lMin[c], b1 = m[col + 1] * lMax[c];
      wMinY += a1 < b1 ? a1 : b1; wMaxY += a1 < b1 ? b1 : a1;
      const a2 = m[col + 2] * lMin[c], b2 = m[col + 2] * lMax[c];
      wMinZ += a2 < b2 ? a2 : b2; wMaxZ += a2 < b2 ? b2 : a2;
    }
    outMin[0] = wMinX; outMin[1] = wMinY; outMin[2] = wMinZ;
    outMax[0] = wMaxX; outMax[1] = wMaxY; outMax[2] = wMaxZ;
  }

  /**
   * Slab ray-AABB intersection. Returns hit distance `t >= 0` or `Infinity`.
   */
  function intersectRayAabb(orig, invDir, bMin, bMax) {
    let tMin = 0.0;
    let tMax = Infinity;
    for (let i = 0; i < 3; ++i) {
      const inv = invDir[i];
      let t0 = (bMin[i] - orig[i]) * inv;
      let t1 = (bMax[i] - orig[i]) * inv;
      if (t0 > t1) {
        const tmp = t0;
        t0 = t1;
        t1 = tmp;
      }
      if (t0 > tMin) tMin = t0;
      if (t1 < tMax) tMax = t1;
      if (tMax < tMin) return Infinity;
    }
    return tMin;
  }

  const _scratchInvVP = new Float32Array(16);
  const _scratchBoxMin = new Float32Array(3);
  const _scratchBoxMax = new Float32Array(3);
  const _scratchOrigin = new Float32Array(3);
  const _scratchInvDir = new Float32Array(3);

  const BglSceneTools = {
    /**
     * Frames the active renderer camera onto the loaded scene's bounding volume.
     * @param {Object} renderer - BglWebGpuRenderer instance
     */
    frameBounds(renderer) {
      if (!renderer || !renderer.camera) return false;
      const mb = renderer.modelBounds;
      if (!mb) return false;
      if (mb.isSponza && mb.minBound && mb.maxBound) {
        const dy = mb.maxBound[1] - mb.minBound[1];
        renderer.camera.target = [mb.center[0], mb.minBound[1] + dy * 0.26, mb.center[2]];
        renderer.camera.distance = 8.5;
      } else {
        renderer.camera.target = [mb.center[0], mb.center[1], mb.center[2]];
        renderer.camera.distance = Math.max(renderer.camera.minDistance, (mb.radius || 1.0) * 2.2);
      }
      renderer.camera.fov = (45 * Math.PI) / 180;
      return true;
    },

    /**
     * Applies a glTF camera (from `gltf.cameras[camIndex]`) to `renderer.camera`.
     * When `camIndex < 0`, restores default interactive scene framing.
     * @param {Object} renderer
     * @param {Object|null} gltf
     * @param {number} camIndex
     * @returns {boolean}
     */
    applyGltfCamera(renderer, gltf, camIndex) {
      if (!renderer || !renderer.camera) return false;
      if (!Number.isInteger(camIndex) || camIndex < 0) {
        return this.frameBounds(renderer);
      }
      if (!gltf || !Array.isArray(gltf.cameras) || camIndex >= gltf.cameras.length) {
        return false;
      }
      const gCam = gltf.cameras[camIndex];
      const nodes = gltf.nodes || [];
      let camNodeIdx = -1;
      for (let i = 0; i < nodes.length; ++i) {
        if (nodes[i] && nodes[i].camera === camIndex) {
          camNodeIdx = i;
          break;
        }
      }
      const rNode = (camNodeIdx >= 0 && renderer.nodes) ? renderer.nodes[camNodeIdx] : null;
      if (!rNode || !rNode.worldMatrix) {
        return false;
      }

      const m = rNode.worldMatrix;
      const ex = m[12], ey = m[13], ez = m[14];
      // glTF camera looks along local -Z
      let fx = -m[8], fy = -m[9], fz = -m[10];
      const fLen = Math.hypot(fx, fy, fz);
      if (fLen < 1e-6) return false;
      fx /= fLen; fy /= fLen; fz /= fLen;

      const fallbackDist = (renderer.modelBounds && renderer.modelBounds.radius > 0)
        ? renderer.modelBounds.radius * 2.2
        : 3.5;
      const dist = Math.max(renderer.camera.minDistance, fallbackDist);
      renderer.camera.target = [ex + fx * dist, ey + fy * dist, ez + fz * dist];
      renderer.camera.distance = dist;
      // Renderer eye = target + dist * [cos(pitch)*sin(yaw), sin(pitch), cos(pitch)*cos(yaw)]
      // So back vector (-forward) = [cos(pitch)*sin(yaw), sin(pitch), cos(pitch)*cos(yaw)]
      const clampedY = Math.max(-0.999, Math.min(0.999, -fy));
      renderer.camera.pitch = Math.max(-1.45, Math.min(1.45, Math.asin(clampedY)));
      renderer.camera.yaw = Math.atan2(-fx, -fz);

      if (gCam && gCam.type === 'perspective' && gCam.perspective) {
        if (Number.isFinite(gCam.perspective.yfov) && gCam.perspective.yfov > 0.05) {
          renderer.camera.fov = gCam.perspective.yfov;
        }
        if (Number.isFinite(gCam.perspective.znear) && gCam.perspective.znear > 0) {
          renderer.camera.near = Math.max(0.001, gCam.perspective.znear);
        }
        if (Number.isFinite(gCam.perspective.zfar) && gCam.perspective.zfar > renderer.camera.near) {
          renderer.camera.far = gCam.perspective.zfar;
        }
      }
      return true;
    },

    /**
     * Performs CPU 3D ray-AABB picking against rendered primitives using the latest view-projection matrix.
     * @param {Object} renderer
     * @param {number} screenX
     * @param {number} screenY
     * @param {number} viewportW
     * @param {number} viewportH
     * @returns {number} Hit node index (`>= 0`) or `-1` when nothing was hit.
     */
    pickNodeAtScreenPos(renderer, screenX, screenY, viewportW, viewportH) {
      if (!renderer || !renderer.isActive || !renderer._scratchViewProj || !renderer.primitives ||
          renderer.primitives.length === 0 || viewportW <= 0 || viewportH <= 0) {
        return -1;
      }

      const ndcX = (screenX / viewportW) * 2.0 - 1.0;
      const ndcY = 1.0 - (screenY / viewportH) * 2.0;
      if (!Number.isFinite(ndcX) || !Number.isFinite(ndcY)) {
        return -1;
      }

      const invVP = BglWebGpuMath.mat4.invert(_scratchInvVP, renderer._scratchViewProj);
      const unproject = (x, y, z) => {
        const w = invVP[3] * x + invVP[7] * y + invVP[11] * z + invVP[15];
        if (!Number.isFinite(w) || Math.abs(w) < 1e-12) return null;
        const iw = 1.0 / w;
        return [
          (invVP[0] * x + invVP[4] * y + invVP[8] * z + invVP[12]) * iw,
          (invVP[1] * x + invVP[5] * y + invVP[9] * z + invVP[13]) * iw,
          (invVP[2] * x + invVP[6] * y + invVP[10] * z + invVP[14]) * iw
        ];
      };

      const pNear = unproject(ndcX, ndcY, 0.0);
      const pFar = unproject(ndcX, ndcY, 1.0);
      if (!pNear || !pFar) return -1;

      const dx = pFar[0] - pNear[0];
      const dy = pFar[1] - pNear[1];
      const dz = pFar[2] - pNear[2];
      const len = Math.hypot(dx, dy, dz);
      if (len < 1e-8) return -1;

      const rdx = dx / len, rdy = dy / len, rdz = dz / len;
      _scratchOrigin[0] = pNear[0];
      _scratchOrigin[1] = pNear[1];
      _scratchOrigin[2] = pNear[2];
      _scratchInvDir[0] = Math.abs(rdx) > 1e-9 ? 1.0 / rdx : 1e9;
      _scratchInvDir[1] = Math.abs(rdy) > 1e-9 ? 1.0 / rdy : 1e9;
      _scratchInvDir[2] = Math.abs(rdz) > 1e-9 ? 1.0 / rdz : 1e9;

      let bestDist = Infinity;
      let bestNode = -1;

      for (let i = 0; i < renderer.primitives.length; ++i) {
        const prim = renderer.primitives[i];
        const m = prim.modelMatrix;
        if (!m || prim.nodeIdx < 0) continue;

        if (prim.localMin && prim.localMax) {
          transformLocalAabb(m, prim.localMin, prim.localMax, _scratchBoxMin, _scratchBoxMax);
        } else if (prim.worldCenter && prim.worldRadius > 0) {
          const r = prim.worldRadius;
          _scratchBoxMin[0] = prim.worldCenter[0] - r;
          _scratchBoxMin[1] = prim.worldCenter[1] - r;
          _scratchBoxMin[2] = prim.worldCenter[2] - r;
          _scratchBoxMax[0] = prim.worldCenter[0] + r;
          _scratchBoxMax[1] = prim.worldCenter[1] + r;
          _scratchBoxMax[2] = prim.worldCenter[2] + r;
        } else {
          continue;
        }

        const hitDist = intersectRayAabb(_scratchOrigin, _scratchInvDir, _scratchBoxMin, _scratchBoxMax);
        if (hitDist < bestDist) {
          bestDist = hitDist;
          bestNode = prim.nodeIdx;
        }
      }

      return bestNode;
    },

    writeAabbWireframe(dst, off, minX, minY, minZ, maxX, maxY, maxZ, r, g, b, a) {
      if (!Number.isFinite(minX) || !Number.isFinite(maxX) || minX > maxX) return off;
      const writeEdge = (x0, y0, z0, x1, y1, z1) => {
        dst[off] = x0; dst[off + 1] = y0; dst[off + 2] = z0;
        dst[off + 3] = r; dst[off + 4] = g; dst[off + 5] = b; dst[off + 6] = a;
        dst[off + 7] = x1; dst[off + 8] = y1; dst[off + 9] = z1;
        dst[off + 10] = r; dst[off + 11] = g; dst[off + 12] = b; dst[off + 13] = a;
        off += 14;
      };
      writeEdge(minX, minY, minZ, maxX, minY, minZ);
      writeEdge(maxX, minY, minZ, maxX, minY, maxZ);
      writeEdge(maxX, minY, maxZ, minX, minY, maxZ);
      writeEdge(minX, minY, maxZ, minX, minY, minZ);
      writeEdge(minX, maxY, minZ, maxX, maxY, minZ);
      writeEdge(maxX, maxY, minZ, maxX, maxY, maxZ);
      writeEdge(maxX, maxY, maxZ, minX, maxY, maxZ);
      writeEdge(minX, maxY, maxZ, minX, maxY, minZ);
      writeEdge(minX, minY, minZ, minX, maxY, minZ);
      writeEdge(maxX, minY, minZ, maxX, maxY, minZ);
      writeEdge(maxX, minY, maxZ, maxX, maxY, maxZ);
      writeEdge(minX, minY, maxZ, minX, maxY, maxZ);
      return off;
    },

    encodeBBoxOverlay(renderer, pass, viewProj) {
      if (!renderer.bboxPipeline || !renderer.bboxUniformBuffer || !renderer.bboxBindGroup) return;
      const showBbox = !!renderer.showBBox;
      const showQuadtree = typeof globalThis.BglState !== 'undefined' && !!globalThis.BglState.isQuadtreeActive;
      if (!showBbox && !showQuadtree) return;

      const maxBoxes = (showBbox ? (1 + renderer.primitives.length) : 0) + (showQuadtree ? 20 : 0);
      const neededFloats = maxBoxes * 24 * 7;
      if (neededFloats <= 0) return;

      if (!renderer._bboxScratchF32 || renderer._bboxVertexCapacityFloats < neededFloats || !renderer.bboxVertexBuffer) {
        const capFloats = Math.max(neededFloats, 256 * 7);
        renderer._bboxScratchF32 = new Float32Array(capFloats);
        renderer._bboxVertexCapacityFloats = capFloats;
        if (renderer.bboxVertexBuffer && renderer.bboxVertexBuffer.destroy) {
          renderer.bboxVertexBuffer.destroy();
        }
        renderer.bboxVertexBuffer = renderer.device.createBuffer({
          size: capFloats * 4,
          usage: GPUBufferUsage.VERTEX | GPUBufferUsage.COPY_DST
        });
      }

      const dst = renderer._bboxScratchF32;
      let off = 0;
      if (showBbox) {
        if (renderer.modelBounds && renderer.modelBounds.minBound && renderer.modelBounds.maxBound) {
          const sbMin = renderer.modelBounds.minBound;
          const sbMax = renderer.modelBounds.maxBound;
          off = this.writeAabbWireframe(dst, off, sbMin[0], sbMin[1], sbMin[2], sbMax[0], sbMax[1], sbMax[2], 1.0, 0.84, 0.0, 0.95);
        }

        const selectedIdx = (typeof globalThis.BglState !== 'undefined') ? globalThis.BglState.selectedNodeIndex : -1;
        for (let i = 0; i < renderer.primitives.length; ++i) {
          const prim = renderer.primitives[i];
          const m = prim.modelMatrix;
          if (!m) continue;
          const isSel = selectedIdx !== null && selectedIdx >= 0 && prim.nodeIdx === selectedIdx;
          const cr = isSel ? 1.0 : 0.2;
          const cg = isSel ? 0.55 : 0.85;
          const cb = isSel ? 0.1 : 1.0;
          const ca = isSel ? 0.98 : 0.82;

          if (prim.localMin && prim.localMax) {
            transformLocalAabb(m, prim.localMin, prim.localMax, _scratchBoxMin, _scratchBoxMax);
            off = this.writeAabbWireframe(dst, off, _scratchBoxMin[0], _scratchBoxMin[1], _scratchBoxMin[2],
              _scratchBoxMax[0], _scratchBoxMax[1], _scratchBoxMax[2], cr, cg, cb, ca);
          } else if (prim.worldCenter && prim.worldRadius > 0) {
            const wc = prim.worldCenter;
            const r = prim.worldRadius;
            off = this.writeAabbWireframe(dst, off, wc[0] - r, wc[1] - r, wc[2] - r,
              wc[0] + r, wc[1] + r, wc[2] + r, cr, cg, cb, ca);
          }
        }
      }

      if (showQuadtree && renderer.modelBounds && renderer.modelBounds.minBound && renderer.modelBounds.maxBound) {
        const bMin = renderer.modelBounds.minBound;
        const bMax = renderer.modelBounds.maxBound;
        const midX = (bMin[0] + bMax[0]) * 0.5;
        const midZ = (bMin[2] + bMax[2]) * 0.5;
        const y0 = bMin[1];
        const y1 = bMax[1];
        const quads = [
          [bMin[0], bMin[2], midX, midZ],
          [midX, bMin[2], bMax[0], midZ],
          [bMin[0], midZ, midX, bMax[2]],
          [midX, midZ, bMax[0], bMax[2]]
        ];
        for (let q = 0; q < quads.length; ++q) {
          const [qx0, qz0, qx1, qz1] = quads[q];
          off = this.writeAabbWireframe(dst, off, qx0, y0, qz0, qx1, y1, qz1, 0.1, 0.9, 0.55, 0.75);
          const subMidX = (qx0 + qx1) * 0.5;
          const subMidZ = (qz0 + qz1) * 0.5;
          const subQuads = [
            [qx0, qz0, subMidX, subMidZ],
            [subMidX, qz0, qx1, subMidZ],
            [qx0, subMidZ, subMidX, qz1],
            [subMidX, subMidZ, qx1, qz1]
          ];
          for (let s = 0; s < subQuads.length; ++s) {
            const [sx0, sz0, sx1, sz1] = subQuads[s];
            off = this.writeAabbWireframe(dst, off, sx0, y0, sz0, sx1, y0, sz1, 0.25, 0.95, 0.85, 0.55);
          }
        }
      }

      const vertexCount = Math.floor(off / 7);
      if (vertexCount <= 0) return;
      renderer.device.queue.writeBuffer(renderer.bboxUniformBuffer, 0, viewProj);
      renderer.device.queue.writeBuffer(renderer.bboxVertexBuffer, 0, dst, 0, off);
      pass.setPipeline(renderer.bboxPipeline);
      pass.setBindGroup(0, renderer.bboxBindGroup);
      pass.setVertexBuffer(0, renderer.bboxVertexBuffer);
      pass.draw(vertexCount);
    }
  };

  globalThis.BglSceneTools = BglSceneTools;
  if (typeof window !== 'undefined') {
    window.BglSceneTools = BglSceneTools;
  }
})();
