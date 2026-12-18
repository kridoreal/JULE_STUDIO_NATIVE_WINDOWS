const EventEmitter = require("events");
const axios = require("axios");
const {
  normalizeTikTokEvent,
  normalizeTikTokViewerCount,
  normalizeYouTubeItem
} =
  require("./event_normalizer");
const { createYouTubePollLoop, getRetryDelayMs } =
  require("./youtube_poll_loop");
const { getTikTokRetryDelayMs } = require("./tiktok_reconnect");
const { parseYouTubeLivePage } = require("./youtube_live_page");

const TIKTOK_STABLE_CONNECTION_MS = 30000;
let tiktokConnection = null;
let youtubePollLoop = null;
let stopped = false;
let tiktokTarget = "";
let tiktokConnectionType = null;
let tiktokReconnectTimer = null;
let tiktokStableTimer = null;
let tiktokRetryAttempt = 0;
let tiktokGeneration = 0;
let youtubeTarget = "";
let youtubeReconnectTimer = null;
let youtubeRetryAttempt = 0;
let youtubeSession = null;
let youtubeConnected = false;

function send(type, payload = {}) {
  process.stdout.write(JSON.stringify({ type, payload }) + "\n");
}

function cleanTikTokUsername(raw) {
  const value = String(raw || "").trim();
  const at = value.match(/@([A-Za-z0-9_.-]+)/);
  if (at) return at[1];
  const domain = value.match(/tiktok\.com\/(?:@)?([A-Za-z0-9_.-]+)/i);
  if (domain) return domain[1];
  return value.replace(/^https?:\/\/[^/]+\//i, "").replace(/^@/, "").split(/[/?]/)[0];
}

async function startTikTok(username) {
  tiktokTarget = cleanTikTokUsername(username);
  if (!tiktokTarget) throw new Error("TikTok username required");
  const moduleExport = await import("tiktok-live-connector");
  tiktokConnectionType =
    moduleExport.WebcastPushConnection ||
    moduleExport.TikTokLiveConnection ||
    moduleExport.default?.WebcastPushConnection ||
    moduleExport.default?.TikTokLiveConnection;
  if (!tiktokConnectionType) {
    throw new Error("TikTok live connector export was not found");
  }
  await connectTikTok();
}

function scheduleTikTokReconnect(error, connection, generation, waitingForLive = false) {
  if (stopped || !tiktokTarget ||
      tiktokReconnectTimer !== null ||
      (connection && generation !== tiktokGeneration)) {
    return;
  }
  if (tiktokStableTimer !== null) {
    clearTimeout(tiktokStableTimer);
    tiktokStableTimer = null;
  }
  if (connection && tiktokConnection === connection) {
    tiktokConnection = null;
    tiktokGeneration += 1;
    Promise.resolve(connection.disconnect()).catch(() => {});
  }
  tiktokRetryAttempt += 1;
  const retryInMs = getTikTokRetryDelayMs(
    tiktokRetryAttempt - 1,
    waitingForLive
  );
  send("live-status", {
    platform: "tiktok",
    connected: false,
    reconnecting: true
  });
  send("live-retry", {
    platform: "tiktok",
    attempt: tiktokRetryAttempt,
    retryInMs,
    message: error?.message || String(error || "TikTok disconnected.")
  });
  tiktokReconnectTimer = setTimeout(() => {
    tiktokReconnectTimer = null;
    connectTikTok().catch((connectError) => {
      scheduleTikTokReconnect(connectError);
    });
  }, retryInMs);
}

async function connectTikTok() {
  if (stopped || !tiktokTarget || !tiktokConnectionType) return;
  const generation = ++tiktokGeneration;
  const connection = new tiktokConnectionType(tiktokTarget, {
    processInitialData: false,
    enableExtendedGiftInfo: true
  });
  tiktokConnection = connection;
  connection.on("connected", (state) => {
    if (generation !== tiktokGeneration || tiktokConnection !== connection) return;
    if (tiktokStableTimer !== null) clearTimeout(tiktokStableTimer);
    tiktokStableTimer = setTimeout(() => {
      if (generation === tiktokGeneration && tiktokConnection === connection) {
        tiktokRetryAttempt = 0;
      }
      tiktokStableTimer = null;
    }, TIKTOK_STABLE_CONNECTION_MS);
    send("live-status", {
      platform: "tiktok",
      connected: true,
      roomId: state?.roomId
    });
    const viewerCount = normalizeTikTokViewerCount(connection.roomInfo);
    if (viewerCount !== null) {
      send("viewer-count", { platform: "tiktok", count: viewerCount });
    }
  });
  for (const eventType of ["chat", "gift", "follow", "share", "like"]) {
    connection.on(eventType, (data) => {
      if (generation !== tiktokGeneration || tiktokConnection !== connection) return;
      const payload = normalizeTikTokEvent(eventType, data);
      if (payload) send(eventType, payload);
    });
  }
  connection.on("roomUser", (data) => {
    if (generation !== tiktokGeneration || tiktokConnection !== connection) return;
    const count = normalizeTikTokViewerCount(data);
    if (count !== null) send("viewer-count", { platform: "tiktok", count });
  });
  connection.on("disconnected", (info) => {
    scheduleTikTokReconnect(
      new Error(info?.reason || "TikTok connection closed."),
      connection,
      generation
    );
  });
  connection.on("streamEnd", () => {
    scheduleTikTokReconnect(
      new Error("TikTok live ended; waiting for the account's next live."),
      connection,
      generation,
      true
    );
  });
  connection.on("error", (error) => {
    if (generation !== tiktokGeneration || tiktokConnection !== connection) return;
    const message = error?.message || error?.exception?.message || String(error);
    send("live-warning", { platform: "tiktok", message });
  });
  try {
    await connection.connect();
  } catch (error) {
    scheduleTikTokReconnect(error, connection, generation);
  }
}

function extractYouTubeVideoId(raw) {
  const text = String(raw || "").trim();
  const direct = text.match(/(?:youtube\.com\/(?:watch\?[^#]*v=|live\/|shorts\/|embed\/)|youtu\.be\/)([A-Za-z0-9_-]{11})/i);
  if (direct) return direct[1];
  return /^[A-Za-z0-9_-]{11}$/.test(text) ? text : null;
}

async function resolveYouTubeLiveId(raw) {
  const direct = extractYouTubeVideoId(raw);
  if (direct) return direct;
  const handle = String(raw).replace(/^@/, "").split(/[/?]/)[0];
  for (const path of [`@${handle}/live`, `@${handle}`]) {
    const response = await axios.get(`https://www.youtube.com/${path}`, {
      headers: { "User-Agent": "Mozilla/5.0", "Accept-Language": "en-US,en;q=0.9" },
      timeout: 10000,
      maxRedirects: 5
    });
    const finalUrl = response.request?.res?.responseUrl || "";
    const fromUrl = extractYouTubeVideoId(finalUrl);
    if (fromUrl) return fromUrl;
    const html = String(response.data || "");
    const meta = html.match(/<meta\b[^>]*itemprop=["']videoId["'][^>]*content=["']([A-Za-z0-9_-]{11})["']/i);
    if (meta) return meta[1];
  }
  throw new Error("YouTube live stream was not found");
}

async function startYouTube(input) {
  youtubeTarget = String(input || "").trim();
  if (!youtubeTarget) throw new Error("YouTube live target is required");
  await initializeYouTube();
}

async function fetchYouTubeSession() {
  const videoId = await resolveYouTubeLiveId(youtubeTarget);
  const response = await axios.get(`https://www.youtube.com/watch?v=${videoId}`, {
    headers: { "User-Agent": "Mozilla/5.0", "Accept-Language": "en-US,en;q=0.9" },
    timeout: 15000,
    maxRedirects: 5
  });
  return parseYouTubeLivePage(String(response.data || ""));
}

function scheduleYouTubeReconnect(error) {
  if (stopped || !youtubeTarget || youtubeReconnectTimer !== null) return;
  youtubeRetryAttempt += 1;
  const retryInMs = getRetryDelayMs(youtubeRetryAttempt - 1);
  youtubeConnected = false;
  send("live-status", {
    platform: "youtube",
    connected: false,
    reconnecting: true,
    videoId: youtubeSession?.videoId
  });
  send("live-retry", {
    platform: "youtube",
    attempt: youtubeRetryAttempt,
    retryInMs,
    message: error?.message || String(error || "YouTube connection interrupted.")
  });
  youtubeReconnectTimer = setTimeout(async () => {
    youtubeReconnectTimer = null;
    if (youtubePollLoop) {
      youtubePollLoop.stop();
      youtubePollLoop = null;
    }
    await initializeYouTube();
  }, retryInMs);
}

async function initializeYouTube() {
  if (stopped || !youtubeTarget) return;
  try {
    youtubeSession = await fetchYouTubeSession();
  } catch (error) {
    scheduleYouTubeReconnect(error);
    return;
  }
  const videoId = youtubeSession.videoId;
  send("live-session", { platform: "youtube", videoId });
  if (youtubeSession.viewerCount !== null) {
    send("viewer-count", {
      platform: "youtube",
      count: youtubeSession.viewerCount
    });
  }
  youtubePollLoop = createYouTubePollLoop({
    poll: async () => {
      if (!youtubeSession) throw new Error("YouTube live session is not initialized.");
      let response;
      try {
        response = await axios.post(
          `https://www.youtube.com/youtubei/v1/live_chat/get_live_chat?key=${youtubeSession.apiKey}`,
          {
            context: { client: { clientName: "WEB", clientVersion: youtubeSession.clientVersion } },
            continuation: youtubeSession.continuation
          },
          { headers: { "Content-Type": "application/json", "User-Agent": "Mozilla/5.0" }, timeout: 15000 }
        );
      } catch (error) {
        const status = error?.response?.status;
        if ([400, 403, 404, 410].includes(status)) {
          youtubeSession = await fetchYouTubeSession();
        }
        throw error;
      }
      if (stopped) return {};
      const liveChat = response.data?.continuationContents?.liveChatContinuation;
      if (!liveChat) {
        youtubeSession = await fetchYouTubeSession();
        throw new Error("YouTube returned no active live chat continuation.");
      }
      const actions = liveChat.actions || [];
      for (const action of actions) {
        const item = action?.addChatItemAction?.item;
        for (const event of normalizeYouTubeItem(item)) {
          send(event.type, event.payload);
        }
      }
      const continuations = liveChat.continuations || [];
      const next = continuations.find((entry) =>
        entry?.invalidationContinuationData?.continuation) ||
        continuations.find((entry) => entry?.timedContinuationData?.continuation) ||
        continuations.find((entry) => entry?.reloadContinuationData?.continuation);
      const nextData = next?.invalidationContinuationData ||
        next?.timedContinuationData ||
        next?.reloadContinuationData;
      if (!nextData?.continuation) {
        youtubeSession = await fetchYouTubeSession();
        throw new Error("YouTube live chat continuation was not returned");
      }
      youtubeSession.continuation = nextData.continuation;
      const viewerCountText = liveChat.viewerCountText?.simpleText ||
        liveChat.viewerCountText?.runs?.map((run) => run?.text || "").join("");
      const viewerCount = viewerCountText
        ? Number(viewerCountText.replace(/[^\d]/g, ""))
        : youtubeSession.viewerCount;
      return {
        delayMs: nextData.timeoutMs,
        viewerCount: Number.isSafeInteger(viewerCount) ? viewerCount : null
      };
    },
    onPoll: (result) => {
      if (!stopped) {
        youtubeRetryAttempt = 0;
        if (!youtubeConnected) {
          youtubeConnected = true;
          send("live-status", {
            platform: "youtube",
            connected: true,
            videoId: youtubeSession?.videoId || videoId
          });
        }
        if (result?.viewerCount !== null && result?.viewerCount !== undefined) {
          send("viewer-count", {
            platform: "youtube",
            count: result.viewerCount
          });
        }
      }
    },
    onError: (error, retry) => {
      if (youtubeConnected) {
        youtubeConnected = false;
        send("live-status", {
          platform: "youtube",
          connected: false,
          reconnecting: true,
          videoId: youtubeSession?.videoId || videoId
        });
      }
      youtubeRetryAttempt = retry.attempt;
      send("live-retry", {
        platform: "youtube",
        attempt: retry.attempt,
        retryInMs: retry.delayMs,
        message: error?.message || String(error)
      });
    }
  });
  await youtubePollLoop.start();
}

async function stop() {
  stopped = true;
  if (tiktokReconnectTimer !== null) {
    clearTimeout(tiktokReconnectTimer);
    tiktokReconnectTimer = null;
  }
  if (tiktokStableTimer !== null) {
    clearTimeout(tiktokStableTimer);
    tiktokStableTimer = null;
  }
  if (youtubeReconnectTimer !== null) {
    clearTimeout(youtubeReconnectTimer);
    youtubeReconnectTimer = null;
  }
  if (youtubePollLoop) {
    youtubePollLoop.stop();
    youtubePollLoop = null;
  }
  if (tiktokConnection?.disconnect) {
    try { await tiktokConnection.disconnect(); } catch (_) {}
    tiktokConnection = null;
  }
  send("live-status", { platform: tiktokTarget ? "tiktok" : "youtube", connected: false });
  process.exit(0);
}

process.stdin.setEncoding("utf8");
let buffer = "";
process.stdin.on("data", (chunk) => {
  buffer += chunk;
  let newline;
  while ((newline = buffer.indexOf("\n")) >= 0) {
    const line = buffer.slice(0, newline).trim();
    buffer = buffer.slice(newline + 1);
    if (!line) continue;
    let command;
    try { command = JSON.parse(line); } catch (_) { continue; }
    (async () => {
      try {
        if (command.type === "start-tiktok") await startTikTok(command.username);
        if (command.type === "start-youtube") await startYouTube(command.live);
        if (command.type === "stop") await stop();
      } catch (error) {
        send("live-error", { platform: command.type?.replace("start-", ""), message: error?.message || String(error) });
        process.exitCode = 1;
        process.stdin.pause();
      }
    })();
  }
});
