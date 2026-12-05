@group(0) @binding(0) var srcMip : texture_2d<f32>;

@vertex
fn vs_mip(@builtin(vertex_index) vid : u32) -> @builtin(position) vec4<f32> {
    let x = f32((vid & 1u) << 2u) - 1.0;
    let y = f32((vid & 2u) << 1u) - 1.0;
    return vec4<f32>(x, y, 0.0, 1.0);
}

fn sampleMipPolyphase(fragPos : vec4<f32>) -> vec4<f32> {
    let srcSize = max(vec2<i32>(textureDimensions(srcMip, 0)), vec2<i32>(1, 1));
    let maxCoord = srcSize - vec2<i32>(1, 1);
    let dstCoord = vec2<i32>(fragPos.xy);
    let dstSize = max(srcSize / 2, vec2<i32>(1, 1));
    let base = dstCoord * 2;

    let oddX = (srcSize.x > 1) && ((srcSize.x & 1) == 1);
    let oddY = (srcSize.y > 1) && ((srcSize.y & 1) == 1);

    var wx = array<f32, 3>(0.5, 0.5, 0.0);
    if (oddX) {
        let invSrcX = 1.0 / f32(srcSize.x);
        wx[0] = f32(dstSize.x - dstCoord.x) * invSrcX;
        wx[1] = f32(dstSize.x) * invSrcX;
        wx[2] = f32(dstCoord.x + 1) * invSrcX;
    }

    var wy = array<f32, 3>(0.5, 0.5, 0.0);
    if (oddY) {
        let invSrcY = 1.0 / f32(srcSize.y);
        wy[0] = f32(dstSize.y - dstCoord.y) * invSrcY;
        wy[1] = f32(dstSize.y) * invSrcY;
        wy[2] = f32(dstCoord.y + 1) * invSrcY;
    }

    var sum = vec4<f32>(0.0);
    for (var dy : i32 = 0; dy < 3; dy = dy + 1) {
        if (wy[dy] == 0.0) { continue; }
        for (var dx : i32 = 0; dx < 3; dx = dx + 1) {
            if (wx[dx] == 0.0) { continue; }
            let coord = clamp(base + vec2<i32>(dx, dy), vec2<i32>(0), maxCoord);
            sum += textureLoad(srcMip, coord, 0) * (wx[dx] * wy[dy]);
        }
    }
    return sum;
}

@fragment
fn fs_mip(@builtin(position) fragPos : vec4<f32>) -> @location(0) vec4<f32> {
    return sampleMipPolyphase(fragPos);
}

@fragment
fn fs_mip_normal(@builtin(position) fragPos : vec4<f32>) -> @location(0) vec4<f32> {
    let avg = sampleMipPolyphase(fragPos);
    let n = avg.xyz * 2.0 - vec3<f32>(1.0);
    let len = length(n);
    let nn = select(vec3<f32>(0.0, 0.0, 1.0), n / len, len > 1e-4);
    return vec4<f32>(nn * 0.5 + vec3<f32>(0.5), avg.w);
}
