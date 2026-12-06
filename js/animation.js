/**
 * @file js/animation.js
 * @brief glTF 2.0 scene-graph hierarchy traversal, keyframe sampler interpolation, skinning matrices, and draw-list sorting.
 */
(() => {
  'use strict';

  function slerpQuat(out, ax, ay, az, aw, bx, by, bz, bw, t) {
    let dot = ax * bx + ay * by + az * bz + aw * bw;
    if (dot < 0.0) {
      dot = -dot;
      bx = -bx; by = -by; bz = -bz; bw = -bw;
    }
    let scale0;
    let scale1;
    if (dot > 0.9995) {
      scale0 = 1.0 - t;
      scale1 = t;
    } else {
      const omega = Math.acos(Math.min(1.0, dot));
      const sinom = Math.sin(omega);
      scale0 = Math.sin((1.0 - t) * omega) / sinom;
      scale1 = Math.sin(t * omega) / sinom;
    }
    out[0] = scale0 * ax + scale1 * bx;
    out[1] = scale0 * ay + scale1 * by;
    out[2] = scale0 * az + scale1 * bz;
    out[3] = scale0 * aw + scale1 * bw;
    const len = Math.hypot(out[0], out[1], out[2], out[3]);
    if (len > 1e-6) {
      const inv = 1.0 / len;
      out[0] *= inv; out[1] *= inv; out[2] *= inv; out[3] *= inv;
    }
  }

  const BglAnimator = {
    /**
     * Splits and sorts scene primitives into opaque/masked vs alpha-blended lists
     * ordered by pipeline state (skinnability -> doubleSided -> material index).
     * @param {Object} renderer - Active BglWebGpuRenderer instance.
     */
    rebuildSortedPrimitives(renderer) {
      const compareState = (a, b) => {
        const skinA = a.isSkinned ? 1 : 0;
        const skinB = b.isSkinned ? 1 : 0;
        if (skinA !== skinB) return skinA - skinB;
        const dsA = a.doubleSided ? 1 : 0;
        const dsB = b.doubleSided ? 1 : 0;
        if (dsA !== dsB) return dsA - dsB;
        return (a.materialIdx || 0) - (b.materialIdx || 0);
      };
      renderer._opaquePrimitives = [];
      renderer._transparentPrimitives = [];
      for (let i = 0; i < renderer.primitives.length; ++i) {
        const p = renderer.primitives[i];
        if (p.alphaMode === 2) {
          renderer._transparentPrimitives.push(p);
        } else {
          renderer._opaquePrimitives.push(p);
        }
      }
      renderer._opaquePrimitives.sort(compareState);
      renderer._transparentPrimitives.sort(compareState);
      renderer._sortedPrimitives = renderer._opaquePrimitives.concat(renderer._transparentPrimitives);
      renderer._frameDrawOrder = new Array(renderer._sortedPrimitives.length);
    },

    /**
     * Traverses `renderer.rootNodes` iteratively to update node local and world matrices
     * and propagate them to primitives. Guards against DAG cycles.
     * @param {Object} renderer - Active BglWebGpuRenderer instance.
     */
    updateNodeHierarchy(renderer) {
      renderer._hierarchyVersion = (renderer._hierarchyVersion || 0) + 1;
      const nodeCount = renderer.nodes.length;
      if (nodeCount === 0) return;
      if (!renderer._hierarchyVisited || renderer._hierarchyVisited.length < nodeCount) {
        renderer._hierarchyVisited = new Uint8Array(nodeCount);
      } else {
        renderer._hierarchyVisited.fill(0, 0, nodeCount);
      }
      if (!renderer._hierarchyStack) renderer._hierarchyStack = [];
      const stack = renderer._hierarchyStack;
      stack.length = 0;

      const mat4 = renderer.mat4;
      const visited = renderer._hierarchyVisited;

      for (let r = renderer.rootNodes.length - 1; r >= 0; --r) {
        const rIdx = renderer.rootNodes[r];
        if (rIdx >= 0 && rIdx < nodeCount) {
          stack.push(rIdx, -1);
        }
      }

      while (stack.length > 0) {
        const parentIdx = stack.pop();
        const nodeIdx = stack.pop();
        if (visited[nodeIdx]) continue;
        visited[nodeIdx] = 1;

        const node = renderer.nodes[nodeIdx];
        if (node.matrix) {
          node.localMatrix.set(node.matrix);
        } else {
          mat4.fromRotationTranslationScale(node.localMatrix, node.rotation, node.translation, node.scale);
        }
        if (parentIdx >= 0) {
          mat4.multiply(node.worldMatrix, renderer.nodes[parentIdx].worldMatrix, node.localMatrix);
        } else {
          node.worldMatrix.set(node.localMatrix);
        }

        if (node.children && node.children.length > 0) {
          for (let i = node.children.length - 1; i >= 0; --i) {
            const cIdx = node.children[i];
            if (cIdx >= 0 && cIdx < nodeCount && !visited[cIdx]) {
              stack.push(cIdx, nodeIdx);
            }
          }
        }
      }

      for (let i = 0; i < renderer.primitives.length; ++i) {
        const prim = renderer.primitives[i];
        if (prim.nodeIdx >= 0 && prim.nodeIdx < nodeCount) {
          prim.modelMatrix.set(renderer.nodes[prim.nodeIdx].worldMatrix);
        }
      }
    },

    /**
     * Evaluates a glTF 2.0 keyframe sampler (`STEP`, `LINEAR` + quaternion `slerp`, `CUBICSPLINE`).
     * Uses binary search for O(log N) lookup and writes into `out` without allocations.
     * Supports both `(sampler, time, path, out, renderer)` and `(sampler, time, out, renderer)`.
     * @param {Object} sampler
     * @param {number} time
     * @param {string|Float32Array} pathOrOut
     * @param {Float32Array|Object} outOrRenderer
     * @param {Object} [optRenderer]
     * @returns {Float32Array}
     */
    sampleAnimationSampler(sampler, time, pathOrOut, outOrRenderer, optRenderer) {
      const hasPathArg = typeof pathOrOut === 'string';
      const out = hasPathArg ? outOrRenderer : pathOrOut;
      const input = sampler.input;
      const output = sampler.output;
      const stride = sampler.stride;
      const interp = sampler.interpolation;
      const count = input.length;

      if (count === 0) return out;
      if (count === 1 || time <= input[0]) {
        const baseIdx = interp === 'CUBICSPLINE' ? stride : 0;
        for (let k = 0; k < stride; ++k) out[k] = output[baseIdx + k];
        return out;
      }
      if (time >= input[count - 1]) {
        const lastStart = interp === 'CUBICSPLINE' ? ((count - 1) * 3 + 1) * stride : (count - 1) * stride;
        for (let k = 0; k < stride; ++k) out[k] = output[lastStart + k];
        return out;
      }

      let lo = 0;
      let hi = count - 2;
      while (lo <= hi) {
        const mid = (lo + hi) >> 1;
        if (input[mid + 1] <= time) lo = mid + 1;
        else if (input[mid] > time) hi = mid - 1;
        else { lo = mid; break; }
      }
      const idx = Math.max(0, Math.min(count - 2, lo));
      const t0 = input[idx];
      const t1 = input[idx + 1];
      const dt = t1 - t0;
      const alpha = dt > 1e-6 ? Math.max(0.0, Math.min(1.0, (time - t0) / dt)) : 0.0;

      if (interp === 'STEP') {
        const baseIdx = idx * stride;
        for (let k = 0; k < stride; ++k) out[k] = output[baseIdx + k];
      } else if (interp === 'CUBICSPLINE') {
        const p0Base = (idx * 3 + 1) * stride;
        const b0Base = (idx * 3 + 2) * stride;
        const a1Base = ((idx + 1) * 3 + 0) * stride;
        const p1Base = ((idx + 1) * 3 + 1) * stride;
        const t2 = alpha * alpha;
        const t3 = t2 * alpha;
        const h00 = 2 * t3 - 3 * t2 + 1;
        const h10 = t3 - 2 * t2 + alpha;
        const h01 = -2 * t3 + 3 * t2;
        const h11 = t3 - t2;
        for (let k = 0; k < stride; ++k) {
          out[k] = h00 * output[p0Base + k] + h10 * dt * output[b0Base + k] + h01 * output[p1Base + k] + h11 * dt * output[a1Base + k];
        }
        if (stride === 4) {
          const len = Math.hypot(out[0], out[1], out[2], out[3]);
          if (len > 1e-6) {
            const invL = 1.0 / len;
            out[0] *= invL; out[1] *= invL; out[2] *= invL; out[3] *= invL;
          }
        }
      } else {
        const b0 = idx * stride;
        const b1 = (idx + 1) * stride;
        if (stride === 4) {
          slerpQuat(
            out,
            output[b0], output[b0 + 1], output[b0 + 2], output[b0 + 3],
            output[b1], output[b1 + 1], output[b1 + 2], output[b1 + 3],
            alpha
          );
        } else {
          const invA = 1.0 - alpha;
          for (let k = 0; k < stride; ++k) {
            out[k] = output[b0 + k] * invA + output[b1 + k] * alpha;
          }
        }
      }
      return out;
    },

    /**
     * Evaluates all animation channels at `time` (wrapped by duration) and updates scene hierarchy.
     * @param {Object} renderer
     * @param {number} animIndex
     * @param {number} time
     */
    evaluateAnimation(renderer, animIndex, time) {
      if (animIndex < 0 || animIndex >= renderer.animations.length) return;
      const anim = renderer.animations[animIndex];
      const t = anim.duration > 0 ? (time % anim.duration) : 0.0;
      const sampleVal = renderer._scratchSampleVal;

      for (let c = 0; c < anim.channels.length; ++c) {
        const ch = anim.channels[c];
        if (ch.targetNode < 0 || ch.targetNode >= renderer.nodes.length) continue;
        const node = renderer.nodes[ch.targetNode];
        const sampler = anim.samplers[ch.sampler];
        if (!sampler || sampler.input.length === 0) continue;

        this.sampleAnimationSampler(sampler, t, ch.path, sampleVal, renderer);
        if (ch.path === 'translation') {
          node.translation[0] = sampleVal[0];
          node.translation[1] = sampleVal[1];
          node.translation[2] = sampleVal[2];
          node.matrix = null;
        } else if (ch.path === 'rotation') {
          node.rotation[0] = sampleVal[0];
          node.rotation[1] = sampleVal[1];
          node.rotation[2] = sampleVal[2];
          node.rotation[3] = sampleVal[3];
          node.matrix = null;
        } else if (ch.path === 'scale') {
          node.scale[0] = sampleVal[0];
          node.scale[1] = sampleVal[1];
          node.scale[2] = sampleVal[2];
          node.matrix = null;
        }
      }
      this.updateNodeHierarchy(renderer);
    },

    /**
     * Computes `invMeshWorld * jointWorld * IBM` matrices for each skin and uploads joint storage buffers.
     * @param {Object} renderer
     */
    updateSkinMatrices(renderer) {
      if (!renderer.device || renderer.skins.length === 0) return;
      const invMat = renderer._scratchInvMat;
      const jointMat = renderer._scratchJointMat;
      const mat4 = renderer.mat4;

      for (let s = 0; s < renderer.skins.length; ++s) {
        const skin = renderer.skins[s];
        const bindingEntries = (skin.nodeBindings && skin.nodeBindings.size > 0)
          ? Array.from(skin.nodeBindings.values())
          : [{ nodeIdx: skin.meshNodeIdx, jointMatricesData: skin.jointMatricesData, jointBuffer: skin.jointBuffer }];

        for (let b = 0; b < bindingEntries.length; ++b) {
          const entry = bindingEntries[b];
          const meshNodeIdx = entry.nodeIdx;
          if (meshNodeIdx >= 0 && meshNodeIdx < renderer.nodes.length) {
            mat4.invert(invMat, renderer.nodes[meshNodeIdx].worldMatrix);
          } else {
            invMat.fill(0);
            invMat[0] = 1; invMat[5] = 1; invMat[10] = 1; invMat[15] = 1;
          }

          for (let j = 0; j < skin.joints.length; ++j) {
            const jNodeIdx = skin.joints[j];
            if (jNodeIdx >= 0 && jNodeIdx < renderer.nodes.length) {
              const ibmOffset = j * 16;
              const jWorld = renderer.nodes[jNodeIdx].worldMatrix;
              for (let r = 0; r < 4; ++r) {
                for (let c = 0; c < 4; ++c) {
                  jointMat[c * 4 + r] =
                    jWorld[0 * 4 + r] * skin.inverseBindMatrices[ibmOffset + c * 4 + 0] +
                    jWorld[1 * 4 + r] * skin.inverseBindMatrices[ibmOffset + c * 4 + 1] +
                    jWorld[2 * 4 + r] * skin.inverseBindMatrices[ibmOffset + c * 4 + 2] +
                    jWorld[3 * 4 + r] * skin.inverseBindMatrices[ibmOffset + c * 4 + 3];
                }
              }
              for (let r = 0; r < 4; ++r) {
                for (let c = 0; c < 4; ++c) {
                  entry.jointMatricesData[j * 16 + c * 4 + r] =
                    invMat[0 * 4 + r] * jointMat[c * 4 + 0] +
                    invMat[1 * 4 + r] * jointMat[c * 4 + 1] +
                    invMat[2 * 4 + r] * jointMat[c * 4 + 2] +
                    invMat[3 * 4 + r] * jointMat[c * 4 + 3];
                }
              }
            }
          }
          renderer.device.queue.writeBuffer(entry.jointBuffer, 0, entry.jointMatricesData);
        }
      }
    },

    /**
     * Selects an animation clip and evaluates pose at `t = 0`.
     * @param {Object} renderer
     * @param {number} animIndex
     */
    setAnimation(renderer, animIndex) {
      if (animIndex >= -1 && animIndex < renderer.animations.length) {
        renderer.activeAnimationIndex = animIndex;
        renderer.animationTime = 0.0;
        if (animIndex >= 0) {
          this.evaluateAnimation(renderer, animIndex, 0.0);
        } else {
          this.updateNodeHierarchy(renderer);
        }
        this.updateSkinMatrices(renderer);
      }
    },

    /**
     * Toggles animation playback.
     * @param {Object} renderer
     * @param {boolean} playing
     */
    setAnimationPlaying(renderer, playing) {
      renderer.animationPlaying = !!playing;
    }
  };

  globalThis.BglAnimator = BglAnimator;
})();
