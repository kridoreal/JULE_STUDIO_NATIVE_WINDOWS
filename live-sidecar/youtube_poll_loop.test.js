"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const {
  createYouTubePollLoop,
  getRetryDelayMs,
  getYouTubePollDelayMs
} = require("./youtube_poll_loop");

function createFakeTimers() {
  const scheduled = [];
  return {
    scheduled,
    setTimeout(callback, delayMs) {
      const timer = { callback, delayMs, cancelled: false };
      scheduled.push(timer);
      return timer;
    },
    clearTimeout(timer) {
      timer.cancelled = true;
    },
    async fireNext() {
      const timer = scheduled.find((candidate) => !candidate.cancelled);
      assert.ok(timer, "expected a pending timer");
      timer.cancelled = true;
      await timer.callback();
    }
  };
}

test("uses YouTube continuation delays and clamps polling intervals", () => {
  assert.equal(getYouTubePollDelayMs(2200), 2200);
  assert.equal(getYouTubePollDelayMs(100), 800);
  assert.equal(getYouTubePollDelayMs(90000), 60000);
  assert.equal(getYouTubePollDelayMs(undefined), 1500);
});

test("polling is sequential and stop cancels the next poll", async () => {
  const timers = createFakeTimers();
  let resolvePoll;
  let calls = 0;
  const loop = createYouTubePollLoop({
    poll() {
      calls += 1;
      return new Promise((resolve) => {
        resolvePoll = resolve;
      });
    },
    setTimeoutFn: timers.setTimeout,
    clearTimeoutFn: timers.clearTimeout
  });

  const firstPoll = loop.start();
  await loop.start();
  assert.equal(calls, 1);
  resolvePoll({ delayMs: 1800 });
  await firstPoll;
  assert.equal(timers.scheduled[0].delayMs, 1800);

  loop.stop();
  assert.equal(timers.scheduled[0].cancelled, true);
});

test("backs off after errors and resets retry count after recovery", async () => {
  const timers = createFakeTimers();
  const failures = [];
  let calls = 0;
  const loop = createYouTubePollLoop({
    poll() {
      calls += 1;
      if (calls === 1 || calls === 3) throw new Error("temporary network error");
      return { delayMs: 2000 };
    },
    onError(error, retry) {
      failures.push({ message: error.message, ...retry });
    },
    setTimeoutFn: timers.setTimeout,
    clearTimeoutFn: timers.clearTimeout,
    random: () => 0.5
  });

  await loop.start();
  assert.deepEqual(failures[0], {
    message: "temporary network error",
    attempt: 1,
    delayMs: 3000
  });
  assert.equal(timers.scheduled[0].delayMs, 3000);

  await timers.fireNext();
  assert.equal(timers.scheduled[1].delayMs, 2000);
  await timers.fireNext();
  assert.equal(failures[1].attempt, 1);
  assert.equal(failures[1].delayMs, 3000);
  loop.stop();
});
