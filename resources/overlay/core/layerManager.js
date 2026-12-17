(function (global) {
    class OverlayLayerManager {
        constructor() {
            this.mediaShareElement = document.getElementById("media-share-overlay");
            this.config = null;
            this.currentAspect = null;
            this.handleViewportResize = this.handleViewportResize.bind(this);
            if (typeof global.ResizeObserver === "function" && document.documentElement) {
                this.viewportObserver = new global.ResizeObserver(this.handleViewportResize);
                this.viewportObserver.observe(document.documentElement);
            } else {
                global.addEventListener?.("resize", this.handleViewportResize);
            }
        }

        resolveAspect(config) {
            const requestedAspect = new URLSearchParams(global.location.search).get("aspect");
            if (["16:9", "9:16", "1:1"].includes(requestedAspect)) return requestedAspect;

            const width = document.documentElement.clientWidth || global.innerWidth;
            const height = document.documentElement.clientHeight || global.innerHeight;
            if (!(width > 0 && height > 0)) return config.aspect || "9:16";

            const ratio = width / height;
            if (ratio >= 0.85 && ratio <= 1.15) return "1:1";
            return ratio > 1 ? "16:9" : "9:16";
        }

        handleViewportResize() {
            if (!this.config) return;
            const nextAspect = this.resolveAspect(this.config);
            if (nextAspect !== this.currentAspect) this.applyConfig(this.config);
        }

        isMediaShareEnabled() {
            const value = new URLSearchParams(global.location.search).get("mediaShare");
            return value === null || !["0", "false", "off", "no"].includes(value.toLowerCase());
        }

        mediaShareSource() {
            return this.currentAspect || this.config?.aspect || "9:16";
        }

        mountMediaShare() {
            this.mediaShareElement = this.mediaShareElement ||
                document.getElementById("media-share-overlay");
            if (!this.isMediaShareEnabled() || this.config?.modules?.mediaShare?.enabled === false) {
                global.OverlayRealtimeMetrics?.setConnectionState("media-share", false);
                if (this.mediaShareElement) this.mediaShareElement.hidden = true;
                global.MediaShareOverlay?.destroy();
                return;
            }
            if (!this.mediaShareElement) {
                console.error("[OVERLAY] Mount point Media Share tidak ditemukan.");
                return;
            }
            this.mediaShareElement.hidden = false;
            const mediaRoot = document.getElementById("ms-root");
            if (mediaRoot) mediaRoot.dataset.aspect = this.mediaShareSource();
            global.MediaShareOverlay?.init();
        }

        mount(config) {
            this.config = config;
            this.currentAspect = this.resolveAspect(config || {});
            this.mountMediaShare();
            this.applyConfig(config);
        }

        applyConfig(config) {
            if (!config || !config.modules) return;
            this.config = config;
            const activeConfig = { ...config, aspect: this.resolveAspect(config) };
            this.currentAspect = activeConfig.aspect;
            this.mountMediaShare();

            const elements = {
                primary: document.getElementById("app"),
                hud: document.getElementById("root"),
                chat: document.getElementById("chat-root"),
                interactionWar: document.getElementById("interaction-war-widget"),
                throwables: document.getElementById("throwables-widget"),
                mediaShare: this.mediaShareElement,
                speech: document.getElementById("speech-caption-widget")
            };
            const legacyParams = new URLSearchParams(global.location.search);
            const legacyOverrides = {
                hud: ["showHud"],
                chat: ["showChat"],
                mediaShare: ["mediaShare"]
            };

            for (const [moduleId, element] of Object.entries(elements)) {
                const moduleConfig = activeConfig.modules[moduleId];
                if (!element || !moduleConfig) continue;

                const legacyParam = legacyOverrides[moduleId]?.[0];
                const legacyDisabled = legacyParam && legacyParams.has(legacyParam) &&
                    ["0", "false", "off", "no"].includes(legacyParams.get(legacyParam).toLowerCase());
                const disabledByWidget = moduleId === "chat" && activeConfig.widgets?.showChat === false ||
                    moduleId === "hud" && activeConfig.widgets &&
                    !["showGift", "showGoal", "showBadge", "showYouTube"].some((key) => activeConfig.widgets[key]);
                const enabled = moduleConfig.enabled && !legacyDisabled && !disabledByWidget;
                element.hidden = !enabled;
                const profileEnabled = String(enabled);
                if (element.dataset.profileEnabled !== profileEnabled) {
                    element.dataset.profileEnabled = profileEnabled;
                    global.dispatchEvent(new CustomEvent("jule-overlay-module-visibility", {
                        detail: { id: moduleId, enabled }
                    }));
                }
                element.style.position = "fixed";
                element.style.inset = "auto";
                element.style.left = `${moduleConfig.x}%`;
                element.style.top = `${moduleConfig.y}%`;
                element.style.width = `${moduleConfig.width}%`;
                element.style.height = `${moduleConfig.height}%`;
                element.style.opacity = String(moduleConfig.opacity / 100);
                element.style.zIndex = String(moduleConfig.zIndex);
                this.applyFrameAppearance(element, activeConfig);
            }

            document.body.dataset.overlayTheme = activeConfig.theme || "default";
            document.body.dataset.overlayAnimation = activeConfig.animation || "normal";
            document.body.dataset.performanceMode = activeConfig.performanceMode || "normal";
            document.documentElement.dataset.overlayAspect = activeConfig.aspect;
            document.documentElement.dataset.performanceMode = activeConfig.performanceMode || "normal";
            this.syncWidgetFrames(activeConfig);
        }

        applyFrameAppearance(element, config) {
            if (element.tagName !== "IFRAME") return;
            const apply = () => {
                try {
                    const activeConfig = this.config || config;
                    const frameDocument = element.contentDocument;
                    if (!frameDocument?.documentElement || !frameDocument.head) return;
                    frameDocument.documentElement.dataset.overlayTheme = activeConfig.theme || "default";
                    frameDocument.documentElement.dataset.overlayAnimation = activeConfig.animation || "normal";
                    frameDocument.documentElement.dataset.performanceMode = activeConfig.performanceMode || "normal";
                    let style = frameDocument.getElementById("jule-unified-overlay-style");
                    if (!style) {
                        style = frameDocument.createElement("style");
                        style.id = "jule-unified-overlay-style";
                        frameDocument.head.appendChild(style);
                    }
                    style.textContent = `
                        html[data-overlay-theme="neon"] body { filter: saturate(1.3) hue-rotate(12deg); }
                        html[data-overlay-theme="minimal"] body { filter: saturate(.65); }
                        html[data-overlay-animation="reduced"] *, html[data-overlay-animation="reduced"] *::before,
                        html[data-overlay-animation="reduced"] *::after { animation-duration: .01ms !important; animation-iteration-count: 1 !important; transition-duration: .01ms !important; }
                        html[data-overlay-animation="off"] *, html[data-overlay-animation="off"] *::before,
                        html[data-overlay-animation="off"] *::after { animation: none !important; transition: none !important; }
                        html[data-performance-mode="low"] * { box-shadow: none !important; backdrop-filter: none !important; }
                        html[data-performance-mode="ultra-low"] *, html[data-performance-mode="ultra-low"] *::before,
                        html[data-performance-mode="ultra-low"] *::after {
                            animation-duration: .01ms !important; animation-iteration-count: 1 !important;
                            transition-duration: .01ms !important; box-shadow: none !important;
                            text-shadow: none !important; backdrop-filter: none !important; filter: none !important;
                        }
                    `;
                } catch (error) {
                    console.warn("[OVERLAY] Tidak dapat menerapkan tema/animasi ke layer:", error.message || error);
                }
            };
            apply();
            if (element.dataset.unifiedStyleListener !== "true") {
                element.addEventListener("load", apply);
                element.dataset.unifiedStyleListener = "true";
            }
        }

        syncWidgetFrames(config) {
            const sourceParams = new URLSearchParams(global.location.search);
            const widgets = config.widgets || {};
            const overlayConfig = { ...config, aspect: this.currentAspect };
            global.JuleOverlayConfig = overlayConfig;
            global.dispatchEvent(new CustomEvent("jule-overlay-config", { detail: overlayConfig }));

            if (document.getElementById("chat-root")?.hidden) {
                global.ChatOverlay?.destroy();
                return;
            }

            global.ChatOverlay?.init({
                aspect: this.currentAspect,
                chatWidth: sourceParams.has("chatWidth") ? Number(sourceParams.get("chatWidth")) : widgets.chatWidth,
                chatHeight: sourceParams.has("chatHeight") ? Number(sourceParams.get("chatHeight")) : widgets.chatHeight,
                chatTransparency: sourceParams.has("chatTransparency")
                    ? Number(sourceParams.get("chatTransparency"))
                    : 0,
                chatPosition: sourceParams.get("chatPosition") || widgets.chatPosition
            });
        }

        destroy() {
            global.OverlayRealtimeMetrics?.setConnectionState("media-share", false);
            global.MediaShareOverlay?.destroy();
            global.ChatOverlay?.destroy();
            this.config = null;
            this.currentAspect = null;
            this.viewportObserver?.disconnect();
            this.viewportObserver = null;
            global.removeEventListener?.("resize", this.handleViewportResize);
        }
    }

    global.OverlayLayerManager = OverlayLayerManager;
})(window);
