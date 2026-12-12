/**
 * @file js/notifier.js
 * @brief Floating toast notification system for user-facing errors, warnings, and status updates.
 */
import { BglLogger } from './logger.js';
import { BglUI } from './state.js';

export const BglNotifier = {
  container: document.getElementById('user-toast-container'),

  icons: {
    error: '✕',
    warning: '⚠️',
    success: '✓',
    info: 'ℹ️'
  },

  /**
   * Show a modern floating toast notification to the user.
   * @param {Object} options
   * @param {'error'|'warning'|'success'|'info'} [options.type]
   * @param {string} [options.title]
   * @param {string} [options.message]
   * @param {string|Object} [options.details]
   * @param {number} [options.durationMs]
   */
  show({ type = 'info', title = '', message = '', details = '', durationMs = 5000 }) {
    if (!this.container) {
      this.container = document.getElementById('user-toast-container');
      if (!this.container) return;
    }

    const toast = document.createElement('div');
    toast.className = `toast toast-${type}`;
    toast.setAttribute('role', type === 'error' ? 'alert' : 'status');

    const iconSpan = document.createElement('span');
    iconSpan.className = 'toast-icon';
    iconSpan.textContent = this.icons[type] || '•';

    const bodyDiv = document.createElement('div');
    bodyDiv.className = 'toast-body';

    if (title) {
      const titleDiv = document.createElement('div');
      titleDiv.className = 'toast-title';
      titleDiv.textContent = title;
      bodyDiv.appendChild(titleDiv);
    }

    const msgDiv = document.createElement('div');
    msgDiv.className = 'toast-message';
    msgDiv.textContent = message;
    bodyDiv.appendChild(msgDiv);

    if (details) {
      const detailsPre = document.createElement('pre');
      detailsPre.className = 'toast-details';
      detailsPre.textContent = typeof details === 'string' ? details : JSON.stringify(details, null, 2);
      bodyDiv.appendChild(detailsPre);
    }

    const closeBtn = document.createElement('button');
    closeBtn.className = 'toast-close-btn';
    closeBtn.setAttribute('aria-label', 'Dismiss notification');
    closeBtn.textContent = '✕';

    toast.appendChild(iconSpan);
    toast.appendChild(bodyDiv);
    toast.appendChild(closeBtn);
    this.container.appendChild(toast);

    let timeoutId = null;
    const dismiss = () => {
      if (toast.classList.contains('toast-hiding')) return;
      toast.classList.add('toast-hiding');
      setTimeout(() => {
        if (toast.parentNode) toast.parentNode.removeChild(toast);
      }, 260);
    };

    closeBtn.addEventListener('click', (e) => {
      e.stopPropagation();
      if (timeoutId) clearTimeout(timeoutId);
      dismiss();
    });

    if (durationMs > 0) {
      timeoutId = setTimeout(dismiss, durationMs);
      toast.addEventListener('mouseenter', () => {
        if (timeoutId) clearTimeout(timeoutId);
      });
      toast.addEventListener('mouseleave', () => {
        timeoutId = setTimeout(dismiss, 2000);
      });
    }

    if (type === 'error') {
      BglLogger.error('Notification', `${title}: ${message}`, details || '');
    } else if (type === 'warning') {
      BglLogger.warn('Notification', `${title}: ${message}`, details || '');
    } else {
      BglLogger.log('Notification', `${title}: ${message}`);
    }
  },

  error(title, message, details = '') {
    this.show({ type: 'error', title, message, details, durationMs: 8000 });
    BglUI.setStatusText(`Error: ${message}`, true);
  },

  warning(title, message, details = '') {
    this.show({ type: 'warning', title, message, details, durationMs: 6000 });
    BglUI.setStatusText(`Warning: ${message}`);
  },

  success(title, message, details = '') {
    this.show({ type: 'success', title, message, details, durationMs: 4000 });
    BglUI.setStatusText(message);
  },

  info(title, message, details = '') {
    this.show({ type: 'info', title, message, details, durationMs: 3500 });
  }
};

globalThis.BglNotifier = BglNotifier;
