(function (global) {
  function initialize() {
  const root = document.getElementById('ms-root');
  if (!root) return null;
  const card = document.getElementById('ms-card');
  const platformBadge = document.getElementById('ms-platform-badge');
  const senderNameEl = document.getElementById('ms-sender-name');
  const statusLabelEl = document.getElementById('ms-status-label');
  const timerEl = document.getElementById('ms-timer');
  const mountEl = document.getElementById('ms-player-mount');
  const audioVisualEl = document.getElementById('ms-audio-visual');
  const audioThumbEl = document.getElementById('ms-audio-thumb');
  const audioFallbackEl = document.getElementById('ms-audio-fallback');
  const pausedCurtainEl = document.getElementById('ms-paused-curtain');
  const noticeCurtainEl = document.getElementById('ms-notice-curtain');
  const noticeTitleEl = document.getElementById('ms-notice-title');
  const noticeSubEl = document.getElementById('ms-notice-sub');
  const mediaTitleEl = document.getElementById('ms-media-title');
  const viewerMsgEl = document.getElementById('ms-viewer-message');
  const progressFillEl = document.getElementById('ms-progress-fill');
  const progressTrackEl = document.querySelector('.ms-progress-track');
  const nextRowEl = document.getElementById('ms-next-row');
  const nextTitleEl = document.getElementById('ms-next-title');

  const query = new URLSearchParams(window.location.search);
  const engineMode = query.get('mode') === 'engine';
  const audioOnly = engineMode && (query.get('audioOnly') === '1' || query.get('audioOnly') === 'true');
  if (document.body) document.body.classList.toggle('ms-engine-audio-only', audioOnly);
  const aspectParam = query.get('aspect');
  const detectAspect = () => {
    if (aspectParam === '9:16' || aspectParam === '16:9' || aspectParam === '1:1') return aspectParam;
    const activeAspect = document.documentElement?.dataset?.overlayAspect;
    if (activeAspect === '9:16' || activeAspect === '16:9' || activeAspect === '1:1') return activeAspect;
    const ratio = window.innerWidth / Math.max(1, window.innerHeight);
    if (ratio >= 0.85 && ratio <= 1.15) return '1:1';
    return ratio < 1 ? '9:16' : '16:9';
  };
  root.dataset.aspect = detectAspect();
  const forcedMute = !engineMode || query.get('muted') === '1' || query.get('muted') === 'true';

  const STATUS_TEXT = {
    idle: 'Standby',
    starting: 'Media Starting',
    playing: 'Media Playing',
    paused: 'Media Paused',
    finished: 'Media Finished',
    error: 'Media Error'
  };

  let socket = null;
  let engineAuthorized = false;
  let sse = null;
  let reconnectTimer = null;
  let reconnectAttempts = 0;
  let stableTimer = null;
  let disposed = false;
  let sseReconnectTimer = null;
  let wsFallbackTimer = null;
  let latestSnapshot = null;
  let activeQueueId = null;
  let detectedOrientation = null;
  let activeYtPlayer = null;
  let ytStartupTimer = null;
  let activeHtmlMedia = null;
  let htmlMediaStartupTimer = null;
  let activeSpotifyController = null;
  let spotifyStartupTimer = null;
  let spotifyAwaitingStart = false;
  let externalEmbedStartupTimer = null;
  let activeExternalEmbedFrame = null;
  let activeExternalEmbedUrl = '';
  let externalEmbedPaused = false;
  let externalEmbedStarted = false;
  let activeTikTokQueueId = null;
  let ytApiPromise = null;
  let spotifyApiPromise = null;
  let spotifyIframeApi = null;

  function reportRealtimeConnection(connected) {
    if (window.parent === window) {
      global.OverlayRealtimeMetrics?.setConnectionState('media-share', Boolean(connected));
      return;
    }
    window.parent.postMessage({
      type: 'jule-overlay-realtime',
      connection: 'media-share',
      connected: Boolean(connected)
    }, window.location.origin);
  }

  function formatSec(sec) {
    const safe = Math.max(0, Math.floor(sec));
    const m = String(Math.floor(safe / 60)).padStart(2, '0');
    const s = String(safe % 60).padStart(2, '0');
    return `${m}:${s}`;
  }

  function loadYouTubeIframeApi() {
    if (window.YT && typeof window.YT.Player === 'function') {
      return Promise.resolve(window.YT);
    }
    if (ytApiPromise) return ytApiPromise;
    ytApiPromise = new Promise((resolve, reject) => {
      const prev = window.onYouTubeIframeAPIReady;
      window.onYouTubeIframeAPIReady = function () {
        if (typeof prev === 'function') prev();
        resolve(window.YT);
      };
      const script = document.createElement('script');
      script.src = 'https://www.youtube.com/iframe_api';
      script.async = true;
      script.onerror = () => reject(new Error('YouTube IFrame API gagal dimuat'));
      document.head.appendChild(script);
    });
    return ytApiPromise;
  }

  function loadSpotifyIframeApi() {
    if (spotifyIframeApi) return Promise.resolve(spotifyIframeApi);
    if (spotifyApiPromise) return spotifyApiPromise;
    spotifyApiPromise = new Promise((resolve, reject) => {
      const previous = window.onSpotifyIframeApiReady;
      const apiTimeout = window.setTimeout(() => {
        spotifyApiPromise = null;
        reject(new Error('Spotify Embed API timeout'));
      }, 15000);
      window.onSpotifyIframeApiReady = (api) => {
        window.clearTimeout(apiTimeout);
        if (typeof previous === 'function') {
          try { previous(api); } catch (_) {}
        }
        spotifyIframeApi = api;
        resolve(api);
      };
      const script = document.createElement('script');
      script.src = 'https://open.spotify.com/embed/iframe-api/v1';
      script.async = true;
      script.onerror = () => {
        window.clearTimeout(apiTimeout);
        spotifyApiPromise = null;
        reject(new Error('Spotify Embed API gagal dimuat'));
      };
      document.head.appendChild(script);
    });
    return spotifyApiPromise;
  }

  async function reportPlayback(status, queueId, reason) {
    if (!engineMode || !engineAuthorized || !queueId) return;
    if (socket && socket.readyState === WebSocket.OPEN) {
      try {
        socket.send(JSON.stringify({
          type: 'mediashare.playback',
          status,
          queueId,
          reason: reason || ''
        }));
        return;
      } catch (_) {}
    }
  }

  function cleanupActivePlayer() {
    if (ytStartupTimer) {
      window.clearTimeout(ytStartupTimer);
      ytStartupTimer = null;
    }
    if (activeYtPlayer) {
      try { activeYtPlayer.destroy(); } catch (_) {}
      activeYtPlayer = null;
    }
    if (activeHtmlMedia) {
      try {
        activeHtmlMedia.pause();
        activeHtmlMedia.removeAttribute('src');
        activeHtmlMedia.load();
      } catch (_) {}
      activeHtmlMedia = null;
    }
    if (htmlMediaStartupTimer) {
      window.clearTimeout(htmlMediaStartupTimer);
      htmlMediaStartupTimer = null;
    }
    if (spotifyStartupTimer) {
      window.clearTimeout(spotifyStartupTimer);
      spotifyStartupTimer = null;
    }
    if (externalEmbedStartupTimer) {
      window.clearTimeout(externalEmbedStartupTimer);
      externalEmbedStartupTimer = null;
    }
    if (activeSpotifyController) {
      try { activeSpotifyController.destroy(); } catch (_) {}
      activeSpotifyController = null;
    }
    spotifyAwaitingStart = false;
    activeExternalEmbedFrame = null;
    activeExternalEmbedUrl = '';
    externalEmbedPaused = false;
    externalEmbedStarted = false;
    activeTikTokQueueId = null;
    mountEl.innerHTML = '';
    audioVisualEl.hidden = true;
  }

  function applyVolumeSettings(settings = {}) {
    const muted = forcedMute || Boolean(settings.overlayMuted);
    const volPct = Math.round(Math.min(1, Math.max(0, Number(settings.overlayVolume ?? 0.85))) * 100);
    if (activeYtPlayer && typeof activeYtPlayer.setVolume === 'function') {
      try {
        if (muted) activeYtPlayer.mute();
        else activeYtPlayer.unMute();
        activeYtPlayer.setVolume(volPct);
      } catch (_) {}
    }
    if (activeHtmlMedia) {
      activeHtmlMedia.muted = muted;
      activeHtmlMedia.volume = volPct / 100;
    }
    if (activeSpotifyController && typeof activeSpotifyController.setVolume === 'function') {
      try { activeSpotifyController.setVolume(muted ? 0 : volPct / 100); } catch (_) {}
    }
  }

  function applyPauseState(isPaused) {
    pausedCurtainEl.hidden = !isPaused;
    if (activeYtPlayer) {
      try {
        if (isPaused && typeof activeYtPlayer.pauseVideo === 'function') activeYtPlayer.pauseVideo();
        else if (!isPaused && typeof activeYtPlayer.playVideo === 'function') activeYtPlayer.playVideo();
      } catch (_) {}
    }
    if (activeHtmlMedia) {
      try {
        if (isPaused) activeHtmlMedia.pause();
        else activeHtmlMedia.play().catch(() => {});
      } catch (_) {}
    }
    if (activeSpotifyController) {
      try {
        if (isPaused) {
          spotifyAwaitingStart = true;
          if (spotifyStartupTimer) {
            window.clearTimeout(spotifyStartupTimer);
            spotifyStartupTimer = null;
          }
          activeSpotifyController.pause();
        } else {
          if (spotifyAwaitingStart && !spotifyStartupTimer) {
            const queueId = activeQueueId;
            spotifyStartupTimer = window.setTimeout(() => {
              spotifyStartupTimer = null;
              if (activeQueueId === queueId && spotifyAwaitingStart) {
                spotifyAwaitingStart = false;
                reportPlayback('error', queueId, 'Spotify tidak mulai memutar. Pastikan track publik dan Spotify Embed dapat diakses.');
              }
            }, 20000);
          }
          activeSpotifyController.resume();
        }
      } catch (_) {}
    }
    if (activeExternalEmbedFrame) {
      if (isPaused && !externalEmbedPaused) {
        externalEmbedPaused = true;
        if (externalEmbedStartupTimer) {
          window.clearTimeout(externalEmbedStartupTimer);
          externalEmbedStartupTimer = null;
        }
        activeExternalEmbedFrame.src = 'about:blank';
      } else if (!isPaused && externalEmbedPaused) {
        externalEmbedPaused = false;
        activeExternalEmbedFrame.src = activeExternalEmbedUrl;
        if (!externalEmbedStarted) {
          externalEmbedStartupTimer = window.setTimeout(() => {
            externalEmbedStartupTimer = null;
            if (activeQueueId && !externalEmbedStarted) {
              reportPlayback('error', activeQueueId, 'Embed Reel tidak dapat dimuat. Pastikan konten publik dan embed diizinkan.');
            }
          }, 20000);
        }
      }
    }
  }

  function resolveMediaOrientation(item) {
    const explicitOrientation = String(item?.orientation || item?.videoOrientation || '').toLowerCase();
    if (explicitOrientation === 'portrait' || explicitOrientation === 'landscape') {
      return explicitOrientation;
    }

    const aspectRatio = Number(item?.aspectRatio || item?.videoAspectRatio);
    if (Number.isFinite(aspectRatio) && aspectRatio > 0) {
      return aspectRatio < 1 ? 'portrait' : 'landscape';
    }

    const provider = String(item?.provider || '').toLowerCase();
    const playbackType = String(item?.playbackType || '').toLowerCase();
    const mediaUrl = String(item?.mediaUrl || item?.normalizedUrl || item?.embedUrl || '').toLowerCase();
    const portraitProviders = ['tiktok', 'instagram', 'facebook'];
    const portraitPlayback = ['tiktok_embed', 'instagram_reel_embed', 'facebook_reel_embed'];
    for (const candidate of portraitProviders) {
      if (provider.includes(candidate)) return 'portrait';
    }
    if (portraitPlayback.includes(playbackType)) return 'portrait';
    // YouTube Shorts memakai player yang sama dengan video biasa, tetapi
    // kontennya vertikal sehingga butuh panggung 9:16.
    if (/youtube(?:-nocookie)?\.com\/shorts\//.test(mediaUrl)) return 'portrait';
    return 'landscape';
  }

  function markHtmlMediaPlaying(mediaEl, queueId) {
    return () => {
      if (activeQueueId !== queueId || activeHtmlMedia !== mediaEl) return;
      if (htmlMediaStartupTimer) {
        window.clearTimeout(htmlMediaStartupTimer);
        htmlMediaStartupTimer = null;
      }
      reportPlayback('started', queueId);
    };
  }

  // Chromium/CEF OBS dapat memblokir autoplay bersuara. Coba putar normal,
  // lalu ulangi sekali dalam mode muted agar video tetap tampil di OBS.
  function startHtmlMediaPlayback(mediaEl, queueId, label) {
    if (htmlMediaStartupTimer) {
      window.clearTimeout(htmlMediaStartupTimer);
      htmlMediaStartupTimer = null;
    }
    htmlMediaStartupTimer = window.setTimeout(() => {
      htmlMediaStartupTimer = null;
      if (activeQueueId === queueId && activeHtmlMedia === mediaEl && mediaEl.paused) {
        reportPlayback(
          'error',
          queueId,
          `${label} tidak dapat diputar otomatis. Aktifkan audio/autoplay pada Browser Source OBS.`
        );
      }
    }, 20000);

    const attempt = mediaEl.play();
    if (attempt && typeof attempt.catch === 'function') {
      attempt.catch(() => {
        if (activeQueueId !== queueId || activeHtmlMedia !== mediaEl) return;
        try {
          mediaEl.muted = true;
          const mutedAttempt = mediaEl.play();
          if (mutedAttempt && typeof mutedAttempt.catch === 'function') {
            mutedAttempt.catch(() => {
              if (activeQueueId === queueId && activeHtmlMedia === mediaEl) {
                reportPlayback(
                  'error',
                  queueId,
                  `${label} tidak dapat diputar otomatis di Browser Source OBS.`
                );
              }
            });
          }
        } catch (_) {}
      });
    }
  }


  function markExternalEmbedStarted(queueId) {
    if (activeQueueId !== queueId) return;
    if (externalEmbedStartupTimer) {
      window.clearTimeout(externalEmbedStartupTimer);
      externalEmbedStartupTimer = null;
    }
    if (externalEmbedStarted) return;
    externalEmbedStarted = true;
    reportPlayback('started', queueId);
  }

  function extractTikTokVideoId(item) {
    const direct = String(item?.videoId || '').trim();
    if (/^\d+$/.test(direct)) return direct;
    const source = String(item?.mediaUrl || item?.normalizedUrl || item?.embedUrl || '');
    return source.match(/\/(?:video|v|embed\/v2|player\/v1)\/(\d+)/)?.[1] || '';
  }

  // Player resmi TikTok (player/v1) bisa autoplay dan mengirim event playback,
  // sedangkan embed/v2 hanya menampilkan tombol play sehingga overlay tidak
  // pernah tahu kapan video benar-benar mulai/berakhir.
  function buildTikTokPlayerUrl(item) {
    const videoId = extractTikTokVideoId(item);
    if (!videoId) return String(item?.embedUrl || '');
    const embedUrl = String(item?.embedUrl || '');
    const playerUrl = /tiktok\.com\/player\/v1\//i.test(embedUrl)
      ? new URL(embedUrl)
      : new URL(`https://www.tiktok.com/player/v1/${videoId}`);
    playerUrl.searchParams.set('autoplay', engineMode ? '1' : '0');
    playerUrl.searchParams.set('loop', '0');
    playerUrl.searchParams.set('music_info', '0');
    playerUrl.searchParams.set('description', '0');
    if (!engineMode) {
      playerUrl.searchParams.set('mute', '1');
      playerUrl.searchParams.set('muted', '1');
      playerUrl.searchParams.set('volume', '0');
    }
    return playerUrl.toString();
  }

  function handleTikTokPlayerMessage(event) {
    if (!activeQueueId || !activeTikTokQueueId) return;
    if (event.origin !== 'https://www.tiktok.com') return;
    const data = event.data;
    if (!data || typeof data !== 'object' || data['x-tiktok-player'] !== true) return;
    if (activeExternalEmbedFrame && event.source && event.source !== activeExternalEmbedFrame.contentWindow) return;
    const queueId = activeTikTokQueueId;
    if (queueId !== activeQueueId) return;
    const type = String(data.type || '');

    if (type === 'onStateChange') {
      const state = Number(data.value);
      if (state === 1) {
        markExternalEmbedStarted(queueId);
      } else if (state === 0) {
        markExternalEmbedStarted(queueId);
        reportPlayback('finished', queueId);
      }
      return;
    }

    if (type === 'onCurrentTime') {
      const current = Number(data.value?.currentTime);
      if (Number.isFinite(current) && current > 0) {
        markExternalEmbedStarted(queueId);
      }
    }
  }

  function mountExternalEmbedFrame(embedUrl, queueId, errorMessage, allow, options = {}) {
    const waitForPlaybackSignal = Boolean(options.waitForPlaybackSignal);
    const iframe = document.createElement('iframe');
    iframe.src = embedUrl;
    iframe.allow = allow || 'autoplay; encrypted-media; picture-in-picture; web-share';
    iframe.referrerPolicy = 'strict-origin-when-cross-origin';
    if (!engineMode) iframe.style.pointerEvents = 'none';
    iframe.addEventListener('load', () => {
      if (waitForPlaybackSignal) return;
      if (activeQueueId !== queueId || externalEmbedPaused || externalEmbedStarted) return;
      markExternalEmbedStarted(queueId);
    });
    iframe.addEventListener('error', () => {
      if (activeQueueId !== queueId) return;
      externalEmbedStarted = true;
      if (externalEmbedStartupTimer) {
        window.clearTimeout(externalEmbedStartupTimer);
        externalEmbedStartupTimer = null;
      }
      reportPlayback('error', queueId, errorMessage);
    });
    activeExternalEmbedFrame = iframe;
    activeExternalEmbedUrl = embedUrl;
    mountEl.appendChild(iframe);
    externalEmbedStartupTimer = window.setTimeout(() => {
      externalEmbedStartupTimer = null;
      if (activeQueueId === queueId && !externalEmbedStarted) {
        externalEmbedStarted = true;
        reportPlayback('error', queueId, errorMessage);
      }
    }, 20000);
  }

  function mountMediaPlayer(item, settings) {
    cleanupActivePlayer();
    const queueId = item.id;
    const startSec = Math.floor((item.timing?.elapsedMs || 0) / 1000);
    const muted = forcedMute || Boolean(settings?.overlayMuted);
    const volume01 = Math.min(1, Math.max(0, Number(settings?.overlayVolume ?? 0.85)));

    if (!engineMode && (item.playbackType === 'spotify_embed' || item.playbackType === 'html5_audio' ||
        (item.mediaUrl && /^audio\//i.test(String(item.mimeType || ''))))) {
      audioVisualEl.hidden = false;
      if (item.thumbnailUrl) {
        audioThumbEl.src = item.thumbnailUrl;
        audioThumbEl.hidden = false;
        audioFallbackEl.hidden = true;
      } else {
        audioThumbEl.hidden = true;
        audioFallbackEl.hidden = false;
      }
      return;
    }

    if (item.playbackType === 'youtube_iframe' && item.videoId) {
      const container = document.createElement('div');
      container.id = `yt-player-${queueId}`;
      container.style.width = '100%';
      container.style.height = '100%';
      mountEl.appendChild(container);

      loadYouTubeIframeApi()
        .then((YT) => {
          if (activeQueueId !== queueId) return;
          activeYtPlayer = new YT.Player(container.id, {
            videoId: item.videoId,
            playerVars: {
              autoplay: 1,
              controls: 0,
              modestbranding: 1,
              rel: 0,
              start: startSec,
              enablejsapi: 1,
              origin: window.location.origin,
              playsinline: 1,
              mute: muted ? 1 : 0
            },
            events: {
              onReady: (evt) => {
                if (activeQueueId !== queueId) return;
                applyVolumeSettings(settings);
                if (item.status === 'paused') {
                  evt.target.pauseVideo();
                } else {
                  evt.target.playVideo();
                  ytStartupTimer = window.setTimeout(() => {
                    ytStartupTimer = null;
                    if (activeQueueId === queueId) {
                      reportPlayback('error', queueId, 'YouTube tidak mulai memutar. Periksa koneksi, izin embed, dan dukungan codec di browser OBS.');
                    }
                  }, 20000);
                }
              },
              onAutoplayBlocked: (evt) => {
                if (activeQueueId !== queueId || item.status === 'paused') return;
                try {
                  evt.target.mute();
                  evt.target.playVideo();
                } catch (_) {}
              },
              onStateChange: (evt) => {
                if (activeQueueId !== queueId) return;
                if (evt.data === YT.PlayerState.PLAYING) {
                  if (ytStartupTimer) {
                    window.clearTimeout(ytStartupTimer);
                    ytStartupTimer = null;
                  }
                  reportPlayback('started', queueId);
                } else if (evt.data === YT.PlayerState.ENDED) {
                  reportPlayback('finished', queueId);
                }
              },
              onError: (evt) => {
                if (activeQueueId !== queueId) return;
                if (ytStartupTimer) {
                  window.clearTimeout(ytStartupTimer);
                  ytStartupTimer = null;
                }
                const errorMessages = {
                  2: 'ID video YouTube tidak valid.',
                  5: 'Browser OBS gagal mendekode video YouTube. Perbarui OBS/browser atau gunakan browser yang mendukung codec video.',
                  100: 'Video YouTube tidak tersedia, privat, atau telah dihapus.',
                  101: 'Pemilik video melarang pemutaran melalui embed.',
                  150: 'Pemilik video melarang pemutaran melalui embed.',
                  153: 'YouTube menolak embed karena informasi referrer tidak tersedia.'
                };
                reportPlayback('error', queueId, errorMessages[evt.data] || `YouTube Player error code ${evt.data}`);
              }
            }
          });
        })
        .catch(() => {
          // Fallback to plain iframe embed if IFrame script blocked
          if (activeQueueId !== queueId) return;
          const iframe = document.createElement('iframe');
          const fallbackUrl = new URL(item.embedUrl);
          if (!engineMode) fallbackUrl.searchParams.set('mute', '1');
          iframe.src = fallbackUrl.toString();
          iframe.allow = 'autoplay; encrypted-media';
          iframe.referrerPolicy = 'strict-origin-when-cross-origin';
          if (!engineMode) iframe.style.pointerEvents = 'none';
          mountEl.appendChild(iframe);
          reportPlayback('started', queueId);
        });
      return;
    }

    if (item.playbackType === 'tiktok_embed' || item.provider === 'tiktok') {
      const tiktokEmbedUrl = buildTikTokPlayerUrl(item);
      if (!tiktokEmbedUrl) {
        reportPlayback('error', queueId, 'URL embed TikTok tidak tersedia untuk player.');
        return;
      }

      activeTikTokQueueId = queueId;
      mountExternalEmbedFrame(
        tiktokEmbedUrl,
        queueId,
        'TikTok tidak dapat diputar. Pastikan video publik, embed diizinkan, dan tidak diputar di video lain.',
        'autoplay; encrypted-media; picture-in-picture; web-share',
        { waitForPlaybackSignal: true }
      );
      return;
    }

    if (item.playbackType === 'spotify_embed' || item.provider === 'spotify') {
      const spotifyUrl = item.mediaUrl || item.normalizedUrl || String(item.embedUrl || '').replace('/embed/', '/');
      if (!spotifyUrl) {
        reportPlayback('error', queueId, 'URL Spotify tidak tersedia untuk player.');
        return;
      }

      const container = document.createElement('div');
      container.id = `spotify-player-${queueId}`;
      container.style.width = '100%';
      container.style.height = '100%';
      mountEl.appendChild(container);

      spotifyAwaitingStart = item.status !== 'paused';
      if (spotifyAwaitingStart) {
        spotifyStartupTimer = window.setTimeout(() => {
          spotifyStartupTimer = null;
          if (activeQueueId === queueId && spotifyAwaitingStart) {
            spotifyAwaitingStart = false;
            reportPlayback('error', queueId, 'Spotify tidak mulai memutar. Pastikan track publik dan Spotify Embed dapat diakses.');
          }
        }, 20000);
      }
      loadSpotifyIframeApi()
        .then((SpotifyIframeAPI) => {
          if (activeQueueId !== queueId) return;
          SpotifyIframeAPI.createController(container, {
            url: spotifyUrl,
            width: '100%',
            height: '100%'
          }, (controller) => {
            if (activeQueueId !== queueId) {
              controller.destroy();
              return;
            }
            activeSpotifyController = controller;
            controller.addListener('ready', () => {
              if (activeQueueId !== queueId) return;
              if (startSec > 0) controller.seek(startSec);
              const currentPaused =
                latestSnapshot?.currentItem?.id === queueId &&
                (latestSnapshot.currentItem.status === 'paused' || latestSnapshot.playbackStatus === 'paused');
              if (currentPaused) {
                spotifyAwaitingStart = true;
                if (spotifyStartupTimer) {
                  window.clearTimeout(spotifyStartupTimer);
                  spotifyStartupTimer = null;
                }
                controller.pause();
              } else {
                controller.resume();
              }
            });
            controller.addListener('playback_started', () => {
              if (activeQueueId !== queueId) return;
              spotifyAwaitingStart = false;
              if (spotifyStartupTimer) {
                window.clearTimeout(spotifyStartupTimer);
                spotifyStartupTimer = null;
              }
              reportPlayback('started', queueId);
            });
            controller.addListener('playback_update', (event) => {
              const state = event?.data;
              if (
                activeQueueId === queueId &&
                state?.isPaused &&
                Number(state.duration) > 0 &&
                Number(state.position) >= Number(state.duration) - 500
              ) {
                reportPlayback('finished', queueId);
              }
            });
          });
        })
        .catch((err) => {
          if (activeQueueId === queueId) {
            spotifyAwaitingStart = false;
            if (spotifyStartupTimer) {
              window.clearTimeout(spotifyStartupTimer);
              spotifyStartupTimer = null;
            }
            reportPlayback('error', queueId, err.message || 'Spotify Embed API gagal dimuat');
          }
        });
      return;
    }

    const isInstagramEmbed = item.playbackType === 'instagram_reel_embed' || item.provider === 'instagram';
    const isFacebookEmbed = item.playbackType === 'facebook_reel_embed' || item.provider === 'facebook';
    if (isInstagramEmbed || isFacebookEmbed) {
      const mediaUrl = item.mediaUrl || item.normalizedUrl || '';
      let embedUrl = item.embedUrl || '';
      if (!embedUrl && mediaUrl && isInstagramEmbed) {
        embedUrl = `${mediaUrl.replace(/\/+$/, '')}/embed/`;
      } else if (!embedUrl && mediaUrl && isFacebookEmbed) {
        const facebookEmbedUrl = new URL('https://www.facebook.com/plugins/video.php');
        facebookEmbedUrl.searchParams.set('href', mediaUrl);
        facebookEmbedUrl.searchParams.set('show_text', 'false');
        facebookEmbedUrl.searchParams.set('autoplay', 'true');
        facebookEmbedUrl.searchParams.set('allowfullscreen', 'true');
        embedUrl = facebookEmbedUrl.toString();
      }
      if (!embedUrl) {
        const platformName = isInstagramEmbed ? 'Instagram' : 'Facebook';
        reportPlayback('error', queueId, `URL embed ${platformName} tidak tersedia untuk player.`);
        return;
      }

      const externalEmbedUrl = new URL(embedUrl);
      const autoplay = engineMode ? '1' : '0';
      if (isInstagramEmbed) {
        externalEmbedUrl.searchParams.set('autoplay', autoplay);
        externalEmbedUrl.searchParams.set('playsinline', '1');
        if (engineMode) externalEmbedUrl.searchParams.delete('muted');
        else externalEmbedUrl.searchParams.set('muted', '1');
      } else {
        externalEmbedUrl.searchParams.set('autoplay', engineMode ? 'true' : 'false');
        if (engineMode) externalEmbedUrl.searchParams.delete('mute');
        else externalEmbedUrl.searchParams.set('mute', '1');
      }

      mountExternalEmbedFrame(
        externalEmbedUrl.toString(),
        queueId,
        'Embed Reel tidak dapat dimuat. Pastikan konten publik dan embed diizinkan.',
        'autoplay; encrypted-media; picture-in-picture; web-share'
      );
      return;
    }

    if (
      item.playbackType === 'html5_video' ||
      (item.mediaUrl && /^video\//i.test(String(item.mimeType || '')))
    ) {
      const video = document.createElement('video');
      video.src = item.mediaUrl;
      video.autoplay = item.status !== 'paused';
      video.playsInline = true;
      video.muted = muted;
      video.volume = volume01;
      video.addEventListener('loadedmetadata', () => {
        const width = Number(video.videoWidth);
        const height = Number(video.videoHeight);
        if (width > 0 && height > 0) {
          detectedOrientation = height > width ? 'portrait' : 'landscape';
          if (activeQueueId === queueId) root.dataset.orientation = detectedOrientation;
        }
        if (startSec > 0 && Number.isFinite(video.duration) && startSec < video.duration) {
          video.currentTime = startSec;
        }
      });
      video.addEventListener('playing', markHtmlMediaPlaying(video, queueId));
      video.addEventListener('ended', () => reportPlayback('finished', queueId));
      video.addEventListener('error', () => reportPlayback('error', queueId, 'HTML5 video gagal diputar'));
      activeHtmlMedia = video;
      mountEl.appendChild(video);
      if (item.status !== 'paused') {
        startHtmlMediaPlayback(video, queueId, 'Video Media Share');
      }
      return;
    }

    if (
      item.playbackType === 'html5_audio' ||
      (item.mediaUrl && /^audio\//i.test(String(item.mimeType || '')))
    ) {
      audioVisualEl.hidden = false;
      if (item.thumbnailUrl) {
        audioThumbEl.src = item.thumbnailUrl;
        audioThumbEl.hidden = false;
        audioFallbackEl.hidden = true;
      } else {
        audioThumbEl.hidden = true;
        audioFallbackEl.hidden = false;
      }
      const audio = document.createElement('audio');
      audio.src = item.mediaUrl;
      audio.autoplay = item.status !== 'paused';
      audio.muted = muted;
      audio.volume = volume01;
      audio.addEventListener('loadedmetadata', () => {
        if (startSec > 0 && Number.isFinite(audio.duration) && startSec < audio.duration) {
          audio.currentTime = startSec;
        }
      });
      audio.addEventListener('playing', markHtmlMediaPlaying(audio, queueId));
      audio.addEventListener('ended', () => reportPlayback('finished', queueId));
      audio.addEventListener('error', () => reportPlayback('error', queueId, 'Audio stream gagal dimuat atau diputar'));
      activeHtmlMedia = audio;
      mountEl.appendChild(audio);
      if (item.status !== 'paused') {
        startHtmlMediaPlayback(audio, queueId, 'Audio Media Share');
      }
      return;
    }

    reportPlayback(
      'error',
      queueId,
      `Format playback tidak dikenali (provider: ${item.provider || '?'}, tipe: ${item.playbackType || '?'})`
    );
  }

  function applySnapshot(snapshot) {
    if (!snapshot || typeof snapshot !== 'object') return;
    if (engineMode && !engineAuthorized) return;
    latestSnapshot = { ...snapshot, receivedAt: Date.now() };
    const settings = snapshot.settings || {};
    const current = snapshot.currentItem || null;
    const playbackStatus = snapshot.playbackStatus || 'idle';

    statusLabelEl.dataset.status = playbackStatus;
    statusLabelEl.textContent = STATUS_TEXT[playbackStatus] || 'Standby';

    if (!settings.enabled) {
      root.classList.add('ms-hidden');
      if (activeQueueId) {
        activeQueueId = null;
        cleanupActivePlayer();
      }
      return;
    }

    if (!current) {
      if (activeQueueId) {
        activeQueueId = null;
        cleanupActivePlayer();
      }
      detectedOrientation = null;
      root.dataset.orientation = 'landscape';
      if (playbackStatus === 'finished' || playbackStatus === 'error') {
        root.classList.remove('ms-hidden');
        pausedCurtainEl.hidden = true;
        noticeCurtainEl.hidden = false;
        noticeTitleEl.textContent = STATUS_TEXT[playbackStatus];
        noticeSubEl.textContent = snapshot.statusNote || '';
        progressFillEl.style.width = playbackStatus === 'finished' ? '100%' : '0%';
      } else {
        noticeCurtainEl.hidden = true;
        root.classList.add('ms-hidden');
      }
      return;
    }

    noticeCurtainEl.hidden = true;
    root.classList.remove('ms-hidden');

    const platform = String(current.platform || 'simulasi').toLowerCase();
    platformBadge.className = `ms-platform ms-platform-${platform === 'youtube' ? 'youtube' : platform === 'tiktok' ? 'tiktok' : 'simulasi'}`;
    platformBadge.textContent = platform.toUpperCase();
    senderNameEl.textContent = `@${current.username || current.displayName || 'Viewer'}`;
    mediaTitleEl.textContent = current.title || current.mediaUrl;

    if (settings.showViewerMessage !== false && current.message) {
      viewerMsgEl.textContent = current.message;
      viewerMsgEl.hidden = false;
    } else {
      viewerMsgEl.textContent = '';
      viewerMsgEl.hidden = true;
    }

    if (snapshot.nextItem) {
      nextTitleEl.textContent = `@${snapshot.nextItem.username} · ${snapshot.nextItem.title || snapshot.nextItem.provider}`;
      nextRowEl.hidden = false;
    } else {
      nextRowEl.hidden = true;
    }

    if (activeQueueId !== current.id) {
      activeQueueId = current.id;
      detectedOrientation = null;
      mountMediaPlayer(current, settings);
    } else {
      applyVolumeSettings(settings);
    }

    root.dataset.orientation = detectedOrientation || resolveMediaOrientation(current);
    applyPauseState(current.status === 'paused' || playbackStatus === 'paused');
    updateTimerDisplay();
  }

  function updateTimerDisplay() {
    if (!latestSnapshot || !latestSnapshot.currentItem) return;
    const item = latestSnapshot.currentItem;
    const timing = item.timing || {};
    const durationMs = Math.max(1000, timing.durationMs || item.requestedDurationSeconds * 1000);
    let elapsedMs = Number(timing.elapsedMs || 0);
    if (item.status === 'playing' && latestSnapshot.playbackStatus === 'playing' && latestSnapshot.receivedAt) {
      elapsedMs += Math.max(0, Date.now() - latestSnapshot.receivedAt);
    }
    elapsedMs = Math.min(durationMs, Math.max(0, elapsedMs));
    const remainingSec = Math.ceil((durationMs - elapsedMs) / 1000);
    const totalSec = Math.round(durationMs / 1000);
    const pct = Math.min(100, Math.max(0, (elapsedMs / durationMs) * 100));

    timerEl.textContent = `-${formatSec(remainingSec)} / ${formatSec(totalSec)}`;
    progressFillEl.style.width = `${pct.toFixed(1)}%`;
    if (progressTrackEl) {
      progressTrackEl.setAttribute('aria-valuenow', String(Math.round(pct)));
    }
  }

  function connectSseFallback() {
    if (disposed || engineMode) return;
    if (sse) return;
    try {
      sse = new EventSource('/api/mediashare/stream');
      sse.addEventListener('mediashare-init', (evt) => {
        try { applySnapshot(JSON.parse(evt.data)); } catch (_) {}
      });
      sse.addEventListener('mediashare-state', (evt) => {
        try { applySnapshot(JSON.parse(evt.data)); } catch (_) {}
      });
      sse.addEventListener('error', () => {
        if (disposed) return;
        try { sse?.close(); } catch (_) {}
        sse = null;
        if (!sseReconnectTimer && (!socket || socket.readyState !== WebSocket.OPEN)) {
          sseReconnectTimer = window.setTimeout(() => {
            sseReconnectTimer = null;
            connectSseFallback();
          }, 3000);
        }
      });
    } catch (_) {}
  }

  function connectWebSocket() {
    if (disposed) return;
    if (socket && (socket.readyState === WebSocket.OPEN || socket.readyState === WebSocket.CONNECTING)) {
      return;
    }
    try {
      const protocol = window.location.protocol === 'https:' ? 'wss:' : 'ws:';
      socket = new WebSocket(`${protocol}//${window.location.host}/api/realtime`, 'jule.v1');
      const currentSocket = socket;

      // SSE hanya dipakai bila WebSocket gagal terbuka; jangan membuka dua
      // kanal realtime sekaligus agar overlay tidak memproses state ganda.
      if (wsFallbackTimer) {
        window.clearTimeout(wsFallbackTimer);
        wsFallbackTimer = null;
      }
      wsFallbackTimer = window.setTimeout(() => {
        wsFallbackTimer = null;
        if (!engineMode && (!socket || socket.readyState !== WebSocket.OPEN)) {
          connectSseFallback();
        }
      }, 4000);

      socket.addEventListener('open', () => {
        if (disposed || socket !== currentSocket) return;
        if (engineMode) {
          engineAuthorized = false;
          socket.send(JSON.stringify({ type: 'mediashare.engine.register' }));
        }
        reportRealtimeConnection(true);
        if (wsFallbackTimer) {
          window.clearTimeout(wsFallbackTimer);
          wsFallbackTimer = null;
        }
        if (sse) {
          try { sse.close(); } catch (_) {}
          sse = null;
        }
        window.clearTimeout(stableTimer);
        stableTimer = window.setTimeout(() => {
          reconnectAttempts = 0;
          stableTimer = null;
        }, 30000);
      });

      socket.addEventListener('message', (msg) => {
        try {
          const packet = JSON.parse(msg.data);
          if (engineMode && packet.type === 'mediashare.engine.accepted') {
            engineAuthorized = true;
            applySnapshot(packet.data);
            return;
          }
          if (engineMode && packet.type === 'mediashare.engine.rejected') {
            engineAuthorized = false;
            console.error('[MediaShare Engine] Engine lain sudah memegang playback lock.');
            return;
          }
          if (packet.type === 'snapshot' && packet.data?.mediashare) {
            applySnapshot(packet.data.mediashare);
          } else if (packet.type === 'event' && packet.event === 'mediashare.state') {
            applySnapshot(packet.data);
          }
        } catch (_) {}
      });

      socket.addEventListener('close', () => {
        reportRealtimeConnection(false);
        if (disposed || socket !== currentSocket) return;
        socket = null;
        engineAuthorized = false;
        if (wsFallbackTimer) {
          window.clearTimeout(wsFallbackTimer);
          wsFallbackTimer = null;
        }
        if (!engineMode) connectSseFallback();
        window.clearTimeout(stableTimer);
        stableTimer = null;
        scheduleWebSocketReconnect();
      });

      socket.addEventListener('error', () => {
        try { socket?.close(); } catch (_) {}
      });
    } catch (_) {
      if (!engineMode) connectSseFallback();
      scheduleWebSocketReconnect();
    }
  }

  function scheduleWebSocketReconnect() {
    if (disposed || reconnectTimer) return;
    reconnectAttempts += 1;
    const delay = Math.min(30000, 1000 * (2 ** Math.min(reconnectAttempts - 1, 5)));
    reconnectTimer = window.setTimeout(() => {
      reconnectTimer = null;
      connectWebSocket();
    }, delay);
  }

  window.addEventListener('message', handleTikTokPlayerMessage);

  // Initial state hydration + realtime sync (WebSocket primary, SSE fallback)
  if (!engineMode) {
    fetch('/api/mediashare/state', { cache: 'no-store' })
      .then((r) => (r.ok ? r.json() : null))
      .then((data) => {
        if (data) applySnapshot(data);
      })
      .catch(() => {});
  }

  connectWebSocket();

  const tickTimer = window.setInterval(updateTimerDisplay, 250);
  const resizeHandler = () => { root.dataset.aspect = detectAspect(); };
  const dispose = () => {
    if (disposed) return;
    disposed = true;
    window.removeEventListener?.('pagehide', dispose);
    reportRealtimeConnection(false);
    window.clearInterval(tickTimer);
    if (wsFallbackTimer) {
      window.clearTimeout(wsFallbackTimer);
      wsFallbackTimer = null;
    }
    if (reconnectTimer) {
      window.clearTimeout(reconnectTimer);
      reconnectTimer = null;
    }
    if (sseReconnectTimer) {
      window.clearTimeout(sseReconnectTimer);
      sseReconnectTimer = null;
    }
    window.clearTimeout(stableTimer);
    stableTimer = null;
    window.removeEventListener?.('resize', resizeHandler);
    window.removeEventListener?.('message', handleTikTokPlayerMessage);
    cleanupActivePlayer();
    try { socket?.close(); } catch (_) {}
    try { sse?.close(); } catch (_) {}
  };
  window.addEventListener('resize', resizeHandler);
  window.addEventListener('pagehide', dispose, { once: true });
  return dispose;
  }

  let disposeActive = null;
  global.MediaShareOverlay = {
    init() {
      if (!disposeActive) disposeActive = initialize();
    },
    destroy() {
      disposeActive?.();
      disposeActive = null;
    }
  };
  if (!global.JuleOverlayManaged) global.MediaShareOverlay.init();
})(window);
