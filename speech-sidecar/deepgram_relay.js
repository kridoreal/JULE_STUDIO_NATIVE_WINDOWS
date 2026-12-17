const WebSocket = require("ws");

const apiKey = process.env.DEEPGRAM_API_KEY || "";
const language = process.env.DEEPGRAM_LANGUAGE || "id";
if (!apiKey) {
  process.stderr.write("DEEPGRAM_API_KEY is required\n");
  process.exit(2);
}

const url =
  "wss://api.deepgram.com/v1/listen?" +
  new URLSearchParams({
    model: "nova-3",
    language,
    interim_results: "true",
    smart_format: "true",
    encoding: "linear16",
    sample_rate: "16000",
    channels: "1"
  }).toString();

const upstream = new WebSocket(url, {
  headers: { Authorization: `Token ${apiKey}` }
});

let closed = false;
upstream.on("open", () => {
  process.stdout.write(JSON.stringify({ type: "speech.started", language }) + "\n");
});
upstream.on("message", (raw) => {
  let message;
  try { message = JSON.parse(raw.toString()); } catch (_) { return; }
  if (message.type !== "Results") return;
  const alternative = message.channel?.alternatives?.[0];
  const text = alternative?.transcript;
  if (typeof text !== "string" || !text.trim()) return;
  process.stdout.write(JSON.stringify({
    type: "speech.caption",
    text: text.trim().slice(0, 500),
    isFinal: message.is_final === true,
    speechFinal: message.speech_final === true,
    timestamp: Date.now()
  }) + "\n");
});
upstream.on("error", (error) => {
  process.stdout.write(JSON.stringify({
    type: "speech.error",
    message: error?.message || "Deepgram connection failed"
  }) + "\n");
});
upstream.on("close", () => {
  if (!closed) process.stdout.write(JSON.stringify({ type: "speech.stopped" }) + "\n");
});

process.stdin.on("data", (chunk) => {
  if (upstream.readyState === WebSocket.OPEN) upstream.send(chunk, { binary: true });
});
process.stdin.on("end", () => {
  if (upstream.readyState === WebSocket.OPEN) {
    upstream.send(JSON.stringify({ type: "CloseStream" }));
  }
  closed = true;
  setTimeout(() => upstream.close(), 500);
});
