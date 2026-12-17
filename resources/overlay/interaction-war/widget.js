(function () {
  const widget = document.getElementById('interaction-war-widget');
  let socket = null;
  let sse = null;
  let reconnectTimer = null;
  let checking = false;
  let reconnectAttempts = 0;
  let stableTimer = null;
  let profileEnabled = true;
  let lastSettingsError = '';

  function scheduleReconnect() {
    if (widget.hidden || reconnectTimer) return;
    reconnectAttempts += 1;
    const delay = Math.min(30000, 1000 * (2 ** Math.min(reconnectAttempts - 1, 5)));
    reconnectTimer = window.setTimeout(() => {
      reconnectTimer = null;
      connect();
    }, delay);
  }

  function closeStream() {
    if (reconnectTimer) {
      window.clearTimeout(reconnectTimer);
      reconnectTimer = null;
    }
    window.clearTimeout(stableTimer);
    stableTimer = null;
    window.OverlayRealtimeMetrics?.setConnectionState('interaction-war', false);
    if (socket) {
      const closingSocket = socket;
      socket = null;
      closingSocket.onclose = null;
      closingSocket.close();
    }
    if (sse) {
      sse.close();
      sse = null;
    }
  }

  function connectSseFallback() {
    if (sse || widget.hidden || typeof EventSource !== 'function') return;
    try {
      sse = new EventSource('/api/realtime/monitor?topics=interaction');
      sse.addEventListener('monitor.interaction', (event) => {
        try {
          const packet = JSON.parse(event.data);
          if (packet.data?.type === 'settings') applySettings(packet.data.settings || {});
        } catch (error) {
          console.error('[Interaction War widget] SSE tidak valid:', error);
        }
      });
    } catch (error) {
      sse = null;
      console.error('[Interaction War widget] Gagal membuka SSE fallback:', error);
    }
  }

  function connect() {
    if (socket && (socket.readyState === WebSocket.CONNECTING || socket.readyState === WebSocket.OPEN)) return;
    const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
    socket = new WebSocket(`${protocol}//${window.location.host}/api/realtime`, 'jule.v1');
    const currentSocket = socket;
    socket.addEventListener('open', () => {
      if (socket !== currentSocket) return;
      window.OverlayRealtimeMetrics?.setConnectionState('interaction-war', true);
      if (sse) {
        sse.close();
        sse = null;
      }
      window.clearTimeout(stableTimer);
      stableTimer = window.setTimeout(() => {
        reconnectAttempts = 0;
        stableTimer = null;
      }, 30000);
    });
    socket.addEventListener('message', (message) => {
      try {
        const packet = JSON.parse(message.data);
        if (packet.type === 'event' && packet.event === 'interaction.event') {
          window.InteractionWarAnimations.acceptEvent(packet.data);
        } else if (packet.type === 'event' && packet.event === 'interaction.settings') {
          applySettings(packet.data || {});
        }
      } catch (error) {
        console.error('[Interaction War widget] Event tidak valid:', error);
      }
    });
    socket.addEventListener('close', () => {
      if (socket !== currentSocket) return;
      window.OverlayRealtimeMetrics?.setConnectionState('interaction-war', false);
      window.clearTimeout(stableTimer);
      stableTimer = null;
      socket = null;
      connectSseFallback();
      scheduleReconnect();
    });
    socket.addEventListener('error', () => socket?.close());
  }

  function applySettings(settings) {
    const visible = settings.enabled === true &&
      settings.overlayEnabled === true &&
      settings.showWidgetInOverlay === true &&
      profileEnabled;
    widget.hidden = !visible;
    widget.classList.toggle('compact', settings.compactOverlay === true);
    if (visible) connect();
    else {
      closeStream();
      window.InteractionWarAnimations.clear();
    }
  }

  async function syncWidgetSetting() {
    if (checking) return;
    checking = true;
    try {
      const response = await fetch('/api/interaction-war/state', { cache: 'no-store' });
      if (!response.ok) throw new Error(`HTTP ${response.status}`);
      const data = await response.json();
      lastSettingsError = '';
      applySettings(data.settings || {});
    } catch (error) {
      const message = error?.message || String(error);
      if (message !== lastSettingsError) {
        console.error('[Interaction War widget] Gagal memuat pengaturan:', error);
        lastSettingsError = message;
      }
      widget.hidden = true;
      closeStream();
      window.InteractionWarAnimations.clear();
    } finally {
      checking = false;
    }
  }

  syncWidgetSetting();
  const settingsTimer = window.setInterval(syncWidgetSetting, 3000);
  window.addEventListener('jule-overlay-module-visibility', (event) => {
    if (event.detail?.id !== 'interactionWar') return;
    profileEnabled = event.detail.enabled === true;
    if (!profileEnabled) {
      widget.hidden = true;
      closeStream();
      window.InteractionWarAnimations.clear();
    } else {
      syncWidgetSetting();
    }
  });
  window.addEventListener('pagehide', () => {
    window.clearInterval(settingsTimer);
    closeStream();
    window.InteractionWarAnimations.clear();
  }, { once: true });
})();
