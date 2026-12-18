"use strict";

const test = require("node:test");
const assert = require("node:assert/strict");
const { parseYouTubeLivePage } = require("./youtube_live_page");

function createLivePage({
  isLiveNow = true,
  continuation = "continuation-token"
} = {}) {
  const player = {
    videoDetails: { videoId: "abcdefghijk", isLive: true },
    microformat: {
      playerMicroformatRenderer: {
        liveBroadcastDetails: { isLiveNow }
      }
    }
  };
  const initialData = {
    contents: {
      liveChatRenderer: {
        viewerCountText: { simpleText: "1,234 watching" },
        continuations: [{
          timedContinuationData: {
            continuation,
            timeoutMs: 1800
          }
        }]
      }
    }
  };
  return [
    `var ytInitialPlayerResponse = ${JSON.stringify(player)};`,
    `var ytInitialData = ${JSON.stringify(initialData)};`,
    `var ytcfg = {"INNERTUBE_API_KEY":"test-api-key","clientVersion":"test-client"};`
  ].join("\n");
}

test("extracts the active YouTube live chat continuation", () => {
  assert.deepEqual(parseYouTubeLivePage(createLivePage()), {
    videoId: "abcdefghijk",
    apiKey: "test-api-key",
    clientVersion: "test-client",
    continuation: "continuation-token",
    delayMs: 1800,
    viewerCount: 1234
  });
});

test("reports an ended video instead of treating it as connected", () => {
  assert.throws(
    () => parseYouTubeLivePage(createLivePage({ isLiveNow: false })),
    /not currently live/
  );
});

test("rejects a live page without a chat continuation", () => {
  assert.throws(
    () => parseYouTubeLivePage(createLivePage({ continuation: "" })),
    /continuation was not found/
  );
});
