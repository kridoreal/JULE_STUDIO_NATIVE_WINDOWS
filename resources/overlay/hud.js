(function () {
    "use strict";

    const params = new URLSearchParams(window.location.search);
    const frame = document.getElementById("overlay-hud");
    const chatFrame = document.getElementById("overlay-chat");
    if (!frame || !chatFrame) return;

    frame.hidden = params.get("showHud") === "0";
    const overlayParams = new URLSearchParams({
        overlay: "true",
        aspect: params.get("aspect") || "16:9",
        chatWidth: params.get("chatWidth") || "22",
        chatHeight: params.get("chatHeight") || "38",
        chatTransparency: params.get("chatTransparency") || "0",
        chatPosition: params.get("chatPosition") || "bottom-left",
        showChat: "0"
    });

    ["showGift", "showGoal", "showBadge", "showYouTube"].forEach((key) => {
        if (params.get(key) === "0") overlayParams.set(key, "0");
    });

    if (!frame.hidden) {
        frame.src = `/?${overlayParams.toString()}`;
    }

    chatFrame.hidden = params.get("showChat") === "0";
    if (chatFrame.hidden) return;

    const chatParams = new URLSearchParams({
        aspect: params.get("aspect") || "16:9",
        chatWidth: params.get("chatWidth") || "22",
        chatHeight: params.get("chatHeight") || "38",
        chatTransparency: params.get("chatTransparency") || "0",
        chatPosition: params.get("chatPosition") || "bottom-left"
    });

    ["showtime", "theme", "size", "align", "platform", "max", "font", "chroma", "hidebots", "bots", "hideevents", "events"].forEach((key) => {
        if (params.has(key)) chatParams.set(key, params.get(key));
    });

    chatFrame.src = `/overlay/chat/chat.html?${chatParams.toString()}`;
})();
