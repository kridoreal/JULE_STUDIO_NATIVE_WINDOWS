(function (global) {
    const SCRIPT_LOAD_TIMEOUT_MS = 8000;
    const HTML_LOAD_TIMEOUT_MS = 8000;
    const CSS_LOAD_TIMEOUT_MS = 8000;
    const MODULE_LIFECYCLE_TIMEOUT_MS = 8000;

    class OverlayModuleRouter {
        constructor(root) {
            if (!root) throw new Error("Elemen root overlay #app tidak ditemukan.");
            this.root = root;
            this.pages = new Map();
            this.currentMode = "";
            this.currentModule = null;
            this.transitionId = 0;
            this.transitionController = null;
        }

        createAbortError() {
            const error = new Error("Transisi overlay dibatalkan.");
            error.name = "AbortError";
            return error;
        }

        isTransitionActive(transitionId, signal) {
            return transitionId === this.transitionId && !signal?.aborted;
        }

        loadCSS(file, transitionId, signal) {
            if (!this.isTransitionActive(transitionId, signal)) return Promise.resolve(false);
            const resolved = global.OverlayModuleRegistry.resolveAsset(file);
            const currentLink = document.getElementById("page-style");
            if (currentLink?.href.includes(file)) return Promise.resolve(true);

            const link = document.createElement("link");
            link.rel = "stylesheet";
            link.href = resolved;

            return new Promise((resolve, reject) => {
                let timeout;
                let abortListener;
                const cleanup = () => {
                    clearTimeout(timeout);
                    link.onload = null;
                    link.onerror = null;
                    if (abortListener) signal?.removeEventListener("abort", abortListener);
                };
                const onAbort = () => {
                    cleanup();
                    link.remove();
                    resolve(false);
                };

                timeout = setTimeout(() => {
                    cleanup();
                    link.remove();
                    reject(new Error(`Timeout memuat stylesheet: ${file}`));
                }, CSS_LOAD_TIMEOUT_MS);
                abortListener = onAbort;
                if (signal?.aborted) {
                    onAbort();
                    return;
                }
                signal?.addEventListener("abort", abortListener, { once: true });

                link.onload = () => {
                    cleanup();
                    if (!this.isTransitionActive(transitionId, signal)) {
                        link.remove();
                        resolve(false);
                        return;
                    }

                    currentLink?.remove();
                    link.id = "page-style";
                    resolve(true);
                };
                link.onerror = () => {
                    cleanup();
                    link.remove();
                    reject(new Error(`Gagal memuat stylesheet: ${file}`));
                };
                document.head.insertBefore(link, currentLink || null);
            });
        }

        async loadHTML(file, signal) {
            if (signal?.aborted) throw this.createAbortError();
            const resolved = global.OverlayModuleRegistry.resolveAsset(file);
            if (this.pages.has(resolved)) return this.pages.get(resolved);

            const controller = new AbortController();
            const abort = () => controller.abort();
            signal?.addEventListener("abort", abort, { once: true });
            const timeout = setTimeout(() => controller.abort(), HTML_LOAD_TIMEOUT_MS);
            try {
                const response = await fetch(resolved, { signal: controller.signal });
                if (signal?.aborted) throw this.createAbortError();
                if (!response.ok) {
                    throw new Error(`Gagal memuat ${resolved}: HTTP ${response.status}`);
                }

                const html = await response.text();
                this.pages.set(resolved, html);
                return html;
            } finally {
                clearTimeout(timeout);
                signal?.removeEventListener("abort", abort);
            }
        }

        async loadJS(file, transitionId, signal) {
            if (!this.isTransitionActive(transitionId, signal)) return false;
            const resolved = global.OverlayModuleRegistry.resolveAsset(file);
            const oldScript = document.getElementById("page-script");
            if (oldScript) oldScript.remove();

            const script = document.createElement("script");
            script.id = "page-script";
            script.src = resolved;

            return new Promise((resolve, reject) => {
                let timeout;
                let abortListener;
                const cleanup = () => {
                    clearTimeout(timeout);
                    script.onload = null;
                    script.onerror = null;
                    if (abortListener) signal?.removeEventListener("abort", abortListener);
                };
                const onAbort = () => {
                    cleanup();
                    script.remove();
                    resolve(false);
                };

                timeout = setTimeout(() => {
                    cleanup();
                    script.remove();
                    reject(new Error(`Timeout memuat script: ${file}`));
                }, SCRIPT_LOAD_TIMEOUT_MS);
                abortListener = onAbort;
                if (signal?.aborted) {
                    onAbort();
                    return;
                }
                signal?.addEventListener("abort", abortListener, { once: true });

                script.onload = () => {
                    cleanup();
                    resolve(this.isTransitionActive(transitionId, signal));
                };
                script.onerror = () => {
                    cleanup();
                    reject(new Error(`Gagal memuat script: ${file}`));
                };
                document.body.appendChild(script);
            });
        }

        invokeModuleLifecycle(module, method, args = [], transitionSignal = null) {
            if (typeof module?.[method] !== "function") return Promise.resolve(undefined);
            const controller = new AbortController();
            let abortListener;
            let rejectAbort;
            const abortPromise = new Promise((_, reject) => {
                rejectAbort = reject;
            });
            abortListener = () => {
                controller.abort();
                rejectAbort(this.createAbortError());
            };
            if (transitionSignal?.aborted) {
                abortListener();
            } else {
                transitionSignal?.addEventListener("abort", abortListener, { once: true });
            }
            const operation = Promise.resolve().then(() => {
                if (controller.signal.aborted) throw this.createAbortError();
                return module[method](...args, controller.signal);
            });
            let timeout;
            return Promise.race([
                operation,
                abortPromise,
                new Promise((_, reject) => {
                    timeout = setTimeout(
                        () => {
                            controller.abort();
                            reject(new Error(`Timeout menjalankan ${method}() pada modul overlay.`));
                        },
                        MODULE_LIFECYCLE_TIMEOUT_MS
                    );
                })
            ]).finally(() => {
                clearTimeout(timeout);
                if (abortListener) transitionSignal?.removeEventListener("abort", abortListener);
            });
        }

        async changeMode(mode, page, transitionId, force = false, signal = null) {
            if (!this.isTransitionActive(transitionId, signal)) return false;
            if (!force && mode === this.currentMode) return true;

            this.root.classList?.add("is-transitioning");
            try {
                const previousModule = this.currentModule;
                this.currentModule = null;
                if (typeof previousModule?.pause === "function") {
                    try {
                        await this.invokeModuleLifecycle(previousModule, "pause", [], signal);
                    } catch (error) {
                        if (signal?.aborted) return false;
                        console.error(`[OVERLAY] Gagal pause modul ${this.currentMode}:`, error);
                    }
                }
                if (!this.isTransitionActive(transitionId, signal)) return false;
                if (typeof previousModule?.destroy === "function") {
                    try {
                        await this.invokeModuleLifecycle(previousModule, "destroy", [], signal);
                    } catch (error) {
                        if (signal?.aborted) return false;
                        console.error("Gagal destroy modul overlay sebelumnya:", error);
                    }
                }
                if (!this.isTransitionActive(transitionId, signal)) return false;

                const cssLoaded = await this.loadCSS(page.css, transitionId, signal);
                if (!cssLoaded || !this.isTransitionActive(transitionId, signal)) return false;
                const html = await this.loadHTML(page.html, signal);
                if (!this.isTransitionActive(transitionId, signal)) return false;
                this.root.innerHTML = html;
                const jsLoaded = await this.loadJS(page.js, transitionId, signal);
                if (!jsLoaded || !this.isTransitionActive(transitionId, signal)) return false;

                this.currentModule = global[page.global];
                if (!this.currentModule) {
                    throw new Error(`Modul overlay ${page.global} tidak ditemukan.`);
                }
                if (typeof this.currentModule.initialize === "function") {
                    await this.invokeModuleLifecycle(this.currentModule, "initialize", [], signal);
                } else if (typeof this.currentModule.init === "function") {
                    await this.invokeModuleLifecycle(this.currentModule, "init", [], signal);
                }
                if (!this.isTransitionActive(transitionId, signal)) return false;
                if (typeof this.currentModule.mount === "function") {
                    await this.invokeModuleLifecycle(this.currentModule, "mount", [this.root], signal);
                }
                if (!this.isTransitionActive(transitionId, signal)) return false;

                this.currentMode = mode;
                return true;
            } finally {
                if (transitionId === this.transitionId) {
                    this.root.classList?.remove("is-transitioning");
                }
            }
        }

        async applyState(data, externalSignal = null) {
            if (!data || typeof data !== "object") return;
            this.transitionController?.abort();
            const transitionController = new AbortController();
            this.transitionController = transitionController;
            const abortTransition = () => transitionController.abort();
            if (externalSignal?.aborted) abortTransition();
            else externalSignal?.addEventListener("abort", abortTransition, { once: true });
            const signal = transitionController.signal;
            const transitionId = ++this.transitionId;
            const resolved = global.OverlayModuleRegistry.resolve(data.mode || "dashboard", data);

            try {
                if (!resolved) {
                    console.warn(`[OVERLAY] Mode "${data.mode}" tidak dikenali; kembali ke dashboard.`);
                    const fallback = {
                        mode: "dashboard",
                        type: "idle",
                        message: "Mode overlay tidak dikenal. Menunggu aktivitas..."
                    };
                    const dashboard = global.OverlayModuleRegistry.resolve("dashboard");
                    await this.changeMode(dashboard.mode, dashboard.module, transitionId, true, signal);
                    if (!this.isTransitionActive(transitionId, signal)) return;
                    await this.invokeModuleLifecycle(this.currentModule, "update", [fallback], signal);
                    global.OverlayEventBus.emit("overlay.state", data);
                    return;
                }

                await this.changeMode(resolved.mode, resolved.module, transitionId, false, signal);
                if (!this.isTransitionActive(transitionId, signal)) return;

                if (!["labirin", "siapa", "warzone"].includes(resolved.mode)) {
                    await this.invokeModuleLifecycle(this.currentModule, "update", [data], signal);
                } else if (typeof this.currentModule?.resume === "function") {
                    await this.invokeModuleLifecycle(this.currentModule, "resume", [data], signal);
                }
                if (!this.isTransitionActive(transitionId, signal)) return;

                global.OverlayEventBus.emit("overlay.state", data);
                if (["game", "tts", "labirin", "siapa", "warzone"].includes(resolved.mode)) {
                    global.OverlayEventBus.emit("game.state", data);
                }
            } catch (error) {
                if (!this.isTransitionActive(transitionId, signal)) return;
                console.error(`[OVERLAY] Modul "${resolved.mode}" gagal; memulihkan shell ke dashboard:`, error);
                const dashboard = global.OverlayModuleRegistry.resolve("dashboard");
                await this.changeMode(dashboard.mode, dashboard.module, transitionId, true, signal);
                if (!this.isTransitionActive(transitionId, signal)) return;
                await this.invokeModuleLifecycle(this.currentModule, "update", [{
                    mode: "dashboard",
                    type: "error",
                    message: `Modul ${resolved.mode} gagal dimuat. Menunggu aktivitas berikutnya.`
                }], signal);
                global.OverlayEventBus.emit("overlay.error", {
                    mode: resolved.mode,
                    message: error?.message || String(error)
                });
            } finally {
                externalSignal?.removeEventListener("abort", abortTransition);
                if (this.transitionController === transitionController) this.transitionController = null;
            }
        }

        destroy() {
            this.transitionId++;
            this.transitionController?.abort();
            this.transitionController = null;
            const currentModule = this.currentModule;
            this.currentModule = null;
            const mode = this.currentMode;
            this.currentMode = "";
            Promise.resolve().then(async () => {
                try {
                    await this.invokeModuleLifecycle(currentModule, "pause");
                } catch (error) {
                    console.error(`[OVERLAY] Gagal pause modul ${mode}:`, error);
                }
                try {
                    await this.invokeModuleLifecycle(currentModule, "destroy");
                } catch (error) {
                    console.error(`[OVERLAY] Gagal destroy modul ${mode}:`, error);
                }
            }).catch((error) => console.error(`[OVERLAY] Cleanup modul ${mode} gagal:`, error));
        }
    }

    global.OverlayModuleRouter = OverlayModuleRouter;
})(window);
