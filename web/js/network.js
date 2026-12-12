/**
 * @file js/network.js
 * @brief Offline CacheStorage model cache, loading progress overlay, and streaming network fetcher.
 */
import { BglLogger } from './logger.js';
import { BglNotifier } from './notifier.js';
import { BglUI } from './state.js';

export const BglNetwork = {
  MAX_MODEL_BYTES: 128 * 1024 * 1024,
  FETCH_TIMEOUT_MS: 60000,
  ALLOWED_QUERY_HOSTS: new Set(['raw.githubusercontent.com']),

  /**
   * Validate asset URLs against strict scheme, credential, path, and CORS allowlist policies.
   * @param {string} rawUrl
   * @param {{ allowData?: boolean, allowCustomHttps?: boolean, baseUrl?: string|null }} [opts]
   * @returns {{ ok: boolean, url?: string, reason?: string }}
   */
  validateAssetUrl(rawUrl, opts = {}) {
    const { allowData = false, allowCustomHttps = false, baseUrl = null } = opts || {};
    if (typeof rawUrl !== 'string') {
      return { ok: false, reason: 'URL must be a string' };
    }
    const url = rawUrl.trim();
    if (!url || /[\u0000-\u001F\u007F]/.test(url)) {
      return { ok: false, reason: 'Empty URL or control characters detected' };
    }
    if (/^(?:javascript|vbscript|file|blob|ftp):/i.test(url)) {
      return { ok: false, reason: 'Disallowed URI scheme' };
    }
    if (/^data:/i.test(url)) {
      if (!allowData) {
        return { ok: false, reason: 'Data URI not permitted in this context' };
      }
      const safeDataRe = /^data:(?:application\/octet-stream|model\/gltf-binary|model\/gltf\+json|image\/(?:png|jpeg|webp))(?:[;,]|$)/i;
      if (!safeDataRe.test(url)) {
        return { ok: false, reason: 'Disallowed data URI MIME type' };
      }
      return { ok: true, url };
    }

    const loc = globalThis.location || (typeof window !== 'undefined' ? window.location : null);
    const appHref = (loc && loc.href)
      ? loc.href
      : (loc && loc.protocol && loc.host ? `${loc.protocol}//${loc.host}${loc.pathname || '/'}` : 'https://localhost/web/index.html');
    const resolveBase = baseUrl || appHref;

    let parsed;
    let baseParsed;
    let appParsed;
    try {
      appParsed = new URL(appHref);
      baseParsed = new URL(resolveBase, appParsed);
      parsed = new URL(url, baseParsed);
    } catch (_) {
      return { ok: false, reason: 'Malformed URL' };
    }

    if (parsed.username || parsed.password) {
      return { ok: false, reason: 'Embedded URL credentials are prohibited' };
    }

    const isLoopback = parsed.hostname === 'localhost' || parsed.hostname === '127.0.0.1' || parsed.hostname === '[::1]';
    if (parsed.protocol !== 'https:' && !(parsed.protocol === 'http:' && isLoopback)) {
      return { ok: false, reason: `Insecure scheme '${parsed.protocol}' is not allowed` };
    }

    const sameOrigin = parsed.origin === appParsed.origin;
    if (sameOrigin) {
      if (/(?:^|[\\/])\.\.(?:[\\/]|$)/.test(url) || /(?:%2e){2}/i.test(url)) {
        return { ok: false, reason: 'Path traversal sequence prohibited' };
      }
      const baseDir = appParsed.pathname.replace(/[^/]*$/, '');
      if (baseDir !== '/' && !parsed.pathname.startsWith(baseDir)) {
        return { ok: false, reason: 'Resolved path escapes application directory' };
      }
      return { ok: true, url: parsed.href };
    }

    if (!allowCustomHttps && !this.ALLOWED_QUERY_HOSTS.has(parsed.hostname.toLowerCase())) {
      return { ok: false, reason: `Untrusted external host '${parsed.hostname}'` };
    }
    return { ok: true, url: parsed.href };
  },

  /**
   * Download binary resource with real-time streaming progress, size cap, and timeout.
   * @param {string} url
   * @param {function(object): void|null} onProgress
   * @param {AbortSignal|null} [signal]
   * @returns {Promise<ArrayBuffer>}
   */
  async fetchWithProgress(url, onProgress, signal) {
    const check = this.validateAssetUrl(url, { allowData: true, allowCustomHttps: true });
    if (!check.ok) {
      throw new Error(`Blocked unsafe asset URL '${url}': ${check.reason}`);
    }
    const safeUrl = check.url;

    if (/^data:/i.test(safeUrl)) {
      const commaIdx = safeUrl.indexOf(',');
      if (commaIdx === -1) throw new Error('Malformed data URI.');
      const meta = safeUrl.slice(5, commaIdx).toLowerCase();
      const payload = safeUrl.slice(commaIdx + 1);
      let bytes;
      if (meta.includes(';base64')) {
        const binStr = atob(payload);
        if (binStr.length > this.MAX_MODEL_BYTES) {
          throw new Error(`Asset exceeds maximum allowed size (${this.MAX_MODEL_BYTES / (1024 * 1024)} MB).`);
        }
        bytes = new Uint8Array(binStr.length);
        for (let i = 0; i < binStr.length; ++i) bytes[i] = binStr.charCodeAt(i);
      } else {
        bytes = new TextEncoder().encode(decodeURIComponent(payload));
        if (bytes.byteLength > this.MAX_MODEL_BYTES) {
          throw new Error(`Asset exceeds maximum allowed size (${this.MAX_MODEL_BYTES / (1024 * 1024)} MB).`);
        }
      }
      if (onProgress) {
        onProgress({
          percent: 100,
          msg: `Decoded ${(bytes.byteLength / (1024 * 1024)).toFixed(2)} MB`,
          transferredBytes: bytes.byteLength,
          totalBytes: bytes.byteLength,
          speedMbS: '0.0'
        });
      }
      return bytes.buffer;
    }

    const startTime = performance.now();
    BglLogger.log('Network', `Initiating fetch for resource: ${safeUrl}`);

    const fetchCtrl = new AbortController();
    let timedOut = false;
    const timeoutId = setTimeout(() => {
      timedOut = true;
      fetchCtrl.abort();
    }, this.FETCH_TIMEOUT_MS);

    const onExternalAbort = () => fetchCtrl.abort();
    if (signal) {
      if (signal.aborted) {
        clearTimeout(timeoutId);
        throw new Error('Download aborted by user.');
      }
      signal.addEventListener('abort', onExternalAbort, { once: true });
    }

    let response;
    try {
      response = await fetch(safeUrl, {
        signal: fetchCtrl.signal,
        credentials: 'omit',
        mode: 'cors',
        referrerPolicy: 'no-referrer'
      });
    } catch (networkErr) {
      clearTimeout(timeoutId);
      if (signal) signal.removeEventListener('abort', onExternalAbort);
      if (timedOut) {
        throw new Error(`Request timed out after ${this.FETCH_TIMEOUT_MS / 1000}s while fetching '${safeUrl}'.`);
      }
      if (signal && signal.aborted) {
        throw new Error('Download aborted by user.');
      }
      throw new Error(`Network connection error fetching '${safeUrl}': ${networkErr.message}`);
    }

    if (!response.ok) {
      clearTimeout(timeoutId);
      if (signal) signal.removeEventListener('abort', onExternalAbort);
      throw new Error(`HTTP ${response.status} (${response.statusText || 'Not Found'}) while fetching '${safeUrl}'`);
    }

    const contentLengthHeader = response.headers ? response.headers.get('content-length') : null;
    let totalBytes = 0;
    if (contentLengthHeader) {
      const trimmedLen = contentLengthHeader.trim();
      if (!/^\d+$/.test(trimmedLen)) {
        clearTimeout(timeoutId);
        if (signal) signal.removeEventListener('abort', onExternalAbort);
        throw new Error(`Invalid Content-Length header '${trimmedLen}'`);
      }
      totalBytes = Number(trimmedLen);
      if (!Number.isSafeInteger(totalBytes) || totalBytes > this.MAX_MODEL_BYTES) {
        clearTimeout(timeoutId);
        if (signal) signal.removeEventListener('abort', onExternalAbort);
        throw new Error(`Asset exceeds maximum allowed size (${this.MAX_MODEL_BYTES / (1024 * 1024)} MB).`);
      }
    }
    const totalMbStr = totalBytes > 0 ? (totalBytes / (1024 * 1024)).toFixed(1) : 'unknown';

    BglLogger.log('Network', `HTTP ${response.status} OK. Content-Length: ${totalBytes.toLocaleString()} bytes (${totalMbStr} MB)`);

    try {
      if (!response.body || typeof ReadableStream === 'undefined') {
        BglLogger.log('Network', 'Streaming not supported on this response body, falling back to arrayBuffer()');
        const buf = await response.arrayBuffer();
        if (buf.byteLength > this.MAX_MODEL_BYTES) {
          throw new Error(`Asset exceeds maximum allowed size (${this.MAX_MODEL_BYTES / (1024 * 1024)} MB).`);
        }
        if (onProgress) {
          onProgress({
            percent: 100,
            msg: `Downloaded ${(buf.byteLength / (1024 * 1024)).toFixed(1)} MB`,
            transferredBytes: buf.byteLength,
            totalBytes: buf.byteLength,
            speedMbS: '0.0'
          });
        }
        return buf;
      }

      const reader = response.body.getReader();
      const chunks = [];
      let receivedBytes = 0;
      let lastReportTime = startTime;

      while (true) {
        const { done, value } = await reader.read();
        if (done) break;
        if (!value || value.length === 0) continue;

        if (receivedBytes + value.length > this.MAX_MODEL_BYTES) {
          try { await reader.cancel(); } catch (_) {}
          throw new Error(`Asset download exceeded ${this.MAX_MODEL_BYTES / (1024 * 1024)} MB security limit.`);
        }

        chunks.push(value);
        receivedBytes += value.length;

        const now = performance.now();
        if (now - lastReportTime > 50 || receivedBytes === totalBytes) {
          lastReportTime = now;
          const elapsedSec = (now - startTime) / 1000;
          const speedMbS = elapsedSec > 0 ? ((receivedBytes / (1024 * 1024)) / elapsedSec).toFixed(1) : '0.0';
          const receivedMb = (receivedBytes / (1024 * 1024)).toFixed(1);
          const shortName = safeUrl.split(/[?#]/)[0].split('/').pop() || 'model.glb';

          if (totalBytes > 0) {
            const percent = Math.min(99, Math.round((receivedBytes / totalBytes) * 100));
            if (onProgress) {
              onProgress({
                percent,
                msg: `Downloading ${shortName}: ${receivedMb} / ${totalMbStr} MB (${percent}%)`,
                transferredBytes: receivedBytes,
                totalBytes,
                speedMbS
              });
            }
          } else if (onProgress) {
            onProgress({
              percent: 50,
              msg: `Downloading ${shortName}: ${receivedMb} MB received`,
              transferredBytes: receivedBytes,
              totalBytes: 0,
              speedMbS
            });
          }
        }
      }

      const combined = new Uint8Array(receivedBytes);
      let offset = 0;
      for (let i = 0; i < chunks.length; ++i) {
        combined.set(chunks[i], offset);
        offset += chunks[i].length;
        chunks[i] = null;
      }

      const totalElapsed = ((performance.now() - startTime) / 1000).toFixed(2);
      const avgSpeed = (totalElapsed > 0 ? (receivedBytes / (1024 * 1024)) / parseFloat(totalElapsed) : 0).toFixed(1);
      BglLogger.log('Network', `Finished transfer (${(receivedBytes / (1024 * 1024)).toFixed(2)} MB in ${totalElapsed}s, avg ${avgSpeed} MB/s)`);
      return combined.buffer;
    } finally {
      clearTimeout(timeoutId);
      if (signal) signal.removeEventListener('abort', onExternalAbort);
    }
  }
};

export const BglModelCache = {
  CACHE_NAME: 'bgl-gltf-models-v1',
  MAX_MEMORY_ENTRIES: 4,
  MAX_MEMORY_BYTES: 160 * 1024 * 1024,
  memoryFallback: new Map(),

  _normalizeCacheKey(url) {
    if (typeof url !== 'string' || !url || /^local:/i.test(url)) return null;
    const check = BglNetwork.validateAssetUrl(url, { allowData: false, allowCustomHttps: true });
    return check.ok ? check.url : null;
  },

  _isCacheableUrl(url) {
    return this._normalizeCacheKey(url) !== null;
  },

  _enforceMemoryCap() {
    let total = 0;
    for (const buf of this.memoryFallback.values()) {
      total += buf ? buf.byteLength : 0;
    }
    while (this.memoryFallback.size > this.MAX_MEMORY_ENTRIES || total > this.MAX_MEMORY_BYTES) {
      const oldestKey = this.memoryFallback.keys().next().value;
      if (oldestKey === undefined) break;
      const oldBuf = this.memoryFallback.get(oldestKey);
      this.memoryFallback.delete(oldestKey);
      total -= oldBuf ? oldBuf.byteLength : 0;
    }
  },

  async getCache() {
    if ('caches' in globalThis && globalThis.caches && typeof globalThis.caches.open === 'function') {
      try {
        return await globalThis.caches.open(this.CACHE_NAME);
      } catch (e) {
        BglLogger.warn('Cache', 'CacheStorage access error:', e);
      }
    }
    return null;
  },

  async has(url) {
    const key = this._normalizeCacheKey(url);
    if (!key) return false;
    try {
      const cache = await this.getCache();
      if (cache) {
        const match = await cache.match(key);
        return !!match;
      }
    } catch (_) {}
    return this.memoryFallback.has(key);
  },

  async get(url) {
    const key = this._normalizeCacheKey(url);
    if (!key) return null;
    try {
      const cache = await this.getCache();
      if (cache) {
        const match = await cache.match(key);
        if (match) {
          BglLogger.log('Cache', `CacheStorage HIT for model: ${key}`);
          return await match.arrayBuffer();
        }
      }
    } catch (e) {
      BglLogger.warn('Cache', `Failed reading from CacheStorage for ${key}:`, e);
    }
    if (this.memoryFallback.has(key)) {
      BglLogger.log('Cache', `Memory Cache HIT for model: ${key}`);
      return this.memoryFallback.get(key).slice(0);
    }
    return null;
  },

  async put(url, arrayBuffer) {
    const key = this._normalizeCacheKey(url);
    if (!key || !arrayBuffer || !(arrayBuffer instanceof ArrayBuffer)) return;
    try {
      const cache = await this.getCache();
      if (cache) {
        const response = new Response(arrayBuffer.slice(0), {
          headers: {
            'Content-Type': 'model/gltf-binary',
            'Content-Length': String(arrayBuffer.byteLength),
            'X-Bgl-Cached-At': new Date().toISOString()
          }
        });
        await cache.put(key, response);
        BglLogger.log('Cache', `Successfully cached model (${(arrayBuffer.byteLength / (1024 * 1024)).toFixed(2)} MB): ${key}`);
        await this.updateCacheStatusUI();
        return;
      }
    } catch (e) {
      BglLogger.warn('Cache', `CacheStorage put failed for ${key}:`, e);
    }
    this.memoryFallback.set(key, arrayBuffer.slice(0));
    this._enforceMemoryCap();
    await this.updateCacheStatusUI();
  },

  async clear() {
    try {
      if ('caches' in window) {
        await window.caches.delete(this.CACHE_NAME);
      }
      this.memoryFallback.clear();
      BglLogger.log('Cache', 'Model cache cleared successfully.');
      await this.updateCacheStatusUI();
      BglNotifier.success('Cache Cleared', 'All locally cached 3D models were purged from browser storage.');
    } catch (e) {
      BglLogger.error('Cache', 'Error clearing model cache:', e);
      BglNotifier.error('Cache Clear Error', 'Failed to purge model cache: ' + e.message);
    }
  },

  async getCachedCount() {
    try {
      const cache = await this.getCache();
      if (cache) {
        const keys = await cache.keys();
        return keys.length;
      }
    } catch (_) {}
    return this.memoryFallback.size;
  },

  async updateCacheStatusUI() {
    const count = await this.getCachedCount();
    const indicator = document.getElementById('cache-indicator-pill');
    if (indicator) {
      if (count > 0) {
        indicator.textContent = `${count} Model${count > 1 ? 's' : ''} Cached`;
        indicator.classList.add('has-cache');
      } else {
        indicator.textContent = 'Browser Storage Ready';
        indicator.classList.remove('has-cache');
      }
    }
    await this.updateDropdownBadges();
  },

  async updateDropdownBadges() {
    const select = document.getElementById('model-select');
    if (!select) return;
    for (const opt of select.options) {
      if (!opt.value) continue;
      const isCached = await this.has(opt.value);
      const baseLabel = opt.getAttribute('data-label') || opt.textContent.replace(' [Cached]', '').replace(' ⚡', '');
      opt.setAttribute('data-label', baseLabel);
      opt.textContent = isCached ? `${baseLabel} [Cached]` : baseLabel;
    }
  }
};

export const BglLoadingScreen = {
  screen: null,
  title: null,
  source: null,
  bar: null,
  status: null,
  pct: null,
  statSize: null,
  statSpeed: null,
  statCache: null,
  abortController: null,

  initDom() {
    this.screen = document.getElementById('model-loading-screen');
    this.title = document.getElementById('loading-model-name');
    this.source = document.getElementById('loading-source-label');
    this.bar = document.getElementById('loading-bar-fill');
    this.status = document.getElementById('loading-status-text');
    this.pct = document.getElementById('loading-pct-badge');
    this.statSize = document.getElementById('loading-stat-size');
    this.statSpeed = document.getElementById('loading-stat-speed');
    this.statCache = document.getElementById('loading-stat-cache');
  },

  show(modelName, sourceUrl) {
    if (!this.screen) this.initDom();
    if (!this.screen) return;

    const cleanName = modelName || (sourceUrl ? sourceUrl.split(/[?#]/)[0].split('/').pop() : 'Model.glb');
    const cleanSource = (sourceUrl && sourceUrl.includes('githubusercontent.com'))
      ? 'Khronos glTF-Sample-Assets (GitHub)'
      : (sourceUrl && sourceUrl.startsWith('assets/') ? 'Local Engine Asset' : 'Remote 3D Asset');

    if (this.title) this.title.textContent = `Loading ${cleanName}`;
    if (this.source) this.source.textContent = cleanSource;
    if (this.bar) this.bar.style.width = '0%';
    if (this.pct) this.pct.textContent = '0%';
    if (this.status) this.status.textContent = 'Connecting to asset server...';
    if (this.statSize) this.statSize.textContent = '0.0 / 0.0 MB';
    if (this.statSpeed) this.statSpeed.textContent = '0.0 MB/s';
    if (this.statCache) this.statCache.textContent = 'Streaming';

    this.screen.style.display = 'flex';
    this.abortController = new AbortController();
  },

  update(pct, text, transferredBytes = 0, totalBytes = 0, speedMbS = '0.0', isCached = false) {
    if (!this.screen) this.initDom();
    const roundedPct = Math.min(100, Math.max(0, Math.round(pct)));
    if (this.bar) this.bar.style.width = `${roundedPct}%`;
    if (this.pct) this.pct.textContent = `${roundedPct}%`;
    if (this.status && text) this.status.textContent = text;

    if (this.statSize) {
      if (totalBytes > 0) {
        const curMb = (transferredBytes / (1024 * 1024)).toFixed(1);
        const totMb = (totalBytes / (1024 * 1024)).toFixed(1);
        this.statSize.textContent = `${curMb} / ${totMb} MB`;
      } else if (transferredBytes > 0) {
        this.statSize.textContent = `${(transferredBytes / (1024 * 1024)).toFixed(1)} MB`;
      }
    }

    if (this.statSpeed && speedMbS !== undefined) {
      this.statSpeed.textContent = `${speedMbS} MB/s`;
    }

    if (this.statCache) {
      this.statCache.textContent = isCached ? 'Cached (Offline)' : 'Streaming';
    }
  },

  hide() {
    if (!this.screen) this.initDom();
    if (this.screen) {
      this.screen.style.display = 'none';
    }
    this.abortController = null;
  },

  cancel() {
    if (this.abortController) {
      this.abortController.abort();
      this.abortController = null;
    }
    this.hide();
    BglUI.setProgress(0, 'Download cancelled by user.');
    BglNotifier.warning('Download Cancelled', 'Model download was cancelled by user.');
  }
};

globalThis.BglNetwork = BglNetwork;
globalThis.BglModelCache = BglModelCache;
globalThis.BglLoadingScreen = BglLoadingScreen;
