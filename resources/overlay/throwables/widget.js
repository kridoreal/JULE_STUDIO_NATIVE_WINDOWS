(function () {
  const widget = document.getElementById('throwables-widget');
  const stage = document.getElementById('throwables-stage');
  if (!widget || !stage || !window.JuleThrowablesEngine) return;

  const engine = new window.JuleThrowablesEngine(stage, { aspect: 'auto' });
  window.JuleThrowablesRuntime = engine;
  let socket = null;
  let sse = null;
  let wsReconnectTimer = null;
  let wsFallbackTimer = null;
  let checking = false;
  let reconnectAttempts = 0;
  let stableTimer = null;
  let profileEnabled = true;
  let lastSettingsError = '';

  function scheduleReconnect() {
    if (widget.hidden || wsReconnectTimer) return;
    reconnectAttempts += 1;
    const delay = Math.min(30000, 1000 * (2 ** Math.min(reconnectAttempts - 1, 5)));
    wsReconnectTimer = window.setTimeout(() => {
      wsReconnectTimer = null;
      connectStreams();
    }, delay);
  }

  function connectSseFallback() {
    if (sse || widget.hidden) return;
    try {
      sse = new EventSource('/api/throwables/stream');
      sse.addEventListener('throwable', (event) => {
        try {
          engine.acceptEvent(JSON.parse(event.data));
        } catch (_) {}
      });
      sse.addEventListener('throwable-settings', (event) => {
        try {
          applySettings(JSON.parse(event.data));
        } catch (_) {}
      });
    } catch (error) {
      console.error('[Throwables widget] Gagal membuka SSE fallback:', error);
    }
  }

  function closeStreams() {
    if (wsReconnectTimer) {
      window.clearTimeout(wsReconnectTimer);
      wsReconnectTimer = null;
    }
    window.clearTimeout(wsFallbackTimer);
    wsFallbackTimer = null;
    window.clearTimeout(stableTimer);
    stableTimer = null;
    window.OverlayRealtimeMetrics?.setConnectionState('throwables', false);
    if (socket) {
      const closingSocket = socket;
      socket = null;
      closingSocket.onclose = null;
      try { closingSocket.close(); } catch (_) {}
    }
    if (sse) {
      try { sse.close(); } catch (_) {}
      sse = null;
    }
  }

  function connectStreams() {
    if (!socket || (socket.readyState !== WebSocket.CONNECTING && socket.readyState !== WebSocket.OPEN)) {
      try {
        const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
        socket = new WebSocket(`${protocol}//${window.location.host}/api/realtime`, 'jule.v1');
        const currentSocket = socket;
        socket.addEventListener('open', () => {
          if (socket !== currentSocket) return;
          window.OverlayRealtimeMetrics?.setConnectionState('throwables', true);
          window.clearTimeout(wsFallbackTimer);
          wsFallbackTimer = null;
          window.clearTimeout(stableTimer);
          stableTimer = window.setTimeout(() => {
            reconnectAttempts = 0;
            stableTimer = null;
          }, 30000);
          if (sse) {
            sse.close();
            sse = null;
          }
        });
        socket.addEventListener('message', (msg) => {
          try {
            const packet = JSON.parse(msg.data);
            if (packet.type === 'event' && packet.event === 'throwable.event') {
              engine.acceptEvent(packet.data);
            } else if (packet.type === 'event' && packet.event === 'throwable.settings') {
              applySettings(packet.data);
            }
          } catch (_) {}
        });
        socket.addEventListener('close', () => {
          if (socket !== currentSocket) return;
          window.OverlayRealtimeMetrics?.setConnectionState('throwables', false);
          window.clearTimeout(wsFallbackTimer);
          wsFallbackTimer = null;
          window.clearTimeout(stableTimer);
          stableTimer = null;
          socket = null;
          connectSseFallback();
          scheduleReconnect();
        });
        socket.addEventListener('error', () => {
          try { socket?.close(); } catch (_) {}
        });
        wsFallbackTimer = window.setTimeout(() => {
          wsFallbackTimer = null;
          if (!socket || socket.readyState !== WebSocket.OPEN) connectSseFallback();
        }, 4000);
      } catch (error) {
        console.error('[Throwables widget] Gagal membuat WebSocket:', error);
        connectSseFallback();
      }
    }
  }

  function applySettings(settings = {}) {
    const visible = settings.enabled === true &&
      settings.overlayEnabled === true &&
      settings.showInMainOverlay !== false &&
      profileEnabled;
    widget.hidden = !visible;
    engine.applySettings(settings);
    if (visible) {
      connectStreams();
    } else {
      closeStreams();
      engine.clear();
    }
  }

  async function syncWidgetSetting() {
    if (checking) return;
    checking = true;
    try {
      const response = await fetch('/api/throwables/state', { cache: 'no-store' });
      if (!response.ok) throw new Error(`HTTP ${response.status}`);
      const data = await response.json();
      lastSettingsError = '';
      applySettings(data.settings || {});
    } catch (error) {
      const message = error?.message || String(error);
      if (message !== lastSettingsError) {
        console.error('[Throwables widget] Gagal memuat pengaturan:', error);
        lastSettingsError = message;
      }
      widget.hidden = true;
      closeStreams();
      engine.clear();
    } finally {
      checking = false;
    }
  }

  syncWidgetSetting();
  window.addEventListener('jule-overlay-module-visibility', (event) => {
    if (event.detail?.id !== 'throwables') return;
    profileEnabled = event.detail.enabled === true;
    if (!profileEnabled) {
      widget.hidden = true;
      closeStreams();
      engine.clear();
    } else {
      syncWidgetSetting();
    }
  });
  window.addEventListener('resize', () => engine.applySettings({}));
  window.addEventListener('pagehide', () => {
    closeStreams();
    engine.clear();
  }, { once: true });
})();
