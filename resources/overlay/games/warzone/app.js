(function () {
    "use strict";

    const root = document.getElementById("warzone");
    const mission = document.getElementById("mission-content");
    const statusChip = document.getElementById("status-chip");
    const statusLabel = statusChip.querySelector("span");
    const missionKicker = document.getElementById("mission-kicker");
    const missionFooter = document.getElementById("mission-footer-text");
    const totalCount = document.getElementById("total-count");
    const survivorCount = document.getElementById("survivor-count");
    const phaseCount = document.getElementById("phase-count");
    const duration = document.getElementById("duration");
    const rosterCount = document.getElementById("roster-count");
    const survivorList = document.getElementById("survivor-list");
    const survivorOverflow = document.getElementById("survivor-overflow");
    const killFeed = document.getElementById("kill-feed");
    const eliminatedList = document.getElementById("eliminated-list");
    const eliminatedCount = document.getElementById("eliminated-count");
    const championHistory = document.getElementById("champion-history");
    const connectionState = document.getElementById("connection-state");
    let removeRealtimeListener = null;
    let initialized = false;
    let lastSequence = -1;
    let missionSignature = "";
    let survivorSignature = "";
    let feedSignature = "";
    let eliminatedSignature = "";
    let championSignature = "";

    function escapeHTML(value) {
        return String(value == null ? "" : value)
            .replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;")
            .replace(/"/g, "&quot;").replace(/'/g, "&#039;");
    }

    function safeColor(value) {
        return /^#[0-9a-f]{6}$/i.test(String(value || "")) ? value : "#53e0a0";
    }

    function formatTime(seconds) {
        const total = Math.max(0, Number(seconds) || 0);
        return `${String(Math.floor(total / 60)).padStart(2, "0")}:${String(total % 60).padStart(2, "0")}`;
    }

    function renderMission(state) {
        const status = state.status;
        const phase = state.phase || {};
        const winner = state.winner || {};
        const missionKey = JSON.stringify({
            status,
            phaseNumber: state.phaseNumber,
            phaseTitle: phase.title,
            phaseNarrative: phase.narrative,
            phaseResult: phase.result,
            phaseEliminated: phase.eliminated,
            phaseSurvivors: phase.survivors,
            totalPlayers: status === "deploying" ? state.totalPlayers : null,
            survivorCount: status === "battle" ? state.survivorCount : null,
            eliminatedCount: status === "battle" ? state.eliminatedCount : null,
            winner: status === "champion" ? winner : null
        });
        if (missionKey === missionSignature) {
            const countdown = mission.querySelector(".countdown-value");
            if (countdown) {
                countdown.textContent = Math.max(0, status === "lobby" ? state.lobbyCountdown : state.countdown);
            }
            const resultCountdown = mission.querySelector(".result-countdown");
            if (resultCountdown) resultCountdown.textContent = Math.max(0, state.countdown);
            const lobbyMeter = mission.querySelector(".lobby-meter span");
            if (lobbyMeter) {
                const lobbyDuration = Math.max(1, Number(state.lobbyDuration) || 60);
                const progress = Math.max(0, Math.min(100, ((lobbyDuration - state.lobbyCountdown) / lobbyDuration) * 100));
                lobbyMeter.style.width = `${progress}%`;
            }
            return;
        }
        missionSignature = missionKey;

        if (status === "lobby") {
            const lobbyDuration = Math.max(1, Number(state.lobbyDuration) || 60);
            const progress = Math.max(0, Math.min(100, ((lobbyDuration - state.lobbyCountdown) / lobbyDuration) * 100));
            missionKicker.textContent = "WARZONE ANNOUNCEMENT // WAITING FOR SOLDIERS";
            missionFooter.textContent = "LOBBY OPEN // TYPE !JOIN";
            mission.innerHTML = `
                <div class="radar" aria-hidden="true"><div class="radar-sweep"></div><span></span></div>
                <p class="eyebrow red-text">WAITING FOR SOLDIERS</p>
                <h2 class="mission-title">JULE <span>WARZONE</span></h2>
                <div class="countdown"><span class="countdown-value">${Math.max(0, state.lobbyCountdown)}</span><small class="eyebrow"> SEC</small></div>
                <p class="lobby-instruction">Prajurit, ketik <b>!join</b> di live chat untuk deploy.</p>
                <div class="lobby-meter"><span style="width:${progress}%"></span></div>`;
            return;
        }

        if (status === "deploying") {
            missionKicker.textContent = "LOBBY CLOSED // DEPLOYMENT IN PROGRESS";
            missionFooter.textContent = "DEPLOYING SOLDIERS...";
            mission.innerHTML = `
                <div class="radar" aria-hidden="true"><div class="radar-sweep"></div><span></span></div>
                <p class="eyebrow red-text">LOBBY CLOSED</p>
                <h2 class="deploy-title">DEPLOYING<br>SOLDIERS...</h2>
                <div class="countdown"><span class="countdown-value">${Math.max(0, state.countdown)}</span></div>
                <p class="mission-copy">${state.totalPlayers} prajurit masuk ke zona tempur.</p>`;
            return;
        }

        if (status === "battle") {
            missionKicker.textContent = `PHASE ${String(state.phaseNumber).padStart(2, "0")} // COMBAT ACTIVE`;
            missionFooter.textContent = "WARZONE HAS BEGUN!";
            mission.innerHTML = `
                <div class="radar" aria-hidden="true"><div class="radar-sweep"></div><span></span></div>
                <p class="phase-label">PHASE ${String(state.phaseNumber).padStart(2, "0")} // COMBAT ACTIVE</p>
                <h2 class="mission-title">${escapeHTML(phase.title || "BATTLE ACTIVE")}</h2>
                <p class="phase-copy">${escapeHTML(phase.narrative || "Pertempuran sedang berlangsung.")}</p>
                <div class="countdown"><span class="countdown-value">${Math.max(0, state.countdown)}</span><small class="eyebrow"> SEC</small></div>
                <p class="phase-result">${state.survivorCount} SURVIVOR // ${state.eliminatedCount} ELIMINATED</p>`;
            return;
        }

        if (status === "resolving") {
            missionKicker.textContent = `AFTER ACTION REPORT // PHASE ${String(state.phaseNumber).padStart(2, "0")}`;
            missionFooter.textContent = "CASUALTY REPORT";
            mission.innerHTML = `
                <p class="eyebrow red-text">PHASE COMPLETE</p>
                <h2 class="resolve-title">${escapeHTML(phase.title || "BATTLE RESULT")}</h2>
                <p class="phase-copy">${escapeHTML(phase.result || "Hasil pertempuran diperbarui.")}</p>
                <p class="phase-result">FASE BERIKUTNYA DIMULAI DALAM <span class="result-countdown">${Math.max(0, state.countdown)}</span> DETIK</p>`;
            return;
        }

        if (status === "champion_countdown") {
            missionKicker.textContent = "WARZONE HAS ENDED";
            missionFooter.textContent = "THE LAST SURVIVOR IS...";
            mission.innerHTML = `
                <div class="champion-view">
                    <div class="champion-crown">◇</div>
                    <p class="eyebrow">WARZONE HAS ENDED</p>
                    <h2 class="champion-title">THE LAST<br>SURVIVOR IS...</h2>
                    <div class="countdown"><span class="countdown-value">${Math.max(0, state.countdown)}</span></div>
                </div>`;
            return;
        }

        if (status === "champion" && state.winner) {
            const winner = state.winner;
            missionKicker.textContent = "WARZONE HAS ENDED // CHAMPION CONFIRMED";
            missionFooter.textContent = "ONE ARENA. ONE CHAMPION.";
            mission.dataset.screen = "champion";
            mission.innerHTML = `
                <div class="champion-view">
                    <div class="champion-crown">♛</div>
                    <p class="eyebrow">THE LAST SURVIVOR</p>
                    <h2 class="champion-title">WARZONE<br>CHAMPION</h2>
                    <p class="champion-name">${escapeHTML(winner.username)}</p>
                    <p class="champion-meta">${escapeHTML(winner.character.className)} // ${escapeHTML(winner.character.callsign)}</p>
                    <p class="champion-meta">${winner.kills} ELIMINATIONS // ${formatTime(state.durationSeconds)} SURVIVED</p>
                </div>`;
            return;
        }

        mission.dataset.screen = "";
        missionKicker.textContent = "BATTLE ROYALE // LIVE CHAT";
        missionFooter.textContent = status === "cancelled" ? "DEPLOYMENT CANCELLED" : "WAITING FOR DEPLOYMENT";
        if (status === "cancelled") {
            mission.innerHTML = `<div class="cancelled-view"><p class="eyebrow red-text">DEPLOYMENT CANCELLED</p><h2 class="deploy-title">NOT ENOUGH<br>SOLDIERS</h2><p class="mission-copy">Lobby membutuhkan minimal dua prajurit.</p></div>`;
        } else {
            mission.innerHTML = `<div class="radar" aria-hidden="true"><div class="radar-sweep"></div><span></span></div><p class="eyebrow red-text">AWAITING HOST COMMAND</p><h2>THE LAST<br><span>SURVIVOR</span></h2><p class="mission-copy">Streamer: ketik <b>!warzone</b><br>Penonton: ketik <b>!join</b> saat lobby dibuka.</p>`;
        }
    }

    function render(state) {
        root.dataset.status = state.status || "idle";
        statusChip.dataset.state = state.status || "idle";
        const labels = {
            idle: "STANDBY", lobby: "WAITING", deploying: "DEPLOYING",
            battle: "COMBAT", resolving: "REPORT", champion_countdown: "FINAL",
            champion: "CHAMPION", cancelled: "CANCELLED"
        };
        statusLabel.textContent = labels[state.status] || String(state.status || "STANDBY").toUpperCase();
        totalCount.textContent = state.totalPlayers || 0;
        survivorCount.textContent = state.survivorCount || 0;
        phaseCount.textContent = String(state.phaseNumber || 0).padStart(2, "0");
        duration.textContent = formatTime(state.durationSeconds);
        rosterCount.textContent = state.survivorCount || 0;
        eliminatedCount.textContent = state.eliminatedCount || 0;
        renderMission(state);

        const survivors = Array.isArray(state.survivors) ? state.survivors : [];
        const nextSurvivorSignature = JSON.stringify(survivors);
        if (nextSurvivorSignature !== survivorSignature) {
            survivorSignature = nextSurvivorSignature;
            survivorList.innerHTML = survivors.length
                ? survivors.map(player => `
                <article class="soldier-card" style="--soldier-color:${safeColor(player.character && player.character.color)}">
                    <span class="soldier-class">${escapeHTML(player.character && player.character.className)}</span>
                    <div class="soldier-name">${escapeHTML(player.username)}</div>
                    <div class="soldier-call">${escapeHTML(player.character && player.character.callsign)} // ${player.kills || 0} ELIM</div>
                </article>`).join("")
                : '<div class="empty-state">Prajurit akan tampil di sini setelah bergabung.</div>';
        }
        survivorOverflow.textContent = state.moreSurvivors ? `+ ${state.moreSurvivors} survivor lainnya` : "";

        const feed = Array.isArray(state.killFeed) ? state.killFeed : [];
        const nextFeedSignature = JSON.stringify(feed);
        if (nextFeedSignature !== feedSignature) {
            feedSignature = nextFeedSignature;
            killFeed.innerHTML = feed.length
                ? feed.map(event => `
                <div class="feed-row">
                    <span class="feed-icon">×</span>
                    <div class="feed-main">
                        <strong>${escapeHTML(event.username)} <span aria-hidden="true">—</span> ELIMINATED</strong>
                        <span>${escapeHTML(event.cause)}${event.attacker ? ` // oleh ${escapeHTML(event.attacker)}` : ""}</span>
                    </div>
                </div>`).join("")
                : '<div class="empty-state">Belum ada eliminasi. Bersiaplah.</div>';
        }

        const eliminated = Array.isArray(state.eliminations) ? state.eliminations : [];
        const nextEliminatedSignature = JSON.stringify(eliminated);
        if (nextEliminatedSignature !== eliminatedSignature) {
            eliminatedSignature = nextEliminatedSignature;
            eliminatedList.innerHTML = eliminated.length
                ? eliminated.map(player => `
                <div class="fallen-row">
                    <strong>${escapeHTML(player.username)} <span>(${escapeHTML(player.character)})</span></strong>
                    <span>${escapeHTML(player.cause)}</span>
                </div>`).join("")
                : '<div class="empty-state">Riwayat eliminasi akan tercatat di sini.</div>';
        }

        const champions = Array.isArray(state.recentWinners) ? state.recentWinners : [];
        const nextChampionSignature = JSON.stringify(champions);
        if (nextChampionSignature !== championSignature) {
            championSignature = nextChampionSignature;
            championHistory.innerHTML = champions.length
                ? champions.map(champion => `
                <div class="champion-row">
                    <strong>${escapeHTML(champion.username)}</strong>
                    <span>${escapeHTML(champion.className)} // ${champion.kills} ELIM</span>
                </div>`).join("")
                : '<div class="empty-state">Champion Warzone berikutnya bisa jadi kamu.</div>';
        }
    }

    function applyState(state) {
        if (!state || state.game !== "warzone") return;
        connectionState.textContent = "ARENA LINK ACTIVE";
        connectionState.classList.remove("offline");
        if (state.stateSequence !== lastSequence) {
            lastSequence = state.stateSequence;
            render(state);
        }
    }

    window.WarzoneOverlay = {
        init() {
            if (initialized) return;
            initialized = true;
            if (window.OverlayRealtime) {
                removeRealtimeListener = window.OverlayRealtime.subscribe("game.state", applyState);
            }
        },
        update: applyState,
        destroy() {
            if (removeRealtimeListener) removeRealtimeListener();
            removeRealtimeListener = null;
            initialized = false;
        }
    };

    window.WarzoneOverlay.init();
})();
