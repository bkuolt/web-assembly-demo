#!/usr/bin/env python3
"""Drift check between native C++ GPU shaders, standalone web WGSL shaders, and JS UBO layout."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def _extract_binding_vars(text: str, group: int) -> dict[int, str]:
    pattern = rf"@group\({group}\)\s*@binding\((\d+)\)\s*var(?:<[^>]+>)?\s*([A-Za-z_]\w*)"
    return {int(b): name for b, name in re.findall(pattern, text)}


def _extract_struct_fields(text: str, struct_name: str) -> list[tuple[str, str]]:
    match = re.search(rf"struct\s+{re.escape(struct_name)}\s*\{{([^}}]*)\}}", text, re.DOTALL)
    if not match:
        return []
    fields: list[tuple[str, str]] = []
    for line in match.group(1).splitlines():
        line = line.split("//", 1)[0].strip()
        if not line:
            continue
        m = re.match(r"([A-Za-z_]\w*)\s*:\s*([^,;]+)", line)
        if m:
            fields.append((m.group(1), m.group(2).strip()))
    return fields


def _wgsl_field_byte_size(wgsl_type: str) -> int:
    if wgsl_type.startswith("mat4x4<"):
        return 64
    if wgsl_type.startswith("vec4<"):
        return 16
    return 0


def main() -> int:
    native_pbr = ROOT / "src/gpu/shaders/pbr.wgsl"
    native_uniforms = ROOT / "src/gpu/shaders/common/uniforms.wgsl"
    web_shaders = ROOT / "web/shaders/pbr.wgsl"
    web_ubo = ROOT / "web/js/ubo_layout.js"
    errors: list[str] = []

    for path in (native_pbr, native_uniforms, web_shaders, web_ubo):
        if not path.is_file():
            print(f"check_shader_sync: missing contract source {path}", file=sys.stderr)
            return 1

    native_src = native_pbr.read_text(encoding="utf-8")
    uniforms_src = native_uniforms.read_text(encoding="utf-8")
    web_src = web_shaders.read_text(encoding="utf-8")
    ubo_src = web_ubo.read_text(encoding="utf-8")

    # 1. Core debugViewMode branches 1..4 must exist in both native and web PBR shaders
    for mode in range(1, 5):
        token = f"debugViewMode == {mode}u"
        if token not in native_src:
            errors.append(f"src/gpu/shaders/pbr.wgsl missing `{token}`")
        if token not in web_src:
            errors.append(f"web/shaders/pbr.wgsl missing `{token}`")

    # 2. Core PBR texture bindings (native group 2, web group 0, slots 1..6) must align
    native_g2 = _extract_binding_vars(native_src, 2)
    web_g0 = _extract_binding_vars(web_src, 0)
    expected_tex = {
        1: "defaultSampler",
        2: "baseColorTexture",
        3: "metallicRoughnessTexture",
        4: "normalTexture",
        5: "emissiveTexture",
        6: "occlusionTexture",
    }
    for slot, var_name in expected_tex.items():
        if native_g2.get(slot) != var_name:
            errors.append(
                f"src/gpu/shaders/pbr.wgsl @group(2) @binding({slot}) expected `{var_name}`, got `{native_g2.get(slot)}`"
            )
        if web_g0.get(slot) != var_name:
            errors.append(
                f"web/shaders/pbr.wgsl @group(0) @binding({slot}) expected `{var_name}`, got `{web_g0.get(slot)}`"
            )

    # 3. Core material scalar/UV transform fields must exist in both MaterialUniforms and Uniforms
    native_mat_fields = {name for name, _ in _extract_struct_fields(uniforms_src, "MaterialUniforms")}
    web_uniform_fields = _extract_struct_fields(web_src, "Uniforms")
    web_mat_fields = {name for name, _ in web_uniform_fields}
    for field in ("baseColorFactor", "emissiveFactor", "uvRotations0", "uvRotations1"):
        if field not in native_mat_fields:
            errors.append(f"MaterialUniforms in uniforms.wgsl missing `{field}`")
        if field not in web_mat_fields:
            errors.append(f"Uniforms in web/shaders/pbr.wgsl missing `{field}`")

    # 4. Guard against zero-length fallback vectors inside getTBN
    tbn_match = re.search(r"fn\s+getTBN\b.*?^\}", web_src, re.DOTALL | re.MULTILINE)
    if not tbn_match:
        errors.append("web/shaders/pbr.wgsl missing `fn getTBN`")
    elif "vec3<f32>(0.0, 0.0, 0.0)" in tbn_match.group(0):
        errors.append("web/shaders/pbr.wgsl `getTBN` contains degenerate zero fallback vector")

    # 5. Verify std140 offsets in web/js/ubo_layout.js match struct Uniforms in web/shaders/pbr.wgsl
    offset_bytes = 0
    wgsl_f32_offsets: dict[str, int] = {}
    for fname, ftype in web_uniform_fields:
        sz = _wgsl_field_byte_size(ftype)
        if sz == 0:
            errors.append(f"web/shaders/pbr.wgsl Uniforms.{fname} has unexpected non-16B type `{ftype}`")
            break
        wgsl_f32_offsets[fname] = offset_bytes // 4
        offset_bytes += sz
    if offset_bytes == 0 or offset_bytes % 16 != 0 or offset_bytes > 512:
        errors.append(
            f"web/shaders/pbr.wgsl struct Uniforms expected 16-byte aligned size <= 512 bytes, computed {offset_bytes} bytes"
        )
    ubo_len_match = re.search(r"\bUBO_BYTE_LENGTH\s*=\s*(\d+)", ubo_src)
    if not ubo_len_match or int(ubo_len_match.group(1)) < offset_bytes:
        errors.append(f"web/js/ubo_layout.js UBO_BYTE_LENGTH must be >= WGSL struct Uniforms size ({offset_bytes} bytes)")
    if wgsl_f32_offsets.get("flags", -1) * 4 != 288:
        errors.append("web/shaders/pbr.wgsl Uniforms.flags expected at byte offset 288")
    expected_js_keys = {
        "VIEW_PROJ": "viewProj",
        "MODEL": "model",
        "NORMAL_MATRIX": "normalMatrix",
        "CAMERA_POS": "cameraPos",
        "LIGHT_DIR": "lightDir",
        "BASE_COLOR_FACTOR": "baseColorFactor",
        "PBR_FACTORS": "pbrFactors",
        "EMISSIVE_FACTOR": "emissiveFactor",
        "BASE_UV_TRANSFORM": "uvTransform",
        "PARAMS": "params",
        "WEATHER": "weather",
        "LOD_PARAMS": "lodParams",
        "MR_UV_TRANSFORM": "mrUvTransform",
        "NORMAL_UV_TRANSFORM": "normalUvTransform",
        "OCCLUSION_UV_TRANSFORM": "occlusionUvTransform",
        "EMISSIVE_UV_TRANSFORM": "emissiveUvTransform",
        "UV_ROTATIONS_0": "uvRotations0",
        "UV_ROTATIONS_1": "uvRotations1",
        "FX_PARAMS": "fxParams",
    }
    for js_key, wgsl_field in expected_js_keys.items():
        m = re.search(rf"\b{js_key}\s*:\s*(\d+)", ubo_src)
        if not m:
            errors.append(f"web/js/ubo_layout.js missing UBO_F32_OFFSET.{js_key}")
        elif int(m.group(1)) != wgsl_f32_offsets.get(wgsl_field, -1):
            errors.append(
                f"web/js/ubo_layout.js UBO_F32_OFFSET.{js_key}={m.group(1)} disagrees with WGSL Uniforms.{wgsl_field}={wgsl_f32_offsets.get(wgsl_field)}"
            )

    if errors:
        for err in errors:
            print(f"SHADER SYNC ERROR: {err}", file=sys.stderr)
        return 1

    print("check_shader_sync: OK (native pbr.wgsl, web/shaders/pbr.wgsl, and web/js/ubo_layout.js aligned)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
