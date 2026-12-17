(function () {
  class ThrowablesAudioEngine {
    constructor() {
      this.ctx = null;
      this.volume = 0.8;
      this.muted = false;
    }

    configure({ volume, muted } = {}) {
      if (typeof volume === 'number' && Number.isFinite(volume)) {
        this.volume = Math.min(1, Math.max(0, volume));
      }
      if (typeof muted === 'boolean') {
        this.muted = muted;
      }
    }

    _ensureContext() {
      if (this.muted || this.volume <= 0) return null;
      const AudioCtx = window.AudioContext || window.webkitAudioContext;
      if (!AudioCtx) return null;
      if (!this.ctx) {
        try {
          this.ctx = new AudioCtx();
        } catch (_) {
          return null;
        }
      }
      if (this.ctx.state === 'suspended') {
        this.ctx.resume().catch(() => {});
      }
      return this.ctx;
    }

    _noiseBuffer(ctx, durationSec) {
      const len = Math.max(1, Math.floor(ctx.sampleRate * durationSec));
      const buffer = ctx.createBuffer(1, len, ctx.sampleRate);
      const data = buffer.getChannelData(0);
      for (let i = 0; i < len; i++) {
        data[i] = Math.random() * 2 - 1;
      }
      return buffer;
    }

    playWhoosh() {
      const ctx = this._ensureContext();
      if (!ctx) return;
      const now = ctx.currentTime;
      const src = ctx.createBufferSource();
      src.buffer = this._noiseBuffer(ctx, 0.22);

      const filter = ctx.createBiquadFilter();
      filter.type = 'bandpass';
      filter.frequency.setValueAtTime(320, now);
      filter.frequency.exponentialRampToValueAtTime(1400, now + 0.18);

      const gain = ctx.createGain();
      gain.gain.setValueAtTime(0.001, now);
      gain.gain.linearRampToValueAtTime(0.16 * this.volume, now + 0.05);
      gain.gain.exponentialRampToValueAtTime(0.001, now + 0.21);

      src.connect(filter);
      filter.connect(gain);
      gain.connect(ctx.destination);
      src.start(now);
      src.stop(now + 0.22);
    }

    playImpact(soundEffect = 'slap') {
      const ctx = this._ensureContext();
      if (!ctx) return;
      const now = ctx.currentTime;
      const vol = this.volume;

      if (soundEffect === 'explosion' || soundEffect === 'thunder') {
        const osc = ctx.createOscillator();
        const gain = ctx.createGain();
        osc.type = soundEffect === 'thunder' ? 'sawtooth' : 'sine';
        osc.frequency.setValueAtTime(soundEffect === 'thunder' ? 140 : 110, now);
        osc.frequency.exponentialRampToValueAtTime(28, now + 0.45);
        gain.gain.setValueAtTime(0.45 * vol, now);
        gain.gain.exponentialRampToValueAtTime(0.001, now + 0.48);
        osc.connect(gain);
        gain.connect(ctx.destination);
        osc.start(now);
        osc.stop(now + 0.5);

        const noise = ctx.createBufferSource();
        noise.buffer = this._noiseBuffer(ctx, 0.42);
        const lp = ctx.createBiquadFilter();
        lp.type = 'lowpass';
        lp.frequency.setValueAtTime(soundEffect === 'thunder' ? 1800 : 850, now);
        lp.frequency.exponentialRampToValueAtTime(120, now + 0.4);
        const ng = ctx.createGain();
        ng.gain.setValueAtTime(0.38 * vol, now);
        ng.gain.exponentialRampToValueAtTime(0.001, now + 0.42);
        noise.connect(lp);
        lp.connect(ng);
        ng.connect(ctx.destination);
        noise.start(now);
        noise.stop(now + 0.43);
        return;
      }

      if (soundEffect === 'sparkle') {
        const notes = [659.25, 880, 1174.66, 1318.5];
        notes.forEach((freq, idx) => {
          const osc = ctx.createOscillator();
          const gain = ctx.createGain();
          osc.type = 'triangle';
          const t = now + idx * 0.055;
          osc.frequency.setValueAtTime(freq, t);
          gain.gain.setValueAtTime(0.18 * vol, t);
          gain.gain.exponentialRampToValueAtTime(0.001, t + 0.24);
          osc.connect(gain);
          gain.connect(ctx.destination);
          osc.start(t);
          osc.stop(t + 0.25);
        });
        return;
      }

      if (soundEffect === 'crack' || soundEffect === 'splat' || soundEffect === 'squish' || soundEffect === 'cream') {
        const noise = ctx.createBufferSource();
        noise.buffer = this._noiseBuffer(ctx, 0.2);
        const bp = ctx.createBiquadFilter();
        bp.type = 'bandpass';
        bp.frequency.setValueAtTime(soundEffect === 'crack' ? 2200 : 900, now);
        bp.frequency.exponentialRampToValueAtTime(220, now + 0.18);
        const gain = ctx.createGain();
        gain.gain.setValueAtTime(0.32 * vol, now);
        gain.gain.exponentialRampToValueAtTime(0.001, now + 0.2);
        noise.connect(bp);
        bp.connect(gain);
        gain.connect(ctx.destination);
        noise.start(now);
        noise.stop(now + 0.21);
        return;
      }

      // Default slap / thud / wet-slap
      const osc = ctx.createOscillator();
      const gain = ctx.createGain();
      osc.type = soundEffect === 'thud' ? 'sine' : 'triangle';
      osc.frequency.setValueAtTime(soundEffect === 'thud' ? 145 : 320, now);
      osc.frequency.exponentialRampToValueAtTime(48, now + 0.16);
      gain.gain.setValueAtTime(0.36 * vol, now);
      gain.gain.exponentialRampToValueAtTime(0.001, now + 0.18);
      osc.connect(gain);
      gain.connect(ctx.destination);
      osc.start(now);
      osc.stop(now + 0.19);
    }
  }

  window.JuleThrowablesAudio = new ThrowablesAudioEngine();
})();
