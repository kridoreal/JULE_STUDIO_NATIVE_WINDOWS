const test = require("node:test");
const assert = require("node:assert/strict");
const {
  normalizeTikTokEvent,
  normalizeTikTokViewerCount,
  normalizeYouTubeItem
} = require("./event_normalizer");

test("normalizes TikTok chat and keeps stable event and user identifiers", () => {
  assert.deepEqual(normalizeTikTokEvent("chat", {
    common: { msgId: "chat-1" },
    userId: 42,
    nickname: "Nina",
    comment: "Halo"
  }), {
    platform: "tiktok",
    eventId: "chat-1",
    platformUserId: "42",
    authorName: "Nina",
    message: "Halo"
  });
});

test("normalizes TikTok gift totals and bounds invalid repetition", () => {
  const gift = normalizeTikTokEvent("gift", {
    userId: "user-2",
    nickname: "Rafi",
    repeatCount: 3,
    diamondCount: 5,
    gift: { name: "Rose" }
  });
  assert.equal(gift.giftName, "Rose");
  assert.equal(gift.repeatCount, 3);
  assert.equal(gift.coinValue, 15);

  const invalidCount = normalizeTikTokEvent("gift", {
    repeatCount: -1,
    diamondCount: 10
  });
  assert.equal(invalidCount.repeatCount, 1);
  assert.equal(invalidCount.coinValue, 10);
});

test("normalizes TikTok follow, share, and batched likes", () => {
  assert.equal(normalizeTikTokEvent("follow", { userId: "u" }).platform, "tiktok");
  assert.equal(normalizeTikTokEvent("share", { userId: "u" }).platformUserId, "u");
  assert.equal(normalizeTikTokEvent("like", { likeCount: 20 }).count, 20);
  assert.equal(normalizeTikTokEvent("unknown", {}), null);
});

test("normalizes TikTok viewer counts from room and audience payloads", () => {
  assert.equal(normalizeTikTokViewerCount({ viewerCount: "128" }), 128);
  assert.equal(normalizeTikTokViewerCount({ user_count: 7 }), 7);
  assert.equal(
    normalizeTikTokViewerCount({ data: { user_count: "27" } }),
    27
  );
  assert.equal(normalizeTikTokViewerCount({ viewerCount: -1 }), null);
});

test("normalizes YouTube chat, paid messages, stickers, and memberships", () => {
  const events = normalizeYouTubeItem({
    liveChatTextMessageRenderer: {
      id: "chat-2",
      authorExternalChannelId: "channel-1",
      authorName: { simpleText: "Dina" },
      message: { runs: [{ text: "Hai" }] }
    },
    liveChatPaidMessageRenderer: {
      id: "paid-1",
      authorName: { simpleText: "Budi" },
      purchaseAmountText: { simpleText: "Rp10.000" }
    },
    liveChatPaidStickerRenderer: {
      id: "sticker-1",
      authorName: { simpleText: "Ayu" },
      purchaseAmountText: { simpleText: "Rp5.000" }
    },
    liveChatMembershipItemRenderer: {
      id: "member-1",
      authorExternalChannelId: "channel-2",
      authorName: { simpleText: "Tono" },
      headerSubtext: { simpleText: "Member baru" }
    }
  });

  assert.deepEqual(events.map((event) => event.type),
                   ["chat", "gift", "gift", "member"]);
  assert.equal(events[0].payload.message, "Hai");
  assert.equal(events[1].payload.giftName, "Super Chat");
  assert.equal(events[1].payload.giftType, "superchat");
  assert.equal(events[1].payload.amount, "Rp10.000");
  assert.equal(events[1].payload.coinValue, undefined);
  assert.equal(events[2].payload.giftName, "Super Sticker");
  assert.equal(events[3].payload.tier, "Member baru");
});
