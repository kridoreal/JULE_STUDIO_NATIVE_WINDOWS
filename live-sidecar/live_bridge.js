const EventEmitter = require("events");
const axios = require("axios");

let tiktokConnection = null;
let youtubeTimer = null;
let stopped = false;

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
  const clean = cleanTikTokUsername(username);
  if (!clean) throw new Error("TikTok username required");
  const moduleExport = await import("tiktok-live-connector");
  const Connection =
    moduleExport.WebcastPushConnection ||
    moduleExport.TikTokLiveConnection ||
    moduleExport.default?.WebcastPushConnection ||
    moduleExport.default?.TikTokLiveConnection;
  if (!Connection) throw new Error("TikTok live connector export was not found");
  tiktokConnection = new Connection(clean, { processInitialData: false, enableExtendedGiftInfo: true });
  tiktokConnection.on("connected", (state) => send("live-status", { platform: "tiktok", connected: true, roomId: state?.roomId }));
  tiktokConnection.on("chat", (data) => send("chat", {
    platform: "tiktok",
    eventId: data?.common?.msgId || data?.commentId || null,
    platformUserId: data?.uniqueId || data?.userId || data?.user?.uniqueId || data?.user?.userId || clean,
    authorName: data?.nickname || data?.uniqueId || "Viewer",
    message: data?.comment || data?.content || ""
  }));
  tiktokConnection.on("gift", (data) => send("gift", {
    platform: "tiktok",
    eventId: data?.common?.msgId || null,
    platformUserId: data?.uniqueId || data?.userId || "",
    authorName: data?.nickname || data?.uniqueId || "Viewer",
    giftName: data?.giftName || data?.gift?.name || "Gift",
    repeatCount: data?.repeatCount || 1,
    coinValue: data?.repeatCount && data?.diamondCount
      ? data.repeatCount * data.diamondCount
      : data?.diamondCount || 0
  }));
  tiktokConnection.on("roomUser", (data) => send("viewer-count", { platform: "tiktok", count: data?.viewerCount || 0 }));
  tiktokConnection.on("disconnected", () => send("live-status", { platform: "tiktok", connected: false }));
  tiktokConnection.on("error", (error) => send("live-error", { platform: "tiktok", message: error?.message || String(error) }));
  await tiktokConnection.connect();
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
  const videoId = await resolveYouTubeLiveId(input);
  const livePage = await axios.get(`https://www.youtube.com/live_chat?v=${videoId}`, {
    headers: { "User-Agent": "Mozilla/5.0", "Accept-Language": "en-US,en;q=0.9" },
    timeout: 10000
  });
  const html = String(livePage.data || "");
  const apiKeyMatch = html.match(/["']INNERTUBE_API_KEY["']:\s*["']([^"']+)/);
  const versionMatch = html.match(/["']clientVersion["']:\s*["']([^"']+)/);
  const continuationMatch =
    html.match(/["']continuation["']:\s*["']([^"']+)["']/) ||
    html.match(/"continuation":"([^"]+)"/) ||
    html.match(/continuation=([A-Za-z0-9_-]+)/);
  if (!apiKeyMatch || !continuationMatch) throw new Error("YouTube live chat continuation was not found");
  let apiKey = apiKeyMatch[1];
  let clientVersion = versionMatch?.[1] || "2.20260911.01.00";
  let continuation = continuationMatch[1].replace(/\\u0026/g, "&").replace(/\\x26/g, "&");
  send("live-status", { platform: "youtube", connected: true, videoId });

  async function poll() {
    if (stopped) return;
    try {
      const response = await axios.post(
        `https://www.youtube.com/youtubei/v1/live_chat/get_live_chat?key=${apiKey}`,
        {
          context: { client: { clientName: "WEB", clientVersion } },
          continuation
        },
        { headers: { "Content-Type": "application/json", "User-Agent": "Mozilla/5.0" }, timeout: 10000 }
      );
      const actions = response.data?.continuationContents?.liveChatContinuation?.actions || [];
      for (const action of actions) {
        const item = action?.addChatItemAction?.item;
        const text = item?.liveChatTextMessageRenderer;
        if (text) {
          const author = text.authorName?.simpleText || text.authorName?.runs?.[0]?.text || "Viewer";
          const message = (text.message?.simpleText ||
            text.message?.runs?.map((run) => run.text).join("") || "").trim();
          send("chat", {
            platform: "youtube",
            eventId: text.id || null,
            platformUserId: text.authorExternalChannelId || author,
            authorName: author,
            message
          });
        }
        const paid = item?.liveChatPaidMessageRenderer;
        if (paid) {
          send("gift", {
            platform: "youtube",
            eventId: paid.id || null,
            platformUserId: paid.authorExternalChannelId || paid.authorName?.simpleText || "",
            authorName: paid.authorName?.simpleText || "Viewer",
            giftName: "Super Chat",
            purchaseAmount: paid.purchaseAmountText?.simpleText || "",
            coinValue: paid.purchaseAmountText?.simpleText || ""
          });
        }
      }
      const continuations =
        response.data?.continuationContents?.liveChatContinuation?.continuations || [];
      const next = continuations.find((entry) => entry?.invalidationContinuationData)
        ?.invalidationContinuationData?.continuation ||
        continuations.find((entry) => entry?.timedContinuationData)
          ?.timedContinuationData?.continuation;
      if (next) continuation = next;
    } catch (error) {
      send("live-error", { platform: "youtube", message: error?.message || String(error) });
    }
  }
  await poll();
  youtubeTimer = setInterval(poll, 1500);
}

async function stop() {
  stopped = true;
  if (youtubeTimer) clearInterval(youtubeTimer);
  if (tiktokConnection?.disconnect) {
    try { tiktokConnection.disconnect(); } catch (_) {}
  }
  send("live-status", { connected: false });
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
      }
    })();
  }
});
