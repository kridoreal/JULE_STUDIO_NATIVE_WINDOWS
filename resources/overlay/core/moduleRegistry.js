(function (global) {
    const modules = {
        dashboard: {
            html: "dashboard/dashboard.html",
            css: "dashboard/dashboard.css",
            js: "dashboard/dashboard.js",
            global: "DashboardOverlay"
        },
        game: {
            html: "games/quiz/soal.html",
            css: "games/quiz/soal.css",
            js: "games/quiz/soal.js",
            global: "SoalOverlay"
        },
        tts: {
            html: "games/tts/tts.html",
            css: "games/tts/tts.css",
            js: "games/tts/tts.js",
            global: "TtsOverlay"
        },
        voting: {
            html: "voting/voting.html",
            css: "voting/voting.css",
            js: "voting/voting.js",
            global: "VotingOverlay"
        },
        story: {
            html: "story/cerita.html",
            css: "story/cerita.css",
            js: "story/cerita.js",
            global: "CeritaOverlay"
        },
        leaderboard: {
            html: "leaderboard/leaderboard-view.html",
            css: "leaderboard/leaderboard.css",
            js: "leaderboard/leaderboard.js",
            global: "LeaderboardOverlay"
        },
        siapa: {
            html: "games/siapa/index.html",
            css: "games/siapa/style.css",
            js: "games/siapa/app.js",
            global: "SiapaOverlay"
        },
        chat: {
            html: "chat/chat.html",
            css: "chat/chat.css",
            js: "chat/chat.js",
            global: "ChatOverlay"
        },
        labirin: {
            html: "games/labirin/index.html",
            css: "games/labirin/style.css",
            js: "games/labirin/app.js",
            global: "LabirinOverlay"
        },
        warzone: {
            html: "games/warzone/index.html",
            css: "games/warzone/style.css",
            js: "games/warzone/app.js",
            global: "WarzoneOverlay"
        }
    };

    const aliases = {
        maze: "labirin",
        cerita: "story",
        soal: "game",
        kuis: "game",
        tts_game: "tts",
        tts_theme: "tts",
        tts_theme_vote: "tts",
        tts_round: "tts",
        tts_success: "tts"
    };

    function normalizeMode(mode, data = {}) {
        const modeName = String(mode || "").trim().toLowerCase();
        const typeName = String(data.type || "").trim().toLowerCase();
        let canonicalMode = aliases[modeName] || modeName;

        if (
            !modules[canonicalMode] &&
            (typeName.startsWith("tts_") || typeName.includes("tts"))
        ) {
            canonicalMode = "tts";
        }

        return canonicalMode;
    }

    function resolve(mode, data = {}) {
        const canonicalMode = normalizeMode(mode, data);
        const module = modules[canonicalMode];
        return module ? { mode: canonicalMode, module } : null;
    }

    function resolveAsset(file) {
        if (!file) return "";
        if (/^https?:\/\//.test(file) || file.startsWith("/")) return file;
        return `/overlay/${file.replace(/^\/+/, "")}`;
    }

    global.OverlayModuleRegistry = {
        resolve,
        normalizeMode,
        resolveAsset,
        modes: Object.keys(modules)
    };
})(window);
