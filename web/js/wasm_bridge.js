/**
 * @file js/wasm_bridge.js
 * @brief Unified rAF frame scheduler and WebAssembly engine runtime bridge.
 */
import { BglLogger } from './logger.js';
import { BglNotifier } from './notifier.js';
import { BglState, BglUI } from './state.js';

export const BglFrameScheduler = {
  _started: false,
  _rendererStep: null,
  _navStep: null,
  _gamepadStep: null,
  _fpsStep: null,
  _lastErrorMs: 0,

  registerRenderer(fn) { this._rendererStep = fn; this.start(); },
  registerNav(fn) { this._navStep = fn; this.start(); },
  registerGamepad(fn) { this._gamepadStep = fn; this.start(); },
  registerFps(fn) { this._fpsStep = fn; this.start(); },

  _safeCall(fn, now) {
    if (!fn) return;
    try {
      fn(now);
    } catch (err) {
      const curMs = performance.now();
      if (curMs - this._lastErrorMs > 2000) {
        this._lastErrorMs = curMs;
        BglLogger.error('FrameScheduler', 'Uncaught frame callback exception:', err && err.message ? err.message : err);
      }
    }
  },

  start() {
    if (this._started || typeof requestAnimationFrame !== 'function') return;
    this._started = true;
    const tick = (now) => {
      this._safeCall(this._navStep, now);
      this._safeCall(this._gamepadStep, now);
      this._safeCall(this._rendererStep, now);
      this._safeCall(this._fpsStep, now);
      requestAnimationFrame(tick);
    };
    requestAnimationFrame(tick);
  }
};

export const BglWasmBridge = {
  /**
   * Safely invoke an exported WASM function if loaded and present.
   * @param {string} fnName
   * @param {...*} args
   * @returns {*}
   */
  call(fnName, ...args) {
    const exp = BglState.wasmExports;
    if (exp && typeof exp[fnName] === 'function') {
      return exp[fnName](...args);
    }
    return undefined;
  },

  /**
   * Synchronize host BglState toggles and camera parameters into the WASM module.
   */
  syncToWasm() {
    const wModeMap = { none: 0, rain: 1, snow: 2, fog: 3, smoke: 4 };
    const wModeIdx = (BglState.weatherMode && wModeMap[BglState.weatherMode] !== undefined)
      ? wModeMap[BglState.weatherMode]
      : 0;
    this.call('bgl_set_show_bbox', BglState.isBboxActive ? 1 : 0);
    this.call('bgl_set_ao_intensity', BglState.isAOActive ? BglState.aoIntensity : 0.0);
    this.call('bgl_set_ssao_intensity', BglState.ssaoIntensity);
    this.call('bgl_set_bloom_intensity', BglState.bloomIntensity);
    this.call('bgl_set_bump_scale', BglState.bumpScale);
    this.call('bgl_set_parallax_scale', BglState.pomScale);
    this.call('bgl_set_lens_flare_intensity', BglState.flareIntensity);
    this.call('bgl_set_weather_mode', wModeIdx);
    this.call('bgl_set_weather_intensity', BglState.weatherIntensity !== undefined ? BglState.weatherIntensity : 1.0);
    this.call('bgl_set_wind_strength', BglState.windStrength !== undefined ? BglState.windStrength : 0.3);
    this.call('bgl_set_turntable_speed', BglState.turntableSpeed !== undefined ? BglState.turntableSpeed : 0.35);
    this.call('bgl_set_time_of_day', BglState.timeOfDay);
    this.call('bgl_set_day_night_speed', BglState.dayNightSpeed);
    this.call('bgl_set_lod_bias', BglState.lodBias);
    this.call('bgl_set_debug_view', BglState.debugViewMode | 0);
  },

  /**
   * Compile and instantiate the WebAssembly runtime engine.
   */
  async init() {
    BglLogger.timeStart('Wasm-Init');
    BglUI.setProgress(20, 'Preparing WebAssembly runtime environment...');

    if (typeof WebAssembly === 'undefined' || !WebAssembly.instantiate) {
      const msg = 'WebAssembly is not supported or execution is disabled in this browser.';
      BglNotifier.error('WebAssembly Unsupported', msg);
      BglUI.setProgress(100, msg);
      return false;
    }

    try {
      const memory = new WebAssembly.Memory({ initial: 256, maximum: 1024 });
      BglState.wasmMemory = memory;

      const importObject = { env: { memory } };
      const wasmUrl = 'dist/bgl_engine.wasm';
      let instantiateResult = null;

      if (typeof WebAssembly.instantiateStreaming === 'function') {
        try {
          BglLogger.log('Wasm', `Streaming WebAssembly compilation via WebAssembly.instantiateStreaming('${wasmUrl}')...`);
          BglUI.setProgress(40, 'Streaming & compiling WebAssembly module in background...');
          instantiateResult = await WebAssembly.instantiateStreaming(fetch(wasmUrl), importObject);
          BglLogger.log('Wasm', 'WebAssembly streaming compilation succeeded.');
        } catch (streamErr) {
          BglLogger.warn('Wasm', `instantiateStreaming failed (${streamErr.message}), falling back to ArrayBuffer download...`);
        }
      }

      if (!instantiateResult) {
        BglUI.setProgress(50, 'Fetching WebAssembly binary buffer...');
        const response = await fetch(wasmUrl);
        if (!response.ok) {
          throw new Error(`HTTP ${response.status} (${response.statusText}) while fetching '${wasmUrl}'`);
        }
        const bytes = await response.arrayBuffer();
        BglLogger.log('Wasm', `Compiling WebAssembly from ArrayBuffer (${bytes.byteLength} bytes)...`);
        BglUI.setProgress(75, 'Compiling WebAssembly module...');
        instantiateResult = await WebAssembly.instantiate(bytes, importObject);
      }

      BglState.wasmExports = instantiateResult.instance.exports;
      BglLogger.log('Wasm', 'WebAssembly instance successfully created.');

      if (BglState.wasmExports && BglState.wasmExports.bgl_init) {
        BglLogger.log('Wasm', `Calling bgl_init(${window.innerWidth}, ${window.innerHeight})...`);
        BglState.wasmExports.bgl_init(window.innerWidth, window.innerHeight);
        this.syncToWasm();
      }

      BglLogger.timeEnd('Wasm', 'Wasm-Init', 'WebAssembly engine runtime initialized');
      BglUI.setProgress(100, 'WebAssembly engine initialized and ready.');
      return true;
    } catch (err) {
      BglLogger.error('Wasm', 'Initialization failure:', err);
      BglNotifier.error(
        'WebAssembly Engine Initialization Failed',
        `Could not instantiate the engine runtime: ${err.message}`,
        err.stack || String(err)
      );
      BglUI.setProgress(100, 'WebAssembly initialization failed.');
      return false;
    }
  },

  /**
   * Push raw model buffer into C++ WebAssembly heap memory.
   */
  sendBufferToWasm(name, arrayBuffer) {
    const exp = BglState.wasmExports;
    if (exp && typeof exp.bgl_reset_scene === 'function') {
      exp.bgl_reset_scene();
    }
    if (!exp || typeof exp.malloc !== 'function' || typeof exp.free !== 'function' ||
        typeof exp.bgl_load_file_buffer !== 'function' || !BglState.wasmMemory || !BglState.wasmMemory.buffer) {
      return false;
    }

    try {
      const uint8 = new Uint8Array(arrayBuffer);
      if (uint8.length >= 64 * 1024 * 1024) {
        BglLogger.log('Wasm', `Buffer '${name}' exceeds 64 MiB WASM heap ceiling. Model renders directly via WebGPU.`);
        return false;
      }

      const bufPtr = BglState.wasmExports.malloc(uint8.length);
      if (!bufPtr) {
        BglLogger.log('Wasm', `Wasm heap memory limit reached for '${name}' (${(uint8.length / (1024 * 1024)).toFixed(1)} MB). Model renders directly via WebGPU.`);
        return false;
      }

      const nameBytes = new TextEncoder().encode(name + '\0');
      const namePtr = BglState.wasmExports.malloc(nameBytes.length);
      if (!namePtr) {
        BglState.wasmExports.free(bufPtr);
        return false;
      }

      try {
        const heap = new Uint8Array(BglState.wasmMemory.buffer);
        heap.set(uint8, bufPtr);
        heap.set(nameBytes, namePtr);
        BglState.wasmExports.bgl_load_file_buffer(namePtr, bufPtr, uint8.length);
      } finally {
        BglState.wasmExports.free(namePtr);
        BglState.wasmExports.free(bufPtr);
      }
      BglLogger.log('Wasm', `Successfully ingested model '${name}' (${uint8.length.toLocaleString()} bytes) into engine memory`);
      return true;
    } catch (err) {
      BglLogger.warn('Wasm', `Notice feeding buffer '${name}' to Wasm:`, err.message || err);
      return false;
    }
  }
};

globalThis.BglFrameScheduler = BglFrameScheduler;
globalThis.BglWasmBridge = BglWasmBridge;
