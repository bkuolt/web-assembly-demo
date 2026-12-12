/**
 * @file app.js
 * @brief bgl-Engine Web Viewer coordinator: model ingestion, event delegation & bootstrap.
 */
import { BglLogger } from './js/logger.js';
import { BglNotifier } from './js/notifier.js';
import { BglState, BglUI } from './js/state.js';
import { BglModelCache, BglLoadingScreen, BglNetwork } from './js/network.js';
import { BglFrameScheduler, BglWasmBridge } from './js/wasm_bridge.js';
import { BglGltf } from './js/gltf.js';
import { BglWebGpuRenderer } from './js/renderer.js';
import { BglControls } from './js/controls.js';
import { BglCompat, checkBrowserCompatibility, showCompatibilityWarning, dismissCompatWarning, copyCompatText } from './js/compat.js';

  let activeModelRequestId = 0;

  async function ingestModel(name, arrayBuffer, reqId = null, baseUrl = null) {
    if (reqId !== null && reqId !== activeModelRequestId) {
      return false;
    }
    BglLogger.timeStart('Model-Ingest');
    BglLogger.log('glTF', `Ingesting 3D model '${name}' (${arrayBuffer.byteLength.toLocaleString()} bytes)...`);

    try {
      const gltf = BglGltf.extractJsonAsync ? await BglGltf.extractJsonAsync(arrayBuffer) : BglGltf.extractJson(arrayBuffer);
      if (reqId !== null && reqId !== activeModelRequestId) {
        return false;
      }

      BglState.currentGltf = gltf;
      BglState.currentModelBuffer = arrayBuffer;
      BglState.currentModelName = name;
      BglState.selectedNodeIndex = -1;
      const details = document.getElementById('node-details-footer');
      if (details) details.style.display = 'none';

      BglWasmBridge.sendBufferToWasm(name, arrayBuffer);

      const externalBuffers = {};
      const isGlb = arrayBuffer && arrayBuffer.byteLength >= 4 && new DataView(arrayBuffer, 0, 4).getUint32(0, true) === 0x46546C67;
      if (!isGlb && baseUrl && Array.isArray(gltf.buffers)) {
        const signal = BglLoadingScreen.abortController ? BglLoadingScreen.abortController.signal : null;
        const binJobs = [];
        for (let i = 0; i < gltf.buffers.length; ++i) {
          const bufDesc = gltf.buffers[i];
          if (!bufDesc || typeof bufDesc.uri !== 'string' || /^data:/i.test(bufDesc.uri)) continue;
          const bufCheck = BglNetwork.validateAssetUrl(bufDesc.uri, {
            allowData: false,
            allowCustomHttps: true,
            baseUrl
          });
          if (!bufCheck.ok) {
            BglLogger.warn('glTF', `Blocked external .bin buffer[${i}] URI: ${bufCheck.reason}`);
            continue;
          }
          binJobs.push(
            BglNetwork.fetchWithProgress(bufCheck.url, null, signal)
              .then((buf) => { externalBuffers[i] = buf; })
              .catch((bufErr) => {
                if (!bufErr || bufErr.name !== 'AbortError') {
                  BglLogger.warn('glTF', `Failed to fetch external buffer[${i}] (${bufCheck.url}): ${bufErr ? bufErr.message : bufErr}`);
                }
              })
          );
        }
        if (binJobs.length > 0) {
          await Promise.all(binJobs);
          if (reqId !== null && reqId !== activeModelRequestId) return false;
        }
      }

      const modelLabel = BglUI.modelNameLabel || document.getElementById('model-name-label');
      const countBadge = BglUI.nodeCountBadge || document.getElementById('node-count-badge');
      if (modelLabel) modelLabel.textContent = name;
      const nodes = gltf.nodes || [];
      if (countBadge) countBadge.textContent = `${nodes.length} Nodes`;

      BglGltf.renderTreeDiagram(gltf);
      BglGltf.renderJsonInspector(gltf);
      BglGltf.updateTelemetry(gltf);
      BglUI.setActiveModelButton(name);
      BglControls.updateCameraDropdown(gltf);

      if (BglWebGpuRenderer.isActive) {
        BglWebGpuRenderer.loadModel(gltf, arrayBuffer, name, { baseUrl, externalBuffers });
      }

      BglLogger.timeEnd('glTF', 'Model-Ingest', `Model '${name}' loaded and inspected`);
      BglNotifier.success(
        'Model Loaded Successfully',
        `'${name}' is active in the engine (${nodes.length} nodes, ${(arrayBuffer.byteLength / (1024 * 1024)).toFixed(2)} MB).`
      );
      return true;
    } catch (ingestErr) {
      BglLogger.warn('glTF', `Failed to ingest model '${name}':`, ingestErr);
      BglNotifier.warning(
        'Model Ingestion Notice',
        `Error processing '${name}' (WASM/WebGPU upload or glTF inspection): ${ingestErr.message}`
      );
      return false;
    }
  }

  async function loadModelFromUrl(url, options = {}) {
    const { throwOnError = false, allowCustomHttps = true } = options;
    const urlCheck = BglNetwork.validateAssetUrl(url, { allowData: true, allowCustomHttps });
    if (!urlCheck.ok) {
      const err = new Error(urlCheck.reason || 'Unsafe or disallowed asset URL');
      BglLogger.warn('Network', `Blocked model URL '${url}': ${err.message}`);
      BglNotifier.error('Blocked Asset URL', `Refused to load model URL "${url}": ${err.message}`);
      if (throwOnError) throw err;
      return false;
    }

    if (BglLoadingScreen.abortController) {
      BglLoadingScreen.abortController.abort();
    }
    const reqId = ++activeModelRequestId;
    const safeUrl = urlCheck.url;
    BglLogger.log('Network', `Requesting model download from URL: ${safeUrl}`);
    const cleanName = safeUrl.split(/[?#]/)[0].split('/').pop() || 'Model.glb';

    const cachedBuffer = await BglModelCache.get(safeUrl);
    if (reqId !== activeModelRequestId) return false;
    if (cachedBuffer) {
      BglLogger.log('Cache', `Instant load for cached asset: ${cleanName}`);
      BglLoadingScreen.show(cleanName, safeUrl);
      BglLoadingScreen.update(100, 'Loading from Browser Storage...', cachedBuffer.byteLength, cachedBuffer.byteLength, 'Instant', true);
      BglUI.setProgress(100, `Instant Cache: ${cleanName}`);

      try {
        const applied = await ingestModel(cleanName, cachedBuffer, reqId, safeUrl);
        if (!applied || reqId !== activeModelRequestId) return false;
        BglNotifier.success('Loaded from Cache', `'${cleanName}' was instantly restored from offline browser cache.`);
        return true;
      } catch (err) {
        BglLogger.error('Engine', `Error ingesting cached asset: ${err.message}`);
        BglNotifier.error('Cache Ingestion Error', `Could not load '${cleanName}' from cache: ${err.message}`);
        if (throwOnError) throw err;
        return false;
      } finally {
        if (reqId === activeModelRequestId) BglLoadingScreen.hide();
      }
    }

    BglLoadingScreen.show(cleanName, safeUrl);
    try {
      BglUI.setProgress(10, `Connecting to ${safeUrl}...`);
      const signal = BglLoadingScreen.abortController ? BglLoadingScreen.abortController.signal : null;

      const arrayBuffer = await BglNetwork.fetchWithProgress(safeUrl, (info) => {
        if (reqId !== activeModelRequestId) return;
        BglUI.setProgress(info.percent, info.msg);
        BglLoadingScreen.update(info.percent, info.msg, info.transferredBytes, info.totalBytes, info.speedMbS, false);
      }, signal);

      if (reqId !== activeModelRequestId) return false;

      BglLoadingScreen.update(100, 'Ingesting into WebGPU Engine...', arrayBuffer.byteLength, arrayBuffer.byteLength, '0.0', false);
      const ingested = await ingestModel(cleanName, arrayBuffer, reqId, safeUrl);
      if (reqId !== activeModelRequestId) return false;

      if (ingested) {
        await BglModelCache.put(safeUrl, arrayBuffer);
      }
      if (reqId !== activeModelRequestId) return false;
      BglUI.setProgress(100, `Ready: ${cleanName}`);
      return true;
    } catch (err) {
      if (reqId !== activeModelRequestId) return false;
      if (err.message && err.message.includes('aborted')) {
        BglLogger.warn('Network', 'Download cancelled by user.');
        return false;
      }
      BglLogger.error('Network', `Failed to load model from '${safeUrl}':`, err);
      BglNotifier.error(
        'Model Download Failed',
        `Could not retrieve 3D model from "${safeUrl}". Please verify the URL, CORS permissions, and network connectivity.`,
        err.message
      );
      BglUI.setProgress(100, `Failed to load: ${cleanName}`);
      if (throwOnError) throw err;
      return false;
    } finally {
      if (reqId === activeModelRequestId) BglLoadingScreen.hide();
    }
  }
  window.loadModelFromUrl = loadModelFromUrl;

  async function loadPresetModel(fileName) {
    BglLogger.log('Engine', `User triggered load of preset asset '${fileName}'`);
    await loadModelFromUrl(`assets/${fileName}`);
  }
  window.loadPresetModel = loadPresetModel;

  function onModelSelectChanged(url) {
    if (url) loadModelFromUrl(url);
  }
  window.onModelSelectChanged = onModelSelectChanged;

  function promptCustomModelUrl() {
    const url = prompt(
      'Enter 3D Model URL (glTF 2.0 Binary .glb or JSON .gltf):',
      'https://raw.githubusercontent.com/KhronosGroup/glTF-Sample-Assets/main/Models/DamagedHelmet/glTF-Binary/DamagedHelmet.glb'
    );
    if (url && url.trim()) loadModelFromUrl(url.trim());
  }
  window.promptCustomModelUrl = promptCustomModelUrl;

  function triggerFileInput() {
    const input = document.getElementById('manual-file-input');
    if (input) input.click();
  }
  window.triggerFileInput = triggerFileInput;

  function ingestLocalFile(file, clearInputEl = null) {
    if (!file) return;
    if (file.size > BglNetwork.MAX_MODEL_BYTES) {
      BglNotifier.error('File Too Large', `'${file.name}' (${(file.size / (1024 * 1024)).toFixed(1)} MB) exceeds the 128 MB browser limit.`);
      return;
    }
    if (BglLoadingScreen.abortController) {
      BglLoadingScreen.abortController.abort();
      BglLoadingScreen.hide();
    }
    const reqId = ++activeModelRequestId;
    BglLogger.log('UI', `Loading local file: ${file.name} (${file.size.toLocaleString()} bytes)`);

    const reader = new FileReader();
    reader.onload = async (evt) => {
      try {
        await ingestModel(file.name, evt.target.result, reqId);
      } catch (err) {
        BglNotifier.error('File Ingestion Error', `Could not ingest '${file.name}': ${err.message}`);
      } finally {
        if (clearInputEl) clearInputEl.value = '';
      }
    };
    reader.onerror = () => {
      BglNotifier.error('File Read Failed', `Failed to read file '${file.name}'.`);
    };
    reader.readAsArrayBuffer(file);
  }

  function onManualFileSelected(event) {
    if (event.target.files && event.target.files.length > 0) {
      ingestLocalFile(event.target.files[0], event.target);
    }
  }
  window.onManualFileSelected = onManualFileSelected;

  function clearModelCache() { BglModelCache.clear(); }
  window.clearModelCache = clearModelCache;

  function cancelModelDownload() {
    activeModelRequestId++;
    BglLoadingScreen.cancel();
  }
  window.cancelModelDownload = cancelModelDownload;

  async function loadDefaultModel() {
    const params = new URLSearchParams(window.location.search);
    const customUrl = params.get('model') || params.get('asset') || params.get('url');
    if (customUrl) {
      BglLogger.log('Engine', `Detected query parameter model override: ${customUrl}`);
      if (await loadModelFromUrl(customUrl, { allowCustomHttps: false })) return;
      BglLogger.warn('Engine', 'Query model override failed or was blocked; falling back to default scene.');
    }

    try {
      BglLogger.log('Engine', 'Loading default lightweight scene: assets/ToyCar.glb');
      await loadModelFromUrl('assets/ToyCar.glb', { throwOnError: true });
    } catch (toyCarErr) {
      BglLogger.warn('Engine', `ToyCar.glb unavailable (${toyCarErr.message}), attempting assets/Sponza.glb...`);
      try {
        await loadModelFromUrl('assets/Sponza.glb', { throwOnError: true });
      } catch (_) {
        BglLogger.warn('Engine', 'No default local asset found in assets/. Waiting for user drag-and-drop.');
        BglUI.setProgress(100, 'Ready: Drop a glTF or GLB file onto the viewport.');
      }
    }
  }

  function reloadPage() {
    if (typeof window !== 'undefined' && window.location && typeof window.location.reload === 'function') {
      window.location.reload();
    }
  }

  async function retryCompatibilityCheck() {
    const ok = await checkBrowserCompatibility();
    if (ok && BglState.wasmExports && !BglState.currentGltf) {
      await loadDefaultModel();
    }
    return ok;
  }

  BglCompat.retryCompatibilityCheck = retryCompatibilityCheck;
  if (typeof window !== 'undefined') {
    window.BglCompat = BglCompat;
  }

  function registerEventListeners() {
    const clickActions = {
      cancelModelDownload,
      clearModelCache,
      copyCompatText: (arg, evt) => copyCompatText(arg, evt),
      cycleDebugView: BglControls.cycleDebugView,
      dismissCompatWarning,
      focusSelection: BglControls.focusSelection,
      frameAll: BglControls.frameAll,
      promptCustomModelUrl,
      reloadPage,
      restoreBookmark: (arg) => BglControls.restoreBookmark(Number(arg)),
      retryCompatibilityCheck,
      saveBookmark: (arg) => BglControls.saveBookmark(Number(arg)),
      setWeatherMode: (arg) => BglControls.setWeatherMode(arg),
      switchTab: (arg) => BglControls.switchTab(arg),
      toggleAnimationPlayback: BglControls.toggleAnimationPlayback,
      toggleAO: BglControls.toggleAO,
      toggleAutoLod: BglControls.toggleAutoLod,
      toggleBBox: BglControls.toggleBBox,
      toggleBloom: BglControls.toggleBloom,
      toggleBump: BglControls.toggleBump,
      toggleCameraMode: BglControls.toggleCameraMode,
      toggleDayNightCycle: BglControls.toggleDayNightCycle,
      toggleFeaturesSection: BglControls.toggleFeaturesSection,
      toggleHUD: BglControls.toggleHUD,
      toggleHudMinimize: BglControls.toggleHudMinimize,
      toggleLensFlare: BglControls.toggleLensFlare,
      toggleLod: BglControls.toggleLod,
      toggleLodHeatmap: BglControls.toggleLodHeatmap,
      toggleMipmaps: BglControls.toggleMipmaps,
      togglePOM: BglControls.togglePOM,
      toggleQuadtree: BglControls.toggleQuadtree,
      toggleReflections: BglControls.toggleReflections,
      toggleShadows: BglControls.toggleShadows,
      toggleSkybox: BglControls.toggleSkybox,
      toggleSSAO: BglControls.toggleSSAO,
      toggleTelemetrySection: BglControls.toggleTelemetrySection,
      toggleTreePanel: BglControls.toggleTreePanel,
      toggleTuningSection: BglControls.toggleTuningSection,
      toggleTurntable: BglControls.toggleTurntable,
      triggerFileInput
    };
    const changeActions = {
      onAnimationSelected: (el) => BglControls.onAnimationSelected(el.value),
      onCameraSelect: (el) => BglControls.onCameraSelect(el.value),
      onManualFileSelected: (_el, evt) => onManualFileSelected(evt),
      onModelSelectChanged: (el) => onModelSelectChanged(el.value)
    };
    const inputActions = {
      filterNodes: (el) => BglControls.filterNodes(el.value),
      onAnimationSpeedSlider: (el) => BglControls.onAnimationSpeedSlider(el.value),
      onAoSlider: (el) => BglControls.onAoSlider(el.value),
      onBloomSlider: (el) => BglControls.onBloomSlider(el.value),
      onBumpSlider: (el) => BglControls.onBumpSlider(el.value),
      onDayNightSpeedSlider: (el) => BglControls.onDayNightSpeedSlider(el.value),
      onFlareSlider: (el) => BglControls.onFlareSlider(el.value),
      onLodBiasSlider: (el) => BglControls.onLodBiasSlider(el.value),
      onPomSlider: (el) => BglControls.onPomSlider(el.value),
      onSsaoSlider: (el) => BglControls.onSsaoSlider(el.value),
      onTimeOfDaySlider: (el) => BglControls.onTimeOfDaySlider(el.value),
      onTurntableSpeedSlider: (el) => BglControls.onTurntableSpeedSlider(el.value),
      onWeatherIntensitySlider: (el) => BglControls.onWeatherIntensitySlider(el.value),
      onWindSlider: (el) => BglControls.onWindSlider(el.value)
    };

    if (typeof document !== 'undefined' && document.addEventListener) {
      document.addEventListener('click', (e) => {
        if (e.target && e.target.id === 'compat-warning-modal') {
          dismissCompatWarning();
          return;
        }
        const target = e.target && e.target.closest ? e.target.closest('[data-action]') : null;
        if (!target) return;
        const fn = clickActions[target.dataset.action];
        if (fn) fn(target.dataset.arg, e);
      });
      document.addEventListener('change', (e) => {
        const target = e.target && e.target.dataset ? e.target : null;
        if (!target || !target.dataset.change) return;
        const fn = changeActions[target.dataset.change];
        if (fn) fn(target, e);
      });
      document.addEventListener('input', (e) => {
        const target = e.target && e.target.dataset ? e.target : null;
        if (!target || !target.dataset.input) return;
        const fn = inputActions[target.dataset.input];
        if (fn) fn(target, e);
      });
    }

    BglControls.registerNavigationAndInput(dismissCompatWarning);

    window.addEventListener('resize', () => {
      BglLogger.log('Engine', `Window resized to ${window.innerWidth} × ${window.innerHeight}`);
      BglWasmBridge.call('bgl_resize', window.innerWidth, window.innerHeight);
    });

    if (BglUI.dropZone) {
      window.addEventListener('dragover', (e) => {
        e.preventDefault();
        BglUI.dropZone.classList.add('active');
        if (BglUI.dropText) BglUI.dropText.style.display = 'block';
      });
      window.addEventListener('dragleave', (e) => {
        if (e.relatedTarget === null) {
          BglUI.dropZone.classList.remove('active');
          if (BglUI.dropText) BglUI.dropText.style.display = 'none';
        }
      });
      window.addEventListener('drop', async (e) => {
        e.preventDefault();
        BglUI.dropZone.classList.remove('active');
        if (BglUI.dropText) BglUI.dropText.style.display = 'none';

        if (e.dataTransfer && e.dataTransfer.files.length > 0) {
          const file = e.dataTransfer.files[0];
          BglLogger.log('UI', `File dropped: ${file.name} (${file.size.toLocaleString()} bytes)`);
          if (!file.name.endsWith('.glb') && !file.name.endsWith('.gltf')) {
            BglNotifier.warning('Unsupported File Format', `'${file.name}' does not appear to be .glb or .gltf. Attempting to parse anyway.`);
          }
          ingestLocalFile(file);
        } else if (e.dataTransfer) {
          const rawUri = (e.dataTransfer.getData('text/uri-list') || e.dataTransfer.getData('text/plain') || '').trim();
          const urlLine = rawUri.split(/\r?\n/).find(line => line.trim() && !line.trim().startsWith('#'));
          if (urlLine) {
            const check = BglNetwork.validateAssetUrl(urlLine.trim(), { allowData: true, allowCustomHttps: true });
            if (check.ok) {
              BglLogger.log('UI', `URL dropped: ${check.url}`);
              await loadModelFromUrl(check.url);
            } else {
              BglNotifier.error('Blocked URL Drop', `Refused to load dropped URI: ${check.reason}`);
            }
          }
        }
      });
    }

    window.addEventListener('error', (evt) => {
      BglLogger.error('Unhandled', evt.message || 'Script error', evt.filename, evt.lineno);
    });
    window.addEventListener('unhandledrejection', (evt) => {
      BglLogger.error('UnhandledPromise', evt.reason ? evt.reason.message || evt.reason : 'Promise rejected');
    });
  }

  Object.assign(window, {
    BglState,
    BglUI,
    BglWebGpuRenderer,
    BglGltf,
    BglLogger,
    BglNotifier,
    BglModelCache,
    BglLoadingScreen,
    BglNetwork,
    BglFrameScheduler,
    BglWasmBridge,
    BglControls,
    getActiveRenderer: BglControls.getActiveRenderer,
  });

  async function bootstrap() {
    BglLogger.banner();
    registerEventListeners();

    let lastTime = performance.now();
    let frameCount = 0;
    const fpsPill = BglUI.hudFpsPill || document.getElementById('hud-fps-pill');
    BglFrameScheduler.registerFps((now) => {
      frameCount++;
      const nowTime = (typeof now === 'number') ? now : performance.now();
      const elapsed = nowTime - lastTime;
      if (elapsed >= 500) {
        const fps = (frameCount * 1000) / elapsed;
        frameCount = 0;
        lastTime = nowTime;
        if (fpsPill) {
          fpsPill.textContent = `${fps.toFixed(1)} FPS`;
          if (fps >= 55) {
            fpsPill.style.background = 'rgba(16, 185, 129, 0.15)';
            fpsPill.style.color = '#34d399';
            fpsPill.style.borderColor = 'rgba(16, 185, 129, 0.35)';
          } else if (fps >= 30) {
            fpsPill.style.background = 'rgba(234, 179, 8, 0.15)';
            fpsPill.style.color = '#facc15';
            fpsPill.style.borderColor = 'rgba(234, 179, 8, 0.35)';
          } else {
            fpsPill.style.background = 'rgba(244, 63, 94, 0.15)';
            fpsPill.style.color = '#fb7185';
            fpsPill.style.borderColor = 'rgba(244, 63, 94, 0.35)';
          }
        }
      }
    });

    BglModelCache.updateCacheStatusUI().catch(e => BglLogger.warn('Cache', 'Initial cache check failed:', e));
    await checkBrowserCompatibility();

    let wasmOk = false;
    try {
      wasmOk = await BglWasmBridge.init();
    } catch (wasmErr) {
      BglLogger.warn('Wasm', 'WebAssembly runtime bridge notice:', wasmErr);
    }
    if (!wasmOk) {
      const compatModal = document.getElementById('compat-warning-modal');
      if (!compatModal || compatModal.style.display === 'none') {
        showCompatibilityWarning(
          [{
            feature: 'WebAssembly Engine Module (dist/bgl_engine.wasm)',
            detail: 'Failed to download, validate, or instantiate WebAssembly engine module dist/bgl_engine.wasm.'
          }],
          []
        );
      }
    }

    await loadDefaultModel();
    await BglModelCache.updateCacheStatusUI().catch(() => {});
    BglLogger.log('Engine', `Bootstrap completed successfully (Backend: ${BglState.backend}).`);
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', bootstrap);
  } else {
    bootstrap();
  }
