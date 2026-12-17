(function (global) {
    const DEFAULT_POLL_INTERVAL_MS = 1500;
    const CONNECTED_STATE_SYNC_INTERVAL_MS = 5000;
    const STATE_APPLY_TIMEOUT_MS = 10000;
    const MAX_RECONNECT_ATTEMPTS = 8;
    const MAX_RECONNECT_DELAY_MS = 30000;
    const SOCKET_STABLE_INTERVAL_MS = 30000;

    class OverlayStateClient {
        constructor(onState) {
            if (typeof onState !== "function") {
                throw new TypeError("OverlayStateClient memerlukan handler state.");
            }

            this.onState = onState;
            this.consecutiveFailures = 0;
            this.socket = null;
            this.eventSource = null;
            this.reconnectTimer = null;
            this.pollingTimer = null;
            this.activeStateController = null;
            this.stateQueue = Promise.resolve();
            this.lastHash = "";
            this.activeHash = "";
            this.pendingState = null;
            this.isDrainingStateQueue = false;
            this.coalescedStateCount = 0;
            this.totalCoalescedStates = 0;
            this.lastAppliedAt = null;
            this.lastApplyError = null;
            this.lastSequence = 0;
            this.reconnectAttempts = 0;
            this.reconnectExhausted = false;
            this.stableTimer = null;
            this.started = false;
            this.stopped = false;
            global.OverlayStateClient = this;
        }

        isConnected() {
            return Boolean(
                global.WebSocket &&
                this.socket &&
                this.socket.readyState === global.WebSocket.OPEN
            );
        }

        queueState(data, sequence = 0) {
            if (this.stopped || !data || typeof data !== "object") return this.stateQueue;
            if (Number.isSafeInteger(sequence) && sequence > 0) {
                if (sequence <= this.lastSequence) return this.stateQueue;
                this.lastSequence = sequence;
            }

            const hash = JSON.stringify(data);
            if (hash === this.lastHash || hash === this.activeHash || hash === this.pendingState?.hash) {
                return this.stateQueue;
            }
            if (this.pendingState) {
                this.coalescedStateCount++;
                this.totalCoalescedStates++;
            }
            this.pendingState = { data, hash };
            if (!this.isDrainingStateQueue) {
                this.isDrainingStateQueue = true;
                this.stateQueue = this.drainStateQueue();
            }
            return this.stateQueue;
        }

        async drainStateQueue() {
            while (this.pendingState && !this.stopped) {
                const next = this.pendingState;
                this.pendingState = null;
                this.activeHash = next.hash;

                if (this.coalescedStateCount > 0) {
                    console.warn(`[OVERLAY] ${this.coalescedStateCount} state snapshot tertunda digabung; state terbaru tetap diproses.`);
                    this.coalescedStateCount = 0;
                }

                let timeoutId;
                const controller = new AbortController();
                this.activeStateController = controller;
                try {
                    await Promise.race([
                        Promise.resolve().then(() => this.onState(next.data, controller.signal)),
                        new Promise((_, reject) => {
                            timeoutId = setTimeout(() => {
                                controller.abort();
                                reject(new Error("Timeout menerapkan state overlay."));
                            }, STATE_APPLY_TIMEOUT_MS);
                        })
                    ]);
                    this.lastHash = next.hash;
                    this.lastAppliedAt = Date.now();
                    this.lastApplyError = null;
                } catch (error) {
                    this.lastApplyError = error?.message || String(error);
                    console.warn("⚠️ [OVERLAY] Gagal menerapkan state:", this.lastApplyError);
                } finally {
                    clearTimeout(timeoutId);
                    if (this.activeStateController === controller) this.activeStateController = null;
                    this.activeHash = "";
                }
            }
            this.isDrainingStateQueue = false;
        }

        getMetrics() {
            return {
                connected: this.isConnected(),
                sseConnected: Boolean(
                    global.EventSource &&
                    this.eventSource &&
                    this.eventSource.readyState === global.EventSource.OPEN
                ),
                queuedStates: (this.isDrainingStateQueue ? 1 : 0) + (this.pendingState ? 1 : 0),
                coalescedStates: this.totalCoalescedStates,
                reconnectAttempts: this.reconnectAttempts,
                reconnectExhausted: this.reconnectExhausted,
                lastAppliedAt: this.lastAppliedAt,
                lastApplyError: this.lastApplyError
            };
        }

        async fetchState() {
            const controller = new AbortController();
            const timeoutId = setTimeout(() => controller.abort(), 10000);

            try {
                const response = await fetch(`/state/overlay.json?ts=${Date.now()}`, {
                    signal: controller.signal,
                    cache: "no-store"
                });

                if (!response.ok) {
                    this.consecutiveFailures++;
                    return;
                }

                const contentType = response.headers?.get?.("content-type") || "";
                if (
                    contentType &&
                    !contentType.includes("application/json") &&
                    !contentType.includes("text/plain")
                ) return;

                const text = (await response.text() || "").trim();
                if (!text || text.startsWith("<")) return;

                let state;
                try {
                    state = JSON.parse(text);
                } catch (_) {
                    return;
                }

                this.consecutiveFailures = 0;
                await this.queueState(state);
            } catch (error) {
                this.consecutiveFailures++;

                if (
                    error?.name === "AbortError" ||
                    error instanceof TypeError ||
                    /failed to fetch|networkerror|load failed|network request failed/i.test(error?.message || "")
                ) return;

                console.warn("⚠️ [OVERLAY] fetch state gagal:", error.message || error);
            } finally {
                clearTimeout(timeoutId);
            }
        }

        async poll() {
            if (this.stopped) return;
            try {
                await this.fetchState();
            } catch (error) {
                this.consecutiveFailures++;
                console.warn("⚠️ [OVERLAY] polling state gagal:", error?.message || error);
            }
            if (this.stopped) return;

            const delay = this.isConnected()
                ? CONNECTED_STATE_SYNC_INTERVAL_MS
                : this.consecutiveFailures > 0
                    ? Math.min(5000, DEFAULT_POLL_INTERVAL_MS + this.consecutiveFailures * 400)
                    : DEFAULT_POLL_INTERVAL_MS;

            this.pollingTimer = setTimeout(() => {
                this.pollingTimer = null;
                this.poll();
            }, delay);
        }

        startSseFallback() {
            if (this.stopped || this.eventSource || typeof global.EventSource !== "function") return;
            try {
                this.eventSource = new global.EventSource("/api/realtime/monitor?topics=overlay,speech");
                const applyOverlay = (event) => {
                    try {
                        const packet = JSON.parse(event.data);
                        const state = packet.event === "monitor.snapshot"
                            ? packet.data?.overlay
                            : packet.data;
                        if (state) this.queueState(state, packet.seq);
                    } catch (error) {
                        console.warn("⚠️ [OVERLAY] Pesan SSE tidak valid:", error.message || error);
                    }
                };
                const applySpeech = (event) => {
                    try {
                        const packet = JSON.parse(event.data);
                        const eventName = packet.data?.event;
                        if (typeof eventName === "string" && eventName.startsWith("speech.")) {
                            global.OverlayEventBus?.emit(eventName, packet.data.data);
                        }
                    } catch (error) {
                        console.warn("⚠️ [OVERLAY] Pesan SSE caption tidak valid:", error.message || error);
                    }
                };
                this.eventSource.addEventListener("monitor.snapshot", applyOverlay);
                this.eventSource.addEventListener("monitor.overlay", applyOverlay);
                this.eventSource.addEventListener("monitor.speech", applySpeech);
            } catch (error) {
                this.eventSource = null;
                console.warn("⚠️ [OVERLAY] SSE realtime gagal dibuat:", error.message || error);
            }
        }

        stopSseFallback() {
            if (!this.eventSource) return;
            this.eventSource.close();
            this.eventSource = null;
        }

        scheduleReconnect() {
            if (this.stopped || this.reconnectTimer) return;
            if (this.reconnectAttempts >= MAX_RECONNECT_ATTEMPTS) {
                if (!this.reconnectExhausted) {
                    this.reconnectExhausted = true;
                    console.error("[OVERLAY] Batas reconnect WebSocket tercapai; state realtime dilanjutkan melalui SSE.");
                }
                return;
            }
            this.reconnectAttempts++;
            const delay = Math.min(MAX_RECONNECT_DELAY_MS, 1000 * (2 ** (this.reconnectAttempts - 1)));
            this.reconnectTimer = setTimeout(() => {
                this.reconnectTimer = null;
                this.connect();
            }, delay);
        }

        connect() {
            const WebSocketClass = global.WebSocket;
            if (
                this.stopped ||
                this.isConnected() ||
                (WebSocketClass && this.socket && this.socket.readyState === WebSocketClass.CONNECTING)
            ) return;

            if (typeof WebSocketClass !== "function") {
                this.startSseFallback();
                this.scheduleReconnect();
                return;
            }

            try {
                const protocol = global.location.protocol === "https:" ? "wss:" : "ws:";
                this.socket = new global.WebSocket(`${protocol}//${global.location.host}/api/realtime`, "jule.v1");

                this.socket.addEventListener("open", () => {
                    global.OverlayRealtimeMetrics?.setConnectionState("overlay-state", true);
                    this.stopSseFallback();
                    this.lastSequence = 0;
                    clearTimeout(this.stableTimer);
                    this.stableTimer = setTimeout(() => {
                        this.reconnectAttempts = 0;
                        this.reconnectExhausted = false;
                        this.stableTimer = null;
                    }, SOCKET_STABLE_INTERVAL_MS);
                });
                this.socket.addEventListener("message", (event) => {
                    try {
                        const packet = JSON.parse(event.data);
                        if (packet.type === "snapshot" && packet.data?.overlay) {
                            this.queueState(packet.data.overlay, packet.seq);
                        } else if (packet.type === "event" && packet.event === "overlay.state") {
                            this.queueState(packet.data, packet.seq);
                        } else if (
                            packet.type === "event" &&
                            typeof packet.event === "string" &&
                            packet.event.startsWith("speech.")
                        ) {
                            global.OverlayEventBus?.emit(packet.event, packet.data);
                        }
                    } catch (error) {
                        console.warn("⚠️ [OVERLAY] Pesan WebSocket tidak valid:", error.message || error);
                    }
                });
                this.socket.addEventListener("close", () => {
                    global.OverlayRealtimeMetrics?.setConnectionState("overlay-state", false);
                    clearTimeout(this.stableTimer);
                    this.stableTimer = null;
                    this.socket = null;
                    this.startSseFallback();
                    this.scheduleReconnect();
                });
                this.socket.addEventListener("error", () => this.socket?.close());
            } catch (error) {
                this.socket = null;
                console.warn("⚠️ [OVERLAY] WebSocket gagal dibuat:", error.message || error);
                this.startSseFallback();
                this.scheduleReconnect();
            }
        }

        start() {
            if (this.started) return;
            this.started = true;
            this.stopped = false;
            this.reconnectAttempts = 0;
            this.reconnectExhausted = false;
            this.connect();
            this.poll();
        }

        stop() {
            this.stopped = true;
            this.started = false;
            this.activeStateController?.abort();
            this.activeStateController = null;
            clearTimeout(this.pollingTimer);
            clearTimeout(this.reconnectTimer);
            clearTimeout(this.stableTimer);
            this.pollingTimer = null;
            this.reconnectTimer = null;
            this.stableTimer = null;
            this.pendingState = null;

            if (this.socket) {
                this.socket.onclose = null;
                this.socket.close();
                this.socket = null;
            }
            this.stopSseFallback();
            global.OverlayRealtimeMetrics?.setConnectionState("overlay-state", false);
        }
    }

    global.OverlayStateClient = null;
    global.OverlayStateClientClass = OverlayStateClient;
})(window);
