#include "mainwindow.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCloseEvent>
#include <QDateTime>
#include <QFrame>
#include <QFont>
#include <QFormLayout>
#include <QGridLayout>
#include <QHash>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QJsonObject>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyle>
#include <QSystemTrayIcon>
#include <QTextDocument>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <QDir>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QCoreApplication>
#include <QProcessEnvironment>

#include <exception>
#include <utility>
#include <vector>

namespace jule {

MainWindow::MainWindow(QString appDataDirectory, QWidget *parent)
    : QMainWindow(parent),
      appDataDirectory_(std::move(appDataDirectory)),
      settingsStore_(QDir(appDataDirectory_).filePath("settings.json")),
      hostedApiConfiguration_(HostedApiConfiguration::fromApplicationEnvironment(
          QProcessEnvironment::systemEnvironment())),
      settings_(settingsStore_.load()),
      labirinHistoryStore_(QDir(appDataDirectory_).filePath("labirin-history.json")),
      siapaHistoryStore_(QDir(appDataDirectory_).filePath("siapa-history.json")),
      interactionWarStore_(
          QDir(appDataDirectory_).filePath("interaction-war.json")),
      storyStore_(QDir(appDataDirectory_).filePath("stories.json")),
      quizQuestionGenerator_(
          QDir(appDataDirectory_).filePath("quiz-questions.json")),
      mediaShareEngine_(
          QDir(appDataDirectory_).filePath("media-share.json")),
      throwablesEngine_(
          QDir(appDataDirectory_).filePath("throwables.json")),
      localServer_(
          labirinGame_,
          QDir(QCoreApplication::applicationDirPath()).filePath("resources/overlay"),
          &labirinHistoryStore_,
          &settingsStore_,
          &settings_,
          [this](const AppSettings &settings) {
              applySettings(settings);
          })
{
    setWindowTitle(tr("JULE STUDIO Native"));
    resize(1180, 760);
    setMinimumSize(900, 600);
    localServer_.setCredentialStore(&credentialStore_);
    connect(&siapaEngine_, &games::SiapaEngine::historyError,
            this, [this](const QString &message) {
        statusBar()->showMessage(tr("Hasil Siapa tidak tersimpan: %1").arg(message), 15000);
    });
    siapaEngine_.setHistoryStore(&siapaHistoryStore_);
    localServer_.setSiapaEngine(&siapaEngine_);
    localServer_.setInteractionWarStore(&interactionWarStore_);
    localServer_.setStoryStore(&storyStore_);
    localServer_.setQuizEngine(&quizEngine_);
    localServer_.setVotingEngine(&votingEngine_);
    localServer_.setMediaShareEngine(&mediaShareEngine_);
    localServer_.setThrowablesEngine(&throwablesEngine_);
    connect(&mediaShareEngine_, &games::MediaShareEngine::stateChanged,
            this, &MainWindow::refreshMediaSharePage);
    connect(&mediaShareEngine_, &games::MediaShareEngine::persistenceError,
            this, [this](const QString &message) {
        statusBar()->showMessage(tr("Media Share: %1").arg(message), 15000);
    });
    connect(&throwablesEngine_, &games::ThrowablesEngine::stateChanged,
            this, &MainWindow::refreshThrowablesPage);
    connect(&throwablesEngine_, &games::ThrowablesEngine::persistenceError,
            this, [this](const QString &message) {
        statusBar()->showMessage(tr("Throwables: %1").arg(message), 15000);
    });
    networkAccessManager_ = new QNetworkAccessManager(this);
    hostedCloudClient_ = new HostedCloudClient(
        hostedApiConfiguration_, credentialStore_, this);
    localServer_.setHostedCloudClient(hostedCloudClient_);
    setupTrayIcon();

    auto *root = new QWidget(this);
    auto *layout = new QHBoxLayout(root);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    navigation_ = new QListWidget(root);
    navigation_->setObjectName("navigation");
    navigation_->setFixedWidth(220);
    navigation_->addItems({
        tr("Pusat Siaran"),
        tr("Live & Platform"),
        tr("Hadiah"),
        tr("Aktivitas & Notifikasi"),
        tr("Chat Live"),
        tr("Game Interaktif"),
        tr("Siapa"),
        tr("Tebak Kata"),
        tr("TTS"),
        tr("Singer"),
        tr("Voting"),
        tr("Peringkat & Poin"),
        tr("Interaction War"),
        tr("Efek Throwables"),
        tr("Audio & Transkripsi"),
        tr("Media Share"),
        tr("OBS Overlays"),
        tr("Pengaturan"),
        tr("Log & Diagnostik")
    });

    pages_ = new QStackedWidget(root);
    pages_->addWidget(createPage(
        tr("JULE STUDIO"),
        tr("Native Windows v%1 — port bertahap dari baseline 3.2.2.")
            .arg(QCoreApplication::applicationVersion()),
        {
            tr("Sebagian game native lokal sudah tersedia; parity fitur penuh masih berlangsung."),
            tr("Data aplikasi: %1").arg(appDataDirectory_),
            tr("Server overlay, Labirin, Siapa, Quiz, Voting, dan SSE aktif bila URL tampil di status bar.")
        },
        true));
    pages_->addWidget(createLivePage());
    pages_->addWidget(createPage(
        tr("Hadiah"),
        tr("Riwayat hadiah live belum dipindahkan sepenuhnya."),
        {
            tr("Event gift live dinormalisasi oleh bridge dan dapat digunakan oleh sink fitur yang sudah tersedia."),
            tr("Aliran hadiah, replay, dan riwayat cloud masih menunggu parity.")
        }));
    pages_->addWidget(createPage(
        tr("Aktivitas & Notifikasi"),
        tr("Ringkasan event dan notifikasi tersedia melalui status live serta server loopback."),
        {
            tr("Gunakan halaman Live untuk status koneksi dan jumlah event."),
            tr("Riwayat notifikasi lintas fitur cloud belum dipindahkan.")
        }));
    pages_->addWidget(createLivePage());
    pages_->addWidget(createGamesPage());
    pages_->addWidget(createSiapaPage());
    pages_->addWidget(createQuizPage());
    pages_->addWidget(createTtsPage());
    pages_->addWidget(createSingerPage());
    pages_->addWidget(createVotingPage());
    pages_->addWidget(createPage(
        tr("Peringkat & Poin"),
        tr("Peringkat lokal dan saldo cloud tersedia di beberapa game native."),
        {
            tr("Leaderboards Labirin dan Siapa disimpan dari riwayat lokal."),
            tr("Sinkronisasi peringkat lintas tenant dan riwayat poin umum belum dipindahkan.")
        }));
    pages_->addWidget(createPage(
        tr("Interaction War"),
        tr("Interaction War tersedia melalui engine dan API native."),
        {
            tr("Pengaturan, riwayat, deduplikasi, dan debit/refund berbayar memiliki tes domain."),
            tr("Panel kontrol desktop khusus masih menunggu penyelesaian parity UI.")
        }));
    pages_->addWidget(createThrowablesPage());
    pages_->addWidget(createPage(
        tr("Audio & Transkripsi"),
        tr("Windows SAPI, Singer, dan fondasi transkripsi Deepgram tersedia."),
        {
            tr("Pengaturan kredensial disimpan melalui Windows Credential Manager."),
            tr("Pemilihan perangkat, playback lanjutan, dan transkripsi realtime end-to-end masih menunggu parity.")
        }));
    pages_->addWidget(createMediaSharePage());
    pages_->addWidget(createPage(
        tr("OBS Overlays"),
        tr("Aset web disajikan server loopback; kompatibilitas saat ini mencakup HTTP dan SSE."),
        {
            tr("URL Browser Source aktif ditampilkan pada status bar aplikasi."),
            tr("WebSocket dan seluruh kontrak backend lama belum dipindahkan.")
        }));
    pages_->addWidget(createSettingsPage());
    pages_->addWidget(createPage(
        tr("Log & Diagnostik"),
        tr("Log aplikasi dan status startup dipertahankan oleh DiagnosticLog native."),
        {
            tr("Log dibatasi satu file 1 MiB, satu arsip rotasi, dan retensi 14 hari."),
            tr("Konten pesan/log, rahasia, dan dump memori tidak disimpan.")
        }));

    layout->addWidget(navigation_);
    layout->addWidget(pages_, 1);
    setCentralWidget(root);
    overlayUrlStatus_ = new QLabel(this);
    statusBar()->addPermanentWidget(overlayUrlStatus_);

    connect(navigation_, &QListWidget::currentRowChanged,
            pages_, &QStackedWidget::setCurrentIndex);
    navigation_->setCurrentRow(0);

    connect(&labirinGame_, &labirin::LabirinGameEngine::eventOccurred,
            this, [this](const QString &eventName, const QVariantMap &payload) {
        labirinEvents_->appendPlainText(
            eventName + " " + QString::fromUtf8(
                QJsonDocument::fromVariant(QVariant(payload))
                    .toJson(QJsonDocument::Compact)));
        if (eventName == "LABIRIN_GAME_RESULT_READY") {
            try {
                if (labirinHistoryStore_.recordGameResult(payload)) {
                    refreshLabirinHistory();
                }
            } catch (const std::exception &error) {
                statusBar()->showMessage(tr("Hasil Labirin tidak tersimpan"), 10000);
                QMessageBox::warning(
                    this,
                    tr("Riwayat Labirin tidak tersimpan"),
                    QString::fromUtf8(error.what()));
            }
        }
        refreshLabirinGame();
        refreshSiapaPage();
        refreshQuizPage();
        refreshVotingPage();
    });
    connect(&votingEngine_, &games::VotingEngine::stateChanged,
            this, &MainWindow::refreshVotingPage);
    connect(&votingEngine_, &games::VotingEngine::stateChanged,
            this, &MainWindow::refreshQuizPage);
    connect(&votingEngine_, &games::VotingEngine::stateChanged,
            this, &MainWindow::refreshSiapaPage);
    connect(&votingEngine_, &games::VotingEngine::stateChanged,
            this, &MainWindow::refreshLabirinGame);
    connect(&quizEngine_, &games::QuizEngine::stateChanged,
            this, &MainWindow::refreshQuizPage);
    connect(&quizEngine_, &games::QuizEngine::stateChanged,
            this, &MainWindow::refreshVotingPage);
    connect(&quizEngine_, &games::QuizEngine::stateChanged,
            this, &MainWindow::refreshSiapaPage);
    connect(&quizEngine_, &games::QuizEngine::stateChanged,
            this, &MainWindow::refreshLabirinGame);
    connect(&siapaEngine_, &games::SiapaEngine::stateChanged,
            this, &MainWindow::refreshSiapaPage);
    connect(&siapaEngine_, &games::SiapaEngine::stateChanged,
            this, &MainWindow::refreshQuizPage);
    connect(&siapaEngine_, &games::SiapaEngine::stateChanged,
            this, &MainWindow::refreshVotingPage);
    connect(&siapaEngine_, &games::SiapaEngine::stateChanged,
            this, &MainWindow::refreshLabirinGame);

    if (localServer_.listen()) {
        const QString overlayUrl = QStringLiteral("http://127.0.0.1:%1/overlay/")
            .arg(localServer_.port());
        overlayUrlStatus_->setText(tr("OBS Browser Source: %1").arg(overlayUrl));
        statusBar()->showMessage(tr("Native shell siap — fitur sedang dimigrasikan"));
    } else {
        overlayUrlStatus_->setText(tr("Server overlay OBS: tidak tersedia"));
        statusBar()->showMessage(tr("Server overlay gagal dijalankan"));
        QMessageBox::warning(
            this,
            tr("Server overlay tidak tersedia"),
            localServer_.errorString());
    }
}

void MainWindow::setupTrayIcon()
{
    if (!QSystemTrayIcon::isSystemTrayAvailable()) {
        return;
    }

    trayIcon_ = new QSystemTrayIcon(style()->standardIcon(QStyle::SP_ComputerIcon), this);
    trayIcon_->setToolTip(tr("JULE STUDIO Native"));

    auto *menu = new QMenu(this);
    QAction *showAction = menu->addAction(tr("Buka JULE STUDIO"));
    menu->addSeparator();
    QAction *quitAction = menu->addAction(tr("Keluar"));
    trayIcon_->setContextMenu(menu);

    connect(showAction, &QAction::triggered, this, &MainWindow::showFromTray);
    connect(quitAction, &QAction::triggered, this, [] {
        QCoreApplication::quit();
    });
    connect(trayIcon_, &QSystemTrayIcon::activated, this,
            [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger ||
            reason == QSystemTrayIcon::DoubleClick) {
            showFromTray();
        }
    });
    trayIcon_->show();
}

void MainWindow::showFromTray()
{
    showNormal();
    raise();
    activateWindow();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (trayIcon_ && trayIcon_->isVisible()) {
        hide();
        event->ignore();
        if (!closeToTrayNoticeShown_) {
            trayIcon_->showMessage(
                tr("JULE STUDIO tetap berjalan"),
                tr("Aplikasi disembunyikan ke system tray. Pilih Keluar dari menu tray untuk menutupnya."),
                QSystemTrayIcon::Information,
                5000);
            closeToTrayNoticeShown_ = true;
        }
        return;
    }

    QMainWindow::closeEvent(event);
}

QWidget *MainWindow::createLivePage()
{
    auto *page = new QWidget(pages_);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(36, 28, 36, 24);
    layout->setSpacing(12);

    auto *heading = new QLabel(tr("Live & Platform"), page);
    QFont headingFont = heading->font();
    headingFont.setPointSize(22);
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);
    layout->addWidget(new QLabel(
        tr("Hubungkan live TikTok atau YouTube melalui sidecar Node lokal."),
        page));

    auto *platform = new QComboBox(page);
    platform->addItem(tr("TikTok"), "tiktok");
    platform->addItem(tr("YouTube"), "youtube");
    auto *target = new QLineEdit(page);
    target->setText(settings_.tiktokUsername.isEmpty()
        ? QStringLiteral("ciduk_warrior")
        : settings_.tiktokUsername);
    target->setPlaceholderText(tr("Username TikTok atau URL/Video ID YouTube"));
    auto *status = new QLabel(tr("Live bridge belum dimulai."), page);
    status->setWordWrap(true);
    auto *viewerCount = new QLabel(tr("Belum tersedia dari provider"), page);
    auto *session = new QLabel(tr("Belum ada sesi live"), page);
    auto *lastEvent = new QLabel(tr("Belum ada event"), page);
    auto *eventSummary = new QLabel(tr("Belum ada event masuk"), page);
    eventSummary->setWordWrap(true);
    auto *start = new QPushButton(tr("Mulai live"), page);
    auto *stop = new QPushButton(tr("Hentikan live"), page);
    stop->setEnabled(false);

    auto *form = new QFormLayout();
    form->addRow(tr("Platform"), platform);
    form->addRow(tr("Target"), target);
    layout->addLayout(form);
    auto *buttons = new QHBoxLayout();
    buttons->addWidget(start);
    buttons->addWidget(stop);
    buttons->addStretch(1);
    layout->addLayout(buttons);
    auto *monitor = new QFormLayout();
    monitor->addRow(tr("Koneksi"), status);
    monitor->addRow(tr("Penonton"), viewerCount);
    monitor->addRow(tr("Sesi"), session);
    monitor->addRow(tr("Event terakhir"), lastEvent);
    monitor->addRow(tr("Event diterima"), eventSummary);
    layout->addLayout(monitor);
    layout->addStretch(1);

    connect(platform, &QComboBox::currentIndexChanged, this,
            [platform, target, &settings = settings_](int) {
        if (platform->currentData().toString() == "tiktok") {
            target->setText(settings.tiktokUsername.isEmpty()
                ? QStringLiteral("ciduk_warrior")
                : settings.tiktokUsername);
        } else {
            target->setText(settings.ytChannelLiveId.isEmpty()
                ? QStringLiteral("9RUmf4ebmqs")
                : settings.ytChannelLiveId);
        }
    });

    const auto refreshLive = [this, status, viewerCount, session, lastEvent,
                              eventSummary, start, stop] {
        QNetworkRequest request(
            QUrl(QStringLiteral("http://127.0.0.1:%1/api/live/state")
                     .arg(localServer_.port())));
        QNetworkReply *reply = networkAccessManager_->get(request);
        connect(reply, &QNetworkReply::finished, this,
                [reply, status, viewerCount, session, lastEvent,
                 eventSummary, start, stop] {
            const QJsonObject payload =
                QJsonDocument::fromJson(reply->readAll()).object();
            if (reply->error() != QNetworkReply::NoError ||
                payload.isEmpty()) {
                status->setText(tr("Status live tidak dapat dimuat: %1")
                                    .arg(reply->errorString()));
                reply->deleteLater();
                return;
            }
            const QString state = payload.value("status").toString();
            const QString platform = payload.value("platform").toString();
            const QHash<QString, QString> stateLabels{
                {"idle", tr("Belum dimulai")},
                {"starting", tr("Memulai koneksi")},
                {"connected", tr("Terhubung")},
                {"reconnecting", tr("Menyambungkan ulang")},
                {"restarting", tr("Memulai ulang bridge")},
                {"disconnected", tr("Terputus")},
                {"error", tr("Gagal")}
            };
            const QString stateLabel =
                stateLabels.value(state, tr("Status tidak diketahui"));
            const QString error = payload.value("error").toString();
            status->setText(
                error.isEmpty()
                    ? QStringLiteral("%1 — %2").arg(
                          platform.isEmpty() ? tr("Live") : platform.toUpper(),
                          stateLabel)
                    : QStringLiteral("%1 — %2: %3").arg(
                          platform.isEmpty() ? tr("Live") : platform.toUpper(),
                          stateLabel,
                          error));
            const QJsonValue count = payload.value("viewerCount");
            viewerCount->setText(
                count.isDouble()
                    ? QString::number(count.toVariant().toLongLong())
                    : tr("Belum tersedia dari provider"));
            const QString sessionId = payload.value("sessionId").toString();
            session->setText(sessionId.isEmpty()
                ? tr("Belum ada sesi live")
                : sessionId);
            const qint64 eventTimestamp =
                payload.value("lastEventAt").toVariant().toLongLong();
            const QString eventType =
                payload.value("lastEventType").toString();
            lastEvent->setText(eventTimestamp > 0
                ? QStringLiteral("%1 — %2").arg(
                      eventType,
                      QDateTime::fromMSecsSinceEpoch(eventTimestamp)
                          .toLocalTime().toString(Qt::ISODate))
                : tr("Belum ada event"));
            QStringList eventLines;
            const QJsonObject counts = payload.value("eventCounts").toObject();
            for (auto it = counts.constBegin(); it != counts.constEnd(); ++it) {
                eventLines.push_back(
                    QStringLiteral("%1: %2").arg(it.key()).arg(it.value().toInt()));
            }
            eventSummary->setText(eventLines.isEmpty()
                ? tr("Belum ada event masuk")
                : eventLines.join(QStringLiteral(" · ")));
            const bool running = payload.value("running").toBool();
            start->setEnabled(!running || state == "error");
            stop->setEnabled(running);
            reply->deleteLater();
        });
    };
    auto *refreshTimer = new QTimer(page);
    refreshTimer->setInterval(1500);
    connect(refreshTimer, &QTimer::timeout, page,
            [this, page, refreshLive] {
        if (pages_->currentWidget() == page) {
            refreshLive();
        }
    });
    refreshTimer->start();

    const auto postLive = [this, status, start, stop, refreshLive](
                              const QString &path,
                              const QByteArray &body) {
        QNetworkRequest request(
            QUrl(QStringLiteral("http://127.0.0.1:%1").arg(localServer_.port()) +
                 path));
        request.setHeader(QNetworkRequest::ContentTypeHeader,
                          QStringLiteral("application/json"));
        QNetworkReply *reply = networkAccessManager_->post(request, body);
        connect(reply, &QNetworkReply::finished, this,
                [reply, status, start, stop, path, refreshLive] {
            const QJsonObject response =
                QJsonDocument::fromJson(reply->readAll()).object();
            if (reply->error() != QNetworkReply::NoError ||
                !response.value("success").toBool()) {
                status->setText(response.value("message").toString(
                    reply->errorString()));
                start->setEnabled(true);
                stop->setEnabled(path == "/api/live/stop");
            } else if (path == "/api/live/start") {
                start->setEnabled(false);
                stop->setEnabled(true);
            } else {
                start->setEnabled(true);
                stop->setEnabled(false);
            }
            reply->deleteLater();
            refreshLive();
        });
    };

    connect(start, &QPushButton::clicked, this,
            [platform, target, postLive, start] {
        start->setEnabled(false);
        const QString selected = platform->currentData().toString();
        const QJsonObject body = selected == "tiktok"
            ? QJsonObject{{"platform", "tiktok"},
                          {"username", target->text().trimmed()}}
            : QJsonObject{{"platform", "youtube"},
                          {"live", target->text().trimmed()}};
        postLive("/api/live/start", QJsonDocument(body).toJson(
                                        QJsonDocument::Compact));
    });
    connect(stop, &QPushButton::clicked, this,
            [postLive, stop] {
        stop->setEnabled(false);
        postLive("/api/live/stop", "{}");
    });
    return page;
}

QWidget *MainWindow::createTtsPage()
{
    auto *page = new QWidget(pages_);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(36, 28, 36, 24);
    layout->setSpacing(12);

    auto *heading = new QLabel(tr("TTS — Tebak Kata"), page);
    QFont headingFont = heading->font();
    headingFont.setPointSize(22);
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);

    auto *theme = new QComboBox(page);
    const QStringList supportedThemes = {
        "makanan indonesia", "dunia anime", "hewan langka",
        "teknologi masa depan", "mitologi nusantara", "dunia roblox",
        "planet dan antariksa", "legenda horor", "game rpg", "transportasi"
    };
    for (const QString &supportedTheme : supportedThemes) {
        theme->addItem(supportedTheme);
    }
    auto *status = new QLabel(tr("TTS belum dimulai."), page);
    status->setWordWrap(true);
    auto *preview = new QPlainTextEdit(page);
    preview->setReadOnly(true);
    preview->setPlaceholderText(tr("State ronde dan leaderboard akan tampil di sini."));

    const QVariantMap ttsSettings = settings_.ttsSettings;
    const QVariantMap defaultRewardRanges = {
        {"easy", QVariantList{5, 10}},
        {"medium", QVariantList{25, 50}},
        {"hard", QVariantList{75, 100}}
    };
    const QVariantMap rewardRanges = ttsSettings.contains("rewardRanges")
        ? ttsSettings.value("rewardRanges").toMap()
        : defaultRewardRanges;
    auto *form = new QFormLayout();
    form->addRow(tr("Tema"), theme);
    auto *roundSeconds = new QSpinBox(page);
    roundSeconds->setRange(10, 3600);
    roundSeconds->setValue(ttsSettings.value("roundSeconds", 300).toInt());
    form->addRow(tr("Durasi ronde (detik)"), roundSeconds);
    auto *wordCount = new QSpinBox(page);
    wordCount->setRange(5, 8);
    wordCount->setValue(ttsSettings.value("wordCount", 5).toInt());
    form->addRow(tr("Jumlah kata per ronde"), wordCount);
    auto *collectionSeconds = new QSpinBox(page);
    collectionSeconds->setRange(5, 300);
    collectionSeconds->setValue(ttsSettings.value("collectionSeconds", 30).toInt());
    form->addRow(tr("Pengumpulan tema (detik)"), collectionSeconds);
    auto *votingSeconds = new QSpinBox(page);
    votingSeconds->setRange(5, 300);
    votingSeconds->setValue(ttsSettings.value("votingSeconds", 30).toInt());
    form->addRow(tr("Voting tema (detik)"), votingSeconds);
    auto *roundTransitionSeconds = new QSpinBox(page);
    roundTransitionSeconds->setRange(3, 15);
    roundTransitionSeconds->setValue(
        ttsSettings.value("roundTransitionSeconds", 6).toInt());
    form->addRow(tr("Transisi ronde (detik)"), roundTransitionSeconds);
    auto *votingEnabled = new QCheckBox(tr("Aktifkan voting komunitas"), page);
    votingEnabled->setChecked(ttsSettings.value("votingEnabled", true).toBool());
    form->addRow(tr("Voting"), votingEnabled);
    auto *preferredTheme = new QComboBox(page);
    preferredTheme->addItem(tr("Gunakan voting/acak"), QString());
    for (const QString &supportedTheme : supportedThemes) {
        preferredTheme->addItem(supportedTheme, supportedTheme);
    }
    preferredTheme->setCurrentIndex(preferredTheme->findData(
        ttsSettings.value("preferredTheme").toString()));
    form->addRow(tr("Tema pilihan"), preferredTheme);

    QHash<QString, QSpinBox *> rewardMinimums;
    QHash<QString, QSpinBox *> rewardMaximums;
    for (const QString &difficulty : {
             QStringLiteral("easy"),
             QStringLiteral("medium"),
             QStringLiteral("hard")}) {
        const QVariantList range = rewardRanges.value(difficulty).toList();
        const int defaultMinimum = difficulty == "easy" ? 5
            : difficulty == "medium" ? 25 : 75;
        const int defaultMaximum = difficulty == "easy" ? 10
            : difficulty == "medium" ? 50 : 100;
        auto *rangeEditor = new QWidget(page);
        auto *rangeLayout = new QHBoxLayout(rangeEditor);
        rangeLayout->setContentsMargins(0, 0, 0, 0);
        auto *minimum = new QSpinBox(rangeEditor);
        minimum->setRange(1, 1000);
        minimum->setPrefix(tr("Min "));
        minimum->setValue(range.isEmpty()
            ? defaultMinimum
            : range.first().toInt());
        auto *maximum = new QSpinBox(rangeEditor);
        maximum->setRange(1, 1000);
        maximum->setPrefix(tr("Maks "));
        maximum->setValue(range.size() < 2
            ? defaultMaximum
            : range.at(1).toInt());
        rangeLayout->addWidget(minimum);
        rangeLayout->addWidget(maximum);
        form->addRow(tr("Reward %1").arg(difficulty), rangeEditor);
        rewardMinimums.insert(difficulty, minimum);
        rewardMaximums.insert(difficulty, maximum);
    }
    layout->addLayout(form);
    auto *saveTtsSettings = new QPushButton(tr("Simpan pengaturan TTS"), page);
    layout->addWidget(saveTtsSettings, 0, Qt::AlignLeft);
    auto *buttons = new QHBoxLayout();
    auto *start = new QPushButton(tr("Mulai"), page);
    auto *startCommunity = new QPushButton(tr("Mulai tema komunitas"), page);
    auto *selectTheme = new QPushButton(tr("Pilih tema sekarang"), page);
    auto *pause = new QPushButton(tr("Jeda"), page);
    auto *resume = new QPushButton(tr("Lanjut"), page);
    auto *next = new QPushButton(tr("Ronde berikut"), page);
    auto *regenerate = new QPushButton(tr("Buat ulang puzzle"), page);
    auto *stop = new QPushButton(tr("Hentikan"), page);
    auto *reset = new QPushButton(tr("Reset"), page);
    buttons->addWidget(start);
    buttons->addWidget(startCommunity);
    buttons->addWidget(selectTheme);
    buttons->addWidget(pause);
    buttons->addWidget(resume);
    buttons->addWidget(next);
    buttons->addWidget(regenerate);
    buttons->addWidget(stop);
    buttons->addWidget(reset);
    buttons->addStretch(1);
    layout->addLayout(buttons);
    layout->addWidget(status);
    layout->addWidget(preview, 1);

    connect(saveTtsSettings, &QPushButton::clicked, this,
            [this, status, preview, roundSeconds, wordCount, collectionSeconds,
             votingSeconds, roundTransitionSeconds, votingEnabled,
             preferredTheme, rewardMinimums, rewardMaximums] {
        QJsonObject rewards;
        for (const QString &difficulty : {
                 QStringLiteral("easy"),
                 QStringLiteral("medium"),
                 QStringLiteral("hard")}) {
            const int minimum = rewardMinimums.value(difficulty)->value();
            const int maximum = rewardMaximums.value(difficulty)->value();
            if (maximum < minimum) {
                status->setText(tr("Batas maksimum reward harus sama dengan atau lebih besar dari minimum."));
                return;
            }
            QJsonArray range;
            range.append(minimum);
            range.append(maximum);
            rewards.insert(difficulty, range);
        }
        const QJsonObject settings{
            {"roundSeconds", roundSeconds->value()},
            {"wordCount", wordCount->value()},
            {"collectionSeconds", collectionSeconds->value()},
            {"votingSeconds", votingSeconds->value()},
            {"roundTransitionSeconds", roundTransitionSeconds->value()},
            {"votingEnabled", votingEnabled->isChecked()},
            {"preferredTheme", preferredTheme->currentData().toString()},
            {"rewardRanges", rewards}
        };
        QNetworkRequest request(
            QUrl(QStringLiteral("http://127.0.0.1:%1/api/tts/settings")
                     .arg(localServer_.port())));
        request.setHeader(QNetworkRequest::ContentTypeHeader,
                          QStringLiteral("application/json"));
        QNetworkReply *reply = networkAccessManager_->post(
            request, QJsonDocument(QJsonObject{{"settings", settings}})
                         .toJson(QJsonDocument::Compact));
        connect(reply, &QNetworkReply::finished, this, [reply, status, preview] {
            const QJsonObject payload =
                QJsonDocument::fromJson(reply->readAll()).object();
            const bool success = payload.value("success").toBool();
            QString message = payload.value("message").toString();
            if (message.isEmpty()) {
                message = success
                    ? tr("Pengaturan TTS tersimpan.")
                    : reply->errorString();
            }
            status->setText(message);
            if (success) {
                preview->setPlainText(QString::fromUtf8(
                    QJsonDocument(payload.value("settings").toObject())
                        .toJson(QJsonDocument::Indented)));
            }
            reply->deleteLater();
        });
    });

    const auto action = [this, status, preview](const QString &name,
                                                 const QJsonObject &extra) {
        QJsonObject body{{"action", name}};
        for (const QString &key : extra.keys()) {
            body.insert(key, extra.value(key));
        }
        QNetworkRequest request(
            QUrl(QStringLiteral("http://127.0.0.1:%1/api/tts/action")
                     .arg(localServer_.port())));
        request.setHeader(QNetworkRequest::ContentTypeHeader,
                          QStringLiteral("application/json"));
        QNetworkReply *reply = networkAccessManager_->post(
            request, QJsonDocument(body).toJson(QJsonDocument::Compact));
        connect(reply, &QNetworkReply::finished, this,
                [reply, status, preview] {
            const QJsonObject payload =
                QJsonDocument::fromJson(reply->readAll()).object();
            status->setText(payload.value("message").toString(
                payload.value("success").toBool()
                    ? tr("Aksi TTS berhasil.")
                    : tr("Aksi TTS gagal.")));
            preview->setPlainText(QString::fromUtf8(
                QJsonDocument(payload.value("state").toObject())
                    .toJson(QJsonDocument::Indented)));
            reply->deleteLater();
        });
    };
    connect(start, &QPushButton::clicked, this,
            [action, theme] { action("start", {{"theme", theme->currentText()}}); });
    connect(startCommunity, &QPushButton::clicked, this,
            [action] { action("start", {}); });
    connect(selectTheme, &QPushButton::clicked, this,
            [action, theme] {
        action("select-theme", {{"theme", theme->currentText()}});
    });
    connect(pause, &QPushButton::clicked, this,
            [action] { action("pause", {}); });
    connect(resume, &QPushButton::clicked, this,
            [action] { action("resume", {}); });
    connect(next, &QPushButton::clicked, this,
            [action] { action("next", {}); });
    connect(regenerate, &QPushButton::clicked, this,
            [action] { action("regenerate", {}); });
    connect(stop, &QPushButton::clicked, this,
            [action] { action("stop", {}); });
    connect(reset, &QPushButton::clicked, this,
            [action] { action("reset", {}); });
    return page;
}

QWidget *MainWindow::createSingerPage()
{
    auto *page = new QWidget(pages_);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(36, 28, 36, 24);
    layout->setSpacing(12);

    auto *heading = new QLabel(tr("Singer — Antrean Suara"), page);
    QFont headingFont = heading->font();
    headingFont.setPointSize(22);
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);
    layout->addWidget(new QLabel(
        tr("Antrean diputar melalui Windows SAPI. Tambahkan teks uji untuk memverifikasi suara."),
        page));

    auto *singerEnabled = new QCheckBox(tr("Singer aktif"), page);
    auto *filterBadWords = new QCheckBox(tr("Filter kata terlarang"), page);
    auto *chatEvents = new QCheckBox(tr("Baca chat"), page);
    auto *giftEvents = new QCheckBox(tr("Baca gift"), page);
    auto *followEvents = new QCheckBox(tr("Baca follow"), page);
    auto *subscriberEvents = new QCheckBox(tr("Baca membership"), page);
    auto *shareEvents = new QCheckBox(tr("Baca share"), page);
    auto *likeEvents = new QCheckBox(tr("Baca like"), page);
    for (QCheckBox *toggle : {
             singerEnabled, filterBadWords, chatEvents, giftEvents,
             followEvents, subscriberEvents, shareEvents, likeEvents}) {
        toggle->setChecked(true);
    }
    auto *settingsLayout = new QGridLayout();
    settingsLayout->addWidget(singerEnabled, 0, 0);
    settingsLayout->addWidget(filterBadWords, 0, 1);
    settingsLayout->addWidget(chatEvents, 1, 0);
    settingsLayout->addWidget(giftEvents, 1, 1);
    settingsLayout->addWidget(followEvents, 2, 0);
    settingsLayout->addWidget(subscriberEvents, 2, 1);
    settingsLayout->addWidget(shareEvents, 3, 0);
    settingsLayout->addWidget(likeEvents, 3, 1);
    auto *saveSingerSettings = new QPushButton(tr("Simpan filter dan event"), page);
    settingsLayout->addWidget(saveSingerSettings, 4, 0, 1, 2);
    layout->addLayout(settingsLayout);

    auto *username = new QLineEdit(tr("Uji TTS"), page);
    auto *text = new QLineEdit(
        tr("Halo! Antrean Singer Windows berfungsi."), page);
    auto *form = new QFormLayout();
    form->addRow(tr("Nama"), username);
    form->addRow(tr("Teks"), text);
    layout->addLayout(form);

    auto *buttons = new QHBoxLayout();
    auto *enqueue = new QPushButton(tr("Uji suara"), page);
    auto *pause = new QPushButton(tr("Jeda"), page);
    auto *resume = new QPushButton(tr("Lanjut"), page);
    auto *skip = new QPushButton(tr("Lewati"), page);
    auto *clear = new QPushButton(tr("Kosongkan"), page);
    buttons->addWidget(enqueue);
    buttons->addWidget(pause);
    buttons->addWidget(resume);
    buttons->addWidget(skip);
    buttons->addWidget(clear);
    buttons->addStretch(1);
    layout->addLayout(buttons);

    auto *status = new QLabel(tr("Memuat status Singer..."), page);
    status->setWordWrap(true);
    auto *preview = new QPlainTextEdit(page);
    preview->setReadOnly(true);
    preview->setPlaceholderText(tr("Antrean dan suara yang sedang diputar."));
    layout->addWidget(status);
    layout->addWidget(preview, 1);

    const auto refresh = [
        this, status, preview, singerEnabled, filterBadWords, chatEvents,
        giftEvents, followEvents, subscriberEvents, shareEvents, likeEvents] {
        QNetworkRequest request(
            QUrl(QStringLiteral("http://127.0.0.1:%1/api/singer/state")
                     .arg(localServer_.port())));
        auto *reply = networkAccessManager_->get(request);
        connect(reply, &QNetworkReply::finished, this,
                [this, reply, status, preview, singerEnabled,
                 filterBadWords, chatEvents, giftEvents, followEvents,
                 subscriberEvents, shareEvents, likeEvents] {
            const QJsonObject state =
                QJsonDocument::fromJson(reply->readAll()).object();
            if (reply->error() != QNetworkReply::NoError || state.isEmpty()) {
                status->setText(tr("Status Singer tidak dapat dimuat: %1")
                                    .arg(reply->errorString()));
            } else {
                status->setText(!state.value("enabled").toBool(true)
                    ? tr("Singer dinonaktifkan.")
                    : state.value("paused").toBool()
                        ? tr("Singer dijeda.")
                        : tr("Singer aktif."));
                preview->setPlainText(QString::fromUtf8(
                    QJsonDocument(state).toJson(QJsonDocument::Indented)));
                if (!singerEnabled->property("settingsLoaded").toBool()) {
                    const QJsonObject settings =
                        state.value("settings").toObject();
                    const QJsonObject eventToggles =
                        settings.value("eventToggles").toObject();
                    singerEnabled->setChecked(
                        settings.value("enabled").toBool(true));
                    filterBadWords->setChecked(
                        settings.value("filterBadWords").toBool(true));
                    chatEvents->setChecked(
                        eventToggles.value("chat").toBool(true));
                    giftEvents->setChecked(
                        eventToggles.value("gift").toBool(true));
                    followEvents->setChecked(
                        eventToggles.value("follow").toBool(true));
                    subscriberEvents->setChecked(
                        eventToggles.value("subscriber").toBool(true));
                    shareEvents->setChecked(
                        eventToggles.value("share").toBool(true));
                    likeEvents->setChecked(
                        eventToggles.value("like").toBool(true));
                    singerEnabled->setProperty("settingsLoaded", true);
                }
            }
            reply->deleteLater();
        });
    };

    const auto sendAction = [this, status, preview, refresh](
                                const QString &action,
                                const QJsonObject &extra) {
        QJsonObject body{{"action", action}};
        for (auto it = extra.constBegin(); it != extra.constEnd(); ++it) {
            body.insert(it.key(), it.value());
        }
        QNetworkRequest request(
            QUrl(QStringLiteral("http://127.0.0.1:%1/api/singer/action")
                     .arg(localServer_.port())));
        request.setHeader(QNetworkRequest::ContentTypeHeader,
                          QStringLiteral("application/json"));
        auto *reply = networkAccessManager_->post(
            request, QJsonDocument(body).toJson(QJsonDocument::Compact));
        connect(reply, &QNetworkReply::finished, this,
                [this, reply, status, preview, refresh] {
            const QJsonObject payload =
                QJsonDocument::fromJson(reply->readAll()).object();
            status->setText(payload.value("message").toString(
                reply->error() == QNetworkReply::NoError
                    ? tr("Aksi Singer berhasil.")
                    : reply->errorString()));
            const QJsonObject state = payload.value("state").toObject();
            if (!state.isEmpty()) {
                preview->setPlainText(QString::fromUtf8(
                    QJsonDocument(state).toJson(QJsonDocument::Indented)));
            }
            reply->deleteLater();
            refresh();
        });
    };

    connect(enqueue, &QPushButton::clicked, this,
            [sendAction, username, text] {
        sendAction("enqueue", {
            {"type", "chat"},
            {"user", username->text()},
            {"text", text->text()},
            {"priority", 2}
        });
    });
    connect(pause, &QPushButton::clicked, this,
            [sendAction] { sendAction("pause", {}); });
    connect(resume, &QPushButton::clicked, this,
            [sendAction] { sendAction("resume", {}); });
    connect(skip, &QPushButton::clicked, this,
            [sendAction] { sendAction("skip", {}); });
    connect(clear, &QPushButton::clicked, this,
            [sendAction] { sendAction("clear", {}); });
    connect(saveSingerSettings, &QPushButton::clicked, this,
            [this, status, refresh, singerEnabled, filterBadWords,
             chatEvents, giftEvents, followEvents, subscriberEvents,
             shareEvents, likeEvents] {
        const QJsonObject body{
            {"settings", QJsonObject{
                {"enabled", singerEnabled->isChecked()},
                {"filterBadWords", filterBadWords->isChecked()},
                {"eventToggles", QJsonObject{
                    {"chat", chatEvents->isChecked()},
                    {"gift", giftEvents->isChecked()},
                    {"follow", followEvents->isChecked()},
                    {"subscriber", subscriberEvents->isChecked()},
                    {"share", shareEvents->isChecked()},
                    {"like", likeEvents->isChecked()}
                }}
            }}
        };
        QNetworkRequest request(
            QUrl(QStringLiteral("http://127.0.0.1:%1/api/singer/settings")
                     .arg(localServer_.port())));
        request.setHeader(QNetworkRequest::ContentTypeHeader,
                          QStringLiteral("application/json"));
        auto *reply = networkAccessManager_->post(
            request, QJsonDocument(body).toJson(QJsonDocument::Compact));
        connect(reply, &QNetworkReply::finished, this,
                [this, reply, status, refresh] {
            const QJsonObject payload =
                QJsonDocument::fromJson(reply->readAll()).object();
            status->setText(payload.value("message").toString(
                reply->error() == QNetworkReply::NoError
                    ? tr("Pengaturan Singer tersimpan.")
                    : reply->errorString()));
            reply->deleteLater();
            refresh();
        });
    });

    auto *refreshTimer = new QTimer(page);
    refreshTimer->setInterval(2000);
    connect(refreshTimer, &QTimer::timeout, this, refresh);
    refreshTimer->start();
    refresh();
    return page;
}

QWidget *MainWindow::createGamesPage()
{
    auto *page = new QWidget(pages_);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(36, 28, 36, 24);
    layout->setSpacing(12);

    auto *heading = new QLabel(tr("Labirin — uji lokal"), page);
    QFont headingFont = heading->font();
    headingFont.setPointSize(22);
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);

    auto *description = new QLabel(
        tr("Mode lokal untuk menguji lifecycle, peserta, dan pergerakan. Platform chat dan reward belum terhubung."),
        page);
    description->setWordWrap(true);
    layout->addWidget(description);

    labirinStatus_ = new QLabel(page);
    layout->addWidget(labirinStatus_);

    auto *gameActions = new QHBoxLayout();
    labirinStartButton_ = new QPushButton(tr("Mulai lobi"), page);
    labirinStopButton_ = new QPushButton(tr("Hentikan"), page);
    gameActions->addWidget(labirinStartButton_);
    gameActions->addWidget(labirinStopButton_);
    gameActions->addStretch(1);
    layout->addLayout(gameActions);

    auto *joinRow = new QHBoxLayout();
    labirinUsername_ = new QLineEdit(page);
    labirinUsername_->setPlaceholderText(tr("Username peserta"));
    labirinJoinButton_ = new QPushButton(tr("Gabung"), page);
    joinRow->addWidget(labirinUsername_, 1);
    joinRow->addWidget(labirinJoinButton_);
    layout->addLayout(joinRow);

    auto *moveRow = new QHBoxLayout();
    labirinDirection_ = new QLineEdit(page);
    labirinDirection_->setPlaceholderText(tr("Gerakan: up/down/left/right atau W/A/S/D"));
    labirinMoveButton_ = new QPushButton(tr("Kirim gerakan"), page);
    moveRow->addWidget(labirinDirection_, 1);
    moveRow->addWidget(labirinMoveButton_);
    layout->addLayout(moveRow);

    auto *content = new QHBoxLayout();
    auto *gameColumn = new QVBoxLayout();
    labirinBoard_ = new QPlainTextEdit(page);
    labirinBoard_->setReadOnly(true);
    labirinBoard_->setMaximumWidth(360);
    labirinBoard_->setStyleSheet("QPlainTextEdit { font-family: Consolas; font-size: 11pt; }");
    auto *leaderboardTitle = new QLabel(tr("Leaderboard lokal"), page);
    labirinLeaderboard_ = new QPlainTextEdit(page);
    labirinLeaderboard_->setReadOnly(true);
    labirinLeaderboard_->setMaximumHeight(150);
    labirinEvents_ = new QPlainTextEdit(page);
    labirinEvents_->setReadOnly(true);
    labirinEvents_->document()->setMaximumBlockCount(500);
    gameColumn->addWidget(labirinBoard_, 1);
    gameColumn->addWidget(leaderboardTitle);
    gameColumn->addWidget(labirinLeaderboard_);
    content->addLayout(gameColumn);
    content->addWidget(labirinEvents_, 1);
    layout->addLayout(content, 1);

    connect(labirinStartButton_, &QPushButton::clicked, this, [this] {
        if (siapaEngine_.isActive() || quizEngine_.hasVisibleState() ||
            votingEngine_.isActive() || votingEngine_.isShowingFinalResult()) {
            labirinStatus_->setText(tr("Selesaikan game lain sebelum memulai Labirin."));
            return;
        }
        const auto result = labirinGame_.start("JULE STUDIO");
        if (!result.success) {
            labirinStatus_->setText(result.message);
        }
        refreshLabirinGame();
    });
    connect(labirinStopButton_, &QPushButton::clicked, this, [this] {
        const auto result = labirinGame_.stop("Streamer");
        if (!result.success) {
            labirinStatus_->setText(result.message);
        }
        refreshLabirinGame();
    });
    connect(labirinJoinButton_, &QPushButton::clicked,
            this, &MainWindow::joinLabirinPlayer);
    connect(labirinMoveButton_, &QPushButton::clicked,
            this, &MainWindow::moveLabirinPlayer);

    refreshLabirinGame();
    refreshLabirinHistory();
    return page;
}

QWidget *MainWindow::createVotingPage()
{
    auto *page = new QWidget(pages_);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(36, 28, 36, 24);
    layout->setSpacing(12);

    auto *heading = new QLabel(tr("Voting Live"), page);
    QFont headingFont = heading->font();
    headingFont.setPointSize(22);
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);

    auto *description = new QLabel(
        tr("Voting menerima pilihan dari chat simulasi sampai connector live dipindahkan. Pemberian points belum tersedia."),
        page);
    description->setWordWrap(true);
    layout->addWidget(description);

    votingOptions_ = new QLineEdit(page);
    votingOptions_->setPlaceholderText(tr("Pilihan dipisahkan koma, contoh: kopi, teh"));
    layout->addWidget(votingOptions_);

    auto *actions = new QHBoxLayout();
    votingStartButton_ = new QPushButton(tr("Mulai voting"), page);
    votingStopButton_ = new QPushButton(tr("Akhiri voting"), page);
    actions->addWidget(votingStartButton_);
    actions->addWidget(votingStopButton_);
    actions->addStretch(1);
    layout->addLayout(actions);

    votingStatus_ = new QLabel(page);
    layout->addWidget(votingStatus_);
    votingPreview_ = new QPlainTextEdit(page);
    votingPreview_->setReadOnly(true);
    votingPreview_->setPlaceholderText(tr("Status voting dan hasil akan tampil di sini."));
    layout->addWidget(votingPreview_, 1);

    connect(votingStartButton_, &QPushButton::clicked, this, [this] {
        if (labirinGame_.isActive() || quizEngine_.hasVisibleState() ||
            siapaEngine_.isActive()) {
            votingStatus_->setText(tr("Selesaikan game lain sebelum memulai voting."));
            return;
        }
        const auto result = votingEngine_.start(votingOptions_->text());
        if (!result.success) {
            votingStatus_->setText(result.message);
        }
    });
    connect(votingStopButton_, &QPushButton::clicked, this, [this] {
        const auto result = votingEngine_.stop();
        votingStatus_->setText(result.message);
    });

    refreshVotingPage();
    return page;
}

QWidget *MainWindow::createMediaSharePage()
{
    auto *page = new QWidget(pages_);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(36, 28, 36, 24);
    layout->setSpacing(12);

    auto *heading = new QLabel(tr("Media Share"), page);
    QFont headingFont = heading->font();
    headingFont.setPointSize(22);
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);

    auto *description = new QLabel(
        tr("Antrean lokal YouTube, TikTok, dan Spotify dengan validasi URL, kontrol, riwayat atomik, dan state overlay. Pembayaran, moderasi cloud, provider metadata, dan playback OBS belum dipindahkan."),
        page);
    description->setWordWrap(true);
    layout->addWidget(description);

    auto *form = new QFormLayout();
    mediaShareUrl_ = new QLineEdit(page);
    mediaShareUrl_->setMaxLength(2048);
    mediaShareUrl_->setPlaceholderText(
        tr("HTTPS YouTube, TikTok video publik, atau Spotify track/episode"));
    mediaShareUsername_ = new QLineEdit(QStringLiteral("studio_host"), page);
    mediaShareUsername_->setMaxLength(64);
    mediaShareMessage_ = new QLineEdit(page);
    mediaShareMessage_->setMaxLength(140);
    mediaShareDuration_ = new QSpinBox(page);
    mediaShareDuration_->setRange(5, 120);
    mediaShareDuration_->setValue(15);
    form->addRow(tr("URL media"), mediaShareUrl_);
    form->addRow(tr("Pengguna"), mediaShareUsername_);
    form->addRow(tr("Pesan"), mediaShareMessage_);
    form->addRow(tr("Durasi permintaan (detik)"), mediaShareDuration_);
    layout->addLayout(form);

    mediaShareSubmitButton_ = new QPushButton(tr("Tambahkan ke antrean"), page);
    layout->addWidget(mediaShareSubmitButton_);

    auto *controls = new QHBoxLayout();
    mediaShareNextButton_ = new QPushButton(tr("Aktifkan berikutnya"), page);
    mediaSharePauseButton_ = new QPushButton(tr("Jeda status"), page);
    mediaShareResumeButton_ = new QPushButton(tr("Lanjutkan status"), page);
    mediaShareSkipButton_ = new QPushButton(tr("Lewati aktif"), page);
    mediaShareStopButton_ = new QPushButton(tr("Hentikan aktif"), page);
    mediaShareClearButton_ = new QPushButton(tr("Kosongkan antrean"), page);
    controls->addWidget(mediaShareNextButton_);
    controls->addWidget(mediaSharePauseButton_);
    controls->addWidget(mediaShareResumeButton_);
    controls->addWidget(mediaShareSkipButton_);
    controls->addWidget(mediaShareStopButton_);
    controls->addWidget(mediaShareClearButton_);
    layout->addLayout(controls);

    auto *removeRow = new QHBoxLayout();
    mediaShareRemoveId_ = new QLineEdit(page);
    mediaShareRemoveId_->setPlaceholderText(tr("ID item antrean"));
    mediaShareRemoveButton_ = new QPushButton(tr("Hapus item antrean"), page);
    removeRow->addWidget(mediaShareRemoveId_, 1);
    removeRow->addWidget(mediaShareRemoveButton_);
    layout->addLayout(removeRow);

    mediaShareStatus_ = new QLabel(page);
    mediaShareStatus_->setWordWrap(true);
    layout->addWidget(mediaShareStatus_);
    mediaSharePreview_ = new QPlainTextEdit(page);
    mediaSharePreview_->setReadOnly(true);
    mediaSharePreview_->setPlaceholderText(
        tr("State antrean dan riwayat Media Share akan tampil di sini."));
    layout->addWidget(mediaSharePreview_, 1);

    connect(mediaShareSubmitButton_, &QPushButton::clicked, this, [this] {
        const auto result = mediaShareEngine_.submit(
            mediaShareUrl_->text(),
            mediaShareUsername_->text(),
            mediaShareMessage_->text(),
            mediaShareDuration_->value());
        mediaShareStatus_->setText(
            result.success ? result.message : tr("%1: %2")
                .arg(result.reason, result.message));
        if (result.success) {
            mediaShareUrl_->clear();
            mediaShareMessage_->clear();
        }
    });

    const auto connectControl = [this](QPushButton *button, const QString &action) {
        connect(button, &QPushButton::clicked, this, [this, action] {
            const QVariantMap result = mediaShareEngine_.control(action);
            if (!result.value("success").toBool()) {
                mediaShareStatus_->setText(
                    tr("Aksi ditolak: %1").arg(result.value("reason").toString()));
            }
        });
    };
    connectControl(mediaShareNextButton_, QStringLiteral("next"));
    connectControl(mediaSharePauseButton_, QStringLiteral("pause"));
    connectControl(mediaShareResumeButton_, QStringLiteral("resume"));
    connectControl(mediaShareSkipButton_, QStringLiteral("skip"));
    connectControl(mediaShareStopButton_, QStringLiteral("stop"));
    connectControl(mediaShareClearButton_, QStringLiteral("clear"));
    connect(mediaShareRemoveButton_, &QPushButton::clicked, this, [this] {
        if (!mediaShareEngine_.removeQueuedItem(mediaShareRemoveId_->text().trimmed())) {
            mediaShareStatus_->setText(tr("Item tidak ditemukan atau penyimpanan gagal."));
            return;
        }
        mediaShareRemoveId_->clear();
    });

    refreshMediaSharePage();
    return page;
}

QWidget *MainWindow::createThrowablesPage()
{
    auto *page = new QWidget(pages_);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(36, 28, 36, 24);
    layout->setSpacing(10);

    auto *heading = new QLabel(tr("Throwables"), page);
    QFont headingFont = heading->font();
    headingFont.setPointSize(22);
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);

    auto *description = new QLabel(
        tr("Katalog, pengaturan, posisi pemain, dan riwayat test Throwables disimpan lokal. Trigger live, poin, dan riwayat lemparan live belum dipindahkan."),
        page);
    description->setWordWrap(true);
    layout->addWidget(description);

    throwablesStatus_ = new QLabel(page);
    throwablesStatus_->setWordWrap(true);
    layout->addWidget(throwablesStatus_);
    throwablesPlatformsStatus_ = new QLabel(page);
    throwablesPlatformsStatus_->setWordWrap(true);
    layout->addWidget(throwablesPlatformsStatus_);

    auto *editors = new QHBoxLayout();
    throwablesItems_ = new QListWidget(page);
    throwablesItems_->setMinimumWidth(210);
    editors->addWidget(throwablesItems_);

    auto *editorColumn = new QVBoxLayout();
    editorColumn->addWidget(new QLabel(tr("Item JSON"), page));
    throwablesEditor_ = new QPlainTextEdit(page);
    throwablesEditor_->setPlaceholderText(
        tr("Pilih item atau buat item baru; ubah properti JSON lalu simpan."));
    editorColumn->addWidget(throwablesEditor_, 2);

    auto *itemActions = new QHBoxLayout();
    auto *newItem = new QPushButton(tr("Item baru"), page);
    auto *saveItem = new QPushButton(tr("Simpan item"), page);
    auto *deleteItem = new QPushButton(tr("Hapus item"), page);
    auto *resetItems = new QPushButton(tr("Pulihkan default"), page);
    auto *testThrow = new QPushButton(tr("Tes animasi"), page);
    itemActions->addWidget(newItem);
    itemActions->addWidget(saveItem);
    itemActions->addWidget(deleteItem);
    itemActions->addWidget(resetItems);
    itemActions->addWidget(testThrow);
    editorColumn->addLayout(itemActions);

    editorColumn->addWidget(new QLabel(tr("Pengaturan Throwables JSON"), page));
    throwablesSettingsEditor_ = new QPlainTextEdit(page);
    throwablesSettingsEditor_->setMaximumHeight(125);
    editorColumn->addWidget(throwablesSettingsEditor_);
    auto *saveSettings = new QPushButton(tr("Simpan pengaturan"), page);
    editorColumn->addWidget(saveSettings, 0, Qt::AlignLeft);
    editorColumn->addWidget(new QLabel(tr("Pemain sesi (simulasi)"), page));
    throwablesActivePlayers_ = new QListWidget(page);
    throwablesActivePlayers_->setMaximumHeight(75);
    editorColumn->addWidget(throwablesActivePlayers_);
    editorColumn->addWidget(new QLabel(tr("Posisi pemain custom (JSON)"), page));
    throwablesPositions_ = new QListWidget(page);
    throwablesPositions_->setMaximumHeight(90);
    editorColumn->addWidget(throwablesPositions_);
    throwablesPositionEditor_ = new QPlainTextEdit(page);
    throwablesPositionEditor_->setMaximumHeight(115);
    editorColumn->addWidget(throwablesPositionEditor_);
    auto *positionActions = new QHBoxLayout();
    auto *newPosition = new QPushButton(tr("Posisi baru"), page);
    auto *savePosition = new QPushButton(tr("Simpan posisi"), page);
    auto *deletePosition = new QPushButton(tr("Hapus posisi"), page);
    positionActions->addWidget(newPosition);
    positionActions->addWidget(savePosition);
    positionActions->addWidget(deletePosition);
    editorColumn->addLayout(positionActions);
    editorColumn->addWidget(new QLabel(tr("Riwayat lemparan lokal"), page));
    throwablesHistory_ = new QPlainTextEdit(page);
    throwablesHistory_->setReadOnly(true);
    throwablesHistory_->setMaximumHeight(150);
    editorColumn->addWidget(throwablesHistory_);
    editors->addLayout(editorColumn, 1);
    layout->addLayout(editors, 1);

    connect(throwablesItems_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row < 0) return;
        const QString id = throwablesItems_->item(row)->data(Qt::UserRole).toString();
        for (const QVariant &entry : throwablesEngine_.listItems()) {
            const QVariantMap item = entry.toMap();
            if (item.value("id").toString() == id) {
                throwablesEditor_->setPlainText(QString::fromUtf8(
                    QJsonDocument(QJsonObject::fromVariantMap(item))
                        .toJson(QJsonDocument::Indented)));
                break;
            }
        }
    });
    connect(throwablesPositions_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row < 0) return;
        const QString key = throwablesPositions_->item(row)->data(Qt::UserRole).toString();
        const QVariantMap position = throwablesEngine_.customPositions().value(key).toMap();
        throwablesPositionEditor_->setPlainText(QString::fromUtf8(
            QJsonDocument(QJsonObject::fromVariantMap(position))
                .toJson(QJsonDocument::Indented)));
    });
    connect(throwablesActivePlayers_, &QListWidget::itemClicked, this,
            [this](QListWidgetItem *item) {
        const QVariantMap player = item->data(Qt::UserRole).toMap();
        const QString key = player.value("key").toString();
        const QVariantMap existingPosition =
            throwablesEngine_.customPositions().value(key).toMap();
        throwablesPositions_->setCurrentRow(-1);
        throwablesPositions_->clearSelection();
        const QJsonObject position = existingPosition.isEmpty()
            ? QJsonObject{
                {"platform", player.value("platform").toString()},
                {"platformUserId", player.value("platformUserId").toString()},
                {"label", player.value("displayName").toString()},
                {"xPct", 20}, {"yPct", 30}
            }
            : QJsonObject::fromVariantMap(existingPosition);
        throwablesPositionEditor_->setPlainText(QString::fromUtf8(
            QJsonDocument(position).toJson(QJsonDocument::Indented)));
    });
    connect(newPosition, &QPushButton::clicked, this, [this] {
        throwablesPositions_->setCurrentRow(-1);
        throwablesPositions_->clearSelection();
        throwablesPositionEditor_->setPlainText(QString::fromUtf8(
            QJsonDocument(QJsonObject{
                {"platform", "tiktok"}, {"platformUserId", ""},
                {"xPct", 20}, {"yPct", 30},
                {"portrait", QJsonObject{{"xPct", 24}, {"yPct", 28}}}
            }).toJson(QJsonDocument::Indented)));
    });
    connect(savePosition, &QPushButton::clicked, this, [this] {
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(
            throwablesPositionEditor_->toPlainText().toUtf8(), &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) {
            throwablesStatus_->setText(
                tr("JSON posisi tidak valid: %1").arg(error.errorString()));
            return;
        }
        const auto result =
            throwablesEngine_.savePlayerPosition(document.object().toVariantMap());
        throwablesStatus_->setText(
            result.success ? tr("Posisi pemain tersimpan.")
                           : tr("Posisi tidak tersimpan: %1").arg(result.reason));
        if (result.success) refreshThrowablesPage();
    });
    connect(deletePosition, &QPushButton::clicked, this, [this] {
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(
            throwablesPositionEditor_->toPlainText().toUtf8(), &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) {
            throwablesStatus_->setText(
                tr("JSON posisi tidak valid: %1").arg(error.errorString()));
            return;
        }
        const auto result =
            throwablesEngine_.removePlayerPosition(document.object().toVariantMap());
        throwablesStatus_->setText(
            result.success && result.value.value("removed").toBool()
                ? tr("Posisi pemain dihapus.")
                : result.success ? tr("Posisi pemain tidak ditemukan.")
                                 : tr("Posisi tidak dihapus: %1").arg(result.reason));
        if (result.success) refreshThrowablesPage();
    });
    connect(newItem, &QPushButton::clicked, this, [this] {
        throwablesItems_->setCurrentRow(-1);
        throwablesItems_->clearSelection();
        throwablesEditor_->setPlainText(QString::fromUtf8(
            QJsonDocument(QJsonObject{
                {"id", "item-baru"}, {"name", "Item baru"}, {"icon", "🎯"},
                {"price", 50}, {"throwAnimation", "arc"},
                {"impactAnimation", "splat"}, {"soundEffect", "slap"},
                {"durationMs", 2000}, {"cooldownMs", 5000},
                {"enabled", true}, {"sortOrder", 11}, {"description", ""}
            }).toJson(QJsonDocument::Indented)));
        throwablesStatus_->setText(tr("Edit JSON lalu pilih Simpan item untuk menambahkan."));
    });
    connect(saveItem, &QPushButton::clicked, this, [this] {
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(
            throwablesEditor_->toPlainText().toUtf8(), &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) {
            throwablesStatus_->setText(tr("JSON item tidak valid: %1").arg(error.errorString()));
            return;
        }
        const QVariantMap item = document.object().toVariantMap();
        const int row = throwablesItems_->currentRow();
        const auto result = row >= 0
            ? throwablesEngine_.updateItem(
                throwablesItems_->item(row)->data(Qt::UserRole).toString(), item)
            : throwablesEngine_.createItem(item);
        if (!result.success) {
            throwablesStatus_->setText(
                tr("Item tidak tersimpan: %1").arg(result.reason));
            return;
        }
        throwablesStatus_->setText(tr("Item tersimpan."));
        refreshThrowablesPage();
    });
    connect(deleteItem, &QPushButton::clicked, this, [this] {
        const int row = throwablesItems_->currentRow();
        if (row < 0) return;
        const auto result = throwablesEngine_.deleteItem(
            throwablesItems_->item(row)->data(Qt::UserRole).toString());
        throwablesStatus_->setText(
            result.success ? tr("Item dihapus.")
                           : tr("Item tidak dihapus: %1").arg(result.reason));
        refreshThrowablesPage();
    });
    connect(resetItems, &QPushButton::clicked, this, [this] {
        const auto result = throwablesEngine_.resetItems();
        throwablesStatus_->setText(
            result.success ? tr("Katalog default dipulihkan.")
                           : tr("Default gagal dipulihkan: %1").arg(result.reason));
        refreshThrowablesPage();
    });
    connect(testThrow, &QPushButton::clicked, this, [this] {
        const int row = throwablesItems_->currentRow();
        const QString itemId = row >= 0
            ? throwablesItems_->item(row)->data(Qt::UserRole).toString()
            : QStringLiteral("bom");
        const auto result = throwablesEngine_.triggerTestThrow({{"itemId", itemId}});
        throwablesStatus_->setText(
            result.success ? result.value.value("message").toString()
                           : tr("Tes animasi gagal: %1").arg(result.reason));
    });
    connect(saveSettings, &QPushButton::clicked, this, [this] {
        QJsonParseError error;
        const QJsonDocument document = QJsonDocument::fromJson(
            throwablesSettingsEditor_->toPlainText().toUtf8(), &error);
        if (error.error != QJsonParseError::NoError || !document.isObject()) {
            throwablesStatus_->setText(
                tr("JSON pengaturan tidak valid: %1").arg(error.errorString()));
            return;
        }
        const auto result =
            throwablesEngine_.saveSettings(document.object().toVariantMap());
        throwablesStatus_->setText(
            result.success ? tr("Pengaturan tersimpan.")
                           : tr("Pengaturan ditolak: %1").arg(result.reason));
        refreshThrowablesPage();
    });

    refreshThrowablesPage();
    return page;
}

QWidget *MainWindow::createSiapaPage()
{
    auto *page = new QWidget(pages_);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(36, 28, 36, 24);
    layout->setSpacing(12);

    auto *heading = new QLabel(tr("Siapa Yang Akan Bertahan"), page);
    QFont headingFont = heading->font();
    headingFont.setPointSize(22);
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);

    auto *description = new QLabel(
        tr("Mode survival lokal: lobby, ronde eliminasi, tantangan chat, poin sesi, dan riwayat/leaderboard lokal. Live connector, TTS, dan cloud points belum dipindahkan."),
        page);
    description->setWordWrap(true);
    layout->addWidget(description);

    auto *lobbyRow = new QHBoxLayout();
    siapaLobbyDuration_ = new QSpinBox(page);
    siapaLobbyDuration_->setRange(10, 300);
    siapaLobbyDuration_->setValue(60);
    siapaStartButton_ = new QPushButton(tr("Buka lobby"), page);
    siapaStopButton_ = new QPushButton(tr("Hentikan"), page);
    lobbyRow->addWidget(new QLabel(tr("Durasi pendaftaran (detik)"), page));
    lobbyRow->addWidget(siapaLobbyDuration_);
    lobbyRow->addWidget(siapaStartButton_);
    lobbyRow->addWidget(siapaStopButton_);
    lobbyRow->addStretch(1);
    layout->addLayout(lobbyRow);

    auto *chatSimulation = new QHBoxLayout();
    siapaChatUser_ = new QLineEdit(page);
    siapaChatUser_->setPlaceholderText(tr("Username chat"));
    siapaChatMessage_ = new QLineEdit(page);
    siapaChatMessage_->setPlaceholderText(tr("!join, !kiri, !kanan, atau !pilih 1-4"));
    siapaSendChatButton_ = new QPushButton(tr("Kirim chat simulasi"), page);
    chatSimulation->addWidget(siapaChatUser_);
    chatSimulation->addWidget(siapaChatMessage_, 1);
    chatSimulation->addWidget(siapaSendChatButton_);
    layout->addLayout(chatSimulation);

    siapaStatus_ = new QLabel(page);
    layout->addWidget(siapaStatus_);
    siapaPreview_ = new QPlainTextEdit(page);
    siapaPreview_->setReadOnly(true);
    siapaPreview_->setPlaceholderText(tr("State lobby, ronde, dan hasil akan tampil di sini."));
    layout->addWidget(siapaPreview_, 1);

    connect(siapaStartButton_, &QPushButton::clicked, this, [this] {
        if (labirinGame_.isActive() || votingEngine_.isActive() ||
            votingEngine_.isShowingFinalResult() ||
            quizEngine_.hasVisibleState()) {
            siapaStatus_->setText(tr("Selesaikan game lain sebelum membuka lobby Siapa."));
            return;
        }
        const auto result = siapaEngine_.startLobby(
            tr("Operator lokal"), siapaLobbyDuration_->value());
        if (!result.success) {
            siapaStatus_->setText(result.message);
        }
    });
    connect(siapaStopButton_, &QPushButton::clicked, this, [this] {
        const auto result = siapaEngine_.stop();
        if (!result.success) {
            siapaStatus_->setText(result.message);
        }
    });
    connect(siapaSendChatButton_, &QPushButton::clicked, this, [this] {
        const QString user = siapaChatUser_->text().trimmed();
        const QString message = siapaChatMessage_->text().trimmed();
        if (!siapaEngine_.isActive() || user.isEmpty() || message.isEmpty()) {
            siapaStatus_->setText(
                tr("Buka lobby dan isi username serta pesan sebelum mengirim chat."));
            return;
        }

        QNetworkRequest request(QUrl(QStringLiteral("http://127.0.0.1:%1/api/chat/simulate")
            .arg(localServer_.port())));
        request.setHeader(
            QNetworkRequest::ContentTypeHeader,
            QStringLiteral("application/json"));
        const QByteArray body = QJsonDocument(QJsonObject{
            {"authorName", user},
            {"message", message}
        }).toJson(QJsonDocument::Compact);
        QNetworkReply *reply = networkAccessManager_->post(request, body);
        connect(reply, &QNetworkReply::finished, this, [this, reply] {
            const QByteArray responseBody = reply->readAll();
            if (reply->error() != QNetworkReply::NoError) {
                siapaStatus_->setText(
                    tr("Chat simulasi gagal dikirim: %1").arg(reply->errorString()));
            } else {
                const QJsonObject response =
                    QJsonDocument::fromJson(responseBody).object();
                const QJsonObject action = response.value("siapaAction").toObject();
                siapaStatus_->setText(action.value("message").toString(
                    tr("Chat simulasi diterima.")));
            }
            reply->deleteLater();
        });
    });

    refreshSiapaPage();
    return page;
}

void MainWindow::refreshSiapaPage()
{
    if (!siapaStatus_ || !siapaPreview_) {
        return;
    }

    const QVariantMap state = siapaEngine_.publicState();
    siapaPreview_->setPlainText(QString::fromUtf8(
        QJsonDocument::fromVariant(QVariant(state)).toJson(QJsonDocument::Indented)));
    siapaStartButton_->setEnabled(
        !siapaEngine_.isActive() &&
        !labirinGame_.isActive() &&
        !votingEngine_.isActive() &&
        !votingEngine_.isShowingFinalResult() &&
        !quizEngine_.hasVisibleState());
    siapaStopButton_->setEnabled(siapaEngine_.isActive());
    siapaSendChatButton_->setEnabled(siapaEngine_.isActive());
    siapaLobbyDuration_->setEnabled(!siapaEngine_.isActive());
    siapaStatus_->setText(
        tr("Status: %1 • Pemain: %2 • Bertahan: %3 • Ronde: %4/%5")
            .arg(state.value("status").toString())
            .arg(state.value("players").toInt())
            .arg(state.value("alive").toInt())
            .arg(state.value("round").toInt())
            .arg(state.value("totalRounds").toInt()));
}

QWidget *MainWindow::createQuizPage()
{
    auto *page = new QWidget(pages_);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(36, 28, 36, 24);
    layout->setSpacing(12);

    auto *heading = new QLabel(tr("Tebak Kata"), page);
    QFont headingFont = heading->font();
    headingFont.setPointSize(22);
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);

    auto *description = new QLabel(
        tr("Masukkan soal JSON atau buat set soal dengan Gemini menggunakan API key tersimpan. TTS, live command, dan cloud points belum dipindahkan."),
        page);
    description->setWordWrap(true);
    layout->addWidget(description);

    quizQuestions_ = new QPlainTextEdit(page);
    quizQuestions_->setPlainText(
        QStringLiteral("[\n  {\"clue\":\"Buah berwarna kuning\",\"answer\":\"pisang\"}\n]"));
    quizQuestions_->setMaximumHeight(150);
    layout->addWidget(quizQuestions_);

    auto *generationRow = new QHBoxLayout();
    quizTopic_ = new QLineEdit(page);
    quizTopic_->setText(tr("umum"));
    quizTopic_->setPlaceholderText(tr("Tema soal"));
    quizGenerateButton_ = new QPushButton(tr("Buat soal dengan Gemini"), page);
    generationRow->addWidget(quizTopic_, 1);
    generationRow->addWidget(quizGenerateButton_);
    layout->addLayout(generationRow);

    auto *actions = new QHBoxLayout();
    quizStartButton_ = new QPushButton(tr("Mulai Quiz"), page);
    quizStopButton_ = new QPushButton(tr("Hentikan Quiz"), page);
    actions->addWidget(quizStartButton_);
    actions->addWidget(quizStopButton_);
    actions->addStretch(1);
    layout->addLayout(actions);

    auto *chatSimulation = new QHBoxLayout();
    quizChatUser_ = new QLineEdit(page);
    quizChatUser_->setPlaceholderText(tr("Username chat"));
    quizChatMessage_ = new QLineEdit(page);
    quizChatMessage_->setPlaceholderText(tr("Jawaban simulasi"));
    quizSendChatButton_ = new QPushButton(tr("Kirim chat simulasi"), page);
    chatSimulation->addWidget(quizChatUser_);
    chatSimulation->addWidget(quizChatMessage_, 1);
    chatSimulation->addWidget(quizSendChatButton_);
    layout->addLayout(chatSimulation);

    quizStatus_ = new QLabel(page);
    layout->addWidget(quizStatus_);
    try {
        const QVariantList savedQuestions =
            quizQuestionGenerator_.loadSavedQuestions();
        if (!savedQuestions.isEmpty()) {
            quizQuestions_->setPlainText(QString::fromUtf8(
                QJsonDocument::fromVariant(QVariant(savedQuestions))
                    .toJson(QJsonDocument::Indented)));
            quizStatus_->setText(
                tr("Memuat %1 soal Gemini tersimpan.").arg(savedQuestions.size()));
        }
    } catch (const std::exception &error) {
        quizStatus_->setText(
            tr("Soal tersimpan tidak dapat dibaca: %1")
                .arg(QString::fromLocal8Bit(error.what())));
    }
    quizPreview_ = new QPlainTextEdit(page);
    quizPreview_->setReadOnly(true);
    quizPreview_->setPlaceholderText(tr("Pertanyaan dan skor sesi tampil di sini."));
    layout->addWidget(quizPreview_, 1);

    connect(&quizQuestionGenerator_, &games::QuizQuestionGenerator::runningChanged,
            this, [this](bool running) {
        quizGenerateButton_->setEnabled(!running);
        quizStartButton_->setEnabled(
            !running &&
            !quizEngine_.hasVisibleState() &&
            !siapaEngine_.isActive() &&
            !labirinGame_.isActive() &&
            !votingEngine_.isActive() &&
            !votingEngine_.isShowingFinalResult());
        if (running) {
            quizStatus_->setText(tr("Meminta set soal ke Gemini..."));
        }
    });
    connect(&quizQuestionGenerator_, &games::QuizQuestionGenerator::generated,
            this, [this](const QVariantList &questions) {
        quizQuestions_->setPlainText(QString::fromUtf8(
            QJsonDocument::fromVariant(QVariant(questions))
                .toJson(QJsonDocument::Indented)));
        quizStatus_->setText(
            tr("%1 soal Gemini siap. Tinjau sebelum memulai Quiz.")
                .arg(questions.size()));
    });
    connect(&quizQuestionGenerator_, &games::QuizQuestionGenerator::failed,
            this, [this](const QString &message) {
        quizStatus_->setText(tr("Pembuatan soal gagal: %1").arg(message));
    });
    connect(quizGenerateButton_, &QPushButton::clicked, this, [this] {
        if (quizEngine_.hasVisibleState() || labirinGame_.isActive() ||
            votingEngine_.isActive() || siapaEngine_.isActive()) {
            quizStatus_->setText(tr("Selesaikan game lain sebelum membuat soal."));
            return;
        }
        try {
            const auto apiKey = credentialStore_.read(CredentialId::GeminiApiKey);
            if (!apiKey) {
                quizStatus_->setText(
                    tr("Simpan Gemini API key di Pengaturan terlebih dahulu."));
                return;
            }
            quizQuestionGenerator_.generate(
                quizTopic_->text(), *apiKey, settings_.geminiModel);
        } catch (const std::exception &error) {
            quizStatus_->setText(
                tr("Gemini API key tidak dapat dibaca: %1")
                    .arg(QString::fromLocal8Bit(error.what())));
        }
    });
    connect(quizStartButton_, &QPushButton::clicked, this, [this] {
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(
            quizQuestions_->toPlainText().toUtf8(), &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isArray()) {
            quizStatus_->setText(tr("Soal harus berupa JSON array yang valid."));
            return;
        }
        if (labirinGame_.isActive() || votingEngine_.isActive() ||
            votingEngine_.isShowingFinalResult() || siapaEngine_.isActive()) {
            quizStatus_->setText(tr("Selesaikan game lain sebelum memulai Quiz."));
            return;
        }
        const auto result = quizEngine_.start(document.array().toVariantList());
        if (!result.success) {
            quizStatus_->setText(result.message);
        }
    });
    connect(quizStopButton_, &QPushButton::clicked, this, [this] {
        const auto result = quizEngine_.stop();
        quizStatus_->setText(
            result.success ? tr("Quiz dihentikan.") : result.message);
    });
    connect(quizSendChatButton_, &QPushButton::clicked, this, [this] {
        const QString user = quizChatUser_->text().trimmed();
        const QString message = quizChatMessage_->text().trimmed();
        if (!quizEngine_.isActive() || user.isEmpty() || message.isEmpty()) {
            quizStatus_->setText(
                tr("Mulai Quiz dan isi username serta pesan sebelum mengirim chat."));
            return;
        }

        QNetworkRequest request(QUrl(QStringLiteral("http://127.0.0.1:%1/api/chat/simulate")
            .arg(localServer_.port())));
        request.setHeader(
            QNetworkRequest::ContentTypeHeader,
            QStringLiteral("application/json"));
        const QByteArray body = QJsonDocument(QJsonObject{
            {"authorName", user},
            {"message", message}
        }).toJson(QJsonDocument::Compact);
        QNetworkReply *reply = networkAccessManager_->post(request, body);
        connect(reply, &QNetworkReply::finished, this, [this, reply] {
            const QByteArray responseBody = reply->readAll();
            if (reply->error() != QNetworkReply::NoError) {
                quizStatus_->setText(
                    tr("Chat simulasi gagal dikirim: %1").arg(reply->errorString()));
            } else {
                const QJsonObject response =
                    QJsonDocument::fromJson(responseBody).object();
                const QJsonObject answer = response.value("quizAnswer").toObject();
                if (!answer.isEmpty()) {
                    quizStatus_->setText(
                        tr("%1 menjawab benar (+%2 poin).")
                            .arg(answer.value("user").toString())
                            .arg(answer.value("points").toInt()));
                } else {
                    quizStatus_->setText(tr("Chat dikirim; jawaban belum benar."));
                }
            }
            reply->deleteLater();
        });
    });

    refreshQuizPage();
    return page;
}

void MainWindow::refreshQuizPage()
{
    if (!quizStatus_ || !quizPreview_) {
        return;
    }

    const QVariantMap state = quizEngine_.publicState();
    quizPreview_->setPlainText(QString::fromUtf8(
        QJsonDocument::fromVariant(QVariant(state)).toJson(QJsonDocument::Indented)));
    quizStartButton_->setEnabled(
        !quizEngine_.isActive() &&
        !quizEngine_.hasVisibleState() &&
        !quizQuestionGenerator_.isRunning() &&
        !siapaEngine_.isActive() &&
        !labirinGame_.isActive() &&
        !votingEngine_.isActive() &&
        !votingEngine_.isShowingFinalResult());
    quizStopButton_->setEnabled(quizEngine_.hasVisibleState());
    quizSendChatButton_->setEnabled(quizEngine_.isActive());
    if (quizEngine_.isActive()) {
        quizStatus_->setText(tr("Quiz aktif. Jawab melalui chat simulasi sampai connector live tersedia."));
    } else if (quizEngine_.hasVisibleState()) {
        quizStatus_->setText(tr("Quiz selesai; leaderboard ditampilkan sementara."));
    } else {
        quizStatus_->setText(tr("Quiz tidak aktif."));
    }
}

void MainWindow::refreshVotingPage()
{
    if (!votingStatus_ || !votingPreview_) {
        return;
    }

    const QVariantMap state = votingEngine_.publicState();
    votingPreview_->setPlainText(QString::fromUtf8(
        QJsonDocument::fromVariant(QVariant(state)).toJson(QJsonDocument::Indented)));
    votingStartButton_->setEnabled(
        !votingEngine_.isActive() &&
        !votingEngine_.isShowingFinalResult() &&
        !quizEngine_.hasVisibleState() &&
        !siapaEngine_.isActive() &&
        !labirinGame_.isActive());
    votingStopButton_->setEnabled(votingEngine_.isActive());
    if (votingEngine_.isActive()) {
        votingStatus_->setText(tr("Voting aktif."));
    } else if (votingEngine_.isShowingFinalResult()) {
        votingStatus_->setText(tr("Voting selesai; hasil ditampilkan sementara."));
    } else {
        votingStatus_->setText(tr("Voting tidak aktif."));
    }
}

void MainWindow::refreshLabirinHistory()
{
    try {
        const QVariantList entries = labirinHistoryStore_.leaderboard(10);
        QStringList rows;
        rows.reserve(entries.size());
        for (const QVariant &entryValue : entries) {
            const QVariantMap entry = entryValue.toMap();
            rows.push_back(tr("%1. %2 — %3 menang, terbaik %4")
                .arg(entry.value("rank").toInt())
                .arg(entry.value("username").toString())
                .arg(entry.value("wins").toInt())
                .arg(entry.value("bestTime").toString()));
        }
        labirinLeaderboard_->setPlainText(
            rows.isEmpty() ? tr("Belum ada hasil tersimpan.") : rows.join(QLatin1Char('\n')));
    } catch (const std::exception &error) {
        labirinLeaderboard_->setPlainText(tr("Riwayat tidak tersedia."));
        statusBar()->showMessage(
            tr("Riwayat Labirin gagal dimuat: %1").arg(QString::fromUtf8(error.what())),
            10000);
    }
}

void MainWindow::refreshMediaSharePage()
{
    if (!mediaShareStatus_ || !mediaSharePreview_) {
        return;
    }
    const QVariantMap state = mediaShareEngine_.publicState();
    mediaSharePreview_->setPlainText(QString::fromUtf8(
        QJsonDocument::fromVariant(QVariant(state)).toJson(QJsonDocument::Indented)));
    const QString storageError = state.value("storageError").toString();
    if (!storageError.isEmpty()) {
        mediaShareStatus_->setText(storageError);
    } else {
        mediaShareStatus_->setText(
            tr("Status: %1 · antrean: %2 · riwayat: %3")
                .arg(state.value("playbackStatus").toString())
                .arg(state.value("queue").toList().size())
                .arg(state.value("history").toList().size()));
    }
    const bool current = !state.value("current").toMap().isEmpty();
    const bool queueAvailable = !state.value("queue").toList().isEmpty();
    const QString playbackStatus = state.value("playbackStatus").toString();
    mediaShareSubmitButton_->setEnabled(storageError.isEmpty());
    mediaShareNextButton_->setEnabled(storageError.isEmpty() && queueAvailable);
    mediaSharePauseButton_->setEnabled(
        storageError.isEmpty() && current && playbackStatus == QStringLiteral("playing"));
    mediaShareResumeButton_->setEnabled(
        storageError.isEmpty() && current && playbackStatus == QStringLiteral("paused"));
    mediaShareSkipButton_->setEnabled(storageError.isEmpty() && current);
    mediaShareStopButton_->setEnabled(storageError.isEmpty() && current);
    mediaShareClearButton_->setEnabled(
        storageError.isEmpty() && queueAvailable);
    mediaShareRemoveButton_->setEnabled(storageError.isEmpty() && queueAvailable);
}

void MainWindow::refreshThrowablesPage()
{
    if (!throwablesStatus_ || !throwablesItems_ ||
        !throwablesEditor_ || !throwablesSettingsEditor_ ||
        !throwablesPlatformsStatus_ || !throwablesPositionEditor_ || !throwablesPositions_ ||
        !throwablesActivePlayers_ || !throwablesHistory_) {
        return;
    }
    const QString selectedId = throwablesItems_->currentItem()
        ? throwablesItems_->currentItem()->data(Qt::UserRole).toString()
        : QString();
    throwablesItems_->clear();
    int selectedRow = -1;
    int row = 0;
    for (const QVariant &entry : throwablesEngine_.listItems()) {
        const QVariantMap item = entry.toMap();
        auto *listItem = new QListWidgetItem(
            QStringLiteral("%1 %2 (%3)")
                .arg(item.value("icon").toString(),
                     item.value("name").toString(),
                     item.value("id").toString()),
            throwablesItems_);
        listItem->setData(Qt::UserRole, item.value("id"));
        if (item.value("id").toString() == selectedId) selectedRow = row;
        ++row;
    }
    if (selectedRow >= 0) {
        throwablesItems_->setCurrentRow(selectedRow);
    }
    const QString storageError = throwablesEngine_.storageError();
    throwablesStatus_->setText(
        storageError.isEmpty()
            ? tr("%1 item katalog tersedia.").arg(throwablesEngine_.listItems().size())
            : storageError);
    const QVariantMap platforms = throwablesEngine_.platformSnapshot();
    const auto platformStatusText = [this](
        const QString &name, const QVariantMap &status) {
        const qint64 lastEventAt = status.value("lastEventAt").toLongLong();
        const QString lastEvent = lastEventAt > 0
            ? QDateTime::fromMSecsSinceEpoch(lastEventAt).toLocalTime().toString(Qt::ISODate)
            : tr("belum ada event simulasi");
        return QStringLiteral("%1: %2 · %3")
            .arg(name)
            .arg(status.value("connected").toBool()
                     ? tr("terhubung")
                     : tr("terputus"))
            .arg(lastEvent);
    };
    throwablesPlatformsStatus_->setText(QStringLiteral("%1 | %2")
        .arg(platformStatusText("TikTok", platforms.value("tiktok").toMap()),
             platformStatusText("YouTube", platforms.value("youtube").toMap())));
    throwablesSettingsEditor_->setPlainText(QString::fromUtf8(
        QJsonDocument(QJsonObject::fromVariantMap(throwablesEngine_.settings()))
            .toJson(QJsonDocument::Indented)));
    const QString selectedPositionKey = throwablesPositions_->currentItem()
        ? throwablesPositions_->currentItem()->data(Qt::UserRole).toString()
        : QString();
    throwablesPositions_->clear();
    int selectedPositionRow = -1;
    int positionRow = 0;
    const QVariantMap positions = throwablesEngine_.customPositions();
    for (auto it = positions.cbegin(); it != positions.cend(); ++it) {
        const QVariantMap position = it.value().toMap();
        auto *listItem = new QListWidgetItem(
            QStringLiteral("%1 · %2")
                .arg(position.value("platform").toString(),
                     position.value("platformUserId").toString()),
            throwablesPositions_);
        listItem->setData(Qt::UserRole, it.key());
        if (it.key() == selectedPositionKey) selectedPositionRow = positionRow;
        ++positionRow;
    }
    if (selectedPositionRow >= 0) {
        throwablesPositions_->setCurrentRow(selectedPositionRow);
    } else if (positions.isEmpty()) {
        throwablesPositionEditor_->setPlainText(QString::fromUtf8(
            QJsonDocument(QJsonObject{
                {"platform", "tiktok"}, {"platformUserId", ""},
                {"xPct", 20}, {"yPct", 30}
            }).toJson(QJsonDocument::Indented)));
    }
    throwablesActivePlayers_->clear();
    for (const QVariant &entry : throwablesEngine_.activePlayers()) {
        const QVariantMap player = entry.toMap();
        const QString label = QStringLiteral("%1 · @%2 · %3")
            .arg(player.value("platform").toString().toUpper(),
                 player.value("username").toString(),
                 player.value("platformUserId").toString());
        auto *listItem = new QListWidgetItem(label, throwablesActivePlayers_);
        listItem->setData(Qt::UserRole, player);
    }
    QStringList historyRows;
    const QVariantList history = throwablesEngine_.historyEntries(50);
    for (const QVariant &entry : history) {
        const QVariantMap historyRow = entry.toMap();
        historyRows.push_back(
            tr("%1 @%2 → @%3 · %4 %5 · %6")
                .arg(historyRow.value("createdAt").toString(),
                     historyRow.value("senderUsername").toString(),
                     historyRow.value("targetUsername").toString(),
                     historyRow.value("itemIcon").toString(),
                     historyRow.value("itemName").toString(),
                     historyRow.value("status").toString()));
    }
    throwablesHistory_->setPlainText(
        historyRows.isEmpty()
            ? tr("Belum ada riwayat.")
            : historyRows.join(QLatin1Char('\n')));
}

void MainWindow::refreshLabirinGame()
{
    if (!labirinStatus_) {
        return;
    }

    const QVariantMap state = labirinGame_.publicState();
    labirinStatus_->setText(tr("Status: %1 | Peserta: %2 | Countdown: %3 | Waktu: %4s")
        .arg(state.value("status").toString())
        .arg(state.value("totalPlayers").toInt())
        .arg(state.value("countdown").toInt())
        .arg(state.value("elapsedSeconds").toDouble(), 0, 'f', 1));
    labirinStartButton_->setEnabled(
        !labirinGame_.isActive() &&
        !siapaEngine_.isActive() &&
        !quizEngine_.hasVisibleState() &&
        !votingEngine_.isActive() &&
        !votingEngine_.isShowingFinalResult());
    labirinStopButton_->setEnabled(labirinGame_.isActive());
    labirinJoinButton_->setEnabled(labirinGame_.isLobby());
    labirinMoveButton_->setEnabled(labirinGame_.isPlaying());

    const auto &maze = labirinGame_.currentMaze();
    if (!maze) {
        labirinBoard_->setPlainText(tr("Maze belum dibuat."));
        return;
    }

    QStringList rows;
    rows.reserve(maze->height);
    const std::vector<labirin::Player> players = labirinGame_.players().getAllPlayers();
    for (int y = 0; y < maze->height; ++y) {
        QString row;
        row.reserve(maze->width);
        for (int x = 0; x < maze->width; ++x) {
            QChar cell = maze->grid[y][x] == 1 ? QLatin1Char('#') : QLatin1Char(' ');
            if (x == maze->start.x && y == maze->start.y) {
                cell = QLatin1Char('S');
            }
            if (x == maze->exit.x && y == maze->exit.y) {
                cell = QLatin1Char('E');
            }
            for (const labirin::Player &player : players) {
                if (x == player.x && y == player.y) {
                    cell = QLatin1Char('P');
                }
            }
            row.append(cell);
        }
        rows.push_back(row);
    }
    labirinBoard_->setPlainText(rows.join(QLatin1Char('\n')));
}

void MainWindow::joinLabirinPlayer()
{
    const auto result = labirinGame_.join(labirinUsername_->text());
    if (!result.success) {
        labirinStatus_->setText(tr("Gagal bergabung: %1").arg(result.reason));
        return;
    }
    refreshLabirinGame();
}

void MainWindow::moveLabirinPlayer()
{
    const auto result = labirinGame_.movePlayer(
        labirinUsername_->text(), labirinDirection_->text());
    if (!result.success) {
        labirinStatus_->setText(tr("Gerakan ditolak: %1").arg(result.reason));
        return;
    }
    labirinDirection_->clear();
    refreshLabirinGame();
}

QWidget *MainWindow::createSettingsPage()
{
    auto *page = new QWidget(pages_);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(36, 32, 36, 28);
    layout->setSpacing(16);

    auto *heading = new QLabel(tr("Pengaturan"), page);
    QFont headingFont = heading->font();
    headingFont.setPointSize(24);
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);

    auto *description = new QLabel(
        tr("Pengaturan non-rahasia disimpan lokal. Kredensial API key dan sesi JULE Cloud disimpan di Windows Credential Manager; kata sandi login tidak disimpan."),
        page);
    description->setWordWrap(true);
    layout->addWidget(description);

    auto *hostedApiStatus = new QLabel(hostedApiConfiguration_.message(), page);
    hostedApiStatus->setWordWrap(true);
    if (hostedApiConfiguration_.state() == HostedApiConfiguration::State::Ready) {
        hostedApiStatus->setStyleSheet("QLabel { color: #176b3a; }");
    } else if (hostedApiConfiguration_.state() == HostedApiConfiguration::State::Invalid) {
        hostedApiStatus->setStyleSheet("QLabel { color: #a12622; }");
    } else {
        hostedApiStatus->setStyleSheet("QLabel { color: #775600; }");
    }
    layout->addWidget(hostedApiStatus);

    auto *form = new QFormLayout();
    tiktokUsername_ = new QLineEdit(settings_.tiktokUsername, page);
    tiktokUsername_->setMaxLength(128);
    ytChannelLiveId_ = new QLineEdit(settings_.ytChannelLiveId, page);
    ytChannelLiveId_->setMaxLength(2048);
    ytChannelLiveOwner_ = new QLineEdit(settings_.ytChannelLiveOwner, page);
    ytChannelLiveOwner_->setMaxLength(256);
    ytTargetGoal_ = new QSpinBox(page);
    ytTargetGoal_->setRange(0, 1000000000);
    ytTargetGoal_->setValue(settings_.ytTargetGoal);
    geminiApiKey_ = new QLineEdit(page);
    geminiApiKey_->setEchoMode(QLineEdit::Password);
    geminiApiKey_->setMaxLength(
        static_cast<int>(CredentialStore::MaximumCredentialBytes));
    geminiApiKey_->setPlaceholderText(tr("Kosongkan untuk mempertahankan key tersimpan"));
    clearGeminiApiKey_ = new QCheckBox(tr("Hapus key Gemini tersimpan"), page);
    deepgramApiKey_ = new QLineEdit(page);
    deepgramApiKey_->setEchoMode(QLineEdit::Password);
    deepgramApiKey_->setMaxLength(
        static_cast<int>(CredentialStore::MaximumCredentialBytes));
    deepgramApiKey_->setPlaceholderText(tr("Kosongkan untuk mempertahankan key tersimpan"));
    clearDeepgramApiKey_ = new QCheckBox(tr("Hapus key Deepgram tersimpan"), page);
    tiktokApiKey_ = new QLineEdit(page);
    tiktokApiKey_->setEchoMode(QLineEdit::Password);
    tiktokApiKey_->setMaxLength(
        static_cast<int>(CredentialStore::MaximumCredentialBytes));
    tiktokApiKey_->setPlaceholderText(tr("Kosongkan untuk mempertahankan key tersimpan"));
    clearTiktokApiKey_ = new QCheckBox(tr("Hapus key TikTok tersimpan"), page);
    aiChatResponsesEnabled_ = new QCheckBox(tr("Aktifkan respons AI pada chat"), page);
    aiChatResponsesEnabled_->setChecked(settings_.aiChatResponsesEnabled);

    cloudUsername_ = new QLineEdit(page);
    cloudUsername_->setMaxLength(32);
    cloudUsername_->setPlaceholderText(tr("Username JULE Cloud"));
    cloudPassword_ = new QLineEdit(page);
    cloudPassword_->setEchoMode(QLineEdit::Password);
    cloudPassword_->setMaxLength(128);
    cloudPassword_->setPlaceholderText(tr("Kata sandi (tidak disimpan)"));
    cloudCurrentPassword_ = new QLineEdit(page);
    cloudCurrentPassword_->setEchoMode(QLineEdit::Password);
    cloudCurrentPassword_->setMaxLength(128);
    cloudCurrentPassword_->setPlaceholderText(tr("Kata sandi saat ini"));
    cloudNewPassword_ = new QLineEdit(page);
    cloudNewPassword_->setEchoMode(QLineEdit::Password);
    cloudNewPassword_->setMaxLength(128);
    cloudNewPassword_->setPlaceholderText(tr("Kata sandi baru"));
    cloudLoginButton_ = new QPushButton(tr("Masuk JULE Cloud"), page);
    cloudLogoutButton_ = new QPushButton(tr("Keluar"), page);
    cloudChangePasswordButton_ = new QPushButton(tr("Ganti kata sandi"), page);
    cloudLeaderboardButton_ = new QPushButton(tr("Muat leaderboard cloud"), page);
    cloudAuthStatus_ = new QLabel(
        tr("Siapkan koneksi Hosted API Staging untuk masuk."),
        page);
    cloudAuthStatus_->setWordWrap(true);
    cloudLeaderboard_ = new QPlainTextEdit(page);
    cloudLeaderboard_->setReadOnly(true);
    cloudLeaderboard_->setMaximumHeight(160);
    cloudLeaderboard_->setPlaceholderText(
        tr("Leaderboard JULE Cloud akan tampil di sini."));

    geminiModel_ = new QComboBox(page);
    geminiModel_->addItems({
        "gemini-3.5-flash-lite",
        "gemini-2.5-flash",
        "gemini-2.5-pro"
    });
    geminiModel_->setCurrentText(settings_.geminiModel);

    geminiTtsVoice_ = new QComboBox(page);
    geminiTtsVoice_->addItems({
        "Zephyr", "Puck", "Charon", "Kore", "Fenrir", "Leda", "Orus", "Aoede",
        "Callirrhoe", "Autonoe", "Enceladus", "Iapetus", "Umbriel", "Algieba",
        "Despina", "Erinome", "Algenib", "Rasalgethi", "Laomedeia", "Achernar",
        "Alnilam", "Schedar", "Gacrux", "Pulcherrima", "Achird",
        "Zubenelgenubi", "Vindemiatrix", "Sadachbia", "Sadaltager", "Sulafat"
    });
    geminiTtsVoice_->setCurrentText(settings_.geminiTtsVoice);

    voiceSpeed_ = new QComboBox(page);
    voiceSpeed_->addItem(tr("Lambat"), "slow");
    voiceSpeed_->addItem(tr("Normal"), "normal");
    voiceSpeed_->addItem(tr("Cepat"), "fast");
    voiceSpeed_->setCurrentIndex(voiceSpeed_->findData(settings_.voiceSpeed));

    form->addRow(tr("TikTok username"), tiktokUsername_);
    form->addRow(tr("YouTube live source"), ytChannelLiveId_);
    form->addRow(tr("YouTube channel owner"), ytChannelLiveOwner_);
    form->addRow(tr("Target YouTube"), ytTargetGoal_);
    form->addRow(tr("Model Gemini"), geminiModel_);
    form->addRow(tr("Suara TTS"), geminiTtsVoice_);
    form->addRow(tr("Kecepatan suara"), voiceSpeed_);
    form->addRow(tr("Gemini API key"), geminiApiKey_);
    form->addRow(QString(), clearGeminiApiKey_);
    form->addRow(tr("Deepgram API key"), deepgramApiKey_);
    form->addRow(QString(), clearDeepgramApiKey_);
    form->addRow(tr("TikTok API key"), tiktokApiKey_);
    form->addRow(QString(), clearTiktokApiKey_);
    form->addRow(QString(), aiChatResponsesEnabled_);
    form->addRow(tr("Username cloud"), cloudUsername_);
    form->addRow(tr("Kata sandi cloud"), cloudPassword_);
    form->addRow(tr("Password saat ini"), cloudCurrentPassword_);
    form->addRow(tr("Password baru"), cloudNewPassword_);
    auto *cloudActions = new QHBoxLayout();
    cloudActions->addWidget(cloudLoginButton_);
    cloudActions->addWidget(cloudLogoutButton_);
    cloudActions->addWidget(cloudChangePasswordButton_);
    cloudActions->addWidget(cloudLeaderboardButton_);
    cloudActions->addStretch(1);
    form->addRow(QString(), cloudActions);
    form->addRow(QString(), cloudAuthStatus_);
    form->addRow(tr("Peringkat cloud"), cloudLeaderboard_);
    auto *formContent = new QWidget(page);
    formContent->setLayout(form);
    auto *formScrollArea = new QScrollArea(page);
    formScrollArea->setFrameShape(QFrame::NoFrame);
    formScrollArea->setWidgetResizable(true);
    formScrollArea->setWidget(formContent);
    layout->addWidget(formScrollArea, 1);

    credentialStatus_ = new QLabel(page);
    credentialStatus_->setWordWrap(true);
    layout->addWidget(credentialStatus_);
    refreshCredentialStatus();

    const auto refreshCloudControls = [this] {
        const bool authenticated = hostedCloudClient_->isAuthenticated();
        const bool busy = hostedCloudClient_->isBusy();
        const bool loginAvailable =
            hostedApiConfiguration_.state() == HostedApiConfiguration::State::Ready &&
            credentialStore_.isAvailable();
        const bool passwordResetRequired =
            hostedCloudClient_->user()
                .value(QStringLiteral("requiresPasswordReset")).toBool();
        cloudUsername_->setEnabled(loginAvailable && !authenticated && !busy);
        cloudPassword_->setEnabled(loginAvailable && !authenticated && !busy);
        cloudLoginButton_->setEnabled(loginAvailable && !authenticated && !busy);
        cloudLogoutButton_->setEnabled(authenticated && !busy);
        cloudCurrentPassword_->setEnabled(authenticated && !busy);
        cloudNewPassword_->setEnabled(authenticated && !busy);
        cloudChangePasswordButton_->setEnabled(authenticated && !busy);
        cloudLeaderboardButton_->setEnabled(
            authenticated && !busy && !passwordResetRequired);
    };
    connect(hostedCloudClient_, &HostedCloudClient::statusChanged,
            this, [this](const QString &message) {
        cloudAuthStatus_->setText(message);
    });
    connect(hostedCloudClient_, &HostedCloudClient::sessionChanged,
            this, [this, refreshCloudControls](const QVariantMap &user) {
        const QString username = user.value(QStringLiteral("username")).toString();
        if (!username.isEmpty()) {
            cloudUsername_->setText(username);
        }
        refreshCloudControls();
    });
    connect(hostedCloudClient_, &HostedCloudClient::busyChanged,
            this, [refreshCloudControls](bool) {
        refreshCloudControls();
    });
    connect(hostedCloudClient_, &HostedCloudClient::leaderboardLoaded,
            this, [this](const QVariantList &entries) {
        QStringList lines;
        for (const QVariant &entry : entries) {
            const QVariantMap row = entry.toMap();
            const QString username = row.value(QStringLiteral("username")).toString();
            const QString displayName = row.value(QStringLiteral("displayName")).toString();
            lines.push_back(QStringLiteral("#%1 %2 (%3) - %4 poin, level %5")
                .arg(row.value(QStringLiteral("rank")).toInt())
                .arg(displayName.isEmpty() ? username : displayName)
                .arg(row.value(QStringLiteral("platform")).toString())
                .arg(row.value(QStringLiteral("points")).toLongLong())
                .arg(row.value(QStringLiteral("level")).toInt()));
        }
        cloudLeaderboard_->setPlainText(lines.isEmpty()
            ? tr("Belum ada data leaderboard.")
            : lines.join(QLatin1Char('\n')));
    });
    connect(cloudLoginButton_, &QPushButton::clicked, this, [this] {
        const QString username = cloudUsername_->text();
        const QString password = cloudPassword_->text();
        cloudPassword_->clear();
        hostedCloudClient_->login(username, password);
    });
    connect(cloudLogoutButton_, &QPushButton::clicked,
            hostedCloudClient_, &HostedCloudClient::logout);
    connect(cloudChangePasswordButton_, &QPushButton::clicked, this, [this] {
        const QString currentPassword = cloudCurrentPassword_->text();
        const QString newPassword = cloudNewPassword_->text();
        cloudCurrentPassword_->clear();
        cloudNewPassword_->clear();
        hostedCloudClient_->changePassword(currentPassword, newPassword);
    });
    connect(cloudLeaderboardButton_, &QPushButton::clicked,
            this, [this] {
        hostedCloudClient_->loadLeaderboard();
    });
    refreshCloudControls();
    hostedCloudClient_->restoreSession();

    auto *saveButton = new QPushButton(tr("Simpan pengaturan"), page);
    connect(saveButton, &QPushButton::clicked, this, [this] {
        saveSettings();
    });
    layout->addWidget(saveButton, 0, Qt::AlignLeft);

    settingsStatus_ = new QLabel(page);
    settingsStatus_->setWordWrap(true);
    layout->addWidget(settingsStatus_);
    layout->addStretch(1);
    return page;
}

void MainWindow::saveSettings()
{
    AppSettings updated;
    updated.tiktokUsername = tiktokUsername_->text().trimmed();
    updated.ytChannelLiveId = ytChannelLiveId_->text().trimmed();
    updated.ytChannelLiveOwner = ytChannelLiveOwner_->text().trimmed();
    updated.ytTargetGoal = ytTargetGoal_->value();
    updated.aiChatResponsesEnabled = aiChatResponsesEnabled_->isChecked();
    updated.geminiModel = geminiModel_->currentText();
    updated.geminiTtsVoice = geminiTtsVoice_->currentText();
    updated.voiceSpeed = voiceSpeed_->currentData().toString();

    QVector<CredentialChange> credentialChanges;
    const auto collectCredential = [&credentialChanges](
        QLineEdit *field,
        QCheckBox *clearBox,
        CredentialId id) {
        const QString value = field->text().trimmed();
        if (clearBox->isChecked()) {
            if (!value.isEmpty()) {
                return false;
            }
            credentialChanges.push_back({id, std::nullopt});
        } else if (!value.isEmpty()) {
            credentialChanges.push_back({id, value});
        }
        return true;
    };
    if (!collectCredential(geminiApiKey_, clearGeminiApiKey_, CredentialId::GeminiApiKey) ||
        !collectCredential(
            deepgramApiKey_, clearDeepgramApiKey_, CredentialId::DeepgramApiKey) ||
        !collectCredential(tiktokApiKey_, clearTiktokApiKey_, CredentialId::TikTokApiKey)) {
        settingsStatus_->setStyleSheet("QLabel { color: #a12622; }");
        settingsStatus_->setText(
            tr("Kosongkan kolom API key sebelum memilih opsi hapus."));
        return;
    }

    try {
        settingsStore_.validate(updated);
        QVector<CredentialChange> previousCredentials;
        if (!credentialChanges.isEmpty()) {
            if (!credentialStore_.isAvailable()) {
                throw std::runtime_error("Windows Credential Manager is unavailable.");
            }
            previousCredentials = credentialStore_.applyChanges(credentialChanges);
        }
        try {
            settingsStore_.save(updated);
        } catch (const std::exception &) {
            if (!previousCredentials.isEmpty()) {
                try {
                    credentialStore_.applyChanges(previousCredentials);
                } catch (const std::exception &) {
                    throw std::runtime_error(
                        "Credential changes could not be rolled back after settings save failed.");
                }
            }
            throw;
        }

        settings_ = updated;
        geminiApiKey_->clear();
        deepgramApiKey_->clear();
        tiktokApiKey_->clear();
        clearGeminiApiKey_->setChecked(false);
        clearDeepgramApiKey_->setChecked(false);
        clearTiktokApiKey_->setChecked(false);
        refreshCredentialStatus();
        settingsStatus_->setStyleSheet("QLabel { color: #176b3a; }");
        settingsStatus_->setText(
            tr("Pengaturan tersimpan; API key dikelola terpisah oleh Windows Credential Manager."));
        statusBar()->showMessage(tr("Pengaturan lokal tersimpan"), 5000);
    } catch (const std::exception &error) {
        settingsStatus_->setStyleSheet("QLabel { color: #a12622; }");
        settingsStatus_->setText(tr("Gagal menyimpan pengaturan."));
        QMessageBox::warning(
            this,
            tr("Pengaturan tidak tersimpan"),
            QString::fromUtf8(error.what()));
    }
}

void MainWindow::refreshCredentialStatus()
{
    const bool available = credentialStore_.isAvailable();
    geminiApiKey_->setEnabled(available);
    clearGeminiApiKey_->setEnabled(available);
    deepgramApiKey_->setEnabled(available);
    clearDeepgramApiKey_->setEnabled(available);
    tiktokApiKey_->setEnabled(available);
    clearTiktokApiKey_->setEnabled(available);
    if (!available) {
        credentialStatus_->setStyleSheet("QLabel { color: #775600; }");
        credentialStatus_->setText(
            tr("Windows Credential Manager tidak tersedia; API key tidak dapat disimpan."));
        return;
    }

    try {
        const auto statusFor = [this](CredentialId id) {
            return credentialStore_.read(id).has_value()
                ? tr("tersimpan")
                : tr("belum disetel");
        };
        credentialStatus_->setStyleSheet("QLabel { color: #444444; }");
        credentialStatus_->setText(
            tr("Windows Credential Manager — Gemini: %1; Deepgram: %2; TikTok: %3.")
                .arg(statusFor(CredentialId::GeminiApiKey))
                .arg(statusFor(CredentialId::DeepgramApiKey))
                .arg(statusFor(CredentialId::TikTokApiKey)));
    } catch (const std::exception &error) {
        credentialStatus_->setStyleSheet("QLabel { color: #a12622; }");
        credentialStatus_->setText(
            tr("Status credential tidak dapat dibaca: %1").arg(QString::fromUtf8(error.what())));
    }
}

void MainWindow::applySettings(const AppSettings &settings)
{
    settings_ = settings;
    tiktokUsername_->setText(settings_.tiktokUsername);
    ytChannelLiveId_->setText(settings_.ytChannelLiveId);
    ytChannelLiveOwner_->setText(settings_.ytChannelLiveOwner);
    ytTargetGoal_->setValue(settings_.ytTargetGoal);
    aiChatResponsesEnabled_->setChecked(settings_.aiChatResponsesEnabled);
    geminiModel_->setCurrentText(settings_.geminiModel);
    geminiTtsVoice_->setCurrentText(settings_.geminiTtsVoice);
    voiceSpeed_->setCurrentIndex(voiceSpeed_->findData(settings_.voiceSpeed));
    refreshCredentialStatus();
    settingsStatus_->setStyleSheet("QLabel { color: #176b3a; }");
    settingsStatus_->setText(tr("Pengaturan diperbarui melalui API lokal."));
}

QWidget *MainWindow::createPage(
    const QString &title,
    const QString &description,
    const QStringList &details,
    bool readyPage)
{
    auto *page = new QWidget(pages_);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(36, 32, 36, 28);
    layout->setSpacing(16);

    auto *heading = new QLabel(title, page);
    QFont headingFont = heading->font();
    headingFont.setPointSize(24);
    headingFont.setBold(true);
    heading->setFont(headingFont);
    layout->addWidget(heading);

    auto *summary = new QLabel(description, page);
    summary->setWordWrap(true);
    layout->addWidget(summary);

    auto *status = new QLabel(
        readyPage ? tr("SHELL NATIVE AKTIF") : tr("BELUM DIPORT"),
        page);
    status->setObjectName(readyPage ? "readyStatus" : "pendingStatus");
    status->setStyleSheet(
        readyPage
            ? "QLabel { color: #176b3a; background: #e6f4ea; }"
            : "QLabel { color: #775600; background: #fff4d6; }");
    status->setMargin(8);
    status->setMaximumWidth(220);
    layout->addWidget(status);

    for (const QString &detail : details) {
        auto *card = new QFrame(page);
        card->setFrameShape(QFrame::StyledPanel);
        auto *cardLayout = new QVBoxLayout(card);
        auto *label = new QLabel(detail, card);
        label->setWordWrap(true);
        cardLayout->addWidget(label);
        layout->addWidget(card);
    }

    layout->addStretch(1);
    return page;
}

} // namespace jule
