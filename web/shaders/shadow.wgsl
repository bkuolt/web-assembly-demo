struct ShadowUniforms {
    viewProj : mat4x4<f32>,
    model : mat4x4<f32>,
    normalMatrix : mat4x4<f32>,
    cameraPos : vec4<f32>,
    lightDir : vec4<f32>,
    baseColorFactor : vec4<f32>,
    pbrFactors : vec4<f32>,
    emissiveFactor : vec4<f32>,
    uvTransform : vec4<f32>,
    flags : vec4<u32>,
    params : vec4<f32>,
    weather : vec4<f32>,
    lodParams : vec4<f32>,
    mrUvTransform : vec4<f32>,
    normalUvTransform : vec4<f32>,
    occlusionUvTransform : vec4<f32>,
    emissiveUvTransform : vec4<f32>,
    uvRotations0 : vec4<f32>,
};

struct ShadowEnvUniforms {
    lightViewProj : mat4x4<f32>,
    shadowParams : vec4<f32>,
};

@group(0) @binding(0) var<uniform> ubo : ShadowUniforms;
@group(0) @binding(1) var defaultSampler : sampler;
@group(0) @binding(2) var baseColorTexture : texture_2d<f32>;
@group(1) @binding(0) var<storage, read> jointMatrices : array<mat4x4<f32>>;
@group(2) @binding(0) var<uniform> envUbo : ShadowEnvUniforms;

struct ShadowVertexInput {
    @location(0) position : vec3<f32>,
};

struct ShadowSkinnedInput {
    @location(0) position : vec3<f32>,
    @location(4) joints : vec4<u32>,
    @location(5) weights : vec4<f32>,
};

struct ShadowMaskVertexInput {
    @location(0) position : vec3<f32>,
    @location(2) uv : vec2<f32>,
};

struct ShadowMaskSkinnedInput {
    @location(0) position : vec3<f32>,
    @location(2) uv : vec2<f32>,
    @location(4) joints : vec4<u32>,
    @location(5) weights : vec4<f32>,
};

struct ShadowMaskOutput {
    @builtin(position) clipPos : vec4<f32>,
    @location(0) uv : vec2<f32>,
};

fn computeShadowSkinMat(joints : vec4<u32>, weights : vec4<f32>) -> mat4x4<f32> {
    let numJoints = arrayLength(&jointMatrices);
    let i0 = min(joints.x, numJoints - 1u);
    let i1 = min(joints.y, numJoints - 1u);
    let i2 = min(joints.z, numJoints - 1u);
    let i3 = min(joints.w, numJoints - 1u);
    return weights.x * jointMatrices[i0] +
           weights.y * jointMatrices[i1] +
           weights.z * jointMatrices[i2] +
           weights.w * jointMatrices[i3];
}

fn transformShadowBaseUv(uv : vec2<f32>) -> vec2<f32> {
    let su = uv * ubo.uvTransform.xy;
    let rot = ubo.uvRotations0.x;
    if (abs(rot) < 1e-6) {
        return su + ubo.uvTransform.zw;
    }
    let s = sin(rot);
    let c = cos(rot);
    return vec2<f32>(c * su.x + s * su.y, -s * su.x + c * su.y) + ubo.uvTransform.zw;
}

@vertex
fn vs_shadow(in : ShadowVertexInput) -> @builtin(position) vec4<f32> {
    return envUbo.lightViewProj * (ubo.model * vec4<f32>(in.position, 1.0));
}

@vertex
fn vs_shadow_skinned(in : ShadowSkinnedInput) -> @builtin(position) vec4<f32> {
    var localPos = in.position;
    let weightSum = in.weights.x + in.weights.y + in.weights.z + in.weights.w;
    if (weightSum > 0.0001) {
        localPos = (computeShadowSkinMat(in.joints, in.weights) * vec4<f32>(in.position, 1.0)).xyz;
    }
    return envUbo.lightViewProj * (ubo.model * vec4<f32>(localPos, 1.0));
}

@vertex
fn vs_shadow_mask(in : ShadowMaskVertexInput) -> ShadowMaskOutput {
    var out : ShadowMaskOutput;
    out.clipPos = envUbo.lightViewProj * (ubo.model * vec4<f32>(in.position, 1.0));
    out.uv = in.uv;
    return out;
}

@vertex
fn vs_shadow_mask_skinned(in : ShadowMaskSkinnedInput) -> ShadowMaskOutput {
    var out : ShadowMaskOutput;
    var localPos = in.position;
    let weightSum = in.weights.x + in.weights.y + in.weights.z + in.weights.w;
    if (weightSum > 0.0001) {
        localPos = (computeShadowSkinMat(in.joints, in.weights) * vec4<f32>(in.position, 1.0)).xyz;
    }
    out.clipPos = envUbo.lightViewProj * (ubo.model * vec4<f32>(localPos, 1.0));
    out.uv = in.uv;
    return out;
}

@fragment
fn fs_shadow_mask(in : ShadowMaskOutput) {
    let baseUv = transformShadowBaseUv(in.uv);
    let texAlpha = select(1.0, textureSample(baseColorTexture, defaultSampler, baseUv).a, (ubo.flags.x & 1u) != 0u);
    let alpha = ubo.baseColorFactor.a * texAlpha;
    if (alpha < ubo.emissiveFactor.w) {
        discard;
    }
}
