"use strict";

const DEFAULT_POLL_DELAY_MS = 1500;
const MIN_POLL_DELAY_MS = 800;
const MAX_POLL_DELAY_MS = 60000;
const RETRY_BASE_DELAY_MS = 3000;
const RETRY_MAX_DELAY_MS = 60000;

function getYouTubePollDelayMs(value) {
  const delay = Number(value);
  if (!Number.isFinite(delay) || delay <= 0) return DEFAULT_POLL_DELAY_MS;
  return Math.min(MAX_POLL_DELAY_MS, Math.max(MIN_POLL_DELAY_MS, Math.floor(delay)));
}

function getRetryDelayMs(attempt, random = Math.random) {
  if (!Number.isInteger(attempt) || attempt < 0) {
    throw new RangeError("Retry attempt must be a non-negative integer.");
  }
  if (typeof random !== "function") {
    throw new TypeError("Retry jitter source must be a function.");
  }

  const exponentialDelay = Math.min(
    RETRY_MAX_DELAY_MS,
    RETRY_BASE_DELAY_MS * (2 ** Math.min(attempt, 30))
  );
  const jitter = 0.8 + (Math.min(1, Math.max(0, random())) * 0.4);
  return Math.min(RETRY_MAX_DELAY_MS, Math.round(exponentialDelay * jitter));
}

function createYouTubePollLoop({
  poll,
  onPoll = () => {},
  onError = () => {},
  setTimeoutFn = setTimeout,
  clearTimeoutFn = clearTimeout,
  random = Math.random
}) {
  if (typeof poll !== "function" ||
      typeof onPoll !== "function" ||
      typeof onError !== "function" ||
      typeof setTimeoutFn !== "function" ||
      typeof clearTimeoutFn !== "function" ||
      typeof random !== "function") {
    throw new TypeError("YouTube poll loop callbacks must be functions.");
  }

  let stopped = false;
  let inFlight = false;
  let timer = null;
  let retryAttempt = 0;

  const schedule = (delayMs) => {
    if (stopped) return;
    if (timer !== null) clearTimeoutFn(timer);
    timer = setTimeoutFn(() => {
      timer = null;
      return run();
    }, getYouTubePollDelayMs(delayMs));
  };

  async function run() {
    if (stopped || inFlight) return;
    inFlight = true;
    try {
      const result = await poll();
      if (stopped) return;
      retryAttempt = 0;
      onPoll(result);
      schedule(result?.delayMs);
    } catch (error) {
      if (stopped) return;
      retryAttempt += 1;
      const delayMs = getRetryDelayMs(retryAttempt - 1, random);
      onError(error, { attempt: retryAttempt, delayMs });
      schedule(delayMs);
    } finally {
      inFlight = false;
    }
  }

  return {
    start: run,
    stop() {
      stopped = true;
      if (timer !== null) {
        clearTimeoutFn(timer);
        timer = null;
      }
    }
  };
}

module.exports = {
  createYouTubePollLoop,
  getRetryDelayMs,
  getYouTubePollDelayMs
};
