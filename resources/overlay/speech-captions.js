(function (global) {
    const root = document.getElementById("speech-caption-widget");
    const linesRoot = document.getElementById("speech-caption-lines");
    if (!root || !linesRoot || !global.OverlayEventBus) return;

    const state = {
        config: null,
        finalLines: [],
        interimText: "",
        clearTimer: null
    };

    function toRgba(hex, opacity) {
        const value = Number.parseInt(hex.slice(1), 16);
        const red = (value >> 16) & 255;
        const green = (value >> 8) & 255;
        const blue = value & 255;
        return `rgba(${red}, ${green}, ${blue}, ${opacity / 100})`;
    }

    function applyConfig(config) {
        if (!config || !config.captions) return;
        state.config = config.captions;
        root.dataset.position = config.captions.position;
        root.dataset.theme = config.captions.theme || "default";
        root.dataset.animation = config.captions.animation || "none";
        root.style.setProperty("--speech-caption-outline", config.captions.outlineColor);
        root.style.setProperty(
            "--speech-caption-background",
            toRgba(config.captions.backgroundColor, config.captions.backgroundOpacity)
        );
        render();
    }

    function render() {
        if (!state.config) return;
        linesRoot.replaceChildren();

        const visibleLines = state.finalLines.slice(-state.config.maxLines);
        if (state.interimText && visibleLines.length < state.config.maxLines) {
            visibleLines.push({ text: state.interimText, interim: true });
        } else if (state.interimText && visibleLines.length > 0) {
            visibleLines[visibleLines.length - 1] = { text: state.interimText, interim: true };
        }

        for (const entry of visibleLines) {
            const line = document.createElement("p");
            line.className = "speech-caption-line";
            line.dataset.interim = String(entry.interim === true);
            line.dataset.animation = state.config.animation || "none";
            line.textContent = entry.text;
            line.style.fontFamily = `"${state.config.fontFamily}", sans-serif`;
            line.style.fontSize = `${state.config.fontSize}px`;
            line.style.fontWeight = String(state.config.fontWeight);
            line.style.color = state.config.textColor;
            linesRoot.appendChild(line);
        }
    }

    function handleCaption(payload) {
        if (!payload || typeof payload.text !== "string" || !state.config) return;
        const text = payload.text.trim().slice(0, 500);
        if (!text) return;

        clearTimeout(state.clearTimer);
        root.hidden = false;
        if (payload.isFinal === true) {
            state.finalLines.push({ text, interim: false });
            state.finalLines = state.finalLines.slice(-state.config.maxLines);
            state.interimText = "";
        } else {
            state.interimText = text;
        }
        render();

        if (payload.isFinal === true) {
            state.clearTimer = setTimeout(() => {
                state.finalLines = [];
                state.interimText = "";
                render();
                root.hidden = true;
            }, 6000);
        }
    }

    function handleStatus(payload) {
        if (payload?.status !== "stopped" && payload?.status !== "error") return;
        clearTimeout(state.clearTimer);
        state.interimText = "";
        state.finalLines = [];
        render();
        root.hidden = true;
    }

    global.addEventListener("jule-overlay-config", (event) => applyConfig(event.detail));
    global.OverlayEventBus.subscribe("speech.caption", handleCaption);
    global.OverlayEventBus.subscribe("speech.status", handleStatus);
    global.OverlayRealtimeMetrics?.setConnectionState("speech-captions", true);
    global.addEventListener("pagehide", () => {
        clearTimeout(state.clearTimer);
        global.OverlayRealtimeMetrics?.setConnectionState("speech-captions", false);
    }, { once: true });
})(window);
