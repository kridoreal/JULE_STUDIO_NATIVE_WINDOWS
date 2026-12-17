(function (global) {
    const MODULES = ["primary", "hud", "chat", "interactionWar", "throwables", "mediaShare", "speech"];
    const ANIMATIONS = ["normal", "reduced", "off"];
    const PERFORMANCE_MODES = ["normal", "low", "ultra-low"];
    const CAPTION_POSITIONS = ["bottom-center", "top-center", "bottom-left", "bottom-right"];
    const CAPTION_THEMES = ["default", "anime", "cartoon", "sport"];
    const CAPTION_ANIMATIONS = ["none", "pop", "bounce", "slide", "glow"];

    function defaultConfig(layout) {
        const enabled = {
            primary: true,
            hud: true,
            chat: layout !== "minimal",
            interactionWar: layout !== "minimal",
            throwables: layout !== "minimal",
            mediaShare: layout !== "minimal"
        };
        return {
            version: 1,
            layout,
            aspect: "9:16",
            theme: layout === "minimal" ? "minimal" : "default",
            animation: "normal",
            performanceMode: "normal",
            widgets: {
                showChat: layout !== "minimal",
                showGift: true,
                showGoal: true,
                showBadge: true,
                showYouTube: true,
                chatWidth: 22,
                chatHeight: 38,
                chatPosition: "bottom-left"
            },
            captions: {
                fontFamily: "Plus Jakarta Sans",
                fontSize: 48,
                fontWeight: 700,
                textColor: "#FFFFFF",
                outlineColor: "#000000",
                backgroundColor: "#000000",
                backgroundOpacity: 55,
                position: "bottom-center",
                theme: "default",
                animation: "none",
                maxLines: 2
            },
            modules: Object.fromEntries(MODULES.map((id, index) => [
                id,
                {
                    enabled: enabled[id],
                    x: 0,
                    y: 0,
                    width: 100,
                    height: 100,
                    opacity: 100,
                    zIndex: id === "speech" ? 90 : (index + 1) * 10
                }
            ]))
        };
    }

    function isValidConfig(config) {
        if (!config || typeof config !== "object" || !config.modules || !config.widgets) return false;
        const validModules = MODULES.every((id) => {
            const module = config.modules[id];
            return module && typeof module.enabled === "boolean" &&
                Number.isInteger(module.x) && module.x >= 0 && module.x <= 100 &&
                Number.isInteger(module.y) && module.y >= 0 && module.y <= 100 &&
                Number.isInteger(module.width) && module.width >= 1 && module.width <= 100 &&
                Number.isInteger(module.height) && module.height >= 1 && module.height <= 100 &&
                Number.isInteger(module.opacity) && module.opacity >= 0 && module.opacity <= 100 &&
                Number.isInteger(module.zIndex) && module.zIndex >= 1 && module.zIndex <= 10000;
        });
        const captions = config.captions;
        const validCaptions = captions &&
            typeof captions.fontFamily === "string" &&
            captions.fontFamily.length >= 1 &&
            captions.fontFamily.length <= 80 &&
            /^[a-zA-Z0-9 ,'"-]+$/.test(captions.fontFamily) &&
            Number.isInteger(captions.fontSize) && captions.fontSize >= 16 && captions.fontSize <= 96 &&
            [400, 500, 600, 700, 800].includes(captions.fontWeight) &&
            /^#[0-9a-fA-F]{6}$/.test(captions.textColor) &&
            /^#[0-9a-fA-F]{6}$/.test(captions.outlineColor) &&
            /^#[0-9a-fA-F]{6}$/.test(captions.backgroundColor) &&
            Number.isInteger(captions.backgroundOpacity) &&
            captions.backgroundOpacity >= 0 && captions.backgroundOpacity <= 90 &&
            CAPTION_POSITIONS.includes(captions.position) &&
            (captions.theme === undefined || CAPTION_THEMES.includes(captions.theme)) &&
            (captions.animation === undefined || CAPTION_ANIMATIONS.includes(captions.animation)) &&
            Number.isInteger(captions.maxLines) && captions.maxLines >= 1 && captions.maxLines <= 3;
        return validModules &&
            validCaptions &&
            (config.animation === undefined || ANIMATIONS.includes(config.animation)) &&
            (config.performanceMode === undefined || PERFORMANCE_MODES.includes(config.performanceMode)) &&
            ["showChat", "showGift", "showGoal", "showBadge", "showYouTube"].every((key) =>
                typeof config.widgets[key] === "boolean"
            ) &&
            Number.isInteger(config.widgets.chatWidth) &&
            Number.isInteger(config.widgets.chatHeight) &&
            ["bottom-left", "bottom-right", "top-left", "top-right"].includes(config.widgets.chatPosition);
    }

    class OverlayConfigClient {
        constructor(layerManager) {
            this.layerManager = layerManager;
            this.current = null;
            this.handlePreviewMessage = this.handlePreviewMessage.bind(this);
            global.addEventListener("message", this.handlePreviewMessage);
        }

        async load() {
            const params = new URLSearchParams(global.location.search);
            const profile = params.get("profile");
            const layout = params.get("layout") || "stream";
            const query = new URLSearchParams();
            if (profile) query.set("profile", profile);
            else query.set("layout", ["gaming", "stream", "minimal"].includes(layout) ? layout : "stream");

            const response = await fetch(`/api/overlay/config?${query.toString()}`, { cache: "no-store" });
            if (!response.ok) {
                throw new Error(`Gagal memuat konfigurasi overlay: HTTP ${response.status}`);
            }
            const payload = await response.json();
            if (!isValidConfig(payload.config)) {
                throw new Error("Konfigurasi overlay yang diterima tidak valid.");
            }
            const config = this.applyUrlOverrides(payload.config, params);
            if (!isValidConfig(config)) {
                throw new Error("Override URL konfigurasi overlay tidak valid.");
            }
            this.apply(config);
            return config;
        }

        applyUrlOverrides(config, params) {
            const animation = params.get("animation");
            const performanceMode = params.get("performanceMode");
            const mediaShare = params.get("mediaShare");
            const nextConfig = {
                ...config,
                modules: {
                    ...config.modules,
                    mediaShare: { ...config.modules.mediaShare }
                }
            };

            if (animation !== null) {
                if (!ANIMATIONS.includes(animation)) {
                    throw new TypeError("Parameter animation overlay tidak didukung.");
                }
                nextConfig.animation = animation;
            }
            if (performanceMode !== null) {
                if (!PERFORMANCE_MODES.includes(performanceMode)) {
                    throw new TypeError("Parameter performanceMode overlay tidak didukung.");
                }
                nextConfig.performanceMode = performanceMode;
            }
            if (mediaShare !== null) {
                if (["1", "true", "on", "yes"].includes(mediaShare.toLowerCase())) {
                    nextConfig.modules.mediaShare.enabled = true;
                } else if (["0", "false", "off", "no"].includes(mediaShare.toLowerCase())) {
                    nextConfig.modules.mediaShare.enabled = false;
                } else {
                    throw new TypeError("Parameter mediaShare overlay harus berupa boolean.");
                }
            }

            return nextConfig;
        }

        apply(config) {
            if (!isValidConfig(config)) throw new TypeError("Konfigurasi preview overlay tidak valid.");
            this.current = config;
            this.layerManager.applyConfig(config);
        }

        handlePreviewMessage(event) {
            if (global.parent === global || event.source !== global.parent || event.origin !== global.location.origin) {
                return;
            }
            if (event.data?.type !== "jule-overlay-preview" || !isValidConfig(event.data.config)) return;
            try {
                this.apply(event.data.config);
            } catch (error) {
                console.error("[OVERLAY] Gagal menerapkan preview konfigurasi:", error);
            }
        }

        destroy() {
            global.removeEventListener("message", this.handlePreviewMessage);
            this.current = null;
        }
    }

    global.OverlayConfigClient = OverlayConfigClient;
    global.OverlayDefaultConfig = defaultConfig;
})(window);
