// overlay/chat.js - Modular LiveChat Overlay Engine for OBS
(function () {
  console.log("💬 [LiveChat] Overlay Engine Initializing...");

  const urlParams = new URLSearchParams(window.location.search);

  // Configuration options from URL
  const CONFIG = {
    showtime: parseShowtime(urlParams.get("showtime") || "10"), // seconds to fade out by default, 0 = persistent
    theme: (urlParams.get("theme") || "dark").toLowerCase(),
    size: (urlParams.get("size") || "medium").toLowerCase(),
    align: (urlParams.get("align") || "left").toLowerCase(),
    filterPlatform: (urlParams.get("platform") || "all").toLowerCase(),
    hideBots: urlParams.has("hidebots") || urlParams.get("bots") === "0",
    hideEvents: urlParams.has("hideevents") || urlParams.get("events") === "0",
    maxMessages: parseInt(urlParams.get("max") || "25", 10),
    chatWidth: parseBoundedNumber(urlParams.get("chatWidth"), 22, 10, 50),
    chatHeight: parseBoundedNumber(urlParams.get("chatHeight"), 38, 15, 80),
    chatTransparency: parseBoundedNumber(urlParams.get("chatTransparency"), 0, 0, 100),
    emoteSize: parseBoundedNumber(urlParams.get("emoteSize"), 26, 12, 72),
    chatPosition: ["top-left", "top-right", "bottom-left", "bottom-right"].includes(urlParams.get("chatPosition"))
      ? urlParams.get("chatPosition")
      : "bottom-left",
    fontSize: parseInt(urlParams.get("font") || "0", 10),
    chroma: urlParams.get("chroma") || "",
    aspect: (urlParams.get("aspect") || "16:9").trim() || "16:9"
  };

  let initialized = false;
  const themeBackgroundOpacity = {
    dark: 0.92,
    glass: 0.65,
    neon: 0.95,
    clean: 0.95,
    minimal: 0.4
  };
  function parseBoundedNumber(value, fallback, min, max) {
    if (value === null || value.trim() === "") return fallback;
    const num = Number(value);
    if (!Number.isFinite(num)) return fallback;
    return Math.min(max, Math.max(min, num));
  }

  function parseShowtime(val) {
    if (!val) return 0;
    const num = parseFloat(val);
    if (isNaN(num) || num <= 0) return 0;
    // If <= 120, treat as seconds, otherwise milliseconds
    return num <= 120 ? num * 1000 : num;
  }

  // State
  let eventSource = null;
  let agingInterval = null;
  let lastSender = null;
  let lastPlatform = null;
  let lastMessageContainer = null;
  let lastMessageTimestamp = 0;
  const messageTimestamps = new Map();
  const recentServerMessages = [];

  function dispatchChatEvent(name, detail) {
    if (typeof CustomEvent !== "function" || typeof window.dispatchEvent !== "function") return;
    window.dispatchEvent(new CustomEvent(name, { detail }));
  }

  function publishServerMessage(message, isHistorical) {
    recentServerMessages.push({ message, isHistorical: Boolean(isHistorical) });
    if (recentServerMessages.length > 100) recentServerMessages.shift();
    dispatchChatEvent("jule-live-chat-message", { message, isHistorical: Boolean(isHistorical) });
  }

  // Platform SVG Icons (Clean, official vector icons)
  const PLATFORM_ICONS = {
    youtube: `
      <svg viewBox="0 0 24 24" fill="none">
        <path d="M23.498 6.186a3.016 3.016 0 0 0-2.122-2.136C19.505 3.545 12 3.545 12 3.545s-7.505 0-9.377.505A3.017 3.017 0 0 0 .502 6.186C0 8.07 0 12 0 12s0 3.93.502 5.814a3.016 3.016 0 0 0 2.122 2.136c1.871.505 9.376.505 9.376.505s7.505 0 9.377-.505a3.015 3.015 0 0 0 2.122-2.136C24 15.93 24 12 24 12s0-3.93-.502-5.814z" fill="#FF0000"/>
        <polygon points="9.545,15.568 15.818,12 9.545,8.432" fill="#FFFFFF"/>
      </svg>
    `,
    tiktok: `
      <svg viewBox="0 0 24 24" fill="none">
        <path d="M19.589 6.686a4.793 4.793 0 0 1-3.77-4.245V2h-3.445v13.672a2.896 2.896 0 0 1-2.883 2.585 2.894 2.894 0 0 1-2.89-2.894 2.895 2.895 0 0 1 2.89-2.894c.32 0 .626.054.914.153V9.083a6.324 6.324 0 0 0-.914-.067c-3.535 0-6.4 2.865-6.4 6.4 0 3.536 2.865 6.4 6.4 6.4a6.38 6.38 0 0 0 6.377-6.075V9.458a8.21 8.21 0 0 0 5.127 1.79V7.785a4.832 4.832 0 0 1-1.406-1.099z" fill="#00F2FE"/>
        <path d="M19.389 6.486a4.793 4.793 0 0 1-3.77-4.245V2h-3.045v13.672a2.896 2.896 0 0 1-2.883 2.585 2.894 2.894 0 0 1-2.89-2.894 2.895 2.895 0 0 1 2.89-2.894c.32 0 .626.054.914.153V9.083a6.324 6.324 0 0 0-.914-.067c-3.535 0-6.4 2.865-6.4 6.4 0 3.536 2.865 6.4 6.4 6.4a6.38 6.38 0 0 0 6.377-6.075V9.458a8.21 8.21 0 0 0 5.127 1.79V7.785a4.832 4.832 0 0 1-1.406-1.099z" fill="#FE2C55" style="mix-blend-mode: screen;"/>
        <path d="M19.189 6.286a4.793 4.793 0 0 1-3.77-4.245V2h-3.445v13.672a2.896 2.896 0 0 1-2.883 2.585 2.894 2.894 0 0 1-2.89-2.894 2.895 2.895 0 0 1 2.89-2.894c.32 0 .626.054.914.153V9.083a6.324 6.324 0 0 0-.914-.067c-3.535 0-6.4 2.865-6.4 6.4 0 3.536 2.865 6.4 6.4 6.4a6.38 6.38 0 0 0 6.377-6.075V9.458a8.21 8.21 0 0 0 5.127 1.79V7.785a4.832 4.832 0 0 1-1.406-1.099z" fill="#000000"/>
      </svg>
    `,
    twitch: `
      <svg viewBox="0 0 24 24" fill="#9146FF">
        <path d="M11.571 4.714h1.715v5.143H11.57zm4.715 0H18v5.143h-1.714zM6 0L1.714 4.286v15.428h5.143V24l4.286-4.286h3.428L22.286 12V0zm14.571 11.143l-3.428 3.428h-3.429l-3 3v-3H6.857V1.714h13.714z"/>
      </svg>
    `,
    kick: `
      <svg viewBox="0 0 24 24" fill="#53FC18">
        <path d="M2.5 0h8.75v6.25H15V0h6.5v24H15v-6.25h-3.75V24H2.5z"/>
      </svg>
    `,
    jule: `
      <svg viewBox="0 0 24 24" fill="none">
        <circle cx="12" cy="12" r="11" fill="#ec4899"/>
        <path d="M12 4l2.2 4.5 5 .7-3.6 3.5.8 5-4.4-2.3-4.4 2.3.8-5-3.6-3.5 5-.7z" fill="#ffffff"/>
      </svg>
    `,
    simulasi: `
      <svg viewBox="0 0 24 24" fill="#3b82f6">
        <path d="M12 2C6.48 2 2 6.48 2 12s4.48 10 10 10 10-4.48 10-10S17.52 2 12 2zm1 15h-2v-2h2v2zm0-4h-2V7h2v6z"/>
      </svg>
    `
  };

  function escapeHtml(str) {
    if (str == null) return "";
    return String(str)
      .replace(/&/g, "&amp;")
      .replace(/</g, "&lt;")
      .replace(/>/g, "&gt;")
      .replace(/"/g, "&quot;")
      .replace(/'/g, "&#039;");
  }

  function renderMessageContent(target, message, segments) {
    if (!target) return;
    while (target.firstChild) target.removeChild(target.firstChild);
    if (!Array.isArray(segments) || segments.length === 0) {
      target.appendChild(document.createTextNode(String(message || "")));
      return;
    }

    for (const segment of segments) {
      if (!segment) continue;
      const text = typeof segment.text === "string" ? segment.text : "";
      const imageUrl = typeof segment.imageUrl === "string" ? segment.imageUrl : "";
      let safeImageUrl = "";
      if (segment.type === "emoji" && imageUrl) {
        try {
          const url = new URL(imageUrl);
          if (url.protocol === "https:") safeImageUrl = url.href;
        } catch (_) {}
      }

      if (safeImageUrl) {
        const label = segment.alt || text || "Chat emoji";
        const image = document.createElement("img");
        image.className = "chat-emote youtube-emote";
        image.src = safeImageUrl;
        image.alt = label;
        image.title = label;
        image.referrerPolicy = "no-referrer";
        image.loading = "lazy";
        image.onerror = () => {
          if (image.parentNode) {
            image.parentNode.replaceChild(document.createTextNode(text || label), image);
          }
        };
        target.appendChild(image);
      } else {
        target.appendChild(document.createTextNode(text || segment.alt || ""));
      }
    }
  }

  function renderAvatar(author, name) {
    const rawImageUrl = author.avatar || author.avatarUrl || author.profileImageUrl || author.profilePictureUrl;
    const imageUrl = typeof rawImageUrl === "string" && /^https?:\/\//i.test(rawImageUrl)
      ? rawImageUrl
      : "";
    const initial = escapeHtml(String(name || "Viewer").trim().charAt(0).toUpperCase() || "?");
    const image = imageUrl
      ? `<img src="${escapeHtml(imageUrl)}" alt="" referrerpolicy="no-referrer" onerror="this.style.display='none'">`
      : "";
    return `<span class="chat-avatar" aria-label="${escapeHtml(name)} profile picture">${initial}${image}</span>`;
  }

  function formatTime(timestamp) {
    if (!timestamp) return "";
    const date = new Date(timestamp);
    const h = String(date.getHours()).padStart(2, "0");
    const m = String(date.getMinutes()).padStart(2, "0");
    return `${h}:${m}`;
  }

  function applyStylesAndClasses() {
    // Apply Theme
    document.body.classList.remove("theme-dark", "theme-glass", "theme-neon", "theme-clean", "theme-minimal");
    document.body.classList.add(`theme-${CONFIG.theme}`);

    // Apply Size
    document.body.classList.remove("size-small", "size-medium", "size-large", "size-xlarge");
    document.body.classList.add(`size-${CONFIG.size}`);

    // Apply Alignment
    document.body.classList.remove("align-left", "align-right");
    document.body.classList.add(`align-${CONFIG.align}`);

    // Custom Font Size
    if (CONFIG.fontSize > 0) {
      document.documentElement.style.fontSize = `${CONFIG.fontSize}px`;
    }

    document.body.classList.remove("aspect-16-9", "aspect-9-16", "aspect-1-1");
    document.body.classList.remove("chat-top-left", "chat-top-right", "chat-bottom-left", "chat-bottom-right");
    const aspectClass = CONFIG.aspect === "9:16"
      ? "aspect-9-16"
      : CONFIG.aspect === "1:1"
        ? "aspect-1-1"
        : "aspect-16-9";
    document.body.classList.add(aspectClass, `chat-${CONFIG.chatPosition}`);
    document.documentElement.style.setProperty("--chat-width", `${CONFIG.chatWidth}vw`);
    document.documentElement.style.setProperty("--chat-height", `${CONFIG.chatHeight}vh`);
    document.documentElement.style.setProperty("--chat-emote-size", `${CONFIG.emoteSize}px`);
    const baseBackgroundOpacity = themeBackgroundOpacity[CONFIG.theme] || 0.92;
    document.documentElement.style.setProperty(
      "--chat-bg-opacity",
      String(baseBackgroundOpacity * (100 - CONFIG.chatTransparency) / 100)
    );
    const chatRoot = document.getElementById("chat-root");
    if (chatRoot) {
      chatRoot.style.backgroundColor = CONFIG.chroma
        ? (CONFIG.chroma.startsWith("#") ? CONFIG.chroma : `#${CONFIG.chroma}`)
        : "transparent";
    }
  }

  function getPlatformIcon(platform) {
    const p = (platform || "youtube").toLowerCase();
    return PLATFORM_ICONS[p] || PLATFORM_ICONS.youtube;
  }

  function renderBadges(badges) {
    if (!Array.isArray(badges) || badges.length === 0) return "";
    return badges
      .slice(0, 3)
      .map((b) => {
        let cls = "user-badge-pill ";
        if (b.type === "owner") cls += "badge-owner";
        else if (b.type === "mod") cls += "badge-mod";
        else if (b.type === "member") cls += "badge-member";
        else if (b.type === "bot") cls += "badge-bot";
        else if (b.type === "level") cls += "badge-level";
        else cls += "badge-mod";
        return `<span class="${cls}">${b.icon || ""} ${escapeHtml(b.label || "")}</span>`;
      })
      .join("");
  }

  function isCutOffAtTop(el, container) {
    const containerRect = container.getBoundingClientRect();
    const elRect = el.getBoundingClientRect();
    return elRect.bottom < containerRect.top;
  }

  function trimCutOffMessages() {
    const container = document.getElementById("chat-container");
    if (!container) return;

    // Remove elements that have completely scrolled above the container view
    while (container.firstElementChild && isCutOffAtTop(container.firstElementChild, container)) {
      const removed = container.firstElementChild;
      messageTimestamps.delete(removed.id);
      container.removeChild(removed);
    }

    // Cap total DOM children to maxMessages
    while (container.children.length > CONFIG.maxMessages) {
      const removed = container.firstElementChild;
      if (!removed) break;
      messageTimestamps.delete(removed.id);
      container.removeChild(removed);
    }
  }

  function autoScroll() {
    const container = document.getElementById("chat-container");
    if (!container) return;

    requestAnimationFrame(() => {
      container.scrollTop = container.scrollHeight;
      setTimeout(() => {
        container.scrollTop = container.scrollHeight;
        trimCutOffMessages();
      }, 40);
    });
  }

  /**
   * Add a regular chat message to the overlay
   */
  function addChatMessage(msg) {
    const container = document.getElementById("chat-container");
    if (!container) return;

    const author = msg.author || {};
    const authorName = author.name || "Viewer";
    const platform = (msg.platform || "youtube").toLowerCase();
    const now = Date.now();

    // Check consecutive grouping (same sender within 60s)
    const isConsecutive =
      lastSender === authorName &&
      lastPlatform === platform &&
      lastMessageContainer &&
      lastMessageContainer.isConnected &&
      !lastMessageContainer.classList.contains("fading") &&
      now - lastMessageTimestamp < 60000;

    if (isConsecutive) {
      // Append text inside existing message bubble
      const bubble = lastMessageContainer.querySelector(".message-bubble");
      if (bubble) {
        const extraText = document.createElement("div");
        extraText.className = "message-text-bundled";
        if (msg.id) extraText.id = String(msg.id);
        renderMessageContent(extraText, msg.message, msg.segments);
        bubble.appendChild(extraText);

        lastMessageTimestamp = now;
        messageTimestamps.set(lastMessageContainer.id, now);
        autoScroll();
        return;
      }
    }

    // Create new message card
    const cardId = msg.id || `msg-${now}-${Math.random().toString(36).slice(2, 6)}`;
    const msgContainer = document.createElement("div");
    msgContainer.className = "message-container";
    msgContainer.id = cardId;

    const iconSvg = getPlatformIcon(platform);
    const badgesHtml = renderBadges(author.badges);
    const timeStr = formatTime(msg.timestamp || now);
    const avatarHtml = renderAvatar(author, authorName);

    msgContainer.innerHTML = `
      <div class="username-box">
        ${avatarHtml}
        <span class="platform-icon-wrap">${iconSvg}</span>
        <span class="username-text">${escapeHtml(authorName)}</span>
        <span class="user-badges">${badgesHtml}</span>
      </div>
      <div class="message-bubble">
        <div class="message-text"></div>
        <span class="message-time">${timeStr}</span>
      </div>
    `;
    renderMessageContent(msgContainer.querySelector(".message-text"), msg.message, msg.segments);

    container.appendChild(msgContainer);

    lastSender = authorName;
    lastPlatform = platform;
    lastMessageContainer = msgContainer;
    lastMessageTimestamp = now;
    messageTimestamps.set(cardId, now);

    autoScroll();
  }

  function updateChatMessageSegments(update) {
    if (!update || update.platform !== "youtube" || !update.id) return;
    const messageElement = document.getElementById(String(update.id));
    if (!messageElement) return;

    const textElement = messageElement.classList.contains("message-text-bundled")
      ? messageElement
      : messageElement.querySelector(".message-text");
    if (textElement) {
      renderMessageContent(textElement, update.message || "", update.segments);
    }
  }

  /**
   * Add an event message (Super Chat, TikTok Gift, Follow, Bot Announcement)
   */
  function addEventMessage(eventData) {
    const container = document.getElementById("chat-container");
    if (!container) return;

    const now = Date.now();
    const type = eventData.type || "event";
    const author = eventData.author || {};
    const authorName = author.name || author.displayName || "Viewer";
    const platform = (eventData.platform || "tiktok").toLowerCase();

    const cardId = eventData.id || `evt-${now}-${Math.random().toString(36).slice(2, 6)}`;
    const eventContainer = document.createElement("div");
    eventContainer.className = "message-container";
    eventContainer.id = cardId;

    let eventCls = "event-card ";
    let badgeTitle = "EVENT";
    let badgeIcon = "⚡";
    let detailHtml = "";
    let amountHtml = "";
    let detailContent = null;

    if (type === "superchat") {
      eventCls += "event-superchat";
      badgeTitle = "SUPER CHAT";
      badgeIcon = "💰";
      amountHtml = escapeHtml(eventData.purchaseAmount || (eventData.coinValue ? `+${eventData.coinValue} Koin` : eventData.amount) || "Donasi");
      detailHtml = `<div class="event-detail-text event-message-content"></div>`;
      detailContent = { message: eventData.message || "", segments: eventData.segments };
    } else if (type === "gift") {
      eventCls += "event-gift";
      if (platform === "youtube") {
        if (eventData.giftType === "supersticker") {
          badgeTitle = "SUPER STICKER";
          badgeIcon = "🏷️";
        } else if (eventData.giftType === "jewels_gift") {
          badgeTitle = "YOUTUBE GIFT";
          badgeIcon = "💎";
        } else if (eventData.giftType === "gift_membership") {
          badgeTitle = "GIFT MEMBERSHIP";
          badgeIcon = "🎟️";
        } else {
          badgeTitle = "YOUTUBE GIFT";
          badgeIcon = "🎁";
        }
      } else {
        badgeTitle = "TIKTOK GIFT";
        badgeIcon = "🎁";
      }
      const amtText = eventData.purchaseAmount || (eventData.coinValue ? `+${eventData.coinValue} Koin` : eventData.amount) || eventData.giftName || "Gift";
      amountHtml = escapeHtml(amtText);
      const giftImgHtml = typeof eventData.giftPictureUrl === "string" && /^https?:\/\//i.test(eventData.giftPictureUrl)
        ? `<img class="event-gift-thumb" src="${escapeHtml(eventData.giftPictureUrl)}" alt="" referrerpolicy="no-referrer" onerror="this.style.display='none'">`
        : "";
      detailHtml = `<div class="event-detail-text">${giftImgHtml}<span class="event-message-content"></span></div>`;
      detailContent = { message: eventData.message || `mengirim ${eventData.giftName || "hadiah"}` };
    } else if (type === "member") {
      eventCls += "event-follow";
      badgeTitle = platform === "youtube" ? "YT MEMBER" : "MEMBER";
      badgeIcon = "⭐";
      amountHtml = escapeHtml(eventData.memberTier || "MEMBER");
      detailHtml = `<div class="event-detail-text event-message-content"></div>`;
      detailContent = { message: eventData.message || "Bergabung menjadi member baru!" };
    } else if (type === "follow") {
      eventCls += "event-follow";
      badgeTitle = "NEW FOLLOWER";
      badgeIcon = "🌟";
      amountHtml = "FOLLOW";
      detailHtml = `<div class="event-detail-text">Baru saja mengikuti siaran live!</div>`;
    } else if (type === "bot") {
      eventCls += "event-bot";
      badgeTitle = "JULE";
      badgeIcon = "🤖";
      amountHtml = "CO-HOST";
      detailHtml = `<div class="event-detail-text event-message-content"></div>`;
      detailContent = { message: eventData.message || "" };
    }

    const iconSvg = getPlatformIcon(platform);
    const avatarHtml = renderAvatar(author, authorName);

    eventContainer.innerHTML = `
      <div class="${eventCls}">
        <div class="event-header">
          <div class="event-badge-label">
            <span>${badgeIcon}</span>
            <span>${badgeTitle}</span>
          </div>
          <div class="event-amount">${amountHtml}</div>
        </div>
        <div class="event-user-row">
          ${avatarHtml}
          <span class="platform-icon-wrap">${iconSvg}</span>
          <span>${escapeHtml(authorName)}</span>
        </div>
        ${detailHtml}
      </div>
    `;
    if (detailContent) {
      renderMessageContent(
        eventContainer.querySelector(".event-message-content"),
        detailContent.message,
        detailContent.segments
      );
    }

    container.appendChild(eventContainer);

    // Reset consecutive grouping on event cards
    lastSender = null;
    lastPlatform = null;
    lastMessageContainer = null;
    lastMessageTimestamp = 0;
    messageTimestamps.set(cardId, now);

    autoScroll();
  }

  /**
   * Router to handle any incoming message packet
   */
  function ensureGiftPopupRoot() {
    let root = document.getElementById("gift-popup-root");
    if (!root) {
      root = document.createElement("div");
      root.id = "gift-popup-root";
      document.body.appendChild(root);
    }
    return root;
  }

  function showGiftPopup(data) {
    if (!data || !(data.type === "gift" || data.type === "superchat")) return;
    const root = ensureGiftPopupRoot();
    const author = data.author || {};
    const name = author.name || author.displayName || "Viewer";
    const giftName = data.giftName || (data.type === "superchat" ? "Super Chat" : "Hadiah");
    const platform = (data.platform || "tiktok").toLowerCase();
    const platformCode = platform === "youtube" ? "yt" : platform === "tiktok" ? "tt" : "live";
    const platformLabel = platform === "youtube" ? "YT" : platform === "tiktok" ? "TT" : "LIVE";
    const titleLabel =
      data.type === "superchat" || data.giftType === "superchat"
        ? "SUPER CHAT"
        : data.giftType === "supersticker"
          ? "SUPER STICKER"
          : data.giftType === "jewels_gift"
            ? "YOUTUBE GIFT"
            : data.giftType === "gift_membership"
              ? "GIFT MEMBERSHIP"
              : "GIFT";

    const coinVal = typeof data.coinValue === "number" && data.coinValue > 0
      ? data.coinValue
      : (typeof data.amount === "number" && data.amount > 0 ? data.amount : null);
    const purchaseLabel = data.purchaseAmount || (typeof data.amount === "string" ? data.amount : "");
    const amountDisplay = purchaseLabel && coinVal
      ? `${purchaseLabel} · +${coinVal} Koin`
      : purchaseLabel || (coinVal ? `+${coinVal} Koin` : giftName);

    const repeatText = Number(data.repeatCount) > 1 ? ` x${data.repeatCount}` : "";
    const msgText = String(data.message || "").trim();
    const showMsg = msgText && !msgText.startsWith("mengirim ");
    const thumbUrl = typeof data.giftPictureUrl === "string" && /^https?:\/\//i.test(data.giftPictureUrl)
      ? data.giftPictureUrl
      : "";
    const iconFallback = typeof data.giftIcon === "string" && !/^https?:\/\//i.test(data.giftIcon)
      ? data.giftIcon
      : "🎁";

    const node = document.createElement("div");
    node.className = `gift-popup-item ${platform === "youtube" ? "gift-popup-yt" : ""}`;
    if (platform === "youtube" && typeof data.color === "string" && data.color.startsWith("#")) {
      node.style.borderColor = data.color;
    }
    node.innerHTML = `
      <div class="gift-popup-header">
        <span class="gift-popup-platform ${platformCode}">${platformLabel}</span>
        <span class="gift-popup-title">${titleLabel}</span>
      </div>
      <div class="gift-popup-main">
        <div class="gift-popup-thumb">
          ${thumbUrl
            ? `<img src="${escapeHtml(thumbUrl)}" alt="" referrerpolicy="no-referrer" onerror="this.style.display='none'">`
            : `<span>${escapeHtml(iconFallback)}</span>`}
        </div>
        <div class="gift-popup-body">
          <div class="gift-popup-user">${renderAvatar(author, name)}<span>${escapeHtml(name)}</span></div>
          <div class="gift-popup-detail">${escapeHtml(giftName)}${escapeHtml(repeatText)}</div>
          ${showMsg ? `<div class="gift-popup-message">“${escapeHtml(msgText)}”</div>` : ""}
        </div>
      </div>
      <div class="gift-popup-amount">${escapeHtml(amountDisplay)}</div>
    `;
    root.appendChild(node);
    requestAnimationFrame(() => node.classList.add("visible"));
    setTimeout(() => {
      node.classList.remove("visible");
      setTimeout(() => node.remove(), 420);
    }, 4800);
  }

  function handleIncomingMessage(data, options = {}) {
    if (!data) return;
    if (data.type === "like") return;

    // Platform filter (?platform=youtube or ?platform=tiktok)
    if (CONFIG.filterPlatform !== "all" && data.platform && data.platform.toLowerCase() !== CONFIG.filterPlatform) {
      return;
    }

    // Hide bots if requested
    if (CONFIG.hideBots && (data.isBot || data.type === "bot" || data.platform === "jule")) {
      return;
    }

    // Hide events if requested
    if (CONFIG.hideEvents && ["superchat", "gift", "follow", "share", "sub", "member"].includes(data.type)) {
      return;
    }

    if (["superchat", "gift", "follow", "share", "sub", "member", "bot"].includes(data.type)) {
      if (!options.isInit && ["superchat", "gift"].includes(data.type)) showGiftPopup(data);
      addEventMessage(data);
    } else {
      addChatMessage(data);
    }
  }

  /**
   * Aging timer: auto-hide messages if showtime > 0
   */
  function startAgingTimer() {
    if (CONFIG.showtime <= 0) return;
    if (agingInterval) clearInterval(agingInterval);

    agingInterval = setInterval(() => {
      const now = Date.now();
      const container = document.getElementById("chat-container");
      if (!container) return;

      const items = Array.from(container.children);
      items.forEach((item) => {
        const ts = messageTimestamps.get(item.id);
        if (ts && now - ts > CONFIG.showtime) {
          if (!item.classList.contains("fading")) {
            item.classList.add("fading");
            // Remove from DOM after transition completes
            setTimeout(() => {
              if (item.isConnected) {
                messageTimestamps.delete(item.id);
                item.remove();
              }
            }, 850);
          }
        }
      });
    }, 1000);
  }

  /**
   * Connect to Real-time SSE Stream
   */
  function connectSSE() {
    if (eventSource) {
      eventSource.close();
      eventSource = null;
    }

    const sseUrl = `/api/chat/stream?ts=${Date.now()}`;
    console.log("📡 [LiveChat] Menghubungkan SSE:", sseUrl);

    try {
      eventSource = new EventSource(sseUrl);

      eventSource.addEventListener("init", (e) => {
        try {
          const payload = JSON.parse(e.data);
          if (Array.isArray(payload.messages)) {
            // Render initial recent messages without popping alerts for history
            payload.messages.forEach((m) => {
              publishServerMessage(m, true);
              handleIncomingMessage(m, { isInit: true });
            });
          }
        } catch (err) {
          console.warn("⚠️ [LiveChat] Gagal parse init payload:", err);
        }
      });

      eventSource.addEventListener("message", (e) => {
        try {
          const msg = JSON.parse(e.data);
          publishServerMessage(msg, false);
          handleIncomingMessage(msg);
        } catch (err) {
          console.warn("⚠️ [LiveChat] Gagal parse message data:", err);
        }
      });

      eventSource.addEventListener("message-update", (e) => {
        try {
          const update = JSON.parse(e.data);
          dispatchChatEvent("jule-live-chat-message-update", update);
          updateChatMessageSegments(update);
        } catch (err) {
          console.warn("⚠️ [LiveChat] Gagal parse pembaruan emoji:", err);
        }
      });

      eventSource.addEventListener("clear", () => {
        dispatchChatEvent("jule-live-chat-clear");
        const container = document.getElementById("chat-container");
        if (container) container.innerHTML = "";
        messageTimestamps.clear();
        lastSender = null;
      });

      eventSource.onerror = () => {
        console.warn("⚠️ [LiveChat] SSE terputus; EventSource akan mencoba reconnect otomatis.");
      };
    } catch (err) {
      console.warn("⚠️ [LiveChat] Gagal inisialisasi EventSource:", err);
    }
  }

  function configure(options = {}) {
    if (options.aspect === "16:9" || options.aspect === "9:16" || options.aspect === "1:1") {
      CONFIG.aspect = options.aspect;
    }
    for (const [key, min, max] of [
      ["chatWidth", 10, 50],
      ["chatHeight", 15, 80],
      ["chatTransparency", 0, 100],
      ["emoteSize", 12, 72]
    ]) {
      if (options[key] !== undefined) {
        CONFIG[key] = parseBoundedNumber(String(options[key]), CONFIG[key], min, max);
      }
    }
    if (["top-left", "top-right", "bottom-left", "bottom-right"].includes(options.chatPosition)) {
      CONFIG.chatPosition = options.chatPosition;
    }
    applyStylesAndClasses();
  }

  // Public Overlay Interface (compatible with overlay/script.js dynamic loader & standalone)
  window.ChatOverlay = {
    renderMessageContent,
    getRecentMessages() {
      return recentServerMessages.map(({ message }) => ({ message, isHistorical: true }));
    },
    isRunning() {
      return initialized;
    },

    init: function (options) {
      configure(options);
      if (initialized) return;
      initialized = true;
      connectSSE();
      startAgingTimer();
    },

    update: function (state) {
      // Called if integrated into overlay/script.js router
      if (state && state.mode === "chat") {
        autoScroll();
      }
    },

    destroy: function () {
      if (eventSource) {
        eventSource.close();
        eventSource = null;
      }
      if (agingInterval) {
        clearInterval(agingInterval);
        agingInterval = null;
      }
      initialized = false;
    },

    clear: function () {
      fetch("/api/chat/clear", { method: "POST" }).catch(() => {});
      const container = document.getElementById("chat-container");
      if (container) container.innerHTML = "";
      messageTimestamps.clear();
      lastSender = null;
    }
  };
  applyStylesAndClasses();

  // Self-boot if loaded directly as standalone page
  if (!window.JuleOverlayManaged && document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", () => {
      window.ChatOverlay.init();
    });
  } else if (!window.JuleOverlayManaged) {
    window.ChatOverlay.init();
  }
})();
