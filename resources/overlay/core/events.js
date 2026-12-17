(function (global) {
    const listeners = new Map();

    const eventBus = {
        subscribe(eventName, listener) {
            if (typeof listener !== "function") {
                throw new TypeError("Overlay event listener harus berupa fungsi.");
            }

            if (!listeners.has(eventName)) listeners.set(eventName, new Set());
            const eventListeners = listeners.get(eventName);
            eventListeners.add(listener);

            return () => {
                eventListeners.delete(listener);
                if (eventListeners.size === 0) listeners.delete(eventName);
            };
        },

        emit(eventName, data) {
            for (const listener of listeners.get(eventName) || []) {
                try {
                    listener(data);
                } catch (error) {
                    console.error(`[OVERLAY] ${eventName} listener failed:`, error);
                }
            }
        }
    };

    global.OverlayEventBus = eventBus;
    const realtimeConnections = new Map();
    global.OverlayRealtimeMetrics = {
        setConnectionState(name, connected) {
            if (connected) realtimeConnections.set(name, true);
            else realtimeConnections.delete(name);
        },
        getSnapshot() {
            return {
                openWebSocketConnections: realtimeConnections.size,
                connections: Array.from(realtimeConnections.keys())
            };
        }
    };
    global.OverlayRealtime = {
        subscribe: eventBus.subscribe,
        isConnected() {
            return Boolean(global.OverlayStateClient?.isConnected());
        }
    };
})(window);
