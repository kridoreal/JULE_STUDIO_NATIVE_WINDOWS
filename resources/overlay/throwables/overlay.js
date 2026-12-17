(function () {
  const root = document.getElementById('throwables-root');
  const stage = document.getElementById('throwables-stage');
  const params = new URLSearchParams(window.location.search);
  const aspectOverride = params.get('aspect');
  const mutedOverride = params.get('muted') === '1' || params.get('muted') === 'true';

  const engine = new window.JuleThrowablesEngine(stage, {
    aspect: aspectOverride === '16:9' || aspectOverride === '9:16' ? aspectOverride : 'auto',
    muted: mutedOverride
  });

  let socket = null;
  let sse = null;
  let wsReconnectTimer = null;

  function applyServerSettings(settings = {}) {
    const visible = settings.enabled !== false && settings.overlayEnabled !== false;
    root.hidden = !visible;
    engine.applySettings({
      ...settings,
      layoutMode: aspectOverride === '16:9' || aspectOverride === '9:16'
        ? aspectOverride
        : (settings.layoutMode || 'auto'),
      muted: mutedOverride ? true : Boolean(settings.muted)
    });
  }

  function connectWebSocket() {
    if (socket && (socket.readyState === WebSocket.CONNECTING || socket.readyState === WebSocket.OPEN)) return;
    try {
      const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
      socket = new WebSocket(`${protocol}//${window.location.host}/api/realtime`, 'jule.v1');
      socket.addEventListener('message', (msg) => {
        try {
          const packet = JSON.parse(msg.data);
          if (packet.type === 'event' && packet.event === 'throwable.event') {
            engine.acceptEvent(packet.data);
          } else if (packet.type === 'event' && packet.event === 'throwable.settings') {
            applyServerSettings(packet.data);
          }
        } catch (_) {}
      });
      socket.addEventListener('close', () => {
        socket = null;
        if (!wsReconnectTimer) {
          wsReconnectTimer = window.setTimeout(() => {
            wsReconnectTimer = null;
            connectWebSocket();
          }, 3000);
        }
      });
      socket.addEventListener('error', () => {
        try { socket?.close(); } catch (_) {}
      });
    } catch (_) {}
  }

  function connectSse() {
    if (sse) return;
    try {
      sse = new EventSource('/api/throwables/stream');
      sse.addEventListener('throwable-init', (e) => {
        try {
          const payload = JSON.parse(e.data);
          if (payload?.settings) applyServerSettings(payload.settings);
        } catch (_) {}
      });
      sse.addEventListener('throwable', (e) => {
        try {
          const payload = JSON.parse(e.data);
          engine.acceptEvent(payload);
        } catch (_) {}
      });
      sse.addEventListener('throwable-settings', (e) => {
        try {
          const settings = JSON.parse(e.data);
          applyServerSettings(settings);
        } catch (_) {}
      });
    } catch (_) {}
  }

  async function syncState() {
    try {
      const res = await fetch('/api/throwables/state', { cache: 'no-store' });
      if (!res.ok) return;
      const data = await res.json();
      if (data?.settings) {
        applyServerSettings(data.settings);
      }
    } catch (_) {}
  }

  syncState();
  connectWebSocket();
  connectSse();

  window.addEventListener('resize', () => engine.applySettings({}));
  window.addEventListener('pagehide', () => {
    if (wsReconnectTimer) window.clearTimeout(wsReconnectTimer);
    if (socket) socket.close();
    if (sse) sse.close();
  }, { once: true });
})();
