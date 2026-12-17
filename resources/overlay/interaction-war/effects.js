(function () {
  const assets = new Set([
    'sandal', 'tomat', 'telur', 'bom', 'petir',
    'bunga', 'love', 'mahkota', 'shield', 'heal', 'duel'
  ]);
  window.InteractionWarEffects = {
    has(item) { return assets.has(String(item || '').toLowerCase()); },
    asset(item) { return `/overlay/interaction-war/assets/${String(item || '').toLowerCase()}.svg`; },
    visualClass(item) { return String(item || '').toLowerCase().replace(/[^a-z0-9_-]/g, ''); }
  };
})();
