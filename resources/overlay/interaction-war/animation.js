(function () {
  const flightRoot = document.getElementById('flight-layer');
  const MAX_SEEN_EVENTS = 300;
  const MAX_QUEUED_EVENTS = 50;
  const MAX_ACTIVE_SCENES = 8;
  const seenEvents = new Set();
  const seenOrder = [];
  const pendingEvents = [];
  const removalTimers = new Set();
  let activeScenes = 0;

  function initials(name) {
    return String(name || '?')
      .trim()
      .split(/\s+/)
      .slice(0, 2)
      .map(part => part.charAt(0))
      .join('')
      .toUpperCase() || '?';
  }

  function createAccount(role, name, avatarUrl) {
    const account = document.createElement('div');
    account.className = `account ${role}`;

    const frame = document.createElement('div');
    frame.className = 'avatar-frame';
    const fallback = document.createElement('span');
    fallback.className = 'avatar-fallback';
    fallback.textContent = initials(name);
    frame.append(fallback);

    if (typeof avatarUrl === 'string' && /^https:\/\//i.test(avatarUrl) && avatarUrl.length <= 2048) {
      const avatar = document.createElement('img');
      avatar.className = 'account-avatar';
      avatar.alt = '';
      avatar.referrerPolicy = 'no-referrer';
      avatar.src = avatarUrl;
      avatar.onerror = () => {
        avatar.remove();
        fallback.hidden = false;
      };
      fallback.hidden = true;
      frame.append(avatar);
    }

    const label = document.createElement('span');
    label.className = 'account-name';
    label.textContent = String(name || (role === 'target' ? 'Target' : 'Penonton')).slice(0, 48);
    account.append(frame, label);
    return account;
  }

  function renderEvent(event) {
    const itemType = String(event.itemType || '').toLowerCase();
    const duration = Math.max(1000, Math.min(15000, Number(event.durationMs) || 3000));
    const scene = document.createElement('div');
    scene.className = `effect-scene ${window.InteractionWarEffects.visualClass(itemType)}${event.targetName ? ' has-target' : ''}`;
    scene.style.setProperty('--duration', `${duration}ms`);

    const actorName = event.actor?.displayName || event.actor?.username || 'Penonton';
    scene.append(createAccount('actor', actorName, event.actor?.avatarUrl));

    const projectile = document.createElement('div');
    projectile.className = 'projectile';
    const asset = document.createElement('img');
    asset.className = 'item-asset';
    asset.src = window.InteractionWarEffects.asset(itemType);
    asset.alt = itemType;
    asset.draggable = false;
    projectile.append(asset);
    scene.append(projectile);

    if (event.targetName) {
      scene.append(createAccount('target', event.targetName, event.targetAvatarUrl));
    }
    flightRoot.append(scene);
    activeScenes += 1;
    let timerId;
    timerId = window.setTimeout(() => {
      removalTimers.delete(timerId);
      scene.remove();
      activeScenes = Math.max(0, activeScenes - 1);
      pump();
    }, duration);
    removalTimers.add(timerId);
  }

  function pump() {
    const mode = document.body?.dataset.performanceMode || 'normal';
    const activeLimit = mode === 'ultra-low' ? 2 : mode === 'low' ? 4 : MAX_ACTIVE_SCENES;
    while (activeScenes < activeLimit && pendingEvents.length > 0) {
      renderEvent(pendingEvents.shift());
    }
  }

  function acceptEvent(event) {
    if (!event || event.type !== 'interaction:animation' || !event.id || seenEvents.has(event.id)) return;
    const itemType = String(event.itemType || '').toLowerCase();
    if (!window.InteractionWarEffects.has(itemType)) return;

    seenEvents.add(event.id);
    seenOrder.push(event.id);
    if (seenOrder.length > MAX_SEEN_EVENTS) seenEvents.delete(seenOrder.shift());
    if (pendingEvents.length >= MAX_QUEUED_EVENTS) pendingEvents.shift();
    pendingEvents.push(event);
    pump();
  }

  function clear() {
    pendingEvents.length = 0;
    for (const timerId of removalTimers) window.clearTimeout(timerId);
    removalTimers.clear();
    activeScenes = 0;
    flightRoot.replaceChildren();
  }

  window.InteractionWarAnimations = { acceptEvent, clear };
})();
