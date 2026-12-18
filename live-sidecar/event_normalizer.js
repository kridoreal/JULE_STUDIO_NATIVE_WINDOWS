function firstString(...values) {
  for (const value of values) {
    if (typeof value === "string" && value.trim()) return value.trim();
    if (typeof value === "number" && Number.isFinite(value)) return String(value);
  }
  return "";
}

function youtubeText(value) {
  if (typeof value === "string") return value;
  return value?.simpleText ||
    value?.runs?.map((run) => run?.text || "").join("") ||
    "";
}

function normalizeTikTokViewerCount(data, depth = 0) {
  if (!data || typeof data !== "object" || depth > 3) return null;
  for (const value of [
    data?.viewerCount,
    data?.userCount,
    data?.totalUser,
    data?.roomUserCount,
    data?.user_count,
    data?.viewer_count,
    data?.total_user,
    data?.room_user_count
  ]) {
    const count = Number(value);
    if (Number.isSafeInteger(count) && count >= 0) return count;
  }
  for (const key of ["data", "roomUser", "roomInfo"]) {
    const count = normalizeTikTokViewerCount(data[key], depth + 1);
    if (count !== null) return count;
  }
  return null;
}

function normalizeTikTokEvent(type, data) {
  if (!data || typeof data !== "object") return null;
  const user = data.user || data.author || {};
  const payload = {
    platform: "tiktok",
    eventId: firstString(data.common?.msgId, data.msgId, data.commentId, data.id),
    platformUserId: firstString(
      data.userId,
      data.uniqueId,
      user.userId,
      user.uniqueId
    ),
    authorName: firstString(data.nickname, user.nickname, data.uniqueId, "Viewer")
  };

  if (type === "chat") {
    payload.message = firstString(data.comment, data.content);
    return payload.message ? payload : null;
  }
  if (type === "gift") {
    const repeatCount = Number(data.repeatCount || 1);
    const diamondCount = Number(data.diamondCount || 0);
    payload.giftName = firstString(data.giftName, data.gift?.name, "Gift");
    payload.repeatCount = Number.isFinite(repeatCount) && repeatCount > 0
      ? Math.floor(repeatCount)
      : 1;
    payload.coinValue = Number.isFinite(diamondCount) && diamondCount > 0
      ? payload.repeatCount * diamondCount
      : 0;
    return payload;
  }
  if (type === "like") {
    const count = Number(data.likeCount ?? data.count ?? 1);
    payload.count = Number.isFinite(count) && count > 0 ? Math.floor(count) : 1;
    return payload;
  }
  if (type === "follow" || type === "share") return payload;
  return null;
}

function normalizeYouTubeItem(item) {
  const events = [];
  const text = item?.liveChatTextMessageRenderer;
  if (text) {
    const message = youtubeText(text.message).trim();
    if (message) {
      events.push({
        type: "chat",
        payload: {
          platform: "youtube",
          eventId: firstString(text.id),
          platformUserId: firstString(
            text.authorExternalChannelId,
            youtubeText(text.authorName)
          ),
          authorName: firstString(youtubeText(text.authorName), "Viewer"),
          message
        }
      });
    }
  }

  const paid = item?.liveChatPaidMessageRenderer;
  if (paid) {
    const purchaseAmount = youtubeText(paid.purchaseAmountText);
    events.push({
      type: "gift",
      payload: {
        platform: "youtube",
        eventId: firstString(paid.id),
        platformUserId: firstString(
          paid.authorExternalChannelId,
          youtubeText(paid.authorName)
        ),
        authorName: firstString(youtubeText(paid.authorName), "Viewer"),
        giftType: "superchat",
        giftName: "Super Chat",
        amount: purchaseAmount,
        purchaseAmount,
        repeatCount: 1
      }
    });
  }

  const sticker = item?.liveChatPaidStickerRenderer;
  if (sticker) {
    const purchaseAmount = youtubeText(sticker.purchaseAmountText);
    events.push({
      type: "gift",
      payload: {
        platform: "youtube",
        eventId: firstString(sticker.id),
        platformUserId: firstString(
          sticker.authorExternalChannelId,
          youtubeText(sticker.authorName)
        ),
        authorName: firstString(youtubeText(sticker.authorName), "Viewer"),
        giftType: "superchat",
        giftName: "Super Sticker",
        amount: purchaseAmount,
        purchaseAmount,
        repeatCount: 1
      }
    });
  }

  const member = item?.liveChatMembershipItemRenderer;
  if (member) {
    events.push({
      type: "member",
      payload: {
        platform: "youtube",
        eventId: firstString(member.id),
        platformUserId: firstString(
          member.authorExternalChannelId,
          youtubeText(member.authorName)
        ),
        authorName: firstString(youtubeText(member.authorName), "Viewer"),
        tier: youtubeText(member.headerSubtext)
      }
    });
  }

  return events;
}

module.exports = {
  normalizeTikTokEvent,
  normalizeTikTokViewerCount,
  normalizeYouTubeItem
};
