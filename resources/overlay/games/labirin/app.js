// overlay/labirin/app.js
// Client-side controller and Canvas renderer for LABIRIN Live Overlay (1080x1920)

(function () {
    "use strict";

    console.log("🎮 LABIRIN Overlay Initializing...");

    // DOM Elements
    const mazeCanvas = document.getElementById("maze-canvas");
    const fxCanvas = document.getElementById("fx-canvas");
    const overlayRoot = document.getElementById("labirin-overlay");
    const mazeCtx = mazeCanvas ? mazeCanvas.getContext("2d") : null;
    const fxCtx = fxCanvas ? fxCanvas.getContext("2d") : null;

    function resizeOverlay() {
        if (!overlayRoot) return;
        if (window.matchMedia("(orientation: landscape)").matches) {
            overlayRoot.style.position = "";
            overlayRoot.style.left = "";
            overlayRoot.style.top = "";
            overlayRoot.style.transform = "";
            return;
        }

        const scale = Math.min(window.innerWidth / 1080, window.innerHeight / 1920);
        overlayRoot.style.position = "fixed";
        overlayRoot.style.left = "50%";
        overlayRoot.style.top = "50%";
        overlayRoot.style.transformOrigin = "center center";
        overlayRoot.style.transform = `translate(-50%, -50%) scale(${scale})`;
    }

    function resizeFxCanvas() {
        if (!fxCanvas) return;
        const isLandscape = window.matchMedia("(orientation: landscape)").matches;
        fxCanvas.width = isLandscape ? Math.max(1, window.innerWidth) : 1080;
        fxCanvas.height = isLandscape ? Math.max(1, window.innerHeight) : 1920;
        resizeOverlay();
    }

    resizeFxCanvas();
    window.addEventListener("resize", resizeFxCanvas);

    const statusBadge = document.getElementById("status-badge");
    const statPlayers = document.getElementById("stat-players");
    const statTimer = document.getElementById("stat-timer");
    const statFinished = document.getElementById("stat-finished");

    const lobbyBanner = document.getElementById("lobby-banner");
    const lobbyTimerVal = document.getElementById("lobby-timer-val");
    const countdownBanner = document.getElementById("countdown-banner");
    const countdownNumberVal = document.getElementById("countdown-number-val");
    const idleScreen = document.getElementById("idle-screen");

    const leaderboardList = document.getElementById("leaderboard-list");
    const lbCountLabel = document.getElementById("lb-count-label");

    const winnerModal = document.getElementById("winner-modal");
    const winnerName = document.getElementById("winner-name");
    const winnerTime = document.getElementById("winner-time");
    const winnerMoves = document.getElementById("winner-moves");
    const winnerPoints = document.getElementById("winner-points");
    const winnerGlow = document.getElementById("winner-glow");

    let currentState = null;
    let removeRealtimeListener = null;
    let confettiParticles = [];
    let animationFrameId = null;
    let lastWinnerKey = null;
    let lastLeaderboardKey = null;
    let lastMazeKey = null;
    const playerImages = new Map();

    // Distinct Avatar Colors for Players
    const AVATAR_PALETTE = [
        "#06b6d4", "#ec4899", "#10b981", "#fbbf24", "#60a5fa",
        "#f472b6", "#34d399", "#fb7185", "#22d3ee", "#f59e0b",
        "#38bdf8", "#a3e635", "#e879f9", "#2dd4bf", "#fda4af"
    ];

    function getPlayerColor(username) {
        if (!username) return "#06b6d4";
        let hash = 0;
        for (let i = 0; i < username.length; i++) {
            hash = username.charCodeAt(i) + ((hash << 5) - hash);
        }
        const index = Math.abs(hash) % AVATAR_PALETTE.length;
        return AVATAR_PALETTE[index];
    }

    function updateFromRealtime(state) {
        if (!state || (state.game !== "labirin" && state.mode !== "labirin")) return;
        currentState = state;
        render(state);
    }

    // =========================================================================
    // 2. MAIN RENDER FUNCTION
    // =========================================================================
    function render(state) {
        if (!state) return;

        const { status, totalPlayers, finishersCount, elapsedSeconds, countdown, winner } = state;

        // 2.1 Update Top Stats
        if (statPlayers) statPlayers.textContent = totalPlayers || 0;
        if (statFinished) statFinished.textContent = finishersCount || 0;
        if (statTimer) {
            statTimer.textContent = `${Number(elapsedSeconds || 0).toFixed(1)}s`;
        }

        // 2.2 Status Badge
        if (statusBadge) {
            statusBadge.className = `status-badge badge-${status || "idle"}`;
            statusBadge.textContent = (status || "IDLE").toUpperCase();
        }

        // 2.3 Banner Overlays
        if (status === "idle") {
            if (idleScreen) idleScreen.classList.remove("hidden");
            if (lobbyBanner) lobbyBanner.classList.add("hidden");
            if (countdownBanner) countdownBanner.classList.add("hidden");
            if (winnerModal) winnerModal.classList.add("hidden");
            if (winnerGlow) winnerGlow.classList.add("hidden");
        } else if (status === "lobby") {
            if (idleScreen) idleScreen.classList.add("hidden");
            if (lobbyBanner) lobbyBanner.classList.remove("hidden");
            if (countdownBanner) countdownBanner.classList.add("hidden");
            if (lobbyTimerVal) lobbyTimerVal.textContent = countdown || 0;
            if (winnerModal) winnerModal.classList.add("hidden");
        } else if (status === "countdown") {
            if (idleScreen) idleScreen.classList.add("hidden");
            if (lobbyBanner) lobbyBanner.classList.add("hidden");
            if (countdownBanner) countdownBanner.classList.remove("hidden");
            if (countdownNumberVal) countdownNumberVal.textContent = countdown || 0;
            if (winnerModal) winnerModal.classList.add("hidden");
        } else if (status === "playing") {
            if (idleScreen) idleScreen.classList.add("hidden");
            if (lobbyBanner) lobbyBanner.classList.add("hidden");
            if (countdownBanner) countdownBanner.classList.add("hidden");
            if (winnerModal) winnerModal.classList.add("hidden");
        } else if (status === "finished") {
            if (idleScreen) idleScreen.classList.add("hidden");
            if (lobbyBanner) lobbyBanner.classList.add("hidden");
            if (countdownBanner) countdownBanner.classList.add("hidden");
        }

        // 2.4 Render Winner Modal
        if (winner && status === "finished") {
            const winnerKey = `${winner.username}:${winner.finishTime}:${winner.moveCount}`;
            if (winnerModal) winnerModal.classList.remove("hidden");
            if (winnerGlow) winnerGlow.classList.remove("hidden");
            if (winnerName) winnerName.textContent = winner.username;
            if (winnerTime) winnerTime.textContent = `${winner.finishTime}s`;
            if (winnerMoves) winnerMoves.textContent = `${winner.moveCount} langkah`;
            if (winnerPoints) winnerPoints.textContent = `+${winner.points} POIN`;
            if (winnerKey !== lastWinnerKey) {
                lastWinnerKey = winnerKey;
                triggerConfetti();
            }
        } else {
            lastWinnerKey = null;
            if (winnerModal) winnerModal.classList.add("hidden");
            if (winnerGlow) winnerGlow.classList.add("hidden");
        }

        // 2.5 Render Leaderboard
        renderLeaderboard(state);

        // 2.6 Render Maze & Players Canvas
        renderMaze(state);
    }

    // =========================================================================
    // 3. LEADERBOARD RENDER
    // =========================================================================
    function renderLeaderboard(state) {
        if (!leaderboardList) return;

        const isAllTime = document.querySelector("[data-leaderboard='all-time']")?.getAttribute("aria-pressed") === "true";
        const list = isAllTime ? state.allTimeLeaderboard : state.leaderboard;
        const finishersCount = state.finishersCount;
        const renderKey = `${isAllTime ? "all-time" : "race"}:${JSON.stringify(list || [])}:${finishersCount}`;
        if (renderKey === lastLeaderboardKey) return;
        lastLeaderboardKey = renderKey;

        const title = document.getElementById("lb-title-text");
        if (title) title.textContent = isAllTime ? "KLASEMEN SEPANJANG WAKTU" : "KLASEMEN FINISHER";
        if (lbCountLabel) {
            lbCountLabel.textContent = isAllTime ? `Top ${(list || []).length}` : `${finishersCount || 0} Selesai`;
        }

        if (!list || list.length === 0) {
            leaderboardList.innerHTML = isAllTime
                ? `<div class="empty-lb">Belum ada statistik Labirin.</div>`
                : `<div class="empty-lb">Belum ada pemain yang berhasil mencapai jalan keluar (EXIT).</div>`;
            return;
        }

        let html = "";
        list.slice(0, 5).forEach((p, idx) => {
            const medal = idx === 0 
                ? '<react-icon name="FaTrophy" color="#ffd166"></react-icon>' 
                : idx === 1 
                ? '<react-icon name="FaMedal" color="#cbd5e1"></react-icon>' 
                : idx === 2 
                ? '<react-icon name="FaMedal" color="#cd7f32"></react-icon>' 
                : `${idx + 1}.`;
            const isFirst = idx === 0 ? "first" : "";
            html += `
                <div class="lb-item ${isFirst}">
                    <div class="lb-left">
                        <span class="lb-rank">${medal}</span>
                        <span class="lb-username">${escapeHtml(p.username)}</span>
                    </div>
                    <div class="lb-right">
                        ${isAllTime
                            ? `<span>${p.wins} menang / ${p.gamesPlayed} game</span><span class="lb-time">${escapeHtml(p.bestTime)}</span>`
                            : `<span>${p.moves} langkah</span><span class="lb-time">${p.time}s</span>`}
                    </div>
                </div>
            `;
        });

        leaderboardList.innerHTML = html;
        if (window.ReactIcons && window.ReactIcons.renderAll) {
            window.ReactIcons.renderAll(leaderboardList);
        }
    }

    function escapeHtml(str) {
        return String(str || "").replace(/[&<>"']/g, (m) => ({
            "&": "&amp;",
            "<": "&lt;",
            ">": "&gt;",
            '"': "&quot;",
            "'": "&#39;"
        }[m]));
    }

    // =========================================================================
    // 4. MAZE CANVAS RENDERING
    // =========================================================================
    function renderMaze(state) {
        if (!mazeCtx || !mazeCanvas) return;
        const { maze, players, status } = state;
        const mazeKey = JSON.stringify({
            status,
            grid: maze?.grid || null,
            start: maze?.start || null,
            exit: maze?.exit || null,
            players: (players || []).map(({ username, x, y, avatarUrl }) => [
                username,
                x,
                y,
                avatarUrl || null,
                avatarUrl && playerImages.get(avatarUrl)?.complete && playerImages.get(avatarUrl)?.naturalWidth > 0
            ])
        });
        if (mazeKey === lastMazeKey) return;
        lastMazeKey = mazeKey;

        const cw = mazeCanvas.width;
        const ch = mazeCanvas.height;

        mazeCtx.clearRect(0, 0, cw, ch);

        if (!maze || !maze.grid) {
            // Gambar latar grid kosong
            mazeCtx.fillStyle = "#0e0b1a";
            mazeCtx.fillRect(0, 0, cw, ch);
            return;
        }

        const grid = maze.grid;
        const cols = grid[0].length;
        const rows = grid.length;
        const cellSize = Math.min(cw / cols, ch / rows);
        const offsetX = (cw - cols * cellSize) / 2;
        const offsetY = (ch - rows * cellSize) / 2;

        // 4.1 Gambar Sel Path & Wall
        for (let r = 0; r < rows; r++) {
            for (let c = 0; c < cols; c++) {
                const cell = grid[r][c];
                const x = offsetX + c * cellSize;
                const y = offsetY + r * cellSize;

                if (cell === 1) {
                    // WALL
                    mazeCtx.fillStyle = "#211936";
                    mazeCtx.fillRect(x, y, cellSize, cellSize);
                    mazeCtx.strokeStyle = "rgba(255, 255, 255, 0.08)";
                    mazeCtx.lineWidth = 1;
                    mazeCtx.strokeRect(x, y, cellSize, cellSize);
                } else {
                    // PATH
                    mazeCtx.fillStyle = "#120e20";
                    mazeCtx.fillRect(x, y, cellSize, cellSize);
                }
            }
        }

        // 4.2 Gambar Sel START
        if (maze.start) {
            const sx = offsetX + maze.start.x * cellSize;
            const sy = offsetY + maze.start.y * cellSize;

            mazeCtx.fillStyle = "rgba(6, 182, 212, 0.22)";
            mazeCtx.fillRect(sx, sy, cellSize, cellSize);

            mazeCtx.strokeStyle = "#06b6d4";
            mazeCtx.lineWidth = 2;
            mazeCtx.strokeRect(sx + 2, sy + 2, cellSize - 4, cellSize - 4);

            // Label START jika cell cukup besar
            if (cellSize >= 20) {
                mazeCtx.font = `bold ${Math.max(10, Math.floor(cellSize * 0.35))}px 'JetBrains Mono'`;
                mazeCtx.fillStyle = "#06b6d4";
                mazeCtx.textAlign = "center";
                mazeCtx.textBaseline = "middle";
                mazeCtx.fillText("IN", sx + cellSize / 2, sy + cellSize / 2);
            }
        }

        // 4.3 Gambar Sel EXIT
        if (maze.exit) {
            const ex = offsetX + maze.exit.x * cellSize;
            const ey = offsetY + maze.exit.y * cellSize;

            // Efek Pulse Glow untuk EXIT
            mazeCtx.fillStyle = "rgba(251, 191, 36, 0.45)";
            mazeCtx.fillRect(ex, ey, cellSize, cellSize);

            mazeCtx.strokeStyle = "#fbbf24";
            mazeCtx.lineWidth = 3;
            mazeCtx.strokeRect(ex + 1, ey + 1, cellSize - 2, cellSize - 2);

            // Icon / Text EXIT
            mazeCtx.font = `bold ${Math.max(11, Math.floor(cellSize * 0.45))}px 'Rajdhani'`;
            mazeCtx.fillStyle = "#fbbf24";
            mazeCtx.textAlign = "center";
            mazeCtx.textBaseline = "middle";
            mazeCtx.fillText("EXIT", ex + cellSize / 2, ey + cellSize / 2);
        }

        // 4.4 Gambar Players
        if (players && players.length > 0) {
            const occupantsByCell = new Map();
            const occupantIndexes = new Map();
            players.forEach((player) => {
                const key = `${player.x},${player.y}`;
                if (!occupantsByCell.has(key)) occupantsByCell.set(key, []);
                const occupants = occupantsByCell.get(key);
                occupantIndexes.set(player, occupants.length);
                occupants.push(player);
            });

            players.forEach((p) => {
                const occupants = occupantsByCell.get(`${p.x},${p.y}`);
                const playerIndex = occupantIndexes.get(p);
                const radius = Math.max(4, cellSize * 0.54 / Math.sqrt(occupants.length));
                const spread = occupants.length > 1
                    ? Math.min(cellSize * 0.32, Math.max(0, cellSize * 0.68 - radius))
                    : 0;
                const angle = (Math.PI * 2 * playerIndex) / occupants.length - Math.PI / 2;
                const px = offsetX + p.x * cellSize + cellSize / 2 + Math.cos(angle) * spread;
                const py = offsetY + p.y * cellSize + cellSize / 2 + Math.sin(angle) * spread;
                const color = getPlayerColor(p.username);
                const avatarUrl = typeof p.avatarUrl === "string" && /^https?:\/\//i.test(p.avatarUrl)
                    ? p.avatarUrl
                    : null;
                let playerImage = avatarUrl ? playerImages.get(avatarUrl) : null;

                if (avatarUrl && !playerImage) {
                    playerImage = new Image();
                    playerImages.set(avatarUrl, playerImage);
                    playerImage.onload = () => {
                        lastMazeKey = null;
                        if (currentState) renderMaze(currentState);
                    };
                    playerImage.src = avatarUrl;
                }

                // Fallback karakter ketika pemain belum memiliki foto profil.
                mazeCtx.beginPath();
                mazeCtx.arc(px, py, radius, 0, Math.PI * 2);
                mazeCtx.fillStyle = color;
                mazeCtx.shadowColor = color;
                mazeCtx.shadowBlur = 10;
                mazeCtx.fill();
                mazeCtx.shadowBlur = 0; // reset

                if (playerImage?.complete && playerImage.naturalWidth > 0) {
                    mazeCtx.save();
                    mazeCtx.beginPath();
                    mazeCtx.arc(px, py, radius, 0, Math.PI * 2);
                    mazeCtx.clip();
                    mazeCtx.drawImage(playerImage, px - radius, py - radius, radius * 2, radius * 2);
                    mazeCtx.restore();
                } else {
                    mazeCtx.textAlign = "center";
                    mazeCtx.textBaseline = "middle";
                    mazeCtx.fillStyle = "#ffffff";
                    mazeCtx.font = `${Math.max(16, Math.floor(radius * 1.15))}px sans-serif`;
                    mazeCtx.fillText(p.icon || "🏃", px, py + 1);
                }

                // Border avatar
                mazeCtx.beginPath();
                mazeCtx.arc(px, py, radius, 0, Math.PI * 2);
                mazeCtx.strokeStyle = "#ffffff";
                mazeCtx.lineWidth = 3;
                mazeCtx.stroke();

                // High-contrast name badges stay readable and stack for players sharing a cell.
                const fontSize = Math.max(15, Math.floor(cellSize * 0.4));
                const badgeHeight = fontSize + 12;
                const badgeGap = 4;
                const maxNameWidth = Math.max(110, cellSize * 3.2);
                const username = String(p.username || "Player");
                mazeCtx.font = `800 ${fontSize}px 'Plus Jakarta Sans', sans-serif`;
                let displayName = username;
                while (displayName.length > 1 && mazeCtx.measureText(displayName).width > maxNameWidth - 20) {
                    displayName = `${displayName.slice(0, -2)}…`;
                }

                const textWidth = mazeCtx.measureText(displayName).width;
                const badgeWidth = Math.min(maxNameWidth, textWidth + 20);
                const badgeX = px - badgeWidth / 2;
                const badgeY = py - radius - badgeHeight - 5 - playerIndex * (badgeHeight + badgeGap);

                mazeCtx.beginPath();
                mazeCtx.roundRect(badgeX, badgeY, badgeWidth, badgeHeight, badgeHeight / 2);
                mazeCtx.fillStyle = "rgba(8, 13, 24, 0.94)";
                mazeCtx.fill();
                mazeCtx.strokeStyle = color;
                mazeCtx.lineWidth = 3;
                mazeCtx.stroke();

                mazeCtx.font = `800 ${fontSize}px 'Plus Jakarta Sans', sans-serif`;
                mazeCtx.fillStyle = "#ffffff";
                mazeCtx.textAlign = "center";
                mazeCtx.textBaseline = "middle";
                mazeCtx.shadowColor = "#000000";
                mazeCtx.shadowBlur = 4;
                mazeCtx.fillText(displayName, px, badgeY + badgeHeight / 2, maxNameWidth - 20);
                mazeCtx.shadowBlur = 0;
            });
        }
    }

    // =========================================================================
    // 5. CONFETTI PARTICLES FX
    // =========================================================================
    function triggerConfetti() {
        for (let i = 0; i < 150; i++) {
            confettiParticles.push({
                x: Math.random() * fxCanvas.width,
                y: -20 - Math.random() * 200,
                vx: (Math.random() - 0.5) * 6,
                vy: 4 + Math.random() * 8,
                size: 8 + Math.random() * 12,
                color: AVATAR_PALETTE[Math.floor(Math.random() * AVATAR_PALETTE.length)],
                rotation: Math.random() * 360,
                rotSpeed: (Math.random() - 0.5) * 10
            });
        }
        if (animationFrameId === null) animateFX();
    }

    function animateFX() {
        if (!fxCtx || !fxCanvas) return;
        fxCtx.clearRect(0, 0, fxCanvas.width, fxCanvas.height);

        for (let index = confettiParticles.length - 1; index >= 0; index--) {
            const p = confettiParticles[index];
            p.x += p.vx;
            p.y += p.vy;
            p.rotation += p.rotSpeed;

            fxCtx.save();
            fxCtx.translate(p.x, p.y);
            fxCtx.rotate((p.rotation * Math.PI) / 180);
            fxCtx.fillStyle = p.color;
            fxCtx.fillRect(-p.size / 2, -p.size / 2, p.size, p.size);
            fxCtx.restore();

            if (p.y > fxCanvas.height + 20) confettiParticles.splice(index, 1);
        }

        animationFrameId = confettiParticles.length > 0 ? requestAnimationFrame(animateFX) : null;
    }

    // =========================================================================
    // 6. INITIALIZATION & EXPORT
    // =========================================================================
    document.querySelectorAll("[data-leaderboard]").forEach((button) => {
        button.addEventListener("click", () => {
            document.querySelectorAll("[data-leaderboard]").forEach((tab) => {
                tab.setAttribute("aria-pressed", String(tab === button));
            });
            lastLeaderboardKey = null;
            if (currentState) renderLeaderboard(currentState);
        });
    });

    // Global Export for Overlay Router
    window.LabirinOverlay = {
        init() {
            console.log("LabirinOverlay mounted.");
            if (window.OverlayRealtime) {
                removeRealtimeListener = window.OverlayRealtime.subscribe("game.state", updateFromRealtime);
            }
        },
        update(state) {
            updateFromRealtime(state);
        },
        destroy() {
            if (removeRealtimeListener) removeRealtimeListener();
            removeRealtimeListener = null;
            if (animationFrameId) cancelAnimationFrame(animationFrameId);
            animationFrameId = null;
            confettiParticles = [];
        }
    };
})();
