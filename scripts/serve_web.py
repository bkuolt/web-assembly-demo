#!/usr/bin/env python3
"""
Minimal local HTTP dev server for the bgl-Engine WebGPU/WASM viewer.
Serves `web/` at `/` while mapping `/assets/<file>` to the repository's
single-source-of-truth `assets/` directory (avoiding duplicate GLB blobs).
"""
import argparse
import http.server
import os
import socketserver
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
WEB_DIR = REPO_ROOT / "web"
ASSETS_DIR = REPO_ROOT / "assets"


class BglDevHandler(http.server.SimpleHTTPRequestHandler):
    """Serves static web files and resolves /assets/* from repo-root assets/."""

    extensions_map = {
        **http.server.SimpleHTTPRequestHandler.extensions_map,
        ".wasm": "application/wasm",
        ".wgsl": "text/plain; charset=utf-8",
        ".mjs": "text/javascript; charset=utf-8",
        ".js": "text/javascript; charset=utf-8",
        ".glb": "model/gltf-binary",
        ".gltf": "model/gltf+json",
    }

    def translate_path(self, path: str) -> str:
        clean_path = path.split("?", 1)[0].split("#", 1)[0]
        if clean_path.startswith("/assets/"):
            rel = clean_path[len("/assets/"):].lstrip("/")
            candidate = (ASSETS_DIR / rel).resolve()
            if candidate.is_relative_to(ASSETS_DIR.resolve()):
                return str(candidate)
        rel = clean_path.lstrip("/")
        candidate = (WEB_DIR / rel).resolve()
        if candidate.is_relative_to(WEB_DIR.resolve()):
            return str(candidate)
        return str(WEB_DIR)


class ReusableTCPServer(socketserver.TCPServer):
    allow_reuse_address = True


def main() -> None:
    parser = argparse.ArgumentParser(description="Serve bgl-Engine web viewer locally.")
    parser.add_argument("--port", type=int, default=8080, help="TCP port (default: 8080)")
    parser.add_argument("--bind", default="127.0.0.1", help="Bind address (default: 127.0.0.1)")
    args = parser.parse_args()

    os.chdir(WEB_DIR)
    with ReusableTCPServer((args.bind, args.port), BglDevHandler) as httpd:
        print(f"Serving bgl-Engine Web viewer at http://{args.bind}:{args.port} (assets -> {ASSETS_DIR})")
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
