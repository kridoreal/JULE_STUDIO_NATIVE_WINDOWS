"use strict";

function parseAssignedObject(html, variableName) {
  const marker = variableName;
  const markerIndex = html.indexOf(marker);
  if (markerIndex < 0) return null;
  const assignmentIndex = html.indexOf("=", markerIndex + marker.length);
  if (assignmentIndex < 0 || assignmentIndex - markerIndex > 80) return null;
  const start = html.indexOf("{", assignmentIndex);
  if (start < 0 || start - assignmentIndex > 80) return null;

  let depth = 0;
  let inString = false;
  let escaped = false;
  for (let index = start; index < html.length; index += 1) {
    const character = html[index];
    if (inString) {
      if (escaped) {
        escaped = false;
      } else if (character === "\\") {
        escaped = true;
      } else if (character === "\"") {
        inString = false;
      }
      continue;
    }
    if (character === "\"") {
      inString = true;
    } else if (character === "{") {
      depth += 1;
    } else if (character === "}") {
      depth -= 1;
      if (depth === 0) {
        try {
          return JSON.parse(html.slice(start, index + 1));
        } catch {
          return null;
        }
      }
    }
  }
  return null;
}

function findObject(root, predicate) {
  if (!root || typeof root !== "object") return null;
  if (!Array.isArray(root) && predicate(root)) return root;
  for (const value of Object.values(root)) {
    const found = findObject(value, predicate);
    if (found) return found;
  }
  return null;
}

function findContinuation(root) {
  if (!root || typeof root !== "object") return null;
  for (const key of [
    "invalidationContinuationData",
    "timedContinuationData",
    "reloadContinuationData"
  ]) {
    const data = root[key];
    if (data?.continuation) {
      return {
        continuation: data.continuation,
        delayMs: data.timeoutMs
      };
    }
  }
  const command = root.continuationCommand ||
    root.continuationEndpoint?.continuationCommand;
  if (command?.token) {
    return { continuation: command.token, delayMs: undefined };
  }
  for (const value of Object.values(root)) {
    const found = findContinuation(value);
    if (found) return found;
  }
  return null;
}

function parseYouTubeLivePage(html) {
  if (typeof html !== "string" || !html) {
    throw new TypeError("YouTube live page was empty.");
  }
  const player = parseAssignedObject(html, "ytInitialPlayerResponse");
  const liveDetails =
    player?.microformat?.playerMicroformatRenderer?.liveBroadcastDetails;
  if (liveDetails?.isLiveNow === false) {
    throw new Error("YouTube video is not currently live.");
  }

  const apiKey = html.match(/["']INNERTUBE_API_KEY["']\s*:\s*["']([^"']+)/)?.[1];
  const clientVersion =
    html.match(/["']clientVersion["']\s*:\s*["']([^"']+)/)?.[1] ||
    "2.20260911.01.00";
  const initialData = parseAssignedObject(html, "ytInitialData");
  const renderer = findObject(
    initialData,
    (value) => value.liveChatRenderer &&
      typeof value.liveChatRenderer === "object"
  )?.liveChatRenderer;
  const continuation = renderer && findContinuation(renderer);
  if (!apiKey || !continuation) {
    throw new Error("YouTube live chat continuation was not found.");
  }
  const viewerCountText = renderer.viewerCountText?.simpleText ||
    renderer.viewerCountText?.runs?.map((run) => run?.text || "").join("");
  const viewerCountValue = viewerCountText
    ? Number(viewerCountText.replace(/[^\d]/g, ""))
    : null;

  return {
    videoId: player?.videoDetails?.videoId || "",
    apiKey,
    clientVersion,
    continuation: continuation.continuation,
    delayMs: continuation.delayMs,
    viewerCount: Number.isSafeInteger(viewerCountValue)
      ? viewerCountValue
      : null
  };
}

module.exports = { parseYouTubeLivePage };
