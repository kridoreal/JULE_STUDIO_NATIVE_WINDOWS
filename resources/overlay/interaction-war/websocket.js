(function () {
  const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
  const socket = new WebSocket(`${protocol}//${window.location.host}/api/realtime`, 'jule.v1');
  const compact = new URLSearchParams(window.location.search).get('compact');
  if (compact === '1' || compact === 'true') document.getElementById('arena').classList.add('compact');

  socket.addEventListener('message', (event) => {
    try {
      const packet = JSON.parse(event.data);
      if (packet.type === 'event' && packet.event === 'interaction.event') {
        window.InteractionWarAnimations.acceptEvent(packet.data);
      }
    } catch (error) {
      console.error('[Interaction War overlay] Event invalid:', error);
    }
  });
  window.addEventListener('pagehide', () => socket.close(), { once: true });
})();
