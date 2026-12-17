(function (global) {
    const root = document.getElementById("root");
    if (!root) throw new Error("Mount point HUD #root tidak ditemukan.");

    function publishConfig() {
        const config = global.OverlayRuntime?.layers?.config;
        if (!config) return;
        global.dispatchEvent(new CustomEvent("jule-overlay-config", {
            detail: {
                ...config,
                aspect: document.documentElement.dataset.overlayAspect || config.aspect
            }
        }));
    }

    async function loadClientApp() {
        if (global.OverlayRuntime?.configReady) {
            await Promise.race([
                global.OverlayRuntime.configReady,
                new Promise((resolve) => global.setTimeout(resolve, 2000))
            ]);
        }
        if (root.hidden) return;
        const response = await fetch("/", { cache: "no-store" });
        if (!response.ok) throw new Error(`Gagal memuat shell HUD (HTTP ${response.status}).`);

        const page = new DOMParser().parseFromString(await response.text(), "text/html");
        const appStyles = Array.from(page.querySelectorAll('link[rel="stylesheet"]'))
            .map((link) => link.getAttribute("href"))
            .filter(Boolean);
        const appScripts = Array.from(page.querySelectorAll('script[type="module"][src]'))
            .map((script) => script.getAttribute("src"))
            .filter((src) => src && !new URL(src, global.location.origin).pathname.startsWith("/@vite/"));
        if (appScripts.length !== 1) {
            throw new Error("Entry point aplikasi HUD tidak ditemukan atau tidak unik.");
        }

        for (const href of appStyles) {
            const url = new URL(href, global.location.origin);
            if (url.origin !== global.location.origin) continue;
            if (document.querySelector(`link[rel="stylesheet"][href="${url.pathname}${url.search}"]`)) continue;
            const link = document.createElement("link");
            link.rel = "stylesheet";
            link.href = `${url.pathname}${url.search}`;
            document.head.appendChild(link);
        }

        const scriptUrl = new URL(appScripts[0], global.location.origin);
        if (scriptUrl.origin !== global.location.origin) {
            throw new Error("Entry point aplikasi HUD harus berasal dari origin yang sama.");
        }
        const script = document.createElement("script");
        script.type = "module";
        script.src = `${scriptUrl.pathname}${scriptUrl.search}`;
        script.addEventListener("load", () => global.setTimeout(publishConfig, 0), { once: true });
        script.addEventListener("error", () => {
            root.textContent = "Gagal memuat HUD overlay.";
            root.setAttribute("role", "alert");
            console.error("[OVERLAY] Entry point HUD gagal dimuat.");
        }, { once: true });
        document.body.appendChild(script);
    }

    loadClientApp().catch((error) => {
        root.textContent = "Gagal memuat HUD overlay.";
        root.setAttribute("role", "alert");
        console.error("[OVERLAY] Aplikasi HUD tidak dapat dimuat:", error);
    });
})(window);
