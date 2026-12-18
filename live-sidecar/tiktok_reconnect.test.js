"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const { getTikTokRetryDelayMs } = require("./tiktok_reconnect");

test("backs off exponentially for TikTok connection failures", () => {
  assert.equal(getTikTokRetryDelayMs(0, false, () => 0), 2400);
  assert.equal(getTikTokRetryDelayMs(1, false, () => 0), 4800);
});

test("waits at least a minute before checking for the next TikTok live", () => {
  assert.equal(getTikTokRetryDelayMs(0, true, () => 0), 60000);
  assert.equal(getTikTokRetryDelayMs(4, true, () => 1), 75000);
});

test("rejects invalid TikTok retry attempts and jitter sources", () => {
  assert.throws(() => getTikTokRetryDelayMs(-1, true), RangeError);
  assert.throws(() => getTikTokRetryDelayMs(0, true, null), TypeError);
});
