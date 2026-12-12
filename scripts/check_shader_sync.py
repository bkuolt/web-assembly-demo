#!/usr/bin/env python3
"""Lightweight drift check between native C++ GPU shaders and standalone web WGSL shaders."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def _extract_binding_vars(text: str, group: int) -> dict[int, str]:
    pattern = rf"@group\({group}\)\s*@binding\((\d+)\)\s*var(?:<[^>]+>)?\s*([A-Za-z_]\w*)"
    return {int(b): name for b, name in re.findall(pattern, text)}


def _extract_struct_fields(text: str, struct_name: str) -> set[str]:
    match = re.search(rf"struct\s+{re.escape(struct_name)}\s*\{{([^}}]*)\}}", text, re.DOTALL)
    if not match:
        return set()
    fields: set[str] = set()
    for line in match.group(1).splitlines():
        line = line.split("//", 1)[0].strip()
        if not line:
            continue
        m = re.match(r"([A-Za-z_]\w*)\s*:", line)
        if m:
            fields.add(m.group(1))
    return fields


def main() -> int:
    native_pbr = ROOT / "src/gpu/shaders/pbr.wgsl"
    native_uniforms = ROOT / "src/gpu/shaders/common/uniforms.wgsl"
    web_shaders = ROOT / "web/shaders/pbr.wgsl"
    errors: list[str] = []

    for path in (native_pbr, native_uniforms, web_shaders):
        if not path.is_file():
            print(f"check_shader_sync: missing shader source {path}", file=sys.stderr)
            return 1

    native_src = native_pbr.read_text(encoding="utf-8")
    uniforms_src = native_uniforms.read_text(encoding="utf-8")
    web_src = web_shaders.read_text(encoding="utf-8")

    # 1. Core debugViewMode branches 1..4 must exist in both native and web PBR shaders
    for mode in range(1, 5):
        token = f"debugViewMode == {mode}u"
        if token not in native_src:
            errors.append(f"src/gpu/shaders/pbr.wgsl missing `{token}`")
        if token not in web_src:
            errors.append(f"web/js/shaders.js missing `{token}`")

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
            errors.append(f"src/gpu/shaders/pbr.wgsl @group(2) @binding({slot}) expected `{var_name}`, got `{native_g2.get(slot)}`")
        if web_g0.get(slot) != var_name:
            errors.append(f"web/js/shaders.js @group(0) @binding({slot}) expected `{var_name}`, got `{web_g0.get(slot)}`")

    # 3. Core material scalar/UV transform fields must exist in both MaterialUniforms and Uniforms
    native_mat_fields = _extract_struct_fields(uniforms_src, "MaterialUniforms")
    web_mat_fields = _extract_struct_fields(web_src, "Uniforms")
    for field in ("baseColorFactor", "emissiveFactor", "uvRotations0", "uvRotations1"):
        if field not in native_mat_fields:
            errors.append(f"MaterialUniforms in uniforms.wgsl missing `{field}`")
        if field not in web_mat_fields:
            errors.append(f"Uniforms in web/js/shaders.js missing `{field}`")

    # 4. Guard against zero-length fallback vectors inside getTBN
    tbn_match = re.search(r"fn\s+getTBN\b.*?^\}", web_src, re.DOTALL | re.MULTILINE)
    if not tbn_match:
        errors.append("web/js/shaders.js missing `fn getTBN`")
    elif "vec3<f32>(0.0, 0.0, 0.0)" in tbn_match.group(0):
        errors.append("web/js/shaders.js `getTBN` contains degenerate zero fallback vector")

    if errors:
        for err in errors:
            print(f"SHADER SYNC ERROR: {err}", file=sys.stderr)
        return 1

    print("check_shader_sync: OK (native pbr.wgsl and web/js/shaders.js contracts aligned)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
