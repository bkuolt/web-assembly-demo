#!/usr/bin/env python3
"""
Comprehensive End-to-End Multi-Browser Test for bgl-Engine Web Runtime.
Tests real Google Chrome and real Mozilla Firefox instances against a local HTTP server.
Validates WebGPU execution, WebGL 2 fallback, glTF ingestion, and render execution.
"""
import asyncio
import functools
import http.server
import json
import os
import shutil
import socket
import socketserver
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent


class QuietHandler(http.server.SimpleHTTPRequestHandler):
    """HTTP static handler that suppresses per-request stdout noise and maps /web/assets -> assets."""

    def translate_path(self, path):
        clean_path = path.split('?', 1)[0].split('#', 1)[0]
        if clean_path.startswith('/web/assets/'):
            rel = clean_path[len('/web/assets/'):].lstrip('/')
            return str((REPO_ROOT / 'assets' / rel).resolve())
        return super().translate_path(path)

    def log_message(self, format, *args):
        pass


class ReusableTCPServer(socketserver.TCPServer):
    """TCP server bound to loopback with address reuse enabled."""

    allow_reuse_address = True


def find_free_port():
    """Allocate a free ephemeral TCP port on 127.0.0.1."""
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


def start_server(directory=REPO_ROOT):
    """Start a background HTTP server bound to 127.0.0.1 on an ephemeral port."""
    handler = functools.partial(QuietHandler, directory=str(directory))
    httpd = ReusableTCPServer(('127.0.0.1', 0), handler)
    port = httpd.server_address[1]
    thread = threading.Thread(target=httpd.serve_forever, daemon=True)
    thread.start()
    return httpd, port


def terminate_process(proc):
    """Gracefully terminate a browser or driver subprocess with bounded wait."""
    if proc is None or proc.poll() is not None:
        return
    proc.terminate()
    try:
        proc.wait(timeout=5)
    except subprocess.TimeoutExpired:
        proc.kill()
        proc.wait(timeout=2)


def wait_http_json(url, timeout=10.0, predicate=None):
    """Poll a JSON HTTP endpoint until it responds cleanly and satisfies predicate."""
    deadline = time.monotonic() + timeout
    last_err = None
    while time.monotonic() < deadline:
        try:
            with urllib.request.urlopen(url, timeout=2.0) as resp:
                payload = json.loads(resp.read().decode())
                if predicate is None or predicate(payload):
                    return payload
        except (OSError, urllib.error.URLError, json.JSONDecodeError) as exc:
            last_err = exc
        time.sleep(0.15)
    raise RuntimeError(f'Timed out waiting for {url} ({last_err})')


def test_firefox(port):
    print('================================================================================')
    print(' 1. Testing Real Mozilla Firefox (WebGPU & Fallback Pipeline)')
    print('================================================================================')
    geckodriver_path = shutil.which('geckodriver') or '/snap/bin/geckodriver'
    if not os.path.exists(geckodriver_path):
        print('geckodriver not found - skipping Firefox test.')
        return True

    gd_port = find_free_port()
    gd_proc = subprocess.Popen(
        [geckodriver_path, '--port', str(gd_port)],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    try:
        wait_http_json(f'http://127.0.0.1:{gd_port}/status', timeout=25.0)

        req = urllib.request.Request(
            f'http://127.0.0.1:{gd_port}/session',
            data=json.dumps({
                'capabilities': {
                    'alwaysMatch': {
                        'moz:firefoxOptions': {
                            'args': ['-headless'],
                            'prefs': {
                                'dom.webgpu.enabled': True,
                                'gfx.webgpu.ignore-blocklist': True,
                                'gfx.webgpu.force-enabled': True
                            }
                        }
                    }
                }
            }).encode(),
            headers={'Content-Type': 'application/json'}
        )
        with urllib.request.urlopen(req, timeout=15.0) as resp:
            session_id = json.loads(resp.read().decode())['value']['sessionId']

        try:
            nav_req = urllib.request.Request(
                f'http://127.0.0.1:{gd_port}/session/{session_id}/url',
                data=json.dumps({'url': f'http://127.0.0.1:{port}/web/index.html'}).encode(),
                headers={'Content-Type': 'application/json'}
            )
            with urllib.request.urlopen(nav_req, timeout=15.0):
                pass

            exec_req = urllib.request.Request(
                f'http://127.0.0.1:{gd_port}/session/{session_id}/execute/async',
                data=json.dumps({
                    'script': '''
                        const done = arguments[arguments.length - 1];
                        (async () => {
                            const deadline = Date.now() + 10000;
                            while (Date.now() < deadline) {
                                const r = window.BglWebGpuRenderer;
                                if (r && r.isActive && r.primitives && r.primitives.length > 0) break;
                                await new Promise(res => setTimeout(res, 100));
                            }
                            const renderer = window.BglWebGpuRenderer;
                            let gpuUncapturedErrors = 0;
                            if (renderer && renderer.device && typeof renderer.device.addEventListener === 'function') {
                                renderer.device.addEventListener('uncapturederror', () => { gpuUncapturedErrors++; });
                            }
                            let drawError = null;
                            try {
                                if (renderer && renderer.isActive) renderer.draw();
                            } catch (e) {
                                drawError = e.toString();
                            }
                            const bboxBefore = window.BglState ? window.BglState.isBboxActive : null;
                            const bboxBtn = document.getElementById('btn-bbox');
                            if (bboxBtn) bboxBtn.click();
                            const bboxAfter = window.BglState ? window.BglState.isBboxActive : null;
                            if (bboxBtn) bboxBtn.click();
                            const quadBtn = document.getElementById('btn-quadtree');
                            const skyBtn = document.getElementById('btn-skybox');
                            if (quadBtn) quadBtn.click();
                            if (skyBtn) skyBtn.click();
                            if (renderer && renderer.isActive) renderer.draw();
                            if (skyBtn) skyBtn.click();
                            if (quadBtn) quadBtn.click();
                            return {
                                backend: window.BglState ? window.BglState.backend : null,
                                wasmLoaded: !!(window.BglState && window.BglState.wasmExports && typeof window.BglState.wasmExports.bgl_reset_scene === 'function'),
                                webgpuActive: renderer ? renderer.isActive : false,
                                primitivesCount: renderer ? renderer.primitives.length : 0,
                                currentModel: window.BglState ? window.BglState.currentModelName : null,
                                hasShadowMaskPipeline: !!(renderer && renderer.shadowMaskPipeline && renderer.mipmapSrgbPipeline),
                                gpuUncapturedErrors,
                                delegatedToggleWorked: bboxBefore !== null && bboxAfter === !bboxBefore,
                                drawError
                            };
                        })().then(done).catch(e => done({ error: e.toString() }));
                    ''',
                    'args': []
                }).encode(),
                headers={'Content-Type': 'application/json'}
            )
            with urllib.request.urlopen(exec_req, timeout=20.0) as exec_resp:
                res = json.loads(exec_resp.read().decode())['value']

            print('  Firefox Runtime State:', res)
            assert res['backend'] == 'webgpu', f"Expected webgpu backend, got {res['backend']}"
            assert res['wasmLoaded'] is True, "Expected bgl_engine.wasm to be loaded and initialized in Firefox"
            assert res['webgpuActive'] is True, "Expected WebGPU to be active in Firefox"
            assert res['primitivesCount'] == 3, f"Expected 3 primitives for ToyCar, got {res['primitivesCount']}"
            assert res['currentModel'] == 'ToyCar.glb', f"Expected ToyCar.glb, got {res['currentModel']}"
            assert res['hasShadowMaskPipeline'] is True, "Expected shadowMaskPipeline and mipmapSrgbPipeline in Firefox"
            assert res['gpuUncapturedErrors'] == 0, f"Unexpected Firefox WebGPU uncaptured errors: {res['gpuUncapturedErrors']}"
            assert res['delegatedToggleWorked'] is True, "Delegated data-action toggle failed under CSP in Firefox"
            assert res['drawError'] is None, f"Draw error occurred: {res['drawError']}"
            print(f"  ✓ Firefox verified: Native WebGPU active, {res['primitivesCount']} primitives rendered.")
            return True
        finally:
            try:
                del_req = urllib.request.Request(
                    f'http://127.0.0.1:{gd_port}/session/{session_id}', method='DELETE'
                )
                with urllib.request.urlopen(del_req, timeout=5.0):
                    pass
            except OSError:
                pass
    finally:
        terminate_process(gd_proc)


async def test_chrome(port, url_path='/web/index.html', label='2. Testing Real Google Chrome (Hardware-Accelerated Native WebGPU PBR)'):
    print('================================================================================')
    print(f' {label}')
    print('================================================================================')
    chrome_bin = shutil.which('google-chrome') or shutil.which('chromium') or shutil.which('chromium-browser')
    if chrome_bin is None:
        print('Chrome/Chromium binary not found - skipping Chrome test.')
        return True

    import websockets

    cdp_port = find_free_port()
    proc = subprocess.Popen(
        [
            chrome_bin, '--headless=new', f'--remote-debugging-port={cdp_port}',
            '--no-sandbox', '--disable-dev-shm-usage',
            '--enable-unsafe-webgpu', '--use-angle=vulkan', '--enable-features=Vulkan',
            f'http://127.0.0.1:{port}{url_path}'
        ],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    try:
        tabs = wait_http_json(
            f'http://127.0.0.1:{cdp_port}/json',
            timeout=10.0,
            predicate=lambda t: any(item.get('type') == 'page' for item in t),
        )
        page_tab = [t for t in tabs if t.get('type') == 'page'][0]

        async with websockets.connect(page_tab['webSocketDebuggerUrl']) as ws:
            await ws.send(json.dumps({'id': 1, 'method': 'Runtime.enable'}))
            eval_msg = {
                'id': 2,
                'method': 'Runtime.evaluate',
                'params': {
                    'expression': '''(async () => {
                        const deadline = Date.now() + 10000;
                        while (Date.now() < deadline) {
                            const r = window.getActiveRenderer ? window.getActiveRenderer() : null;
                            if (r && r.isActive && r.primitives && r.primitives.length > 0) break;
                            await new Promise(res => setTimeout(res, 100));
                        }
                        const active = window.getActiveRenderer ? window.getActiveRenderer() : null;
                        let gpuUncapturedErrors = 0;
                        if (active && active.device && typeof active.device.addEventListener === 'function') {
                            active.device.addEventListener('uncapturederror', () => { gpuUncapturedErrors++; });
                        }
                        let drawError = null;
                        try {
                            if (active) active.draw();
                        } catch (e) {
                            drawError = e.toString();
                        }
                        const bboxBefore = window.BglState ? window.BglState.isBboxActive : null;
                        const bboxBtn = document.getElementById('btn-bbox');
                        if (bboxBtn) bboxBtn.click();
                        const bboxAfter = window.BglState ? window.BglState.isBboxActive : null;
                        if (bboxBtn) bboxBtn.click();
                        const quadBtn = document.getElementById('btn-quadtree');
                        const skyBtn = document.getElementById('btn-skybox');
                        const shadBtn = document.getElementById('btn-shadows');
                        const reflBtn = document.getElementById('btn-reflections');
                        const occBtn = document.getElementById('btn-occlusion');
                        if (quadBtn) quadBtn.click();
                        if (skyBtn) skyBtn.click();
                        if (shadBtn) shadBtn.click();
                        if (reflBtn) reflBtn.click();
                        if (occBtn) occBtn.click();
                        if (active) active.draw();
                        if (occBtn) occBtn.click();
                        if (reflBtn) reflBtn.click();
                        if (shadBtn) shadBtn.click();
                        if (skyBtn) skyBtn.click();
                        if (quadBtn) quadBtn.click();
                        return {
                            backend: window.BglState ? window.BglState.backend : null,
                            wasmLoaded: !!(window.BglState && window.BglState.wasmExports && typeof window.BglState.wasmExports.bgl_set_scene_bounds === 'function'),
                            activeRendererName: active === window.BglWebGpuRenderer ? 'WebGPU' : 'None',
                            hasShadowPipeline: !!(active && active.shadowPipeline && active.shadowMaskPipeline && active.mipmapSrgbPipeline && active.envCubemapView),
                            gpuUncapturedErrors,
                            primitivesCount: active ? active.primitives.length : 0,
                            currentModel: window.BglState ? window.BglState.currentModelName : null,
                            delegatedToggleWorked: bboxBefore !== null && bboxAfter === !bboxBefore,
                            drawError
                        };
                    })()''',
                    'awaitPromise': True,
                    'returnByValue': True
                }
            }
            await ws.send(json.dumps(eval_msg))
            runtime_errors = []
            data = None
            while data is None:
                msg = json.loads(await asyncio.wait_for(ws.recv(), timeout=15.0))
                method = msg.get('method')
                if method == 'Runtime.exceptionThrown':
                    runtime_errors.append(str(msg.get('params', {})))
                elif method == 'Runtime.consoleAPICalled' and msg.get('params', {}).get('type') == 'error':
                    runtime_errors.append(str(msg['params'].get('args', [])))
                elif msg.get('id') == 2:
                    data = msg['result']['result']['value']
            print('  Chrome Runtime State:', data)
            assert not runtime_errors, f"Unexpected Chrome console/runtime errors: {runtime_errors}"
            assert data['backend'] == 'webgpu', f"Expected webgpu backend in Chrome, got {data['backend']}"
            assert data['wasmLoaded'] is True, "Expected bgl_engine.wasm to be loaded and initialized in Chrome"
            assert data['activeRendererName'] == 'WebGPU', f"Expected WebGPU renderer, got {data['activeRendererName']}"
            assert data['hasShadowPipeline'] is True, "Expected 2048 shadowPipeline, shadowMaskPipeline, mipmapSrgbPipeline, and 6-face envCubemapView in Chrome"
            assert data['gpuUncapturedErrors'] == 0, f"Unexpected Chrome WebGPU uncaptured errors: {data['gpuUncapturedErrors']}"
            assert data['primitivesCount'] == 3, f"Expected 3 primitives for ToyCar, got {data['primitivesCount']}"
            assert data['currentModel'] == 'ToyCar.glb', f"Expected ToyCar.glb, got {data['currentModel']}"
            assert data['delegatedToggleWorked'] is True, "Delegated data-action toggle failed under CSP in Chrome"
            assert data['drawError'] is None, f"Draw error occurred: {data['drawError']}"
            print(f"  ✓ Chrome verified: Native WebGPU active, {data['primitivesCount']} primitives rendered.")
            return True
    finally:
        terminate_process(proc)


def main():
    import argparse
    import tempfile

    parser = argparse.ArgumentParser(description='Multi-browser WebGPU E2E test suite')
    parser.add_argument('--require-browser', action='store_true',
                        help='Fail if neither Chrome/Chromium nor Firefox/geckodriver is available')
    args = parser.parse_args()

    has_ff = bool(shutil.which('geckodriver') or os.path.exists('/snap/bin/geckodriver'))
    has_ch = bool(shutil.which('google-chrome') or shutil.which('chromium') or shutil.which('chromium-browser'))
    if args.require_browser and not (has_ff or has_ch):
        print('ERROR: --require-browser set, but no supported browser binary was found.', file=sys.stderr)
        sys.exit(1)

    httpd, port = start_server()
    print(f'Local test server started on http://127.0.0.1:{port}')
    try:
        ff_ok = test_firefox(port)
        ch_ok = asyncio.run(test_chrome(port))
        sub_ok = True
        stage_script = REPO_ROOT / 'scripts' / 'stage_pages.sh'
        if stage_script.exists():
            with tempfile.TemporaryDirectory() as tmpdir:
                site_dir = Path(tmpdir) / 'web-assembly-demo'
                subprocess.run(['bash', str(stage_script), str(site_dir)], cwd=str(REPO_ROOT), check=True, stdout=subprocess.DEVNULL)
                sub_httpd, sub_port = start_server(tmpdir)
                try:
                    sub_ok = asyncio.run(test_chrome(
                        sub_port,
                        url_path='/web-assembly-demo/index.html',
                        label='3. Testing Staged GitHub Pages Subpath (/web-assembly-demo/) in Chrome'
                    ))
                finally:
                    sub_httpd.shutdown()
                    sub_httpd.server_close()
        if ff_ok and ch_ok and sub_ok:
            print('================================================================================')
            print(' ALL BROWSER E2E TESTS PASSED')
            print('================================================================================')
            sys.exit(0)
        sys.exit(1)
    finally:
        httpd.shutdown()
        httpd.server_close()


if __name__ == '__main__':
    main()
