/**
 * @file js/camera_input.js
 * @brief Keyboard WASD/hotkey navigation, canvas click picking, and PS5/standard gamepad polling.
 */
import { BglNotifier } from './notifier.js';
import { BglState, BglUI } from './state.js';
import { BglFrameScheduler, BglWasmBridge } from './wasm_bridge.js';

export function clampCameraZoom(cam, factor) {
  if (!cam) return;
  cam.distance = Math.max(cam.minDistance, Math.min(cam.maxDistance, cam.distance * factor));
}

export function applyCameraOrbitDelta(cam, dx, dy, yawScale = 0.006, pitchScale = 0.006) {
  if (!cam) return;
  cam.yaw += dx * yawScale;
  cam.pitch = Math.max(-1.45, Math.min(1.45, cam.pitch - dy * pitchScale));
}

export function applyCameraPanDelta(cam, dx, dy) {
  if (!cam) return;
  const factor = cam.distance * 0.0015;
  const cosY = Math.cos(cam.yaw);
  const sinY = Math.sin(cam.yaw);
  cam.target[0] -= cosY * dx * factor;
  cam.target[1] += dy * factor;
  cam.target[2] -= sinY * dx * factor;
}

/**
 * Attach canvas mouse/wheel/touch orbit-pan-zoom listeners for a BglWebGpuRenderer instance.
 * Returns an AbortController for teardown.
 * @param {Object} renderer
 * @returns {AbortController|null}
 */
export function attachRendererPointerEvents(renderer) {
  const canvas = renderer.canvas;
  if (!canvas) return null;

  const ac = typeof AbortController === 'function' ? new AbortController() : null;
  const baseOpt = ac ? { signal: ac.signal } : undefined;
  const activeTouchOpt = ac ? { passive: false, signal: ac.signal } : { passive: false };

  canvas.addEventListener('contextmenu', (e) => e.preventDefault(), baseOpt);
  canvas.addEventListener('mousedown', (e) => {
    if (!renderer.isActive) return;
    renderer.isDragging = true;
    renderer.lastMouseX = e.clientX;
    renderer.lastMouseY = e.clientY;
    renderer.dragButton = e.button;
  }, baseOpt);

  window.addEventListener('mousemove', (e) => {
    if (!renderer.isActive || !renderer.isDragging) return;
    const dx = e.clientX - renderer.lastMouseX;
    const dy = e.clientY - renderer.lastMouseY;
    renderer.lastMouseX = e.clientX;
    renderer.lastMouseY = e.clientY;

    if (renderer.dragButton === 0) {
      applyCameraOrbitDelta(renderer.camera, dx, dy);
    } else if (renderer.dragButton === 2) {
      applyCameraPanDelta(renderer.camera, dx, dy);
    }
    renderer._syncCameraToWasm();
  }, baseOpt);

  window.addEventListener('mouseup', () => {
    if (renderer.isActive) renderer.isDragging = false;
  }, baseOpt);

  canvas.addEventListener('wheel', (e) => {
    if (!renderer.isActive) return;
    e.preventDefault();
    clampCameraZoom(renderer.camera, e.deltaY > 0 ? 1.1 : 0.9);
    renderer._syncCameraToWasm();
  }, activeTouchOpt);

  let touchLastPos = { x: 0, y: 0 };
  let touchStartDist = 0;
  let touchLastMid = { x: 0, y: 0 };

  canvas.addEventListener('touchstart', (e) => {
    if (!renderer.isActive) return;
    if (e.touches.length === 1) {
      touchLastPos = { x: e.touches[0].clientX, y: e.touches[0].clientY };
    } else if (e.touches.length === 2) {
      touchStartDist = Math.hypot(
        e.touches[0].clientX - e.touches[1].clientX,
        e.touches[0].clientY - e.touches[1].clientY
      );
      touchLastMid = {
        x: (e.touches[0].clientX + e.touches[1].clientX) * 0.5,
        y: (e.touches[0].clientY + e.touches[1].clientY) * 0.5
      };
    }
  }, activeTouchOpt);

  canvas.addEventListener('touchmove', (e) => {
    if (!renderer.isActive) return;
    e.preventDefault();
    if (e.touches.length === 1) {
      const dx = e.touches[0].clientX - touchLastPos.x;
      const dy = e.touches[0].clientY - touchLastPos.y;
      touchLastPos = { x: e.touches[0].clientX, y: e.touches[0].clientY };
      applyCameraOrbitDelta(renderer.camera, dx, dy);
    } else if (e.touches.length === 2) {
      const curDist = Math.hypot(
        e.touches[0].clientX - e.touches[1].clientX,
        e.touches[0].clientY - e.touches[1].clientY
      );
      const deltaDist = curDist - touchStartDist;
      touchStartDist = curDist;
      if (Math.abs(deltaDist) > 0.5) {
        clampCameraZoom(renderer.camera, deltaDist > 0 ? 0.96 : 1.04);
      }
      const curMid = {
        x: (e.touches[0].clientX + e.touches[1].clientX) * 0.5,
        y: (e.touches[0].clientY + e.touches[1].clientY) * 0.5
      };
      const dMidX = curMid.x - touchLastMid.x;
      const dMidY = curMid.y - touchLastMid.y;
      touchLastMid = curMid;
      applyCameraPanDelta(renderer.camera, dMidX, dMidY);
    }
    renderer._syncCameraToWasm();
  }, activeTouchOpt);

  return ac;
}

/**
 * Register keyboard shortcuts, WASD fly/orbit loop, canvas click picking, and gamepad polling.
 * @param {Function|null} onEscapePressed
 * @param {Object} controls - Control callbacks from controls.js
 */
export function registerNavigationAndInput(onEscapePressed, controls) {
  const activeNavKeys = new Set();
  const navKeyCodes = new Set([
    'KeyW', 'KeyS', 'KeyA', 'KeyD',
    'ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight',
    'Equal', 'Minus', 'NumpadAdd', 'NumpadSubtract'
  ]);

  const keyActions = {
    F: controls.focusSelection,
    HOME: controls.frameAll,
    C: controls.toggleCameraMode,
    T: controls.toggleTurntable,
    B: controls.toggleBBox,
    Z: controls.toggleBloom,
    Q: controls.toggleQuadtree,
    H: controls.toggleOcclusion,
    K: controls.toggleSkybox,
    O: controls.toggleHUD,
    F3: controls.toggleHUD,
    N: controls.toggleTreePanel,
    V: controls.toggleBump,
    P: controls.togglePOM,
    J: controls.toggleLensFlare,
    L: controls.toggleMipmaps,
    M: controls.toggleShadows,
    R: controls.toggleReflections,
    U: controls.toggleAO,
    G: controls.toggleSSAO,
    X: controls.toggleRain,
    Y: controls.toggleSnow,
    F6: controls.toggleFog,
    F7: controls.toggleSmoke,
    I: controls.toggleDayNightCycle,
    F8: controls.toggleDayNightCycle,
    F9: controls.cycleDebugView,
    F10: controls.toggleLodHeatmap,
    F11: controls.toggleLod,
    F12: controls.toggleAutoLod,
    ';': () => controls.onLodBiasSlider((BglState.lodBias || 1.0) - 0.15),
    '\'': () => controls.onLodBiasSlider((BglState.lodBias || 1.0) + 0.15),
  };

  window.addEventListener('keydown', (e) => {
    const activeTag = document.activeElement ? document.activeElement.tagName : '';
    if (activeTag === 'INPUT' || activeTag === 'TEXTAREA' || activeTag === 'SELECT') return;

    if (!e.altKey && !e.metaKey && e.key >= '1' && e.key <= '9') {
      const slot = parseInt(e.key, 10) - 1;
      if (e.ctrlKey) {
        e.preventDefault();
        controls.saveBookmark(slot);
      } else {
        controls.restoreBookmark(slot);
      }
      return;
    }

    if (navKeyCodes.has(e.code)) {
      activeNavKeys.add(e.code);
      if (['KeyW', 'KeyS', 'KeyA', 'KeyD', 'ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight'].includes(e.code)) {
        e.preventDefault();
      }
    }

    if (e.ctrlKey || e.metaKey || e.altKey) return;
    const key = e.key.toUpperCase();
    const action = keyActions[key];
    if (action) {
      action();
      return;
    }

    if ((key === '+' || key === '=') && !e.repeat) {
      const r = controls.getActiveRenderer();
      if (r && r.camera) clampCameraZoom(r.camera, 0.9);
      BglWasmBridge.call('bgl_camera_zoom', 0.8);
    } else if ((key === '-' || key === '_') && !e.repeat) {
      const r = controls.getActiveRenderer();
      if (r && r.camera) clampCameraZoom(r.camera, 1.1);
      BglWasmBridge.call('bgl_camera_zoom', -0.8);
    } else if (key === 'ESCAPE' && onEscapePressed) {
      onEscapePressed();
    }
  });

  window.addEventListener('keyup', (e) => {
    if (navKeyCodes.has(e.code)) activeNavKeys.delete(e.code);
  });
  window.addEventListener('blur', () => activeNavKeys.clear());
  if (typeof document !== 'undefined' && document.addEventListener) {
    document.addEventListener('visibilitychange', () => {
      if (document.hidden) activeNavKeys.clear();
    });
  }

  let lastNavTime = performance.now();
  BglFrameScheduler.registerNav((now) => {
    const dt = Math.min((now - lastNavTime) / 1000, 0.1);
    lastNavTime = now;
    if (activeNavKeys.size === 0) return;

    const r = controls.getActiveRenderer();
    const baseScale = (r && r.camera) ? Math.max(r.camera.distance * 1.5, 1.0) : 4.0;
    const moveSpeed = baseScale * dt;
    let fwd = 0, right = 0, zoom = 0;

    if (activeNavKeys.has('KeyW') || activeNavKeys.has('ArrowUp')) fwd += moveSpeed;
    if (activeNavKeys.has('KeyS') || activeNavKeys.has('ArrowDown')) fwd -= moveSpeed;
    if (activeNavKeys.has('KeyD') || activeNavKeys.has('ArrowRight')) right += moveSpeed;
    if (activeNavKeys.has('KeyA') || activeNavKeys.has('ArrowLeft')) right -= moveSpeed;
    if (activeNavKeys.has('Equal') || activeNavKeys.has('NumpadAdd')) zoom += 3.5 * dt;
    if (activeNavKeys.has('Minus') || activeNavKeys.has('NumpadSubtract')) zoom -= 3.5 * dt;

    if (r && r.camera) {
      const cam = r.camera;
      if (fwd !== 0 || right !== 0) {
        const cy = Math.cos(cam.yaw), sy = Math.sin(cam.yaw);
        if (BglState.isFlyMode) {
          const cp = Math.cos(cam.pitch), sp = Math.sin(cam.pitch);
          cam.target[0] += (-cp * sy * fwd + cy * right);
          cam.target[1] += (-sp * fwd);
          cam.target[2] += (-cp * cy * fwd - sy * right);
        } else {
          cam.target[0] += (-sy * fwd + cy * right);
          cam.target[2] += (-cy * fwd - sy * right);
        }
      }
      if (zoom !== 0) {
        clampCameraZoom(cam, Math.max(0.5, 1.0 - zoom * 0.25));
      }
    }
    if (fwd !== 0 || right !== 0) BglWasmBridge.call('bgl_camera_move', fwd, right, 0);
    if (zoom !== 0) BglWasmBridge.call('bgl_camera_zoom', zoom);
  });

  const canvas = document.getElementById('canvas');
  if (canvas) {
    let isPointerDown = false;
    let isDragging = false;
    let startX = 0, startY = 0;
    canvas.addEventListener('mousedown', (e) => {
      isPointerDown = true;
      isDragging = false;
      startX = e.clientX;
      startY = e.clientY;
    });
    window.addEventListener('mousemove', (e) => {
      if (isPointerDown && Math.hypot(e.clientX - startX, e.clientY - startY) > 6) {
        isDragging = true;
      }
    });
    window.addEventListener('mouseup', () => {
      isPointerDown = false;
    });
    canvas.addEventListener('click', (e) => {
      if (isDragging) return;
      const rect = canvas.getBoundingClientRect();
      controls.pickSceneAt(e.clientX - rect.left, e.clientY - rect.top, rect.width, rect.height);
    });
  }

  let lastGamepadConnected = false;
  let prevBtnA = 0, prevBtnY = 0;
  const gamepadBadge = BglUI.gamepadBadge || document.getElementById('gamepad-badge');
  const gamepadLabel = BglUI.gamepadLabel || document.getElementById('gamepad-label');

  BglFrameScheduler.registerGamepad(() => {
    if (!navigator.getGamepads) return;
    const gamepads = navigator.getGamepads();
    let activePad = null;
    for (const gp of gamepads) {
      if (gp && gp.connected) { activePad = gp; break; }
    }
    if (activePad) {
      const isDualSense = /dualsense|054c|ps5|playstation/i.test(activePad.id);
      const padTitle = isDualSense ? 'PS5 DualSense Controller' : `${activePad.id.split('(')[0].trim() || 'Gamepad'}`;
      if (!lastGamepadConnected) {
        lastGamepadConnected = true;
        if (gamepadBadge) gamepadBadge.style.display = 'inline-flex';
        if (gamepadLabel) gamepadLabel.textContent = isDualSense ? '🎮 PS5 DualSense Active' : `${padTitle} Active`;
        BglNotifier.show({
          type: 'success',
          title: isDualSense ? 'PS5 Controller Detected' : 'Gamepad Connected',
          message: `${padTitle} connected. PS5 cinematic response curve active.`
        });
      }

      const deadzone = 0.12;
      const lx = Math.abs(activePad.axes[0] || 0) > deadzone ? activePad.axes[0] : 0;
      const ly = Math.abs(activePad.axes[1] || 0) > deadzone ? activePad.axes[1] : 0;
      let rx = Math.abs(activePad.axes[2] || 0) > deadzone ? activePad.axes[2] : 0;
      let ry = Math.abs(activePad.axes[3] || 0) > deadzone ? activePad.axes[3] : 0;

      const rMag = Math.hypot(rx, ry);
      if (rMag > 0.001) {
        const curvedMag = Math.pow(Math.min(rMag, 1.0), 2.1);
        rx = (rx / rMag) * curvedMag;
        ry = (ry / rMag) * curvedMag * 0.70;
      }

      const lt = activePad.buttons[6] ? activePad.buttons[6].value : 0;
      const rt = activePad.buttons[7] ? activePad.buttons[7].value : 0;
      const btnA = activePad.buttons[0] && activePad.buttons[0].pressed ? 1 : 0;
      const btnB = activePad.buttons[1] && activePad.buttons[1].pressed ? 1 : 0;
      const btnX = activePad.buttons[2] && activePad.buttons[2].pressed ? 1 : 0;
      const btnY = activePad.buttons[3] && activePad.buttons[3].pressed ? 1 : 0;

      if (r && r.camera) {
        const cam = r.camera;
        applyCameraOrbitDelta(cam, rx, ry, 0.03, 0.02);
        if (lx !== 0 || ly !== 0) {
          const cy = Math.cos(cam.yaw), sy = Math.sin(cam.yaw);
          const sp = Math.max(0.02, cam.distance * 0.02);
          cam.target[0] += (cy * lx + sy * ly) * sp;
          cam.target[2] += (-sy * lx + cy * ly) * sp;
        }
        if (rt > 0.05 || lt > 0.05) {
          clampCameraZoom(cam, 1.0 - (rt - lt) * 0.025);
        }
      }
      if (btnA && !prevBtnA) controls.frameAll();
      if (btnY && !prevBtnY) controls.toggleTurntable();
      prevBtnA = btnA;
      prevBtnY = btnY;

      BglWasmBridge.call('bgl_gamepad_state', lx, ly, rx, ry, lt, rt, btnA, btnB, btnX, btnY);
    } else if (lastGamepadConnected) {
      lastGamepadConnected = false;
      prevBtnA = 0;
      prevBtnY = 0;
      if (gamepadBadge) gamepadBadge.style.display = 'none';
      BglNotifier.show({ type: 'info', title: 'Gamepad Disconnected', message: 'Game controller has been disconnected.' });
    }
  });
}
