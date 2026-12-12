/**
 * @file js/shaders.js
 * @brief ES2022 loader for standalone WGSL shaders in web/shaders/.
 */

/**
 * Load a WGSL shader file relative to this module (fetch in browsers, fs in Node tests).
 * @param {string} relPath
 * @returns {Promise<string>}
 */
async function loadWgslSource(relPath) {
  const url = new URL(relPath, import.meta.url);
  if (typeof process !== 'undefined' && process.versions && process.versions.node) {
    const { readFile } = await import('node:fs/promises');
    return readFile(url, 'utf8');
  }
  const response = await fetch(url);
  if (!response.ok) {
    throw new Error(`Failed to load shader '${relPath}': HTTP ${response.status}`);
  }
  return response.text();
}

export const pbrWgsl = await loadWgslSource('../shaders/pbr.wgsl');
export const shadowWgsl = await loadWgslSource('../shaders/shadow.wgsl');
export const BglWebGpuShaders = { pbrWgsl, shadowWgsl };
globalThis.BglWebGpuShaders = BglWebGpuShaders;
