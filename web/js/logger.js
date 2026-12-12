/**
 * @file js/logger.js
 * @brief Structured color-badged console logger and performance timers.
 */

export const BglLogger = {
  badgeStyles: {
    Engine:  'background: #525c61; color: #ffffff; font-weight: 700; border-radius: 3px; padding: 2px 6px;',
    Wasm:    'background: #8b5cf6; color: #ffffff; font-weight: 700; border-radius: 3px; padding: 2px 6px;',
    WebGPU:  'background: #10b981; color: #042f2e; font-weight: 700; border-radius: 3px; padding: 2px 6px;',
    Network: 'background: #06b6d4; color: #083344; font-weight: 700; border-radius: 3px; padding: 2px 6px;',
    glTF:    'background: #f59e0b; color: #451a03; font-weight: 700; border-radius: 3px; padding: 2px 6px;',
    Perf:    'background: #ec4899; color: #ffffff; font-weight: 700; border-radius: 3px; padding: 2px 6px;',
    UI:      'background: #64748b; color: #ffffff; font-weight: 700; border-radius: 3px; padding: 2px 6px;',
    Error:   'background: #ef4444; color: #ffffff; font-weight: 700; border-radius: 3px; padding: 2px 6px;',
    Warning: 'background: #f59e0b; color: #000000; font-weight: 700; border-radius: 3px; padding: 2px 6px;',
  },

  timers: new Map(),

  formatTimestamp() {
    const d = new Date();
    const pad = (n, s = 2) => String(n).padStart(s, '0');
    return `${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}.${pad(d.getMilliseconds(), 3)}`;
  },

  log(category, message, ...args) {
    const style = this.badgeStyles[category] || this.badgeStyles.Engine;
    const ts = this.formatTimestamp();
    console.log('%c[%s]%c %s - %s', style, category, 'color: inherit;', ts, String(message), ...args);
  },

  warn(category, message, ...args) {
    const style = this.badgeStyles.Warning;
    const ts = this.formatTimestamp();
    console.warn('%c[%s ⚠️]%c %s - %s', style, category, 'color: inherit;', ts, String(message), ...args);
  },

  error(category, message, ...args) {
    const style = this.badgeStyles.Error;
    const ts = this.formatTimestamp();
    console.error('%c[%s ✕]%c %s - %s', style, category, 'color: inherit;', ts, String(message), ...args);
  },

  timeStart(label) {
    this.timers.set(label, performance.now());
  },

  timeEnd(category, label, message) {
    const start = this.timers.get(label);
    if (start !== undefined) {
      const elapsed = (performance.now() - start).toFixed(2);
      this.timers.delete(label);
      this.log(category || 'Perf', `${message || label} (took ${elapsed} ms)`);
      return elapsed;
    }
    return null;
  },

  banner() {
    console.log(
      '%c bgl-Engine %c WebAssembly & WebGPU 3D Runtime v1.6.0 ',
      'background: #0284c7; color: #fff; font-weight: 900; font-size: 13px; border-radius: 4px 0 0 4px; padding: 4px 8px;',
      'background: #0f172a; color: #38bdf8; font-weight: 600; font-size: 13px; border-radius: 0 4px 4px 0; border: 1px solid #0284c7; padding: 3px 8px;'
    );
    this.log('Engine', `Client Platform: ${navigator.userAgent}`);
    this.log('Engine', `Viewport Dimensions: ${window.innerWidth} × ${window.innerHeight} (DPR: ${window.devicePixelRatio || 1})`);
    this.log('Engine', `Secure Context: ${window.isSecureContext ? 'YES (HTTPS/localhost)' : 'NO (Insecure HTTP)'}`);
  }
};

globalThis.BglLogger = BglLogger;
