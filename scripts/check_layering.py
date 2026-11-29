#!/usr/bin/env python3
"""Fails if a module includes a header from a module it must not depend on,
or if any module outside src/rhi directly includes WebGPU / Vulkan headers."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
INCLUDE_RE = re.compile(r'^\s*#\s*include\s+[<"]([^">]+)[>"]', re.MULTILINE)

# module directory (relative to ROOT) -> allowed include prefixes
RULES = {
    "src/core":    {"core"},
    "src/rhi":     {"core", "rhi"},
    "src/audio":   {"core", "audio"},
    "src/scene":   {"core", "rhi", "scene"},
    "src/gpu":     {"core", "rhi", "gpu", "scene"},
    "src/text":    {"core", "rhi", "text"},
    "src/ui":      {"core", "rhi", "text", "ui"},
    "src/engine":  {"core", "rhi", "gpu", "scene", "audio", "text", "ui", "engine", "bgl"},
    "src/wasm":    {"wasm"},
    "apps/viewer": {"core", "rhi", "gpu", "scene", "audio", "text", "ui", "engine", "bgl", "viewer"},
    "include/bgl": {"core", "bgl"},
    "samples":     {"bgl"},
}
FORBIDDEN_IN_PUBLIC = re.compile(
    r'webgpu|WGPU|vulkan|vk_mem_alloc|SDL|fastgltf|miniaudio|ft2build|freetype|hb\.h|curl|ktx',
    re.IGNORECASE,
)
FORBIDDEN_OUTSIDE_RHI = re.compile(r'webgpu|wgpu\.h|vulkan|vk_mem_alloc', re.IGNORECASE)
INTERNAL_PREFIXES = {"core", "rhi", "audio", "scene", "gpu", "text", "ui", "engine", "wasm", "viewer", "bgl"}


def _resolve_include_prefix(path: Path, inc: str) -> str | None:
    if inc.startswith("."):
        resolved = (path.parent / inc).resolve()
        for prefix in INTERNAL_PREFIXES:
            for root_dir in (ROOT / "src" / prefix, ROOT / "include" / prefix, ROOT / "apps" / prefix):
                try:
                    resolved.relative_to(root_dir.resolve())
                    return prefix
                except ValueError:
                    pass
        return None
    if "/" not in inc:
        return None
    prefix = inc.split("/")[0]
    return prefix if prefix in INTERNAL_PREFIXES else None


def main() -> int:
    errors = []
    search_roots = [ROOT / "src", ROOT / "include", ROOT / "apps"]
    for module, allowed in RULES.items():
        base = ROOT / module
        if not base.exists():
            continue
        for path in sorted(base.rglob("*")):
            if path.suffix not in {".hpp", ".cpp", ".h"}:
                continue
            text = path.read_text(encoding="utf-8", errors="replace")
            for inc in INCLUDE_RE.findall(text):
                if module not in {"src/rhi", "src/wasm"} and FORBIDDEN_OUTSIDE_RHI.search(inc):
                    errors.append(
                        f"{path.relative_to(ROOT)}: forbidden graphics API include \"{inc}\" outside src/rhi"
                    )
                prefix = _resolve_include_prefix(path, inc)
                if prefix is None:
                    continue  # same-directory or external/system header
                if prefix not in allowed:
                    errors.append(f"{path.relative_to(ROOT)}: forbidden include \"{inc}\" (module {module})")
            if module == "include/bgl":
                # Check direct and transitive internal headers included from public headers
                stack = [path]
                seen = {path.resolve()}
                while stack:
                    cur = stack.pop()
                    cur_text = cur.read_text(encoding="utf-8", errors="replace")
                    for i, line in enumerate(cur_text.splitlines(), 1):
                        if not line.lstrip().startswith("#include"):
                            continue
                        if FORBIDDEN_IN_PUBLIC.search(line):
                            errors.append(
                                f"{cur.relative_to(ROOT)}:{i}: public header includes backend header (via {path.relative_to(ROOT)})"
                            )
                        m = INCLUDE_RE.match(line)
                        if m:
                            inc = m.group(1)
                            for sr in [cur.parent] + search_roots:
                                cand = (sr / inc).resolve()
                                if cand.is_file() and cand not in seen:
                                    seen.add(cand)
                                    stack.append(cand)
                                    break
    # Also enforce zero raw graphics backend includes in tests/
    tests_dir = ROOT / "tests"
    if tests_dir.exists():
        for path in sorted(tests_dir.rglob("*")):
            if path.suffix not in {".hpp", ".cpp", ".h"}:
                continue
            text = path.read_text(encoding="utf-8", errors="replace")
            for inc in INCLUDE_RE.findall(text):
                if FORBIDDEN_OUTSIDE_RHI.search(inc):
                    errors.append(
                        f"{path.relative_to(ROOT)}: forbidden graphics API include \"{inc}\" outside src/rhi"
                    )

    for e in errors:
        print(e)
    print(f"layering check: {'FAILED' if errors else 'OK'} ({len(errors)} violation(s))")
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
