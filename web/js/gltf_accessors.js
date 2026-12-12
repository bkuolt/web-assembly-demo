/**
 * @file js/gltf_accessors.js
 * @brief GLB binary chunk extraction, embedded data-URI buffer decoding, and safe glTF accessor readers.
 */
import { BglLogger } from './logger.js';

export const TYPE_COMPONENTS = { SCALAR: 1, VEC2: 2, VEC3: 3, VEC4: 4, MAT2: 4, MAT3: 9, MAT4: 16 };
export const ALLOWED_IMAGE_MIMES = new Set(['image/png', 'image/jpeg', 'image/webp']);

export function extractGlbBinChunk(arrayBuffer) {
  if (!arrayBuffer || arrayBuffer.byteLength < 12) return null;
  const dv = new DataView(arrayBuffer, 0, 12);
  if (dv.getUint32(0, true) !== 0x46546C67) return null;
  const version = dv.getUint32(4, true);
  const totalLen = dv.getUint32(8, true);
  const limit = (version === 2 && totalLen >= 12 && totalLen <= arrayBuffer.byteLength)
    ? totalLen
    : arrayBuffer.byteLength;
  let byteOffset = 12;
  while (byteOffset + 8 <= limit) {
    const chunkDv = new DataView(arrayBuffer, byteOffset, 8);
    const chunkLen = chunkDv.getUint32(0, true);
    const chunkType = chunkDv.getUint32(4, true);
    if (chunkLen > limit - byteOffset - 8) {
      BglLogger.warn('glTF', `Truncated GLB chunk (${chunkLen} bytes at offset ${byteOffset}).`);
      break;
    }
    if (chunkType === 0x004E4942) {
      return arrayBuffer.slice(byteOffset + 8, byteOffset + 8 + chunkLen);
    }
    byteOffset += 8 + chunkLen;
  }
  return null;
}

export function createAccessorReaders(gltf, arrayBuffer, binBuffer, embeddedBuffers, externalBuffers) {
  const hasExternalFirstBufUri = Array.isArray(gltf.buffers) && gltf.buffers[0] && typeof gltf.buffers[0].uri === 'string';

  const getBufferViewData = (viewIdx) => {
    if (!Number.isInteger(viewIdx) || viewIdx < 0 || !gltf.bufferViews || !gltf.bufferViews[viewIdx]) return null;
    const bv = gltf.bufferViews[viewIdx];
    const offset = bv.byteOffset === undefined ? 0 : bv.byteOffset;
    const length = bv.byteLength === undefined ? 0 : bv.byteLength;
    const bufferIdx = bv.buffer === undefined ? 0 : bv.buffer;
    if (!Number.isInteger(offset) || offset < 0 || !Number.isInteger(length) || length < 0 ||
        !Number.isInteger(bufferIdx) || bufferIdx < 0) {
      BglLogger.warn('glTF', `BufferView ${viewIdx} has invalid negative/non-integer bounds.`);
      return null;
    }
    let src = null;
    if (bufferIdx === 0) {
      if (binBuffer) src = binBuffer;
      else if (embeddedBuffers[0]) src = embeddedBuffers[0];
      else if (externalBuffers[0]) src = externalBuffers[0];
      else if (!hasExternalFirstBufUri) src = arrayBuffer;
    } else {
      src = embeddedBuffers[bufferIdx] || externalBuffers[bufferIdx] || null;
    }
    if (!src || offset > src.byteLength || length > src.byteLength - offset) {
      BglLogger.warn('glTF', `BufferView ${viewIdx} out of bounds: offset ${offset} + length ${length} > ${src ? src.byteLength : 0}`);
      return null;
    }
    return { buffer: src, byteOffset: offset, byteLength: length };
  };

  const getAccessorData = (accIdx) => {
    if (!Number.isInteger(accIdx) || accIdx < 0 || !gltf.accessors || !gltf.accessors[accIdx]) return null;
    const acc = gltf.accessors[accIdx];
    if (!Number.isInteger(acc.count) || acc.count <= 0 || acc.count > 20000000) return null;
    if (acc.bufferView === undefined) return null;
    const bv = gltf.bufferViews ? gltf.bufferViews[acc.bufferView] : null;
    if (!bv) return null;
    const bvData = getBufferViewData(acc.bufferView);
    if (!bvData) return null;
    const byteOffset = acc.byteOffset === undefined ? 0 : acc.byteOffset;
    if (!Number.isInteger(byteOffset) || byteOffset < 0) return null;

    let TypedArray = Float32Array;
    if (acc.componentType === 5126) TypedArray = Float32Array;
    else if (acc.componentType === 5123) TypedArray = Uint16Array;
    else if (acc.componentType === 5125) TypedArray = Uint32Array;
    else if (acc.componentType === 5121) TypedArray = Uint8Array;
    else if (acc.componentType === 5122) TypedArray = Int16Array;
    else if (acc.componentType === 5120) TypedArray = Int8Array;
    else return null;

    const numComp = TYPE_COMPONENTS[acc.type];
    if (!numComp) return null;
    const elemBytes = TypedArray.BYTES_PER_ELEMENT;
    const minStride = numComp * elemBytes;
    const stride = bv.byteStride === undefined ? minStride : bv.byteStride;
    if (!Number.isInteger(stride) || stride < minStride) {
      BglLogger.warn('glTF', `Accessor ${accIdx} has invalid byteStride ${stride}.`);
      return null;
    }
    const requiredBytes = byteOffset + (acc.count - 1) * stride + minStride;
    if (!Number.isSafeInteger(requiredBytes) || requiredBytes > bvData.byteLength) {
      BglLogger.warn('glTF', `Accessor ${accIdx} exceeds buffer view byte length.`);
      return null;
    }

    const absByteOffset = bvData.byteOffset + byteOffset;
    if (stride === numComp * elemBytes && (absByteOffset % elemBytes === 0)) {
      return new TypedArray(bvData.buffer, absByteOffset, acc.count * numComp);
    }

    const out = new TypedArray(acc.count * numComp);
    const dView = new DataView(bvData.buffer, bvData.byteOffset, bvData.byteLength);
    for (let i = 0; i < acc.count; ++i) {
      const itemOffset = byteOffset + i * stride;
      for (let c = 0; c < numComp; ++c) {
        const valOffset = itemOffset + c * elemBytes;
        if (valOffset + elemBytes <= dView.byteLength) {
          if (acc.componentType === 5126) out[i * numComp + c] = dView.getFloat32(valOffset, true);
          else if (acc.componentType === 5123) out[i * numComp + c] = dView.getUint16(valOffset, true);
          else if (acc.componentType === 5125) out[i * numComp + c] = dView.getUint32(valOffset, true);
          else if (acc.componentType === 5121) out[i * numComp + c] = dView.getUint8(valOffset);
          else if (acc.componentType === 5122) out[i * numComp + c] = dView.getInt16(valOffset, true);
          else if (acc.componentType === 5120) out[i * numComp + c] = dView.getInt8(valOffset);
        }
      }
    }
    return out;
  };

  const getAccessorAsFloat32 = (accIdx, forceNormalize = false) => {
    const raw = getAccessorData(accIdx);
    if (!raw) return null;
    if (raw instanceof Float32Array) return raw;
    const acc = gltf.accessors[accIdx];
    const out = new Float32Array(raw.length);
    const isNorm = !!(acc.normalized || forceNormalize);
    if (isNorm && acc.componentType === 5121) {
      for (let i = 0; i < raw.length; ++i) out[i] = raw[i] / 255.0;
    } else if (isNorm && acc.componentType === 5123) {
      for (let i = 0; i < raw.length; ++i) out[i] = raw[i] / 65535.0;
    } else if (isNorm && acc.componentType === 5120) {
      for (let i = 0; i < raw.length; ++i) out[i] = Math.max(raw[i] / 127.0, -1.0);
    } else if (isNorm && acc.componentType === 5122) {
      for (let i = 0; i < raw.length; ++i) out[i] = Math.max(raw[i] / 32767.0, -1.0);
    } else {
      for (let i = 0; i < raw.length; ++i) out[i] = raw[i];
    }
    return out;
  };

  return { getBufferViewData, getAccessorData, getAccessorAsFloat32 };
}

export function extractUvTransform(texInfo) {
  const tt = texInfo && texInfo.extensions && texInfo.extensions.KHR_texture_transform;
  return {
    scale: (tt && tt.scale) ? [tt.scale[0], tt.scale[1]] : [1.0, 1.0],
    offset: (tt && tt.offset) ? [tt.offset[0], tt.offset[1]] : [0.0, 0.0],
    rotation: (tt && tt.rotation !== undefined) ? tt.rotation : 0.0
  };
}

/**
 * Decodes base64/percent-encoded `data:` buffer URIs from a parsed glTF JSON object.
 * @param {Object} gltf
 * @param {number} maxBufferBytes
 * @returns {ArrayBuffer[]}
 */
export function decodeEmbeddedBuffers(gltf, maxBufferBytes) {
  const predecoded = (gltf && Array.isArray(gltf._bglEmbeddedBuffers)) ? gltf._bglEmbeddedBuffers : null;
  if (predecoded) {
    return predecoded.slice();
  }
  const embeddedBuffers = [];
  if (!gltf || !Array.isArray(gltf.buffers)) {
    return embeddedBuffers;
  }
  const maxBufs = Math.min(gltf.buffers.length, 64);
  let totalDecoded = 0;
  for (let i = 0; i < maxBufs; ++i) {
    const buf = gltf.buffers[i];
    if (!buf || typeof buf.uri !== 'string' || !/^data:/i.test(buf.uri)) continue;
    const commaIdx = buf.uri.indexOf(',');
    if (commaIdx === -1) continue;
    const meta = buf.uri.slice(5, commaIdx).toLowerCase();
    const payload = buf.uri.slice(commaIdx + 1);
    try {
      let bytes;
      if (meta.includes(';base64')) {
        const remainingBudget = maxBufferBytes - totalDecoded;
        if (payload.length > Math.ceil(remainingBudget * 4 / 3) + 4) {
          throw new Error('Encoded base64 embedded buffer exceeds size limit');
        }
        const binStr = atob(payload);
        if (binStr.length > remainingBudget) {
          throw new Error('Decoded embedded buffer exceeds size limit');
        }
        bytes = new Uint8Array(binStr.length);
        for (let b = 0; b < binStr.length; ++b) {
          bytes[b] = binStr.charCodeAt(b);
        }
      } else {
        bytes = new TextEncoder().encode(decodeURIComponent(payload));
        if (bytes.byteLength > maxBufferBytes || totalDecoded + bytes.byteLength > maxBufferBytes) {
          throw new Error('Decoded embedded buffer exceeds size limit');
        }
      }
      totalDecoded += bytes.byteLength;
      embeddedBuffers[i] = bytes.buffer;
    } catch (e) {
      BglLogger.warn('glTF', 'Failed to decode embedded buffer URI:', e);
    }
  }
  return embeddedBuffers;
}
