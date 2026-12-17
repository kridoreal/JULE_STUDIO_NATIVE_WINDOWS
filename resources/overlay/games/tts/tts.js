window.TtsOverlay = (() => {
    let root;
    let roundEl;
    let stageEl;
    let themeEl;
    let difficultyEl;
    let votingPanelEl;
    let optionsEl;
    let collectionPanelEl;
    let collectionCountEl;
    let supportedThemesEl;
    let suggestionNoticeEl;
    let suggestionsEl;
    let boardPanelEl;
    let boardCaptionEl;
    let boardEl;
    let crosswordWrapEl;
    let crosswordEl;
    let sharedRackEl;
    let leaderboardPanelEl;
    let leaderboardHeadingEl;
    let leaderboardEl;
    let lastWinnerEl;
    let winnerPanelEl;
    let winnerAnswerEl;
    let winnerNameEl;
    let winnerPointsEl;
    let progressEl;
    let timerEl;
    let timerCardEl;
    let timerRingEl;
    let statusEl;
    let clockTimer = null;
    let currentDeadline = 0;
    let currentDurationSeconds = 0;
    let pausedRemainingSeconds = 0;
    let currentPhase = "";
    let currentGrid = null;
    let gridResizeObserver = null;
    const RING_CIRCUMFERENCE = 113.1;

    function escapeHTML(value = "") {
        return String(value)
            .replace(/&/g, "&amp;")
            .replace(/</g, "&lt;")
            .replace(/>/g, "&gt;")
            .replace(/"/g, "&quot;")
            .replace(/'/g, "&#39;");
    }

    function init() {
        root = document.querySelector(".tts-shell");
        if (!root) return;

        roundEl = document.getElementById("tts-round");
        stageEl = document.getElementById("tts-stage-label");
        themeEl = document.getElementById("tts-theme");
        difficultyEl = document.getElementById("tts-difficulty");
        votingPanelEl = document.getElementById("tts-voting-panel");
        optionsEl = document.getElementById("tts-theme-options");
        collectionPanelEl = document.getElementById("tts-collection-panel");
        collectionCountEl = document.getElementById("tts-collection-count");
        supportedThemesEl = document.getElementById("tts-supported-themes");
        suggestionNoticeEl = document.getElementById("tts-suggestion-notice");
        suggestionsEl = document.getElementById("tts-suggestion-list");
        boardPanelEl = document.getElementById("tts-board-panel");
        boardCaptionEl = document.getElementById("tts-board-caption");
        boardEl = document.getElementById("tts-word-board");
        crosswordWrapEl = document.querySelector(".tts-crossword-wrap");
        crosswordEl = document.getElementById("tts-crossword-grid");
        sharedRackEl = document.getElementById("tts-shared-letter-rack");
        leaderboardPanelEl = document.getElementById("tts-leaderboard-panel");
        leaderboardHeadingEl = document.getElementById("tts-leaderboard-heading");
        leaderboardEl = document.getElementById("tts-leaderboard");
        lastWinnerEl = document.getElementById("tts-last-winner");
        winnerPanelEl = document.getElementById("tts-winner-panel");
        winnerAnswerEl = document.getElementById("tts-winner-answer");
        winnerNameEl = document.getElementById("tts-winner-name");
        winnerPointsEl = document.getElementById("tts-winner-points");
        progressEl = document.getElementById("tts-progress");
        timerEl = document.getElementById("tts-timer");
        timerCardEl = document.getElementById("tts-timer-card");
        timerRingEl = document.getElementById("tts-timer-ring");
        statusEl = document.getElementById("tts-status");

        clearInterval(clockTimer);
        clockTimer = setInterval(updateClock, 500);
        if (typeof ResizeObserver === "function" && crosswordWrapEl) {
            gridResizeObserver = new ResizeObserver(fitGridCells);
            gridResizeObserver.observe(crosswordWrapEl);
        } else {
            window.addEventListener("resize", fitGridCells);
        }
    }

    function formatTime(seconds) {
        const safe = Math.max(0, Math.ceil(Number(seconds) || 0));
        const minutes = Math.floor(safe / 60);
        return `${String(minutes).padStart(2, "0")}:${String(safe % 60).padStart(2, "0")}`;
    }

    function updateTimerRing(remainingSeconds) {
        if (!timerRingEl) return;
        const fraction = currentDurationSeconds
            ? Math.max(0, Math.min(1, remainingSeconds / currentDurationSeconds))
            : 0;
        timerRingEl.style.strokeDashoffset = (RING_CIRCUMFERENCE * (1 - fraction)).toFixed(1);
        if (timerCardEl) {
            timerCardEl.classList.toggle("danger", currentPhase === "round" && remainingSeconds <= 10);
        }
    }

    function updateClock() {
        if (!timerEl) return;
        if (!currentDeadline) {
            timerEl.textContent = currentPhase === "round" ? "00:00"
                : currentPhase === "transition" ? "SIAP"
                    : currentPhase === "paused" ? `JEDA · ${formatTime(pausedRemainingSeconds)}`
                        : currentPhase === "complete" ? "SELESAI"
                            : "--:--";
            updateTimerRing(0);
            return;
        }
        const remainingSeconds = Math.max(0, (currentDeadline - Date.now()) / 1000);
        timerEl.textContent = formatTime(remainingSeconds);
        updateTimerRing(remainingSeconds);
    }

    function setClock(data, phase) {
        const phaseChanged = currentPhase !== phase;
        currentPhase = phase;
        if (phase !== "paused") pausedRemainingSeconds = 0;
        currentDeadline = Number(data.timerEndsAt || data.phaseEndsAt || 0);
        const durationSeconds = Number(
            data.roundDuration || data.collectionDuration || data.votingDuration ||
            data.transitionDuration || data.timer || 0
        );
        if (phaseChanged || !currentDurationSeconds) {
            currentDurationSeconds = durationSeconds;
        }
        if (data.timer != null && !currentDeadline) {
            const remainingSeconds = Math.max(0, Number(data.timer) || 0);
            currentDeadline = remainingSeconds ? Date.now() + remainingSeconds * 1000 : 0;
            updateClock();
        } else {
            updateClock();
        }
    }

    function renderOptions(data) {
        const options = Array.isArray(data.options) ? data.options : [];
        const tally = data.tally || {};
        optionsEl.innerHTML = options.map((option, index) => `
            <article class="tts-theme-option">
                <span class="tts-option-number">${index + 1}</span>
                <span class="tts-option-name">${escapeHTML(option)}</span>
                <span class="tts-option-votes">${Number(tally[option]) || 0} SUARA</span>
            </article>
        `).join("");
    }

    function renderSuggestions(data) {
        const suggestions = Array.isArray(data.suggestions) ? data.suggestions : [];
        collectionPanelEl.hidden = false;
        collectionCountEl.textContent = `IDE MASUK: ${Number(data.suggestionCount) || suggestions.length} · KIRIM DALAM ${Number(data.collectionDuration) || 0} DETIK`;
        const supportedThemes = Array.isArray(data.supportedThemes) ? data.supportedThemes : [];
        supportedThemesEl.textContent = supportedThemes.length
            ? `Tema yang didukung: ${supportedThemes.join(" · ")}`
            : "Tema tersedia akan ditampilkan di sini.";
        suggestionNoticeEl.textContent = String(data.suggestionNotice || "");
        suggestionsEl.innerHTML = suggestions.length
            ? suggestions.map((item) => `
                <div class="tts-suggestion">
                    <span>${escapeHTML(item.theme)}</span>
                    <small>${escapeHTML(item.username || "")} · ${escapeHTML(item.platform || "")}</small>
                </div>
            `).join("")
            : '<span class="tts-empty-state">Belum ada usulan — kirim satu tema singkat di chat.</span>';
    }

    function renderGrid(grid) {
        if (!grid || !Array.isArray(grid.cells) || !grid.rows || !grid.cols) {
            currentGrid = null;
            crosswordEl.innerHTML = "";
            crosswordEl.style.removeProperty("grid-template-columns");
            crosswordEl.style.removeProperty("grid-template-rows");
            crosswordEl.style.removeProperty("--tts-cell-size");
            return;
        }

        currentGrid = grid;
        crosswordEl.style.gridTemplateColumns = `repeat(${Number(grid.cols)}, auto)`;
        crosswordEl.style.gridTemplateRows = `repeat(${Number(grid.rows)}, auto)`;
        crosswordEl.innerHTML = grid.cells.map((cell) => `
            <div class="tts-crossword-cell${cell.solved ? " is-solved" : ""}"
                style="grid-row:${Number(cell.row)};grid-column:${Number(cell.col)}"
                aria-label="${cell.letter ? `Huruf ${escapeHTML(cell.letter)}` : "Kotak kosong"}">
                ${cell.number ? `<small class="tts-crossword-number">${Number(cell.number)}</small>` : ""}
                <span>${escapeHTML(cell.letter || "")}</span>
            </div>
        `).join("");
        fitGridCells();
    }

    function fitGridCells() {
        if (!currentGrid || !crosswordWrapEl || !crosswordEl) return;
        const rows = Number(currentGrid.rows);
        const cols = Number(currentGrid.cols);
        if (!rows || !cols) return;

        const availableWidth = Math.max(0, crosswordWrapEl.clientWidth - 8);
        const availableHeight = Math.max(0, crosswordWrapEl.clientHeight - 8);
        const gap = Number.parseFloat(getComputedStyle(crosswordEl).columnGap) || 0;
        const cellWidth = (availableWidth - gap * (cols - 1)) / cols;
        const cellHeight = (availableHeight - gap * (rows - 1)) / rows;
        const cellSize = Math.floor(Math.min(64, cellWidth, cellHeight));
        if (cellSize > 0) crosswordEl.style.setProperty("--tts-cell-size", `${cellSize}px`);
    }

    function renderSharedRack(letters = "") {
        const rack = String(letters || "").toUpperCase().replace(/[^A-Z]/g, "");
        if (!sharedRackEl) return;
        sharedRackEl.innerHTML = rack
            ? [...rack].map((letter) => `<span class="tts-letter">${escapeHTML(letter)}</span>`).join("")
            : '<span class="tts-empty-state">Menyiapkan rak huruf...</span>';
    }

    function renderWords(words = [], lastWinner = null) {
        const entries = Array.isArray(words) ? words : [];
        const solvedCount = entries.filter((word) => word && word.solved).length;

        if (!entries.length) {
            boardEl.innerHTML = '<div class="tts-empty-state">Menyiapkan huruf ronde...</div>';
            progressEl.textContent = "0 KATA TERPECAHKAN";
            return;
        }

        boardEl.innerHTML = entries.map((word, index) => {
            const solved = Boolean(word && word.solved);
            const latest = Boolean(lastWinner && word.wordId === lastWinner.wordId);
            const direction = String(word.direction || (index % 2 === 0 ? "across" : "down"));
            const slotLabel = direction === "down" ? "MENURUN" : "MENDATAR";

            const answerText = word.answer
                ? `Jawaban: ${escapeHTML(word.answer)}`
                : solved
                    ? `Ditemukan oleh ${escapeHTML(word.solvedBy || "penonton")}`
                    : `Petunjuk: ${escapeHTML(word.clue || "Susun dari rak huruf bersama")}`;

            return `
                <article class="tts-word-card${solved ? " is-solved" : ""}${latest ? " is-latest" : ""}">
                    <div class="tts-word-meta">
                        <span>KATA ${Number(word.number) || index + 1} · ${slotLabel}</span>
                        <span class="${solved ? "is-solved-label" : ""}">${solved ? `SELESAI · +${Number(word.points) || 0} POIN` : `${Number(word.length) || 0} HURUF · ${Number(word.points) || 0} POIN`}</span>
                    </div>
                    <div class="tts-word-state">${answerText}</div>
                </article>
            `;
        }).join("");

        progressEl.textContent = `${Number.isFinite(Number(entries[0]?.roundSolvedCount)) ? entries[0].roundSolvedCount : solvedCount} / ${entries.length} KATA TERPECAHKAN`;
    }

    function renderLeaderboard(data) {
        const leaderboard = Array.isArray(data.leaderboard) ? data.leaderboard.slice(0, 5) : [];
        leaderboardPanelEl.hidden = leaderboard.length === 0 && !data.showLeaderboard;
        leaderboardEl.innerHTML = leaderboard.map((player, index) => `
            <div class="tts-player${index === 0 ? " is-first" : ""}">
                <strong>${index === 0 ? "👑 " : `${index + 1}. `}${escapeHTML(player.username)}</strong>
                <span>${Number(player.totalPoints) || 0} POIN · ${Number(player.solved) || 0} KATA</span>
            </div>
        `).join("");

        const winner = data.lastWinner;
        if (winner) {
            lastWinnerEl.textContent = `TERAKHIR: ${winner.username} · ${winner.answer} · +${winner.points}`;
        } else if (data.winner) {
            lastWinnerEl.textContent = `PEMENANG: ${data.winner.username} · ${data.winner.totalPoints} POIN`;
        } else {
            lastWinnerEl.textContent = "Belum ada jawaban benar";
        }
    }

    function showCollection(data) {
        stageEl.textContent = "KUMPULKAN TEMA";
        roundEl.textContent = `${Number(data.collectionDuration) || 0} DETIK`;
        themeEl.textContent = "Kirim ide tema singkat di live chat";
        difficultyEl.textContent = "USULAN PENONTON";
        votingPanelEl.hidden = true;
        collectionPanelEl.hidden = false;
        boardPanelEl.hidden = true;
        leaderboardPanelEl.hidden = true;
        winnerPanelEl.hidden = true;
        renderSuggestions(data);
        setClock(data, "collection");
        statusEl.textContent = "MENUNGGU USULAN TEMA";
    }

    function showVoting(data) {
        stageEl.textContent = "VOTING";
        roundEl.textContent = "PILIH TEMA";
        themeEl.textContent = "Suara komunitas menentukan tema permainan";
        difficultyEl.textContent = "COMMUNITY PICK";
        votingPanelEl.hidden = false;
        collectionPanelEl.hidden = true;
        boardPanelEl.hidden = true;
        leaderboardPanelEl.hidden = true;
        winnerPanelEl.hidden = true;
        renderOptions(data);
        setClock(data, "voting");
        statusEl.textContent = "VOTING TEMA · !VOTE 1–4";
    }

    function showThemeResult(data) {
        stageEl.textContent = "TEMA TERPILIH";
        roundEl.textContent = "SIAP MAIN";
        themeEl.textContent = data.theme || "Tema pemenang";
        difficultyEl.textContent = data.themeSource === "host" ? "PILIHAN HOST" : "COMMUNITY PICK";
        votingPanelEl.hidden = false;
        collectionPanelEl.hidden = true;
        boardPanelEl.hidden = true;
        leaderboardPanelEl.hidden = true;
        winnerPanelEl.hidden = true;
        renderOptions(data);

        if (optionsEl && data.theme) {
            const winner = String(data.theme).toLowerCase();
            const cards = optionsEl.querySelectorAll(".tts-theme-option");
            cards.forEach((card) => {
                if (card.querySelector(".tts-option-name")?.textContent.toLowerCase() === winner) {
                    card.classList.add("is-winning-theme");
                }
            });
        }
        setClock(data, "transition");
        statusEl.textContent = "TEMA TERPILIH · MENYIAPKAN GRID";
    }

    function showRound(data) {
        const roundNumber = Number(data.round) || 1;
        stageEl.textContent = `RONDE ${roundNumber} / ${Number(data.totalRounds) || 10}`;
        roundEl.textContent = `RONDE ${roundNumber}`;
        themeEl.textContent = data.theme || "JULE TTS";
        difficultyEl.textContent = data.roundWordSource === "ai"
            ? `${String(data.difficulty || "EASY").toUpperCase()} · AI`
            : String(data.difficulty || "EASY").toUpperCase();
        votingPanelEl.hidden = true;
        collectionPanelEl.hidden = true;
        boardPanelEl.hidden = false;
        winnerPanelEl.hidden = true;
        boardCaptionEl.textContent = data.statusMessage || "Susun huruf acak, lalu jawab langsung di live chat";
        renderGrid(data.grid);
        renderSharedRack(data.sharedLetters);
        renderWords(data.words, data.lastWinner);
        renderLeaderboard(data);
        setClock(data, data.roundExpired ? "transition" : "round");
        statusEl.textContent = data.roundExpired ? "WAKTU HABIS · RONDE DITUTUP" : "JAWAB LANGSUNG DI LIVE CHAT";
    }

    function showRoundGenerating(data) {
        stageEl.textContent = `MENYIAPKAN RONDE ${Number(data.round) || 1}`;
        roundEl.textContent = `RONDE ${Number(data.round) || 1}`;
        themeEl.textContent = data.theme || "JULE TTS";
        difficultyEl.textContent = "AI GENERATOR";
        votingPanelEl.hidden = true;
        collectionPanelEl.hidden = true;
        boardPanelEl.hidden = false;
        leaderboardPanelEl.hidden = true;
        winnerPanelEl.hidden = true;
        boardCaptionEl.textContent = data.statusMessage || "AI sedang menyusun kata dan memeriksa crossword...";
        renderGrid(null);
        renderSharedRack("");
        renderWords([]);
        currentDeadline = 0;
        currentPhase = "generating";
        currentDurationSeconds = 0;
        timerEl.textContent = "AI";
        updateTimerRing(0);
        statusEl.textContent = "MENYIAPKAN CROSSWORD";
    }

    function showSuccess(data) {
        showRound(data);
        boardCaptionEl.textContent = `${data.solvedBy || "Penonton"} berhasil memecahkan satu kata!`;

        winnerAnswerEl.textContent = String(data.answer || "").toUpperCase();
        winnerNameEl.textContent = data.solvedBy || "Penonton";
        winnerPointsEl.textContent = `+${Number(data.points) || 0} POIN`;
        winnerPanelEl.hidden = false;
        statusEl.textContent = "JAWABAN BENAR · POIN DITAMBAHKAN";
    }

    function showRoundComplete(data) {
        showRound(data);
        boardCaptionEl.textContent = data.roundExpired
            ? `Waktu habis — jawaban yang tersisa ditampilkan. Berikutnya dalam ${Number(data.transitionDuration) || 0} detik.`
            : `Ronde ${Number(data.round) || ""} selesai — berikutnya segera dimulai`;
        statusEl.textContent = Number(data.round) >= Number(data.totalRounds || 10)
            ? "RONDE TERAKHIR SELESAI"
            : data.roundExpired ? "JAWABAN DITAMPILKAN · RONDE BERIKUTNYA SEGERA DIMULAI" : "TRANSISI RONDE";
        setClock(data, "transition");
    }

    function showComplete(data) {
        showRound({ ...data, statusMessage: "Semua ronde tema berhasil diselesaikan" });
        stageEl.textContent = "TEMA SELESAI";
        roundEl.textContent = `${Number(data.round) || 10} / 10`;
        difficultyEl.textContent = "GAME OVER";
        leaderboardHeadingEl.textContent = "LEADERBOARD AKHIR";
        leaderboardPanelEl.hidden = false;
        winnerPanelEl.hidden = true;
        boardCaptionEl.textContent = `Total ${Number(data.totalSolved) || 0} kata terpecahkan`;
        statusEl.textContent = data.winner ? `PEMENANG: ${data.winner.username}` : "SESI SELESAI";
        currentDeadline = 0;
        currentPhase = "complete";
        currentDurationSeconds = 0;
        timerEl.textContent = "SELESAI";
        updateTimerRing(0);
    }

    function showPaused(data) {
        if (data.theme) themeEl.textContent = data.theme;
        stageEl.textContent = "GAME DIJEDA";
        roundEl.textContent = data.round ? `RONDE ${data.round}` : "DIJEDA";
        votingPanelEl.hidden = !String(data.pausedPhase || "").includes("voting");
        collectionPanelEl.hidden = !String(data.pausedPhase || "").includes("collecting");
        boardPanelEl.hidden = !["round_playing", "round_transition"].includes(data.pausedPhase);
        if (data.words) renderWords(data.words, data.lastWinner);
        renderGrid(data.grid);
        renderSharedRack(data.sharedLetters);
        renderLeaderboard(data);
        currentDeadline = 0;
        currentPhase = "paused";
        currentDurationSeconds = 0;
        pausedRemainingSeconds = Math.max(0, Number(data.timer) || 0);
        timerEl.textContent = `JEDA · ${formatTime(pausedRemainingSeconds)}`;
        updateTimerRing(0);
        if (String(data.pausedPhase || "").includes("voting")) renderOptions(data);
        if (String(data.pausedPhase || "").includes("collecting")) renderSuggestions(data);
        statusEl.textContent = "MENUNGGU ADMIN MELANJUTKAN";
    }

    function showError(data) {
        stageEl.textContent = "GANGGUAN";
        roundEl.textContent = "SESI DIHENTIKAN";
        themeEl.textContent = data.error || "Game tidak dapat dilanjutkan";
        difficultyEl.textContent = "ERROR";
        collectionPanelEl.hidden = true;
        votingPanelEl.hidden = true;
        boardPanelEl.hidden = true;
        winnerPanelEl.hidden = true;
        currentDeadline = 0;
        currentPhase = "error";
        currentDurationSeconds = 0;
        timerEl.textContent = "--:--";
        updateTimerRing(0);
        statusEl.textContent = "ADMIN DAPAT MENJALANKAN !TTS KEMBALI";
    }

    function update(data) {
        if (!root) init();
        if (!root || !data || !data.type) return;

        switch (data.type) {
            case "tts_theme_collection":
                showCollection(data);
                break;
            case "tts_theme_vote":
                showVoting(data);
                break;
            case "tts_theme_result":
                showThemeResult(data);
                break;
            case "tts_round":
                showRound(data);
                break;
            case "tts_round_generating":
                showRoundGenerating(data);
                break;
            case "tts_success":
                showSuccess(data);
                break;
            case "tts_round_complete":
                showRoundComplete(data);
                break;
            case "tts_complete":
                showComplete(data);
                break;
            case "tts_paused":
                showPaused(data);
                break;
            case "tts_error":
                showError(data);
                break;
            default:
                break;
        }
    }

    function destroy() {
        clearInterval(clockTimer);
        clockTimer = null;
        gridResizeObserver?.disconnect();
        gridResizeObserver = null;
        window.removeEventListener("resize", fitGridCells);
        currentDeadline = 0;
        currentDurationSeconds = 0;
        currentPhase = "";
        currentGrid = null;
        root = null;
        roundEl = null;
        stageEl = null;
        themeEl = null;
        difficultyEl = null;
        votingPanelEl = null;
        optionsEl = null;
        collectionPanelEl = null;
        collectionCountEl = null;
        supportedThemesEl = null;
        suggestionNoticeEl = null;
        suggestionsEl = null;
        boardPanelEl = null;
        boardCaptionEl = null;
        boardEl = null;
        crosswordWrapEl = null;
        crosswordEl = null;
        sharedRackEl = null;
        leaderboardPanelEl = null;
        leaderboardHeadingEl = null;
        leaderboardEl = null;
        lastWinnerEl = null;
        winnerPanelEl = null;
        winnerAnswerEl = null;
        winnerNameEl = null;
        winnerPointsEl = null;
        progressEl = null;
        timerEl = null;
        timerCardEl = null;
        timerRingEl = null;
        statusEl = null;
    }

    return { init, update, destroy };
})();
