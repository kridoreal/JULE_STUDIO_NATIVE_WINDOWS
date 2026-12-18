"use strict";

const { getRetryDelayMs } = require("./youtube_poll_loop");

const OFFLINE_RETRY_MIN_DELAY_MS = 60000;
const OFFLINE_RETRY_JITTER_MS = 15000;

function getTikTokRetryDelayMs(attempt, waitingForLive, random = Math.random) {
  if (typeof random !== "function") {
    throw new TypeError("Retry jitter source must be a function.");
  }
  if (!waitingForLive) return getRetryDelayMs(attempt, random);

  getRetryDelayMs(attempt, () => 0);
  const jitter = Math.min(1, Math.max(0, random()));
  return OFFLINE_RETRY_MIN_DELAY_MS +
    Math.round(jitter * OFFLINE_RETRY_JITTER_MS);
}

module.exports = {
  getTikTokRetryDelayMs
};
