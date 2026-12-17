(function () {
  const DISPLAY_SIZE_MULTIPLIER = 2;
  const PARTICLE_MAP = {
    'explosion': ['💥', '🔥', '💨', '✨'],
    'slap-shake': ['💥', '💫', '⭐', '💨'],
    'splat-red': ['🍅', '💧', '🔴', '💥'],
    'egg-crack': ['🍳', '💛', '🤍', '💥'],
    'cream-stick': ['🧁', '🍰', '🤍', '✨'],
    'rock-smash': ['🪨', '💨', '💥', '⚡'],
    'stink-splat': ['💩', '💨', '🪰', '🤢'],
    'fish-slap': ['🐟', '💦', '🫧', '💫'],
    'petal-shower': ['🌹', '🌸', '💖', '✨'],
    'lightning-bolt': ['⚡', '🌩️', '✨', '💥'],
    'splat': ['💥', '✨', '💫', '💨']
  };

  function resolveAspect(stageEl, preferredAspect) {
    if (preferredAspect === '16:9' || preferredAspect === '9:16') {
      return preferredAspect;
    }
    const rect = stageEl.getBoundingClientRect();
    if (rect.width > 0 && rect.height > 0) {
      return rect.height > rect.width ? '9:16' : '16:9';
    }
    return window.innerHeight > window.innerWidth ? '9:16' : '16:9';
  }

  function createPlayerCard(player, roleLabel, coords, showBadge) {
    if (!showBadge) return null;
    const card = document.createElement('div');
    const platform = String(player?.platform || 'tiktok').toLowerCase();
    card.className = `thr-player-card platform-${platform} ${roleLabel === 'TARGET' ? 'is-target' : 'is-sender'}`;
    card.style.left = `${coords.xPct}%`;
    card.style.top = `${coords.yPct}%`;

    const avatarUrl = player?.avatarUrl || player?.profileImageUrl || player?.profilePictureUrl || player?.avatar;
    if (avatarUrl) {
      const img = document.createElement('img');
      img.className = 'thr-avatar';
      img.src = avatarUrl;
      img.alt = player.username || player.displayName || 'player';
      img.referrerPolicy = 'no-referrer';
      img.onerror = () => {
        const fallback = document.createElement('div');
        fallback.className = 'thr-avatar';
        fallback.textContent = String(player?.username || player?.displayName || '?').charAt(0).toUpperCase();
        img.replaceWith(fallback);
      };
      card.appendChild(img);
    } else {
      const avatar = document.createElement('div');
      avatar.className = 'thr-avatar';
      avatar.textContent = String(player?.username || player?.displayName || '?').charAt(0).toUpperCase();
      card.appendChild(avatar);
    }

    const meta = document.createElement('div');
    meta.className = 'thr-meta';

    const roleRow = document.createElement('div');
    roleRow.className = 'thr-role-row';

    const platBadge = document.createElement('span');
    platBadge.className = `thr-plat-tag ${platform}`;
    platBadge.textContent = platform === 'youtube' ? 'YT' : platform === 'tiktok' ? 'TT' : 'SIM';

    const roleText = document.createElement('span');
    roleText.textContent = roleLabel;

    roleRow.appendChild(platBadge);
    roleRow.appendChild(roleText);

    const nameEl = document.createElement('div');
    nameEl.className = 'thr-name';
    nameEl.textContent = `@${player?.username || player?.displayName || 'viewer'}`;

    meta.appendChild(roleRow);
    meta.appendChild(nameEl);
    card.appendChild(meta);

    return card;
  }

  class ThrowablesOverlayEngine {
    constructor(stageElement, options = {}) {
      this.stage = stageElement;
      this.seenIds = new Set();
      this.seenOrder = [];
      this.activeAnimations = 0;
      this.queue = [];
      this.animationFrameIds = new Set();
      this.timeoutIds = new Set();
      this.animationGeneration = 0;
      this.settings = {
        layoutMode: options.aspect || 'auto',
        overlayPosition: 'full',
        overlayScale: 1,
        volume: 0.8,
        muted: Boolean(options.muted),
        maxConcurrent: 4,
        maxQueueSize: 50,
        showSenderBadge: true,
        showTargetBadge: true
      };
      this.applySettings(this.settings);
    }

    applySettings(patch = {}) {
      this.settings = { ...this.settings, ...patch };
      if (!this.stage) return;

      const scale = Math.min(1.8, Math.max(0.5, Number(this.settings.overlayScale || 1)));
      this.stage.style.setProperty('--thr-scale', String(scale * DISPLAY_SIZE_MULTIPLIER));

      this.stage.classList.remove('pos-full', 'pos-top', 'pos-bottom');
      this.stage.classList.add(`pos-${this.settings.overlayPosition || 'full'}`);

      const aspect = resolveAspect(this.stage, this.settings.layoutMode);
      this.stage.classList.toggle('aspect-9-16', aspect === '9:16');
      this.stage.classList.toggle('aspect-16-9', aspect === '16:9');

      if (window.JuleThrowablesAudio) {
        window.JuleThrowablesAudio.configure({
          volume: Number(this.settings.volume ?? 0.8),
          muted: Boolean(this.settings.muted)
        });
      }
    }

    _performanceMode() {
      return document.body?.dataset.performanceMode ||
        document.documentElement?.dataset.performanceMode ||
        'normal';
    }

    _requestFrame(callback) {
      const requestFrame = window.requestAnimationFrame ||
        (typeof requestAnimationFrame === 'function' ? requestAnimationFrame : null);
      if (!requestFrame) throw new Error('requestAnimationFrame tidak tersedia untuk animasi Throwables.');
      const generation = this.animationGeneration;
      let frameId;
      frameId = requestFrame.call(window, (timestamp) => {
        this.animationFrameIds.delete(frameId);
        if (generation !== this.animationGeneration) return;
        callback(timestamp);
      });
      this.animationFrameIds.add(frameId);
      return frameId;
    }

    _setTimer(callback, delay) {
      let timerId;
      timerId = window.setTimeout(() => {
        this.timeoutIds.delete(timerId);
        callback();
      }, delay);
      this.timeoutIds.add(timerId);
      return timerId;
    }

    _markSeen(eventId) {
      if (!eventId) return true;
      if (this.seenIds.has(eventId)) return false;
      this.seenIds.add(eventId);
      this.seenOrder.push(eventId);
      if (this.seenOrder.length > 500) {
        const oldest = this.seenOrder.shift();
        if (oldest) this.seenIds.delete(oldest);
      }
      return true;
    }

    acceptEvent(eventPayload) {
      if (!eventPayload || !this.stage) return false;
      const eventId = eventPayload.id || eventPayload.transactionId;
      if (eventId && !this._markSeen(eventId)) return false;

      if (eventPayload.settingsSnapshot) {
        const snap = eventPayload.settingsSnapshot;
        this.applySettings({
          overlayScale: snap.overlayScale ?? this.settings.overlayScale,
          volume: snap.volume ?? this.settings.volume,
          showSenderBadge: snap.showSenderBadge ?? this.settings.showSenderBadge,
          showTargetBadge: snap.showTargetBadge ?? this.settings.showTargetBadge
        });
      }

      const maxQueue = Number(this.settings.maxQueueSize || 50);
      if (this.queue.length >= maxQueue) {
        this.queue.shift();
      }
      this.queue.push(eventPayload);
      this._pump();
      return true;
    }

    _pump() {
      const mode = this._performanceMode();
      const configuredMax = Number(this.settings.maxConcurrent || 4);
      const maxConcurrent = Math.min(configuredMax, mode === 'ultra-low' ? 1 : mode === 'low' ? 2 : configuredMax);
      while (this.activeAnimations < maxConcurrent && this.queue.length > 0) {
        const next = this.queue.shift();
        if (next) this._play(next);
      }
    }

    _play(event) {
      if (!this.stage) return;
      this.activeAnimations += 1;

      const rect = this.stage.getBoundingClientRect();
      const width = rect.width || window.innerWidth || 1280;
      const height = rect.height || window.innerHeight || 720;
      const aspect = resolveAspect(this.stage, this.settings.layoutMode);
      this.stage.classList.toggle('aspect-9-16', aspect === '9:16');
      this.stage.classList.toggle('aspect-16-9', aspect === '16:9');

      const pair = (event.positions && event.positions[aspect]) || {
        from: { xPct: 18, yPct: 30 },
        to: { xPct: 82, yPct: 70 }
      };

      const startX = (pair.from.xPct / 100) * width;
      const startY = (pair.from.yPct / 100) * height;
      const endX = (pair.to.xPct / 100) * width;
      const endY = (pair.to.yPct / 100) * height;

      const totalDuration = Math.min(8000, Math.max(900, Number(event.item?.durationMs || 2000)));
      const flightMs = Math.round(totalDuration * 0.48);
      const impactMs = Math.max(650, totalDuration - flightMs);

      const senderCard = createPlayerCard(event.sender, 'PENGIRIM', pair.from, this.settings.showSenderBadge);
      const targetCard = createPlayerCard(event.target, 'TARGET', pair.to, this.settings.showTargetBadge);

      if (senderCard) this.stage.appendChild(senderCard);
      if (targetCard) this.stage.appendChild(targetCard);

      const caption = document.createElement('div');
      caption.className = 'thr-caption';
      caption.style.left = `${pair.from.xPct}%`;
      caption.style.top = `${pair.from.yPct}%`;
      caption.textContent = `${event.item?.icon || '🎯'} ${event.item?.name || 'Item'} → @${event.target?.username || 'target'}`;
      this.stage.appendChild(caption);

      const projectile = document.createElement('div');
      projectile.className = 'thr-projectile';
      projectile.textContent = event.item?.icon || '🎯';
      this.stage.appendChild(projectile);

      if (window.JuleThrowablesAudio) {
        window.JuleThrowablesAudio.playWhoosh();
      }

      const throwAnim = event.item?.throwAnimation || 'arc';
      const impactAnim = event.item?.impactAnimation || 'splat';
      const soundEffect = event.item?.soundEffect || 'slap';
      const arcLift = throwAnim === 'fast-line' ? 18 : throwAnim === 'sky-strike' ? 160 : 95;
      const spinTurns = throwAnim === 'spin-fast' || throwAnim === 'flop-spin' ? 720 : throwAnim === 'wobble' ? 180 : 360;

      const startTime = performance.now();
      let lastTrailTime = 0;
      let lastFrameTime = 0;
      const mode = this._performanceMode();
      const frameInterval = mode === 'ultra-low' ? 1000 / 24 : mode === 'low' ? 1000 / 30 : 0;
      const trailInterval = mode === 'ultra-low' ? Infinity : mode === 'low' ? 110 : 55;

      const step = (now) => {
        if (frameInterval && lastFrameTime && now - lastFrameTime < frameInterval && now - startTime < flightMs) {
          this._requestFrame(step);
          return;
        }
        lastFrameTime = now;
        const elapsed = now - startTime;
        const t = Math.min(1, elapsed / flightMs);
        const ease = t < 0.5 ? 2 * t * t : 1 - Math.pow(-2 * t + 2, 2) / 2;

        let x = startX + (endX - startX) * ease;
        let y = startY + (endY - startY) * ease - Math.sin(Math.PI * t) * arcLift;
        if (throwAnim === 'sky-strike') {
          x = endX + Math.sin(t * Math.PI * 3) * 14 * (1 - t);
          y = -40 + (endY + 40) * ease;
        } else if (throwAnim === 'wobble') {
          y += Math.sin(t * Math.PI * 6) * 12;
        }

        const rot = spinTurns * t;
        const scale = (0.85 + Math.sin(Math.PI * t) * 0.42) *
          Number(this.settings.overlayScale || 1) *
          DISPLAY_SIZE_MULTIPLIER;
        projectile.style.transform = `translate3d(${x}px, ${y}px, 0) rotate(${rot}deg) scale(${scale})`;

        if (now - lastTrailTime > trailInterval && t < 0.92) {
          lastTrailTime = now;
          const trail = document.createElement('div');
          trail.className = 'thr-projectile-trail';
          trail.style.left = `${x}px`;
          trail.style.top = `${y}px`;
          this.stage.appendChild(trail);
          this._setTimer(() => trail.remove(), 390);
        }

        if (t < 1) {
          this._requestFrame(step);
        } else {
          projectile.remove();
          this._triggerImpact({
            event,
            pair,
            impactAnim,
            soundEffect,
            targetCard,
            impactMs
          });

          this._setTimer(() => {
            caption.remove();
            if (senderCard) {
              senderCard.classList.add('leaving');
              this._setTimer(() => senderCard.remove(), 260);
            }
            if (targetCard) {
              targetCard.classList.add('leaving');
              this._setTimer(() => targetCard.remove(), 260);
            }
            this.activeAnimations = Math.max(0, this.activeAnimations - 1);
            this._pump();
          }, impactMs);
        }
      };

      this._requestFrame(step);
    }

    _triggerImpact({ event, pair, impactAnim, soundEffect, targetCard, impactMs }) {
      if (window.JuleThrowablesAudio) {
        window.JuleThrowablesAudio.playImpact(soundEffect);
      }

      if (targetCard) {
        targetCard.classList.add('hit');
      }

      if (impactAnim === 'explosion' || impactAnim === 'rock-smash' || impactAnim === 'lightning-bolt') {
        const cls = impactAnim === 'explosion' ? 'shake-hard' : 'shake-soft';
        this.stage.classList.remove('shake-soft', 'shake-hard');
        if (this._performanceMode() !== 'ultra-low') void this.stage.offsetWidth;
        this.stage.classList.add(cls);
        this._setTimer(() => this.stage.classList.remove(cls), 540);
      }

      const impactEl = document.createElement('div');
      impactEl.className = `thr-impact ${impactAnim}`;
      impactEl.style.left = `${pair.to.xPct}%`;
      impactEl.style.top = `${pair.to.yPct}%`;

      if (impactAnim === 'lightning-bolt') {
        const beam = document.createElement('div');
        beam.className = 'thr-lightning-beam';
        impactEl.appendChild(beam);
      }

      const ring = document.createElement('div');
      ring.className = 'thr-impact-ring';
      impactEl.appendChild(ring);

      const badge = document.createElement('div');
      badge.className = 'thr-impact-badge';
      badge.textContent = event.item?.icon || '💥';
      impactEl.appendChild(badge);

      const particles = PARTICLE_MAP[impactAnim] || PARTICLE_MAP.splat;
      const mode = this._performanceMode();
      const count = mode === 'ultra-low' ? 0 : mode === 'low' ? 4 : 8;
      for (let i = 0; i < count; i++) {
        const angle = (Math.PI * 2 * i) / count + (Math.random() * 0.4 - 0.2);
        const dist = 48 + Math.random() * 58;
        const p = document.createElement('span');
        p.className = 'thr-particle';
        p.textContent = particles[i % particles.length];
        p.style.setProperty('--px', `${Math.round(Math.cos(angle) * dist)}px`);
        p.style.setProperty('--py', `${Math.round(Math.sin(angle) * dist)}px`);
        p.style.setProperty('--pr', `${Math.round(Math.random() * 240 - 120)}deg`);
        p.style.setProperty('--p-dur', `${Math.min(900, impactMs)}ms`);
        impactEl.appendChild(p);
      }

      this.stage.appendChild(impactEl);
      this._setTimer(() => impactEl.remove(), Math.max(700, impactMs));
    }

    clear() {
      this.queue = [];
      this.animationGeneration += 1;
      const cancelFrame = window.cancelAnimationFrame ||
        (typeof cancelAnimationFrame === 'function' ? cancelAnimationFrame : null);
      if (cancelFrame) {
        for (const frameId of this.animationFrameIds) cancelFrame.call(window, frameId);
      }
      for (const timerId of this.timeoutIds) window.clearTimeout(timerId);
      this.animationFrameIds.clear();
      this.timeoutIds.clear();
      this.activeAnimations = 0;
      if (this.stage) {
        this.stage.replaceChildren();
      }
    }
  }

  window.JuleThrowablesEngine = ThrowablesOverlayEngine;
})();
