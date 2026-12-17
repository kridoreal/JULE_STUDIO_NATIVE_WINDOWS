(function (global) {
    if (
        !global.OverlayModuleRouter ||
        !global.OverlayStateClientClass ||
        !global.OverlayLayerManager ||
        !global.OverlayConfigClient ||
        !global.OverlayEventBus
    ) {
        throw new Error("Overlay core belum dimuat lengkap.");
    }

    const root = document.getElementById("app");
    const router = new global.OverlayModuleRouter(root);
    const layers = new global.OverlayLayerManager();
    const configClient = new global.OverlayConfigClient(layers);
    const stateClient = new global.OverlayStateClientClass((state) => router.applyState(state));

    function createPerformanceMonitor(params) {
        if (params.get("monitor") !== "performance") return null;

        const panel = document.createElement("pre");
        panel.setAttribute("aria-label", "Overlay performance monitor");
        panel.style.cssText = [
            "position:fixed",
            "top:8px",
            "left:8px",
            "z-index:2147483647",
            "margin:0",
            "padding:8px 10px",
            "max-width:min(96vw, 680px)",
            "overflow:hidden",
            "border-radius:6px",
            "background:rgba(8,12,20,.82)",
            "color:#d1fae5",
            "font:11px/1.45 Consolas,monospace",
            "pointer-events:none",
            "white-space:pre-wrap"
        ].join(";");
        document.body.appendChild(panel);

        let frameId = null;
        let sampleStartedAt = 0;
        let frames = 0;
        const layerIds = ["app", "root", "chat-root", "interaction-war-widget", "throwables-widget", "media-share-overlay"];

        function sample(now) {
            frameId = null;
            if (document.hidden) return;
            frames += 1;
            const elapsed = now - sampleStartedAt;
            if (elapsed >= 1000) {
                const runtimeMetrics = stateClient.getMetrics();
                const realtimeMetrics = global.OverlayRealtimeMetrics?.getSnapshot();
                const memory = global.performance?.memory?.usedJSHeapSize;
                const activeLayers = layerIds.filter((id) => {
                    const element = document.getElementById(id);
                    return element && !element.hidden;
                });
                panel.textContent = [
                    `FPS: ${Math.round((frames * 1000) / elapsed)} | DOM: ${document.querySelectorAll("*").length}`,
                    `WebSocket terbuka: ${realtimeMetrics?.openWebSocketConnections ?? "n/a"} | Queue state: ${runtimeMetrics.queuedStates}`,
                    `Throwables aktif: ${global.JuleThrowablesRuntime?.activeAnimations ?? 0} | Heap shell: ${Number.isFinite(memory) ? `${(memory / 1048576).toFixed(1)} MB` : "tidak tersedia"}`,
                    `Layer aktif: ${activeLayers.join(", ") || "tidak ada"}`
                ].join("\n");
                sampleStartedAt = now;
                frames = 0;
            }
            frameId = global.requestAnimationFrame(sample);
        }

        function start() {
            if (frameId !== null || document.hidden) return;
            sampleStartedAt = global.performance.now();
            frames = 0;
            frameId = global.requestAnimationFrame(sample);
        }

        function stop() {
            if (frameId !== null) global.cancelAnimationFrame(frameId);
            frameId = null;
        }

        const onVisibilityChange = () => document.hidden ? stop() : start();
        document.addEventListener("visibilitychange", onVisibilityChange);
        start();
        return {
            destroy() {
                stop();
                document.removeEventListener("visibilitychange", onVisibilityChange);
                panel.remove();
            }
        };
    }

    global.OverlayRuntime = {
        router,
        stateClient,
        layers,
        configClient,
        performanceMonitor: null,
        start() {
            const params = new URLSearchParams(global.location.search);
            const requestedLayout = params.get("layout");
            const fallbackLayout = ["gaming", "stream", "minimal"].includes(requestedLayout)
                ? requestedLayout
                : "stream";
            this.performanceMonitor = createPerformanceMonitor(params);
            layers.mount(global.OverlayDefaultConfig(fallbackLayout));
            stateClient.start();
            this.configReady = configClient.load().catch((error) => {
                console.error("[OVERLAY] Konfigurasi tersimpan tidak dapat dimuat; memakai tampilan kompatibel:", error);
            });
        },
        destroy() {
            stateClient.stop();
            router.destroy();
            layers.destroy();
            configClient.destroy();
            this.performanceMonitor?.destroy();
            this.performanceMonitor = null;
        }
    };

    global.OverlayRuntime.start();
    global.addEventListener("pagehide", () => global.OverlayRuntime.destroy(), { once: true });

    console.info("🚀 Overlay runtime modular siap.");
})(window);
