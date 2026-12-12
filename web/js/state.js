/**
 * @file js/state.js
 * @brief Central reactive engine telemetry state and DOM UI element cache.
 */

export const BglState = {
  backend: 'webgpu',
  wasmExports: null,
  wasmMemory: null,
  currentGltf: null,
  currentModelBuffer: null,
  currentModelName: 'ToyCar.glb',
  selectedNodeIndex: null,

  isBboxActive: true,
  isQuadtreeActive: false,
  isSkyboxActive: true,
  isHudActive: true,
  isBumpActive: true,
  isPomActive: true,
  isMipmapsActive: true,
  isShadowsActive: true,
  isReflectionsActive: true,
  isAOActive: true,
  isSsaoActive: true,
  isBloomActive: true,
  isFlareActive: true,
  aoIntensity: 1.0,
  ssaoIntensity: 0.75,
  bloomIntensity: 0.65,
  bumpScale: 1.5,
  pomScale: 0.035,
  flareIntensity: 0.75,
  weatherMode: 'none',
  weatherIntensity: 1.0,
  windStrength: 0.30,
  timeOfDay: 14.0,
  isDayNightCycleActive: false,
  dayNightSpeed: 1.0,
  isLodActive: true,
  isAutoLodActive: false,
  isOcclusionActive: true,
  isFlyMode: false,
  isTurntableActive: false,
  lodBias: 1.0,
  debugViewMode: 0,
};

export const BglUI = {
  pBar: document.getElementById('progress-bar'),
  sText: document.getElementById('status-text'),
  dropZone: document.getElementById('drop-zone'),
  dropText: document.getElementById('drop-text'),
  treePanel: document.getElementById('node-tree-panel'),
  treePill: document.getElementById('tree-toggle-pill'),

  btnBbox: document.getElementById('btn-bbox'),
  btnQuadtree: document.getElementById('btn-quadtree'),
  btnSkybox: document.getElementById('btn-skybox'),
  btnHud: document.getElementById('btn-hud'),
  btnBump: document.getElementById('btn-bump'),
  btnPom: document.getElementById('btn-pom'),
  btnMipmaps: document.getElementById('btn-mipmaps'),
  btnShadows: document.getElementById('btn-shadows'),
  btnReflections: document.getElementById('btn-reflections'),
  btnAO: document.getElementById('btn-ao'),
  btnSSAO: document.getElementById('btn-ssao'),
  btnBloom: document.getElementById('btn-bloom'),
  btnFlare: document.getElementById('btn-flare'),
  btnDayNight: document.getElementById('btn-day-night'),
  btnWeatherNone: document.getElementById('btn-weather-none'),
  btnWeatherRain: document.getElementById('btn-weather-rain'),
  btnWeatherSnow: document.getElementById('btn-weather-snow'),
  btnWeatherFog: document.getElementById('btn-weather-fog'),
  btnWeatherSmoke: document.getElementById('btn-weather-smoke'),

  elDims: document.getElementById('aabb-dims'),
  elMin: document.getElementById('aabb-min'),
  elMax: document.getElementById('aabb-max'),
  elCenter: document.getElementById('aabb-center'),
  elPrims: document.getElementById('aabb-prims'),
  elLodTelemetry: document.getElementById('lod-telemetry'),
  sliderLodBias: document.getElementById('slider-lod-bias'),
  valLodBias: document.getElementById('val-lod-bias'),
  sliderTimeOfDay: document.getElementById('slider-time-of-day'),
  valTimeOfDay: document.getElementById('val-time-of-day'),
  hudFpsPill: document.getElementById('hud-fps-pill'),
  modelNameLabel: document.getElementById('model-name-label'),
  nodeCountBadge: document.getElementById('node-count-badge'),
  gamepadBadge: document.getElementById('gamepad-badge'),
  gamepadLabel: document.getElementById('gamepad-label'),

  setProgress(percent, msg) {
    if (this.pBar) {
      const p = Math.min(100, Math.max(0, percent));
      this.pBar.style.width = `${p}%`;
      const container = this.pBar.parentElement;
      if (container) {
        if (p >= 100) {
          setTimeout(() => { container.classList.add('ready'); }, 500);
        } else {
          container.classList.remove('ready');
        }
      }
    }
    if (this.sText && msg) {
      this.sText.textContent = msg;
      this.sText.style.color = '#cbd5e1';
    }
  },

  setStatusText(msg, isError = false) {
    if (this.sText) {
      this.sText.textContent = msg;
      this.sText.style.color = isError ? '#fb7185' : '#cbd5e1';
    }
  },

  setActiveModelButton(modelName) {
    const select = document.getElementById('model-select');
    if (select) {
      let matched = false;
      for (const opt of select.options) {
        if (opt.value && (opt.value.includes(modelName) || opt.textContent.includes(modelName))) {
          select.value = opt.value;
          matched = true;
          break;
        }
      }
      if (!matched && modelName) {
        let customOpt = Array.from(select.options).find(o => o.value === modelName);
        if (!customOpt) {
          customOpt = document.createElement('option');
          customOpt.value = modelName;
          customOpt.textContent = `Custom: ${modelName}`;
          select.appendChild(customOpt);
        }
        select.value = modelName;
      }
    }
  }
};

globalThis.BglState = BglState;
globalThis.BglUI = BglUI;
