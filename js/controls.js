/**
 * @file js/controls.js
 * @brief Studio HUD toggles, sliders, camera/gamepad/keyboard navigation, 3D picking, and inspector controls.
 */
(() => {
  'use strict';

  const {
    BglLogger,
    BglNotifier,
    BglState,
    BglUI,
    BglWasmBridge,
    BglGltf,
    BglWebGpuRenderer,
    BglSceneTools,
    BglFrameScheduler,
  } = globalThis;

  function getActiveRenderer() {
    if (BglWebGpuRenderer && BglWebGpuRenderer.isActive) return BglWebGpuRenderer;
    return null;
  }

  function applyChipVisual(btn, active) {
    if (!btn) return;
    btn.classList.toggle('active', active);
    btn.style.background = active ? 'rgba(2, 132, 199, 0.25)' : '#1e293b';
  }

  function toggleStateFlag({ stateKey, btnId, uiKey, label, wasmFn, onChanged }) {
    const next = !BglState[stateKey];
    BglState[stateKey] = next;
    const btn = (btnId ? document.getElementById(btnId) : null) || (uiKey && BglUI ? BglUI[uiKey] : null);
    applyChipVisual(btn, next);
    if (onChanged) onChanged(next);
    BglLogger.log('Engine', `Toggle ${label}: ${next ? 'ENABLED' : 'DISABLED'}`);
    BglWasmBridge.call(wasmFn);
    return next;
  }

  function syncCameraToWasm(cam) {
    if (!cam) return;
    BglWasmBridge.call('bgl_camera_set', cam.yaw, cam.pitch, cam.distance, cam.target[0], cam.target[1], cam.target[2]);
  }

  // ============================================================================
  // Dropdowns, Animations & Scene Hierarchy Tree
  // ============================================================================
  function updateCameraDropdown(gltf) {
    const select = document.getElementById('camera-select');
    if (!select) return;
    select.textContent = '';
    const defOpt = document.createElement('option');
    defOpt.value = '-1';
    defOpt.textContent = 'Default Interactive Camera';
    select.appendChild(defOpt);
    const wasmCount = BglWasmBridge.call('bgl_get_camera_count') || 0;
    const cameras = (gltf && Array.isArray(gltf.cameras)) ? gltf.cameras : [];
    const count = Math.max(cameras.length, wasmCount);
    for (let i = 0; i < count; ++i) {
      const opt = document.createElement('option');
      opt.value = String(i);
      opt.textContent = (cameras[i] && cameras[i].name) ? cameras[i].name : `glTF Camera #${i}`;
      select.appendChild(opt);
    }
  }

  function updateAnimationDropdown() {
    const select = document.getElementById('animation-select');
    const playBtn = document.getElementById('btn-anim-play');
    const animSection = document.getElementById('animation-controls-group');
    if (!select) return;
    const anims = BglWebGpuRenderer.animations || [];
    select.textContent = '';
    if (anims.length === 0) {
      const opt = document.createElement('option');
      opt.value = '-1';
      opt.textContent = 'No Animations';
      select.appendChild(opt);
      select.disabled = true;
      if (playBtn) playBtn.disabled = true;
      if (animSection) animSection.style.opacity = '0.6';
      return;
    }
    select.disabled = false;
    if (playBtn) {
      playBtn.disabled = false;
      playBtn.textContent = BglWebGpuRenderer.animationPlaying ? 'Pause' : 'Play';
      playBtn.classList.toggle('active', BglWebGpuRenderer.animationPlaying);
    }
    if (animSection) animSection.style.opacity = '1';
    anims.forEach((anim, idx) => {
      const opt = document.createElement('option');
      opt.value = String(idx);
      opt.textContent = `${anim.name} (${anim.duration.toFixed(2)}s)`;
      if (idx === BglWebGpuRenderer.activeAnimationIndex) opt.selected = true;
      select.appendChild(opt);
    });
  }

  function onAnimationSelected(value) {
    const idx = parseInt(value, 10);
    BglWebGpuRenderer.setAnimation(idx);
    BglWasmBridge.call('bgl_set_animation', idx);
    const playBtn = document.getElementById('btn-anim-play');
    if (playBtn) {
      playBtn.textContent = BglWebGpuRenderer.animationPlaying ? 'Pause' : 'Play';
      playBtn.classList.toggle('active', BglWebGpuRenderer.animationPlaying);
    }
  }

  function toggleAnimationPlayback() {
    const next = !BglWebGpuRenderer.animationPlaying;
    BglWebGpuRenderer.setAnimationPlaying(next);
    BglWasmBridge.call('bgl_set_animation_playing', next ? 1 : 0);
    const playBtn = document.getElementById('btn-anim-play');
    if (playBtn) {
      playBtn.textContent = next ? 'Pause' : 'Play';
      playBtn.classList.toggle('active', next);
    }
  }

  function onAnimationSpeedSlider(value) {
    const spd = Math.max(0.0, Math.min(3.0, parseFloat(value) || 0.0));
    BglWebGpuRenderer.animationSpeed = spd;
    const label = document.getElementById('val-anim-speed');
    if (label) label.textContent = `${spd.toFixed(2)}x`;
  }

  // ============================================================================
  // Render Feature Toggles & Parameter Sliders
  // ============================================================================
  const toggleBBox = () => toggleStateFlag({
    stateKey: 'isBboxActive',
    btnId: 'btn-bbox',
    uiKey: 'btnBbox',
    label: 'Bounding Boxes',
    wasmFn: 'bgl_toggle_bbox',
    onChanged: (next) => {
      const r = getActiveRenderer();
      if (r) r.showBBox = next;
    }
  });

  const toggleQuadtree = () => toggleStateFlag({
    stateKey: 'isQuadtreeActive', btnId: 'btn-quadtree', uiKey: 'btnQuadtree',
    label: 'Quadtree Bounds', wasmFn: 'bgl_toggle_quadtree'
  });

  const toggleOcclusion = () => toggleStateFlag({
    stateKey: 'isOcclusionActive', btnId: 'btn-occlusion', uiKey: 'btnOcclusion',
    label: 'Occlusion Culling', wasmFn: 'bgl_toggle_occlusion'
  });

  const toggleSkybox = () => toggleStateFlag({
    stateKey: 'isSkyboxActive', btnId: 'btn-skybox', uiKey: 'btnSkybox',
    label: 'Skybox', wasmFn: 'bgl_toggle_skybox'
  });

  function toggleHUD() {
    const next = toggleStateFlag({
      stateKey: 'isHudActive', btnId: 'btn-hud', uiKey: 'btnHud',
      label: 'Debug HUD', wasmFn: 'bgl_toggle_debug_overlay'
    });
    const hud = document.getElementById('ui-hud');
    const minBtn = document.getElementById('btn-minimize-hud');
    if (hud) {
      hud.classList.toggle('minimized', !next);
    }
    if (minBtn) {
      minBtn.textContent = next ? '―' : '+';
      minBtn.title = next ? 'Minimize HUD (O)' : 'Expand HUD (O)';
    }
    return next;
  }

  function toggleHudMinimize() {
    const hud = document.getElementById('ui-hud');
    const minBtn = document.getElementById('btn-minimize-hud');
    if (!hud) return;
    const isMin = hud.classList.toggle('minimized');
    BglState.isHudActive = !isMin;
    applyChipVisual(document.getElementById('btn-hud') || (BglUI && BglUI.btnHud), !isMin);
    if (minBtn) {
      minBtn.textContent = isMin ? '+' : '―';
      minBtn.title = isMin ? 'Expand HUD (O)' : 'Minimize HUD (O)';
    }
    BglWasmBridge.call('bgl_toggle_debug_overlay');
    BglLogger.log('UI', `HUD panel: ${isMin ? 'MINIMIZED' : 'EXPANDED'}`);
  }

  const toggleBump = () => toggleStateFlag({
    stateKey: 'isBumpActive', btnId: 'btn-bump', uiKey: 'btnBump',
    label: 'Bump & Normal Mapping', wasmFn: 'bgl_toggle_bump'
  });

  const toggleMipmaps = () => toggleStateFlag({
    stateKey: 'isMipmapsActive',
    btnId: 'btn-mipmaps',
    uiKey: 'btnMipmaps',
    label: '16x Anisotropic Mipmapping',
    wasmFn: 'bgl_toggle_mipmaps',
    onChanged: (next) => {
      const r = getActiveRenderer();
      if (r && typeof r.setMipmapsEnabled === 'function') r.setMipmapsEnabled(next);
    }
  });

  const toggleShadows = () => toggleStateFlag({
    stateKey: 'isShadowsActive', btnId: 'btn-shadows', uiKey: 'btnShadows',
    label: 'PCF & Contact Shadows', wasmFn: 'bgl_toggle_shadows'
  });

  const toggleReflections = () => toggleStateFlag({
    stateKey: 'isReflectionsActive', btnId: 'btn-reflections', uiKey: 'btnReflections',
    label: 'Cubemap IBL Reflections', wasmFn: 'bgl_toggle_reflections'
  });

  const toggleAO = () => toggleStateFlag({
    stateKey: 'isAOActive',
    btnId: 'btn-ao',
    uiKey: 'btnAO',
    label: 'Ambient Occlusion',
    wasmFn: 'bgl_toggle_ao',
    onChanged: (next) => {
      BglWasmBridge.call('bgl_set_ao_intensity', next ? BglState.aoIntensity : 0.0);
    }
  });

  const togglePOM = () => toggleStateFlag({
    stateKey: 'isPomActive', btnId: 'btn-pom', uiKey: 'btnPom',
    label: 'Parallax Occlusion Mapping (POM)', wasmFn: 'bgl_toggle_pom'
  });

  const toggleLensFlare = () => toggleStateFlag({
    stateKey: 'isFlareActive', btnId: 'btn-flare', uiKey: 'btnFlare',
    label: 'Sun Lens Flares', wasmFn: 'bgl_toggle_lens_flare'
  });

  const toggleSSAO = () => toggleStateFlag({
    stateKey: 'isSsaoActive', btnId: 'btn-ssao', uiKey: 'btnSSAO',
    label: 'Screen-Space Ambient Occlusion (SSAO/GTAO)', wasmFn: 'bgl_toggle_ssao'
  });

  const toggleBloom = () => toggleStateFlag({
    stateKey: 'isBloomActive', btnId: 'btn-bloom', uiKey: 'btnBloom',
    label: 'Emissive HDR Bloom', wasmFn: 'bgl_toggle_bloom'
  });

  const toggleLod = () => toggleStateFlag({
    stateKey: 'isLodActive', btnId: 'btn-lod', uiKey: 'btnLod',
    label: 'Multi-Level Mesh & Shader LOD System', wasmFn: 'bgl_toggle_lod'
  });

  const toggleAutoLod = () => toggleStateFlag({
    stateKey: 'isAutoLodActive', btnId: 'btn-auto-lod', uiKey: 'btnAutoLod',
    label: 'Adaptive 60 FPS Auto-LOD', wasmFn: 'bgl_toggle_auto_lod'
  });

  function updateScalarParam(val, stateKey, labelId, wasmFn, decimals = 2, suffix = '×', signed = false) {
    const num = Number(val);
    BglState[stateKey] = num;
    const label = document.getElementById(labelId);
    if (label) {
      const prefix = (signed && num >= 0) ? '+' : '';
      label.textContent = `${prefix}${num.toFixed(decimals)}${suffix}`;
    }
    BglWasmBridge.call(wasmFn, num);
  }

  const onSsaoSlider = (v) => updateScalarParam(v, 'ssaoIntensity', 'val-ssao-intensity', 'bgl_set_ssao_intensity');
  const onBloomSlider = (v) => updateScalarParam(v, 'bloomIntensity', 'val-bloom-intensity', 'bgl_set_bloom_intensity');
  const onAoSlider = (v) => {
    const num = Number(v);
    BglState.aoIntensity = num;
    const label = document.getElementById('val-ao-intensity');
    if (label) label.textContent = `${num.toFixed(2)}×`;
    BglWasmBridge.call('bgl_set_ao_intensity', BglState.isAOActive ? num : 0.0);
  };
  const onBumpSlider = (v) => updateScalarParam(v, 'bumpScale', 'val-bump-scale', 'bgl_set_bump_scale');
  const onPomSlider = (v) => updateScalarParam(v, 'pomScale', 'val-pom-scale', 'bgl_set_parallax_scale', 3, '');
  const onFlareSlider = (v) => updateScalarParam(v, 'flareIntensity', 'val-flare-intensity', 'bgl_set_lens_flare_intensity');

  // ============================================================================
  // Weather, Day/Night & Diagnostic Views
  // ============================================================================
  function setWeatherMode(mode) {
    const validModes = ['none', 'rain', 'snow', 'fog', 'smoke'];
    if (!validModes.includes(mode)) mode = 'none';
    BglState.weatherMode = mode;

    applyChipVisual(document.getElementById('btn-weather-none') || BglUI.btnWeatherNone, mode === 'none');
    applyChipVisual(document.getElementById('btn-weather-rain') || BglUI.btnWeatherRain, mode === 'rain');
    applyChipVisual(document.getElementById('btn-weather-snow') || BglUI.btnWeatherSnow, mode === 'snow');
    applyChipVisual(document.getElementById('btn-weather-fog') || BglUI.btnWeatherFog, mode === 'fog');
    applyChipVisual(document.getElementById('btn-weather-smoke') || BglUI.btnWeatherSmoke, mode === 'smoke');

    BglLogger.log('Engine', `Atmospheric Weather Mode set to: ${mode.toUpperCase()}`);
    const modeMap = { none: 0, rain: 1, snow: 2, fog: 3, smoke: 4 };
    BglWasmBridge.call('bgl_set_weather_mode', modeMap[mode] || 0);

    if (BglNotifier && BglNotifier.info) {
      const titles = {
        none: 'Clear Skies', rain: 'Rain Storm', snow: 'Snowfall',
        fog: 'Atmospheric Fog', smoke: 'Volumetric Smoke'
      };
      const msgs = {
        none: 'Weather simulation disabled.',
        rain: 'Simulating rain precipitation, droplet ripples & wet surface glaze.',
        snow: 'Simulating drifting snowfall flakes & upward surface accumulation.',
        fog: 'Simulating exponential height/distance mist banks & anisotropic Mie scattering.',
        smoke: 'Simulating rising turbulent FBM smoke plumes & warm ember glow.'
      };
      BglNotifier.info(titles[mode], msgs[mode]);
    }
  }

  const toggleRain = () => setWeatherMode(BglState.weatherMode === 'rain' ? 'none' : 'rain');
  const toggleSnow = () => setWeatherMode(BglState.weatherMode === 'snow' ? 'none' : 'snow');
  const toggleFog = () => setWeatherMode(BglState.weatherMode === 'fog' ? 'none' : 'fog');
  const toggleSmoke = () => setWeatherMode(BglState.weatherMode === 'smoke' ? 'none' : 'smoke');

  function onWeatherIntensitySlider(val) {
    const num = Math.max(0.0, Math.min(2.0, Number(val)));
    updateScalarParam(num, 'weatherIntensity', 'val-weather-intensity', 'bgl_set_weather_intensity');
  }

  function onWindSlider(val) {
    const num = Math.max(-1.0, Math.min(1.0, Number(val)));
    updateScalarParam(num, 'windStrength', 'val-wind-strength', 'bgl_set_wind_strength', 2, '', true);
  }

  function onTimeOfDaySlider(val) {
    let num = Number(val) % 24.0;
    if (num < 0.0) num += 24.0;
    const hrs = Math.floor(num) % 24;
    const mins = Math.round((num - hrs) * 60) % 60;
    const icon = (num >= 7.0 && num < 17.5) ? '☀️' : ((num >= 5.5 && num < 19.5) ? '🌅' : '🌙');
    const label = document.getElementById('val-time-of-day');
    if (label) label.textContent = `${String(hrs).padStart(2, '0')}:${String(mins).padStart(2, '0')} ${icon}`;
    BglState.timeOfDay = num;
    BglWasmBridge.call('bgl_set_time_of_day', num);
  }

  function toggleDayNightCycle() {
    const next = toggleStateFlag({
      stateKey: 'isDayNightCycleActive', btnId: 'btn-day-night', uiKey: 'btnDayNight',
      label: 'Automatic Day/Night Cycle', wasmFn: 'bgl_toggle_day_night_cycle'
    });
    if (BglNotifier && BglNotifier.info) {
      BglNotifier.info(
        next ? 'Day/Night Cycle Active' : 'Day/Night Cycle Paused',
        next ? `Continuous sun & moon diurnal progression (${BglState.dayNightSpeed.toFixed(1)} h/s).` : 'Time of day locked at current position.'
      );
    }
  }

  function onDayNightSpeedSlider(val) {
    const num = Math.max(0.05, Math.min(12.0, Number(val)));
    updateScalarParam(num, 'dayNightSpeed', 'val-day-night-speed', 'bgl_set_day_night_speed', 2, ' h/s');
  }

  const DEBUG_VIEW_NAMES = ['Lit', 'LOD Map', 'Normals', 'PBR', 'UV Grid'];

  function updateDebugViewUi() {
    const mode = BglState.debugViewMode || 0;
    applyChipVisual(document.getElementById('btn-lod-heatmap') || BglUI.btnLodHeatmap, mode === 1);
    const btnView = document.getElementById('btn-debug-view') || BglUI.btnDebugView;
    if (btnView) {
      applyChipVisual(btnView, mode !== 0);
      btnView.textContent = `View: ${DEBUG_VIEW_NAMES[mode] || 'Lit'} [F9]`;
    }
  }

  function onLodBiasSlider(val) {
    const num = Math.max(0.25, Math.min(4.0, Number(val)));
    BglState.lodBias = num;
    const label = document.getElementById('val-lod-bias');
    if (label) label.textContent = `${num.toFixed(2)}×`;
    const slider = document.getElementById('slider-lod-bias');
    if (slider) slider.value = String(num);
    BglWasmBridge.call('bgl_set_lod_bias', num);
  }

  function setDebugView(mode) {
    const clamped = Math.max(0, Math.min(4, Number(mode) | 0));
    BglState.debugViewMode = clamped;
    updateDebugViewUi();
    BglLogger.log('Engine', `Diagnostic Debug View: ${DEBUG_VIEW_NAMES[clamped]}`);
    BglWasmBridge.call('bgl_set_debug_view', clamped);
  }

  const cycleDebugView = () => setDebugView(((BglState.debugViewMode || 0) + 1) % 5);
  const toggleLodHeatmap = () => setDebugView(BglState.debugViewMode === 1 ? 0 : 1);

  // ============================================================================
  // Camera Control, Bookmarks, Picking & Turntable
  // ============================================================================
  function focusSelection() {
    BglLogger.log('Engine', 'Focusing camera on selection / scene bounds');
    const r = getActiveRenderer();
    if (r) {
      if (BglSceneTools && BglSceneTools.frameBounds) {
        BglSceneTools.frameBounds(r);
      }
      syncCameraToWasm(r.camera);
    }
    BglWasmBridge.call('bgl_camera_focus_selection');
  }

  function frameAll() {
    BglLogger.log('Engine', 'Framing all scene geometry');
    const r = getActiveRenderer();
    if (r) {
      if (BglSceneTools && BglSceneTools.frameBounds) {
        BglSceneTools.frameBounds(r);
      }
      syncCameraToWasm(r.camera);
    }
    BglWasmBridge.call('bgl_camera_frame_all');
  }

  function toggleCameraMode() {
    BglState.isFlyMode = !BglState.isFlyMode;
    const btn = document.getElementById('btn-cam-mode');
    if (btn) btn.textContent = BglState.isFlyMode ? 'Mode: Fly [C]' : 'Mode: Orbit [C]';
    BglLogger.log('Engine', `Camera Navigation Mode: ${BglState.isFlyMode ? 'FLY' : 'ORBIT'}`);
    BglWasmBridge.call('bgl_toggle_camera_mode');
  }

  function toggleTurntable() {
    BglState.isTurntableActive = !BglState.isTurntableActive;
    const btn = document.getElementById('btn-turntable');
    if (btn) btn.style.background = BglState.isTurntableActive ? '#0284c7' : '#475569';
    const r = getActiveRenderer();
    if (r) r.turntable = BglState.isTurntableActive;
    BglLogger.log('Engine', `Turntable Autorotation: ${BglState.isTurntableActive ? 'ENABLED' : 'DISABLED'}`);
    BglWasmBridge.call('bgl_toggle_turntable');
  }

  function onTurntableSpeedSlider(val) {
    const num = Number(val);
    BglState.turntableSpeed = num;
    const label = document.getElementById('val-turntable-speed');
    if (label) label.textContent = `${num.toFixed(2)} rad/s`;
    const r = getActiveRenderer();
    if (r) r.turntableSpeed = num;
    BglWasmBridge.call('bgl_set_turntable_speed', num);
  }

  function saveBookmark(slot) {
    const r = getActiveRenderer();
    if (r && r.camera) {
      BglState.cameraBookmarks = BglState.cameraBookmarks || {};
      const cam = r.camera;
      BglState.cameraBookmarks[slot] = {
        target: cam.target.slice(),
        distance: cam.distance,
        yaw: cam.yaw,
        pitch: cam.pitch,
        fov: cam.fov
      };
      syncCameraToWasm(cam);
    }
    BglWasmBridge.call('bgl_camera_save_bookmark', slot);
    if (BglState.cameraBookmarks?.[slot] || (BglState.wasmExports && BglState.wasmExports.bgl_camera_save_bookmark)) {
      BglNotifier.show({ type: 'success', title: 'Bookmark Saved', message: `Saved viewpoint to slot #${slot + 1}` });
    }
  }

  function restoreBookmark(slot) {
    const saved = BglState.cameraBookmarks?.[slot];
    const r = getActiveRenderer();
    if (saved && r && r.camera) {
      const cam = r.camera;
      cam.target[0] = saved.target[0];
      cam.target[1] = saved.target[1];
      cam.target[2] = saved.target[2];
      cam.distance = Math.max(cam.minDistance, Math.min(cam.maxDistance, saved.distance));
      cam.yaw = saved.yaw;
      cam.pitch = Math.max(-1.45, Math.min(1.45, saved.pitch));
      if (Number.isFinite(saved.fov) && saved.fov > 0.1 && saved.fov < Math.PI) {
        cam.fov = saved.fov;
      }
      syncCameraToWasm(cam);
    }
    BglWasmBridge.call('bgl_camera_restore_bookmark', slot);
    if (saved || (BglState.wasmExports && BglState.wasmExports.bgl_camera_restore_bookmark)) {
      BglLogger.log('Engine', `Restored viewpoint bookmark #${slot + 1}`);
    }
  }

  function onCameraSelect(val) {
    const idx = parseInt(val, 10);
    const r = getActiveRenderer();
    if (r && BglSceneTools && BglSceneTools.applyGltfCamera) {
      if (BglSceneTools.applyGltfCamera(r, BglState.currentGltf, idx)) {
        syncCameraToWasm(r.camera);
      }
    }
    BglWasmBridge.call('bgl_select_camera', idx);
    BglLogger.log('Engine', `Selected camera index: ${idx}`);
  }

  function selectTreeNodeByIndex(idx) {
    if (idx < 0) return;
    const row = document.querySelector(`.tree-node-row[data-node-index="${idx}"]`);
    if (row) {
      document.querySelectorAll('.tree-node-row').forEach(r => r.classList.remove('selected'));
      row.classList.add('selected');
      let parent = row.closest('.tree-children');
      while (parent) {
        parent.style.display = 'block';
        const caret = parent.parentElement ? parent.parentElement.querySelector('.tree-toggle-caret') : null;
        if (caret) caret.classList.add('open');
        parent = parent.parentElement ? parent.parentElement.closest('.tree-children') : null;
      }
      if (row.scrollIntoView) row.scrollIntoView({ behavior: 'smooth', block: 'nearest' });
      if (BglState.currentGltf && BglState.currentGltf.nodes && BglState.currentGltf.nodes[idx]) {
        BglGltf.showNodeDetails(idx, BglState.currentGltf.nodes[idx], BglState.currentGltf);
      }
    }
  }

  function pickSceneAt(screenX, screenY, viewportW, viewportH) {
    const r = getActiveRenderer();
    let hitIdx = -1;
    if (r && BglSceneTools && BglSceneTools.pickNodeAtScreenPos) {
      hitIdx = BglSceneTools.pickNodeAtScreenPos(r, screenX, screenY, viewportW, viewportH);
    } else if (BglState.wasmExports && BglState.wasmExports.bgl_pick_node) {
      hitIdx = BglState.wasmExports.bgl_pick_node(screenX, screenY, viewportW, viewportH);
    }

    if (hitIdx >= 0) {
      BglState.selectedNodeIndex = hitIdx;
      BglWasmBridge.call('bgl_select_node', hitIdx);
      selectTreeNodeByIndex(hitIdx);
      BglNotifier.show({ type: 'info', title: 'Object Selected', message: `Picked node #${hitIdx} in 3D scene` });
    } else {
      BglState.selectedNodeIndex = -1;
      BglWasmBridge.call('bgl_clear_selection');
      document.querySelectorAll('.tree-node-row').forEach(row => row.classList.remove('selected'));
      const details = document.getElementById('node-details-footer');
      if (details) details.style.display = 'none';
    }
    return hitIdx;
  }

  // ============================================================================
  // UI Sections & Inspector Controls
  // ============================================================================
  function toggleSection(containerId, chevronId, flexMode = true) {
    const container = document.getElementById(containerId);
    const chevron = document.getElementById(chevronId);
    if (!container) return;
    const isHidden = container.style.display === 'none';
    container.style.display = isHidden ? (flexMode ? 'flex' : 'block') : 'none';
    if (chevron) chevron.textContent = isHidden ? '▾' : '▸';
  }

  const toggleFeaturesSection = () => toggleSection('features-chips-container', 'features-chevron', true);
  const toggleTelemetrySection = () => toggleSection('aabb-telemetry-card', 'telemetry-chevron', false);
  const toggleTuningSection = () => toggleSection('tuning-sliders-container', 'tuning-chevron', true);

  function toggleTreePanel() {
    if (!BglUI.treePanel || !BglUI.treePill) return;
    const isHidden = BglUI.treePanel.style.display === 'none';
    BglUI.treePanel.style.display = isHidden ? 'flex' : 'none';
    BglUI.treePill.style.display = isHidden ? 'none' : 'flex';
    BglLogger.log('UI', `Scene Hierarchy Panel: ${isHidden ? 'OPEN' : 'CLOSED'}`);
  }

  function switchTab(tab) {
    const tabTree = document.getElementById('tab-btn-tree');
    const tabJson = document.getElementById('tab-btn-json');
    const viewTree = document.getElementById('tree-container');
    const viewJson = document.getElementById('json-container');
    if (!tabTree || !tabJson || !viewTree || !viewJson) return;

    const showTree = tab === 'tree';
    tabTree.classList.toggle('active', showTree);
    tabJson.classList.toggle('active', !showTree);
    viewTree.style.display = showTree ? 'block' : 'none';
    viewJson.style.display = showTree ? 'none' : 'block';
    BglLogger.log('UI', `Switched inspector view to: ${tab}`);
  }

  function filterNodes(query) {
    const q = String(query || '').trim().toLowerCase();
    const wrappers = document.querySelectorAll('.tree-node-wrapper');
    if (!q) {
      wrappers.forEach(w => { w.style.display = ''; });
      return;
    }
    wrappers.forEach(w => { w.style.display = 'none'; });
    wrappers.forEach(w => {
      const name = (w.dataset && w.dataset.name) ? w.dataset.name : '';
      if (name.includes(q)) {
        let cur = w;
        while (cur) {
          if (cur.classList && cur.classList.contains('tree-node-wrapper')) {
            cur.style.display = '';
          }
          cur = cur.parentElement;
        }
      }
    });
  }

  // ============================================================================
  // Keyboard Navigation, Canvas Picking & Gamepad Polling
  // ============================================================================
  function registerNavigationAndInput(onEscapePressed) {
    const activeNavKeys = new Set();
    const navKeyCodes = new Set([
      'KeyW', 'KeyS', 'KeyA', 'KeyD',
      'ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight',
      'Equal', 'Minus', 'NumpadAdd', 'NumpadSubtract'
    ]);

    window.addEventListener('keydown', (e) => {
      const activeTag = document.activeElement ? document.activeElement.tagName : '';
      if (activeTag === 'INPUT' || activeTag === 'TEXTAREA' || activeTag === 'SELECT') return;

      if (!e.altKey && !e.metaKey && e.key >= '1' && e.key <= '9') {
        const slot = parseInt(e.key, 10) - 1;
        if (e.ctrlKey) {
          e.preventDefault();
          saveBookmark(slot);
        } else {
          restoreBookmark(slot);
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
      switch (key) {
        case 'F': focusSelection(); break;
        case 'HOME': frameAll(); break;
        case 'C': toggleCameraMode(); break;
        case 'T': toggleTurntable(); break;
        case 'B': toggleBBox(); break;
        case 'Z': toggleBloom(); break;
        case 'Q': toggleQuadtree(); break;
        case 'H': toggleOcclusion(); break;
        case 'K': toggleSkybox(); break;
        case 'O':
        case 'F3': toggleHUD(); break;
        case 'N': toggleTreePanel(); break;
        case 'V': toggleBump(); break;
        case 'P': togglePOM(); break;
        case 'J': toggleLensFlare(); break;
        case 'L': toggleMipmaps(); break;
        case 'M': toggleShadows(); break;
        case 'R': toggleReflections(); break;
        case 'U': toggleAO(); break;
        case 'G': toggleSSAO(); break;
        case 'X': toggleRain(); break;
        case 'Y': toggleSnow(); break;
        case 'F6': toggleFog(); break;
        case 'F7': toggleSmoke(); break;
        case 'I':
        case 'F8': toggleDayNightCycle(); break;
        case 'F9': cycleDebugView(); break;
        case 'F10': toggleLodHeatmap(); break;
        case 'F11': toggleLod(); break;
        case 'F12': toggleAutoLod(); break;
        case ';': onLodBiasSlider((BglState.lodBias || 1.0) - 0.15); break;
        case '\'': onLodBiasSlider((BglState.lodBias || 1.0) + 0.15); break;
        case '+':
        case '=':
          if (!e.repeat) {
            const r = getActiveRenderer();
            if (r && r.camera) {
              r.camera.distance = Math.max(r.camera.minDistance, Math.min(r.camera.maxDistance, r.camera.distance * 0.9));
            }
            BglWasmBridge.call('bgl_camera_zoom', 0.8);
          }
          break;
        case '-':
        case '_':
          if (!e.repeat) {
            const r = getActiveRenderer();
            if (r && r.camera) {
              r.camera.distance = Math.max(r.camera.minDistance, Math.min(r.camera.maxDistance, r.camera.distance * 1.1));
            }
            BglWasmBridge.call('bgl_camera_zoom', -0.8);
          }
          break;
        case 'ESCAPE':
          if (onEscapePressed) onEscapePressed();
          break;
        default: break;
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

      const r = getActiveRenderer();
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
          const scale = Math.max(0.5, 1.0 - zoom * 0.25);
          cam.distance = Math.max(cam.minDistance, Math.min(cam.maxDistance, cam.distance * scale));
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
        pickSceneAt(e.clientX - rect.left, e.clientY - rect.top, rect.width, rect.height);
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

        const r = getActiveRenderer();
        if (r && r.camera) {
          const cam = r.camera;
          cam.yaw += rx * 0.03;
          cam.pitch = Math.max(-1.45, Math.min(1.45, cam.pitch - ry * 0.02));
          if (lx !== 0 || ly !== 0) {
            const cy = Math.cos(cam.yaw), sy = Math.sin(cam.yaw);
            const sp = Math.max(0.02, cam.distance * 0.02);
            cam.target[0] += (cy * lx + sy * ly) * sp;
            cam.target[2] += (-sy * lx + cy * ly) * sp;
          }
          if (rt > 0.05 || lt > 0.05) {
            const zoomFactor = 1.0 - (rt - lt) * 0.025;
            cam.distance = Math.max(cam.minDistance, Math.min(cam.maxDistance, cam.distance * zoomFactor));
          }
        }
        if (btnA && !prevBtnA) frameAll();
        if (btnY && !prevBtnY) toggleTurntable();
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

  const controlExports = {
    getActiveRenderer,
    updateCameraDropdown,
    updateAnimationDropdown,
    onAnimationSelected,
    toggleAnimationPlayback,
    onAnimationSpeedSlider,
    toggleBBox,
    toggleQuadtree,
    toggleOcclusion,
    toggleSkybox,
    toggleHUD,
    toggleHudMinimize,
    toggleBump,
    toggleMipmaps,
    toggleShadows,
    toggleReflections,
    toggleAO,
    togglePOM,
    toggleLensFlare,
    toggleSSAO,
    toggleBloom,
    toggleLod,
    toggleAutoLod,
    onSsaoSlider,
    onBloomSlider,
    onAoSlider,
    onBumpSlider,
    onPomSlider,
    onFlareSlider,
    setWeatherMode,
    toggleRain,
    toggleSnow,
    toggleFog,
    toggleSmoke,
    onWeatherIntensitySlider,
    onWindSlider,
    focusSelection,
    frameAll,
    toggleCameraMode,
    toggleTurntable,
    onTurntableSpeedSlider,
    onTimeOfDaySlider,
    toggleDayNightCycle,
    onDayNightSpeedSlider,
    onLodBiasSlider,
    setDebugView,
    cycleDebugView,
    toggleLodHeatmap,
    saveBookmark,
    restoreBookmark,
    onCameraSelect,
    selectTreeNodeByIndex,
    pickSceneAt,
    toggleFeaturesSection,
    toggleTelemetrySection,
    toggleTuningSection,
    toggleTreePanel,
    switchTab,
    filterNodes,
    registerNavigationAndInput,
  };

  globalThis.BglControls = controlExports;
  if (typeof window !== 'undefined') {
    Object.assign(window, controlExports);
  }
})();
