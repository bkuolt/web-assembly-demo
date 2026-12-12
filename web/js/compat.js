/**
 * @file js/compat.js
 * @brief WebGPU / WebAssembly browser capability probe and Chrome/Firefox troubleshooting modal.
 */
import { BglLogger } from './logger.js';
import { BglNotifier } from './notifier.js';
import { BglState } from './state.js';
import { BglWebGpuRenderer } from './renderer.js';

const BROWSER_SETUP_GUIDES = [
  {
    id: 'chrome',
    shortBadge: 'Cr',
    title: 'Google Chrome / Chromium / Edge',
    subtitle: 'Chrome 113+ · Windows, macOS & Linux',
    steps: [
      {
        title: 'Check GPU & WebGPU Status',
        body: 'Open Chrome GPU diagnostics in a new tab and verify that WebGPU and Hardware Acceleration are enabled.',
        codes: ['chrome://gpu']
      },
      {
        title: 'Enable Experimental WebGPU & Vulkan Flags',
        body: 'Open Chrome Flags, enable Unsafe WebGPU (and Vulkan on Linux X11/Wayland), then click "Relaunch".',
        codes: ['chrome://flags/#enable-unsafe-webgpu', 'chrome://flags/#enable-vulkan']
      },
      {
        title: 'Verify Hardware Acceleration & Secure URL',
        body: 'Enable "Use graphics acceleration when available" in System Settings, use HTTPS or http://localhost, or launch Chrome with:',
        codes: ['chrome://settings/system', 'google-chrome --enable-unsafe-webgpu --use-angle=vulkan']
      }
    ]
  },
  {
    id: 'firefox',
    shortBadge: 'Fx',
    title: 'Mozilla Firefox',
    subtitle: 'Firefox 120+ (128+ / Nightly recommended)',
    steps: [
      {
        title: 'Open Firefox Advanced Preferences',
        body: 'Paste about:config into a new Firefox tab address bar and click "Accept the Risk and Continue".',
        codes: ['about:config']
      },
      {
        title: 'Enable WebGPU Preference Flags',
        body: 'Search for dom.webgpu.enabled and set it to true. If no adapter is found on Linux/Mesa or older GPUs, set both gfx overrides to true as well:',
        codes: ['dom.webgpu.enabled', 'gfx.webgpu.force-enabled', 'gfx.webgpu.ignore-blocklist']
      },
      {
        title: 'Restart Firefox & Verify Graphics Stack',
        body: 'Completely close all Firefox windows and relaunch Firefox, then confirm WEBGPU & WebRender status in Troubleshooting Information:',
        codes: ['about:support']
      }
    ]
  }
];

export function detectBrowserFamily(customUa = null) {
  const ua = (typeof customUa === 'string')
    ? customUa
    : ((typeof navigator !== 'undefined' && navigator.userAgent) ? navigator.userAgent : '');
  if (/Firefox\//i.test(ua)) return 'firefox';
  if (/Chrome\/|Chromium\/|Edg\//i.test(ua)) return 'chrome';
  return 'other';
}

function appendNodes(parent, ...nodes) {
  for (const node of nodes) {
    if (node !== null && node !== undefined) {
      parent.appendChild(node);
    }
  }
  return parent;
}

export function copyCompatText(text, event) {
  if (!text) return;
  const btn = (event && event.target && event.target.closest) ? event.target.closest('.compat-copy-btn') : null;
  const markCopied = () => {
    if (!btn) return;
    btn.textContent = 'Copied ✓';
    setTimeout(() => { btn.textContent = 'Copy'; }, 1600);
  };
  if (typeof navigator !== 'undefined' && navigator.clipboard && typeof navigator.clipboard.writeText === 'function') {
    navigator.clipboard.writeText(text).then(markCopied).catch(() => {});
  }
}

export function dismissCompatWarning() {
  const modal = document.getElementById('compat-warning-modal');
  if (modal) modal.style.display = 'none';
}

function buildStatusStrip(statusFlags) {
  const strip = document.createElement('div');
  strip.className = 'compat-status-strip';
  const items = [
    { label: 'WebGPU API', ok: statusFlags.hasGpuApi, text: statusFlags.hasGpuApi ? 'OK' : 'Missing' },
    { label: 'GPU Adapter', ok: statusFlags.hasGpuOperational, text: statusFlags.hasGpuOperational ? 'Ready' : 'Blocked' },
    { label: 'Secure Context', ok: statusFlags.isSecure, warn: !statusFlags.isSecure, text: statusFlags.isSecure ? 'HTTPS/Local' : 'HTTP Only' },
    { label: 'WebAssembly', ok: statusFlags.hasWasm, text: statusFlags.hasWasm ? 'Ready' : 'Disabled' }
  ];
  for (const item of items) {
    const chip = document.createElement('div');
    chip.className = `compat-status-chip ${item.ok ? 'ok' : (item.warn ? 'warn' : 'fail')}`;
    const lbl = document.createElement('span');
    lbl.className = 'compat-status-label';
    lbl.textContent = item.label;
    const badge = document.createElement('span');
    badge.className = 'compat-status-badge';
    badge.textContent = item.text;
    appendNodes(chip, lbl, badge);
    strip.appendChild(chip);
  }
  return strip;
}

function buildBrowserGuideCard(guide, isCurrent) {
  const card = document.createElement('section');
  card.id = `compat-guide-${guide.id}`;
  card.className = `compat-guide-card ${guide.id}${isCurrent ? ' is-current' : ''}`;

  const header = document.createElement('div');
  header.className = 'compat-guide-header';

  const titleWrap = document.createElement('div');
  titleWrap.className = 'compat-guide-title-wrap';
  const iconEl = document.createElement('span');
  iconEl.className = 'compat-browser-badge-icon';
  iconEl.textContent = guide.shortBadge;
  const textWrap = document.createElement('div');
  const titleEl = document.createElement('h4');
  titleEl.className = 'compat-guide-title';
  titleEl.textContent = guide.title;
  const subEl = document.createElement('div');
  subEl.className = 'compat-guide-sub';
  subEl.textContent = guide.subtitle;
  appendNodes(textWrap, titleEl, subEl);
  appendNodes(titleWrap, iconEl, textWrap);
  header.appendChild(titleWrap);

  if (isCurrent) {
    const pill = document.createElement('span');
    pill.className = 'compat-current-pill';
    pill.textContent = 'Detected Browser';
    header.appendChild(pill);
  }
  card.appendChild(header);

  const stepsList = document.createElement('ol');
  stepsList.className = 'compat-steps';
  for (let i = 0; i < guide.steps.length; ++i) {
    const stepData = guide.steps[i];
    const li = document.createElement('li');
    li.className = 'compat-step';

    const num = document.createElement('span');
    num.className = 'compat-step-num';
    num.textContent = String(i + 1);

    const body = document.createElement('div');
    body.className = 'compat-step-body';
    const stepTitle = document.createElement('span');
    stepTitle.className = 'compat-step-title';
    stepTitle.textContent = stepData.title;
    const stepDesc = document.createTextNode(stepData.body);
    appendNodes(body, stepTitle, stepDesc);

    if (Array.isArray(stepData.codes)) {
      for (const cmd of stepData.codes) {
        const codeRow = document.createElement('div');
        codeRow.className = 'compat-code-row';
        const codeEl = document.createElement('code');
        codeEl.textContent = cmd;
        const copyBtn = document.createElement('button');
        copyBtn.type = 'button';
        copyBtn.className = 'compat-copy-btn';
        copyBtn.dataset.action = 'copyCompatText';
        copyBtn.dataset.arg = cmd;
        copyBtn.textContent = 'Copy';
        appendNodes(codeRow, codeEl, copyBtn);
        body.appendChild(codeRow);
      }
    }
    appendNodes(li, num, body);
    stepsList.appendChild(li);
  }
  card.appendChild(stepsList);
  return card;
}

export function showCompatibilityWarning(issues, warnings, statusOverride = null) {
  const modal = document.getElementById('compat-warning-modal');
  const content = document.getElementById('compat-modal-content');
  const hasWasm = statusOverride
    ? Boolean(statusOverride.hasWasm)
    : (typeof WebAssembly === 'object' && typeof WebAssembly.instantiate === 'function');
  const hasGpuApi = statusOverride
    ? Boolean(statusOverride.hasGpuApi)
    : Boolean(typeof navigator !== 'undefined' && ('gpu' in navigator) && navigator.gpu);
  const hasGpuOperational = statusOverride
    ? Boolean(statusOverride.hasGpuOperational)
    : Boolean(BglWebGpuRenderer && BglWebGpuRenderer.isActive);
  const isSecure = statusOverride
    ? Boolean(statusOverride.isSecure)
    : (typeof window === 'undefined' || window.isSecureContext !== false);

  if (content) {
    content.textContent = '';
    if (typeof content.replaceChildren === 'function') {
      content.replaceChildren();
    }
    content.appendChild(buildStatusStrip({ hasGpuApi, hasGpuOperational, isSecure, hasWasm }));

    const appendBox = (item, isWarning) => {
      const box = document.createElement('div');
      box.className = isWarning ? 'compat-issue-box warning' : 'compat-issue-box';
      const title = document.createElement('div');
      title.className = 'compat-issue-title';
      const iconSpan = document.createElement('span');
      iconSpan.textContent = isWarning ? '!' : '✕';
      const strongEl = document.createElement('strong');
      strongEl.textContent = isWarning ? String(item.feature || '') : `${item.feature} Not Available`;
      appendNodes(title, iconSpan, document.createTextNode(' '), strongEl);
      const desc = document.createElement('div');
      desc.className = 'compat-issue-desc';
      desc.textContent = item.detail;
      appendNodes(box, title, desc);
      content.appendChild(box);
    };
    issues.forEach(item => appendBox(item, false));
    warnings.forEach(item => appendBox(item, true));

    const detectedBrowser = (statusOverride && statusOverride.browserFamily) || detectBrowserFamily();
    const orderedGuides = detectedBrowser === 'firefox'
      ? [BROWSER_SETUP_GUIDES[1], BROWSER_SETUP_GUIDES[0]]
      : [BROWSER_SETUP_GUIDES[0], BROWSER_SETUP_GUIDES[1]];

    const grid = document.createElement('div');
    grid.className = 'compat-guides-grid';
    for (const guide of orderedGuides) {
      grid.appendChild(buildBrowserGuideCard(guide, guide.id === detectedBrowser));
    }
    content.appendChild(grid);

    if (!hasWasm) {
      const wasmRec = document.createElement('div');
      wasmRec.className = 'compat-recommendations';
      const wasmHeading = document.createElement('h5');
      wasmHeading.textContent = 'WebAssembly Troubleshooting';
      const wasmList = document.createElement('ul');
      const li = document.createElement('li');
      const strong = document.createElement('strong');
      strong.textContent = 'Enable Wasm Runtime: ';
      li.appendChild(strong);
      li.appendChild(document.createTextNode('Disable strict script/WASM blockers (such as Tor/Lockdown Mode or NoScript WASM restrictions), and in Firefox verify javascript.options.wasm is true in about:config.'));
      wasmList.appendChild(li);
      appendNodes(wasmRec, wasmHeading, wasmList);
      content.appendChild(wasmRec);
    }
  }

  if (modal) modal.style.display = 'flex';
  BglNotifier.warning(
    'Compatibility Advisory',
    `Some engine capabilities are unavailable: ${issues.map(i => i.feature).join(', ') || 'Warnings reported'}. See step-by-step Chrome & Firefox instructions.`
  );
}

export async function checkBrowserCompatibility() {
  const issues = [];
  const warnings = [];
  const hasWasm = (typeof WebAssembly === 'object' &&
    typeof WebAssembly.instantiate === 'function' &&
    typeof WebAssembly.Memory === 'function');
  if (!hasWasm) {
    issues.push({
      feature: 'WebAssembly',
      detail: 'This browser environment does not expose WebAssembly.instantiate / WebAssembly.Memory.'
    });
  }
  const isSecure = (typeof window === 'undefined' || window.isSecureContext !== false);
  if (!isSecure) {
    warnings.push({
      feature: 'Insecure Context (HTTP)',
      detail: 'WebGPU requires a Secure Context (HTTPS or http://localhost / http://127.0.0.1).'
    });
  }

  let gpuOperational = false;
  const hasGpuApi = Boolean(typeof navigator !== 'undefined' && navigator && ('gpu' in navigator) && navigator.gpu);
  if (hasGpuApi) {
    BglLogger.log('Engine', 'Attempting native WebGPU Cook-Torrance PBR pipeline initialization...');
    try {
      gpuOperational = await BglWebGpuRenderer.init();
    } catch (e) {
      BglLogger.warn('WebGPU', 'Exception during WebGPU initialization:', e.message || e);
    }
  }

  if (gpuOperational) {
    BglState.backend = 'webgpu';
    BglWebGpuRenderer.showBBox = Boolean(BglState.isBboxActive);
    const vendorStr = (window.cachedGpuInfo && window.cachedGpuInfo.vendor) ? ` (${window.cachedGpuInfo.vendor})` : '';
    const sub = document.querySelector('.hud-subtitle');
    if (sub) sub.textContent = `Native WebGPU PBR & Wasm Runtime${vendorStr}`;
    const pill = document.getElementById('hud-backend-pill');
    if (pill) {
      pill.textContent = 'WebGPU PBR';
      pill.className = 'badge badge-webgpu';
      pill.title = 'Hardware-accelerated native WebGPU Cook-Torrance PBR pipeline';
    }
    if (!hasWasm) {
      showCompatibilityWarning(issues, warnings, { hasGpuApi, hasGpuOperational: true, isSecure, hasWasm });
      return false;
    }
    dismissCompatWarning();
    BglNotifier.success('WebGPU PBR Engine Operational', `Native hardware WebGPU Cook-Torrance PBR pipeline active${vendorStr}.`);
    return true;
  }

  const gpuDetail = (BglWebGpuRenderer && BglWebGpuRenderer.lastInitError)
    ? BglWebGpuRenderer.lastInitError
    : 'Requires a WebGPU-enabled browser (Chrome 113+, Edge 113+, Firefox with dom.webgpu.enabled, or Safari 18+).';
  issues.push({
    feature: 'WebGPU (3D Hardware Rendering)',
    detail: gpuDetail
  });
  showCompatibilityWarning(issues, warnings, { hasGpuApi, hasGpuOperational: false, isSecure, hasWasm });
  return false;
}

export const BglCompat = {
  checkBrowserCompatibility,
  showCompatibilityWarning,
  detectBrowserFamily,
  dismissCompatWarning,
  copyCompatText
};

globalThis.BglCompat = BglCompat;
globalThis.dismissCompatWarning = dismissCompatWarning;
