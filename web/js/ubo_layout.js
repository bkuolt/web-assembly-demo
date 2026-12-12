/**
 * @file js/ubo_layout.js
 * @brief Shared 512-byte std140 PBR uniform buffer layout constants and zero-allocation writer.
 */

export const UBO_BYTE_LENGTH = 512;
export const UBO_F32_LEN = 128;
export const UBO_U32_BYTE_OFFSET = 288;
export const UBO_U32_LEN = 4;

/**
 * Float32Array element offsets matching `struct Uniforms` in web/shaders/pbr.wgsl.
 */
export const UBO_F32_OFFSET = Object.freeze({
  VIEW_PROJ: 0,
  MODEL: 16,
  NORMAL_MATRIX: 32,
  CAMERA_POS: 48,
  LIGHT_DIR: 52,
  BASE_COLOR_FACTOR: 56,
  PBR_FACTORS: 60,
  EMISSIVE_FACTOR: 64,
  BASE_UV_TRANSFORM: 68,
  // 72..75 = flags (Uint32Array view at byte offset 288)
  PARAMS: 76,
  WEATHER: 80,
  LOD_PARAMS: 84,
  MR_UV_TRANSFORM: 88,
  NORMAL_UV_TRANSFORM: 92,
  OCCLUSION_UV_TRANSFORM: 96,
  EMISSIVE_UV_TRANSFORM: 100,
  UV_ROTATIONS_0: 104,
  UV_ROTATIONS_1: 108,
  FX_PARAMS: 112,
});

/**
 * Write per-frame global uniform fields into preallocated scratch Float32Array.
 * @param {Float32Array} uboF32
 * @param {Object} frame
 */
export function writeFrameUniforms(uboF32, frame) {
  uboF32.set(frame.viewProj, UBO_F32_OFFSET.VIEW_PROJ);
  uboF32[UBO_F32_OFFSET.CAMERA_POS] = frame.eye[0];
  uboF32[UBO_F32_OFFSET.CAMERA_POS + 1] = frame.eye[1];
  uboF32[UBO_F32_OFFSET.CAMERA_POS + 2] = frame.eye[2];
  uboF32[UBO_F32_OFFSET.CAMERA_POS + 3] = 1.0;

  uboF32[UBO_F32_OFFSET.LIGHT_DIR] = frame.lightDir[0];
  uboF32[UBO_F32_OFFSET.LIGHT_DIR + 1] = frame.lightDir[1];
  uboF32[UBO_F32_OFFSET.LIGHT_DIR + 2] = frame.lightDir[2];
  uboF32[UBO_F32_OFFSET.LIGHT_DIR + 3] = frame.solarElev;

  uboF32[UBO_F32_OFFSET.PARAMS] = frame.bumpScale;
  uboF32[UBO_F32_OFFSET.PARAMS + 1] = frame.pomScale;
  uboF32[UBO_F32_OFFSET.PARAMS + 2] = frame.isPomActive ? 1.0 : 0.0;
  uboF32[UBO_F32_OFFSET.PARAMS + 3] = frame.isBumpActive ? 1.0 : 0.0;

  uboF32[UBO_F32_OFFSET.WEATHER] = frame.weatherMode;
  uboF32[UBO_F32_OFFSET.WEATHER + 1] = frame.weatherIntensity;
  uboF32[UBO_F32_OFFSET.WEATHER + 2] = frame.windStrength;
  uboF32[UBO_F32_OFFSET.WEATHER + 3] = frame.timeSec;

  uboF32[UBO_F32_OFFSET.FX_PARAMS] = frame.ssaoStrength;
  uboF32[UBO_F32_OFFSET.FX_PARAMS + 1] = frame.bloomStrength;
  uboF32[UBO_F32_OFFSET.FX_PARAMS + 2] = frame.flareStrength;
  uboF32[UBO_F32_OFFSET.FX_PARAMS + 3] = 0.0;
}

/**
 * Write per-primitive uniform fields into preallocated scratch TypedArray views.
 * @param {Float32Array} uboF32
 * @param {Uint32Array} uboU32
 * @param {Object} prim
 * @param {Object} params
 */
export function writePrimUniforms(uboF32, uboU32, prim, params) {
  uboF32.set(prim.modelMatrix, UBO_F32_OFFSET.MODEL);
  uboF32.set(prim.normalMatrix, UBO_F32_OFFSET.NORMAL_MATRIX);

  uboF32[UBO_F32_OFFSET.BASE_COLOR_FACTOR] = prim.baseColorFactor[0];
  uboF32[UBO_F32_OFFSET.BASE_COLOR_FACTOR + 1] = prim.baseColorFactor[1];
  uboF32[UBO_F32_OFFSET.BASE_COLOR_FACTOR + 2] = prim.baseColorFactor[2];
  uboF32[UBO_F32_OFFSET.BASE_COLOR_FACTOR + 3] = prim.baseColorFactor[3];

  uboF32[UBO_F32_OFFSET.PBR_FACTORS] = prim.metallicFactor;
  uboF32[UBO_F32_OFFSET.PBR_FACTORS + 1] = prim.roughnessFactor;
  uboF32[UBO_F32_OFFSET.PBR_FACTORS + 2] = prim.normalScale;
  uboF32[UBO_F32_OFFSET.PBR_FACTORS + 3] = prim.occlusionStrength;

  uboF32[UBO_F32_OFFSET.EMISSIVE_FACTOR] = prim.emissiveFactor[0];
  uboF32[UBO_F32_OFFSET.EMISSIVE_FACTOR + 1] = prim.emissiveFactor[1];
  uboF32[UBO_F32_OFFSET.EMISSIVE_FACTOR + 2] = prim.emissiveFactor[2];
  uboF32[UBO_F32_OFFSET.EMISSIVE_FACTOR + 3] = prim.alphaCutoff;

  const uvTxs = prim.uvTransforms;
  const baseScale = uvTxs ? uvTxs.baseColor.scale : (prim.uvScale || [1, 1]);
  const baseOff = uvTxs ? uvTxs.baseColor.offset : (prim.uvOffset || [0, 0]);
  uboF32[UBO_F32_OFFSET.BASE_UV_TRANSFORM] = baseScale[0];
  uboF32[UBO_F32_OFFSET.BASE_UV_TRANSFORM + 1] = baseScale[1];
  uboF32[UBO_F32_OFFSET.BASE_UV_TRANSFORM + 2] = baseOff[0];
  uboF32[UBO_F32_OFFSET.BASE_UV_TRANSFORM + 3] = baseOff[1];

  uboU32[0] = prim.flags;
  uboU32[1] = (params.wireframe ? 1 : 0) | (params.isSrgbSurface ? 2 : 0);
  uboU32[2] = prim.doubleSided ? 1 : 0;
  uboU32[3] = prim.alphaMode;

  uboF32[UBO_F32_OFFSET.LOD_PARAMS] = params.activeLod;
  uboF32[UBO_F32_OFFSET.LOD_PARAMS + 1] = params.lodTransition;
  uboF32[UBO_F32_OFFSET.LOD_PARAMS + 2] = params.debugViewMode;
  uboF32[UBO_F32_OFFSET.LOD_PARAMS + 3] = params.lodBias;

  const mr = uvTxs ? uvTxs.mr : null;
  const nm = uvTxs ? uvTxs.normal : null;
  const oc = uvTxs ? uvTxs.occlusion : null;
  const em = uvTxs ? uvTxs.emissive : null;

  uboF32[UBO_F32_OFFSET.MR_UV_TRANSFORM] = mr ? mr.scale[0] : 1.0;
  uboF32[UBO_F32_OFFSET.MR_UV_TRANSFORM + 1] = mr ? mr.scale[1] : 1.0;
  uboF32[UBO_F32_OFFSET.MR_UV_TRANSFORM + 2] = mr ? mr.offset[0] : 0.0;
  uboF32[UBO_F32_OFFSET.MR_UV_TRANSFORM + 3] = mr ? mr.offset[1] : 0.0;

  uboF32[UBO_F32_OFFSET.NORMAL_UV_TRANSFORM] = nm ? nm.scale[0] : 1.0;
  uboF32[UBO_F32_OFFSET.NORMAL_UV_TRANSFORM + 1] = nm ? nm.scale[1] : 1.0;
  uboF32[UBO_F32_OFFSET.NORMAL_UV_TRANSFORM + 2] = nm ? nm.offset[0] : 0.0;
  uboF32[UBO_F32_OFFSET.NORMAL_UV_TRANSFORM + 3] = nm ? nm.offset[1] : 0.0;

  uboF32[UBO_F32_OFFSET.OCCLUSION_UV_TRANSFORM] = oc ? oc.scale[0] : 1.0;
  uboF32[UBO_F32_OFFSET.OCCLUSION_UV_TRANSFORM + 1] = oc ? oc.scale[1] : 1.0;
  uboF32[UBO_F32_OFFSET.OCCLUSION_UV_TRANSFORM + 2] = oc ? oc.offset[0] : 0.0;
  uboF32[UBO_F32_OFFSET.OCCLUSION_UV_TRANSFORM + 3] = oc ? oc.offset[1] : 0.0;

  uboF32[UBO_F32_OFFSET.EMISSIVE_UV_TRANSFORM] = em ? em.scale[0] : 1.0;
  uboF32[UBO_F32_OFFSET.EMISSIVE_UV_TRANSFORM + 1] = em ? em.scale[1] : 1.0;
  uboF32[UBO_F32_OFFSET.EMISSIVE_UV_TRANSFORM + 2] = em ? em.offset[0] : 0.0;
  uboF32[UBO_F32_OFFSET.EMISSIVE_UV_TRANSFORM + 3] = em ? em.offset[1] : 0.0;

  uboF32[UBO_F32_OFFSET.UV_ROTATIONS_0] = uvTxs ? uvTxs.baseColor.rotation : 0.0;
  uboF32[UBO_F32_OFFSET.UV_ROTATIONS_0 + 1] = mr ? mr.rotation : 0.0;
  uboF32[UBO_F32_OFFSET.UV_ROTATIONS_0 + 2] = nm ? nm.rotation : 0.0;
  uboF32[UBO_F32_OFFSET.UV_ROTATIONS_0 + 3] = oc ? oc.rotation : 0.0;

  uboF32[UBO_F32_OFFSET.UV_ROTATIONS_1] = em ? em.rotation : 0.0;
  uboF32[UBO_F32_OFFSET.UV_ROTATIONS_1 + 1] = params.aoMultiplier;
  uboF32[UBO_F32_OFFSET.UV_ROTATIONS_1 + 2] = params.reflectionMultiplier;
  uboF32[UBO_F32_OFFSET.UV_ROTATIONS_1 + 3] = params.shadowMultiplier;
}
