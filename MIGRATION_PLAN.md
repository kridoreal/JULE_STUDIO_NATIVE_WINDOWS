# Rencana Migrasi JULE STUDIO ke C++/Qt Native Windows

## 1. Tujuan dan batasan

Memigrasikan aplikasi pada `E:\jule\jule-v3.2.1` menjadi aplikasi desktop Windows berbasis C++20 dan Qt 6 di `E:\jule\jule-native-windows`, dengan fungsi utama, data pengguna, keamanan, dan alur kerja OBS tetap terjaga.

Dokumen ini menjadi rencana kerja untuk implementasi bertahap. Baseline yang dikonfirmasi adalah 3.2.2; sumber hanya dibaca dan kode native ditulis di direktori tujuan. Sumber berada di folder `jule-v3.2.1`, tetapi `package.json` menyatakan versi 3.2.2. Working tree sumber juga memiliki perubahan lokal setelah commit `c284e82`; migrasi harus menggunakan kode kerja tersebut tanpa menghapus atau mengubahnya.

### Status implementasi native saat ini

- Versi native yang disiapkan untuk rilis awal adalah `0.0.1`; baseline fitur proyek sumber tetap `3.2.2`.
- Shell Qt Widgets dengan penguncian single-instance dan system tray, pengaturan lokal non-rahasia, Labirin lokal, Voting, Quiz, Siapa, serta antrean Media Share lokal dengan UI, aksi HTTP, validasi URL, dan state overlay sudah ditulis.
- Hasil game Labirin, Siapa, dan antrean/riwayat Media Share disimpan atomik di file lokal; leaderboard/statistik game memakai riwayat lokal terbatas. Ini bukan pengganti repository cloud atau integrasi reward points.
- Compatibility server awal memakai `QTcpServer` untuk aset overlay, health degraded, subset API konfigurasi, API Labirin/Siapa, aksi Quiz/Voting/Siapa, antrean Media Share dasar, simulasi chat/gift/member/follow dan recent messages, serta SSE state/chat. Kedua endpoint simulasi chat merutekan input ke game lokal yang aktif; `/api/bot/simulate-chat` tetap bukan command router umum dan tidak memberi author simulasi hak owner/mod. API key Gemini/Deepgram/TikTok menggunakan Windows Credential Manager dan tidak disimpan di JSON; konektor platform dan event live asli belum ada. Ini belum mencakup WebSocket atau seluruh kontrak Express lama.
- Server diikat hanya ke loopback dengan port dinamis; URL Browser Source aktif ditampilkan di status bar.
- Semua 78 aset OBS Browser Source dari sumber tersedia di `resources/overlay/`; server native baru mendukung sebagian kontrak runtime yang dipakai aset tersebut.
- Build Release Windows, delapan target CTest, staging, dan unggah artifact berhasil pada GitHub Actions run `50028994212` untuk fitur Voting; build tag `v0.0.1` berhasil pada run `50021905244` untuk commit fondasi `353a321`. Quiz dan Siapa ditambahkan setelah run tersebut dan belum tervalidasi di CI; tag `v0.0.1` tetap menunjuk ke commit fondasi tersebut.
- **Migrasi seluruh fitur belum selesai.** Lulus build/tes fondasi tidak berarti parity dengan sumber 3.2.2.

### Matriks parity fitur sumber 3.2.2

| Area sumber | Cakupan yang harus dipertahankan | Status native saat ini |
|---|---|---|
| Startup, health, pengaturan, keamanan perangkat | Lifecycle, single-instance, tray, konfigurasi, integrasi, secure storage, diagnostics | Parsial: shell/tray, sejumlah pengaturan dan Credential Manager tersedia; lifecycle bot mengontrol satu platform per sidecar. Konfigurasi dan diagnostics belum seluruhnya dipindahkan. |
| Dashboard dan navigasi | Pusat Siaran, Hadiah, Aktivitas/Notifikasi, Chat Live, Game Interaktif, Peringkat/Poin, Interaction War, Throwables, Audio/Transkripsi, Media Share, OBS, Pengaturan, Log | Parsial: halaman native Media Share menyediakan antrean lokal dan kontrol dasar, halaman Throwables mengelola katalog/pengaturan/posisi pemain lokal; halaman Live dan beberapa area lain masih placeholder. |
| Live platform dan bot | Connector TikTok/YouTube, chat/viewer, normalisasi event, reconnect, queue, bot lifecycle, AI response dan command routing | Parsial: sidecar menormalkan chat/gift/follow/share/like TikTok dan chat/Super Chat/Super Sticker/member YouTube; halaman Live menampilkan koneksi, retry, sesi, viewer count, event terakhir dan hitungan event. Uji nyata baca-saja melalui native pada YouTube `rFZHOHl-L8A` terhubung dan menerima 75 chat/30 detik. TikTok `felixirwansaputra` terhubung; sampel native 30 detik menerima chat/gift/follow/like/share (6/6/1/3/1), dan sampel lanjutan 60 detik menerima chat/gift/like (7/9/6). Viewer count tidak tampak di state native pada sampel itu, walau probe sidecar terpisah menerima pembaruan viewer; parity metrik viewer native masih perlu investigasi. Event live nyata kini terverifikasi end-to-end sampai server native, tetapi pemulihan setelah provider benar-benar putus, multi-platform, dan seluruh command sumber belum diverifikasi/selesai. Sidecar menyegarkan sesi YouTube untuk continuation usang, memakai polling serial/backoff berjitter, dan native mencoba restart maksimal lima kali bila sidecar crash. Chat live yang diterima memakai jalur yang sama dengan simulasi untuk game aktif, Quiz/TTS, dan command `!saldo`, `!lempar`, `!items`, `!iteminfo`; event ID dipakai untuk deduplikasi/transaksi. AI opsional memublikasikan hasil ke overlay/Singer, bukan ke chat platform. |
| Cloud, account, dan points | Cloud sign-in/session, tenant authorization, balance, transaksi, leaderboard, retry/idempotency | Login Hosted API Staging, pemulihan/refresh sesi, ganti kata sandi, logout, penyimpanan sesi di Windows Credential Manager, leaderboard, lookup saldo, transaksi tunggal/batch 1–50, dan retry terbatas/idempotency tersedia. `!saldo`, `!lempar`, serta reward Quiz pada chat live dan simulasi memakai Hosted API; lemparan berbayar memerlukan event ID dan ID platform stabil, mereservasi antrean/cooldown sebelum debit, menyimpan history, lalu menerbitkan event overlay. Refund dicoba bila dispatch lokal gagal. Reward Labirin, Quiz, SIAPA, TTS, Voting (2 poin pada vote pertama), dan Warzone (10 poin join/500 champion) memakai transaksi idempotent; Interaction War memublikasikan aksi berbayar setelah debit terkonfirmasi dan mencoba refund jika persistence gagal. Seluruh 27 target CTest dan 8 subtes sidecar Node.js lulus lokal, termasuk acceptance aplikasi dengan direktori data kosong; transaksi Hosted API nyata belum dijalankan karena perlu identitas test Staging dan persetujuan mutasi saldo. Finish Labirin serta hasil/stop SIAPA menggunakan batch maksimum 50. Reward game lain dan sync umum belum dipindahkan. Guard menolak target Production, privileged key, serta direct database URL. Jangan menghubungkan native langsung ke Supabase dengan privileged credential. |
| Games dan interaksi | Labirin, Quiz, Siapa, Warzone, TTS, Interaction War, Voting, Story, reward/command integration | Parsial: Labirin lokal dengan riwayat file dan hadiah poin join/finish ke Hosted API, Voting, Quiz lokal, Siapa lokal, engine Warzone native, serta TTS native tersedia. Reward Voting dan Warzone sekarang terhubung ke Hosted API dengan kunci idempotensi dan tes jumlah/identitas; TTS memproses jawaban live dan simulasi, kata baru di-commit setelah reward cloud idempotent sukses atau terdeteksi duplikat. Engine mereservasi kata selama request tertunda, menolak klaim bersamaan atas kata yang sama, dan menahan transisi ronde sampai reward tertunda selesai. TTS juga memiliki pengumpulan/voting tema, crossword lokal, generator puzzle Gemini dengan validasi dan fallback offline, bank kata 4–10 huruf, pilihan 5–8 kata per ronde, regenerate/reset, anti-repeat, transisi otomatis, pengungkapan jawaban, layar penyelesaian, dan pengaturan persisten. Interaction War memiliki setting/riwayat atomik, deduplikasi event persisten, dan debit-sebelum-publish untuk item berbayar. Story memiliki penyimpanan atomik daftar/load dan generator Gemini yang hasilnya divalidasi, disimpan, lalu dijalankan. Seluruh 24 target CTest lulus; transaksi Hosted API nyata, koneksi live, dan panggilan Gemini end-to-end masih perlu diuji. Overlay/SSE hanya menampilkan state publik yang sesuai. Singer memiliki toggle/event filters/settings persisten dan deduplikasi dasar; voice/template, efek suara, dedup combo gift, reward cloud untuk game lain, dan fitur lanjutan masih belum dipindahkan. |
| Audio, AI, dan speech | Gemini/TTS, Singer queue, provider audio, Deepgram transcription/voice assistant, caption dan device handling | Windows SAPI dasar, Singer queue, dan fondasi microphone capture + relay Deepgram native tersedia. Format mikrofon fallback kini dikonversi ke PCM 16-bit dengan rate/channel perangkat diteruskan ke Deepgram; Gemini/voice assistant, runtime audio lengkap, dan transkripsi end-to-end nyata masih memerlukan verifikasi perangkat/key. |
| Media Share dan Throwables | Provider media, validasi/security, queue/history/playback, throwable state/effects | Parsial: antrean/history Media Share lokal atomik, URL YouTube/TikTok/Spotify canonicalization, dan kontrol dasar tersedia; Throwables memiliki katalog default, CRUD item, settings, schema store v3, posisi custom, roster dari chat live/simulasi, resolusi target lintas platform, `!items`/`!iteminfo`, `!saldo` dan lemparan berbayar live/simulasi melalui Hosted API, history atomik, reservasi queue/cooldown, refund best-effort, SSE, throw overlay, dan UI native. Lemparan berbayar memerlukan sesi cloud aktif, `platformUserId` dan `eventId` stabil; transaksi/stream platform live nyata belum diuji. Playback provider/OBS, metadata, moderation, dan beberapa fitur sumber belum dipindahkan. |
| OBS, overlay, dan realtime | 78 aset, konfigurasi/profil, event payload, HTTP, SSE, WebSocket, static asset routing | Parsial: aset tersedia dan server loopback mendukung subset HTTP/SSE; WebSocket serta banyak endpoint, profile dan event belum kompatibel. |
| Data lokal dan migrasi | Preferensi/state fitur, cache/queue yang diperlukan, format berversi, backup/restore, migrasi aman | Parsial: settings dan riwayat native ditulis atomik. Importer memverifikasi envelope/checksum `jule-feature-data.json`, hanya membaca allowlist `settings.application.config`, menyediakan dry-run, validasi, backup, dan no-op saat nilai sama. Validasi lokal pada salinan sementara data v3.2.1: dry-run tidak menulis; impor mengubah 3 field yang didukung, membuat backup yang cocok dengan settings sebelum migrasi, dan pengulangan idempotent. File sumber, `.env`, state, serta profil asli tidak diubah. Credential, game history, overlay profiles, cache, dan schema yang tidak dipetakan tidak diimpor; migrasi ke profil pengguna sebenarnya belum dilakukan. |
| Lisensi dan release | License status/verifikasi, diagnostics, installer/portable, update dan clean-profile acceptance | Build Release dari tag `v0.0.1` (commit `353a321f79a43a7320d6e4c045eaa3aec5181473`) menghasilkan binary SHA-256 `3E349C6B365AC98CD8CB34D5BC1134B60C28FFE37359DC7357C352AB550C3BF3`; source HEAD dibangun sebagai `0.0.2` sementara (bukan tag/rilis) menghasilkan `2E72F69F48247092DFFE3886F74AA0FDF8B9B10D291F5FFA71E8E5A9B725CCBD`. Installer Inno untuk keduanya lulus install `0.0.1` → upgrade `0.0.2` → downgrade `0.0.1` → uninstall; executable yang terpasang cocok dengan hash versi masing-masing dan hash settings/marker pada profil terisolasi tetap sama. `0.0.2` berhasil start pada profil sementara. Ini memverifikasi retensi file, bukan kompatibilitas schema saat aplikasi lama membaca data baru: parser `0.0.1` menolak key `ttsSettings`/`singerSettings` yang dapat disimpan `0.0.2`, sehingga downgrade setelah fitur tersebut dipakai belum aman dan tetap menjadi release gate. Portable ZIP dan installer kedua versi berhasil dibuat lokal. Workflow sekarang mengemas teks lisensi LGPLv3 Qt, SBOM Qt Base/Multimedia, lisensi Node.js versi runner, inventaris lockfile seluruh 60 paket runtime, serta teks lisensi pengganti untuk tiga paket yang tidak menyertakan file upstream pada npm; file lisensi AGPL upstream tetap dipertahankan. Qt SBOM memuat alternatif lisensi, jadi dasar aktual dan kewajiban corresponding source masih perlu diverifikasi. `npm audit --omit=dev` sebelumnya melaporkan 0 advisory, tetapi `tiktok-live-connector@2.6.0` dan `tiktok-live-proto@0.2.4` berlisensi AGPL-3.0-only; integrasi proses terpisah bukan kesimpulan hukum. Tidak ada LICENSE tingkat proyek. Distribusi publik tetap diblokir sampai kewajiban AGPL/Qt, lisensi proyek, dan kelengkapan notice/source ditinjau secara kompeten. Pemindaian lokal tidak menemukan nama file credential atau pola secret berkeyakinan tinggi. ISCC 6.7.3 diverifikasi dengan SHA-256; signed publish memerlukan tag cocok dan kedua PFX secrets. Integrasi GitHub Actions sebelumnya mengembalikan 404, jadi belum ada run/artifact CI aktual. Acceptance profil Windows bersih, verifikasi signer, update otomatis, dan `/api/health` (masih `503 degraded`) tetap terbuka. |

Matriks ini adalah definisi kerja parity, bukan pengecualian permanen. Area hanya boleh ditandai selesai setelah perilaku native dan kontrak UI/API/event terkait lulus tes/acceptance yang sesuai. Aset statis yang sudah disalin tidak dihitung sebagai migrasi runtime.

### Kondisi awal yang teramati

- Baseline migrasi yang dikonfirmasi adalah JULE STUDIO 3.2.2 (`package.json`); nama folder snapshot sumber masih `jule-v3.2.1`, jadi jangan gunakan nama folder sebagai nomor versi rilis.
- Dashboard saat ini memakai React/TypeScript dan Vite.
- Runtime utama adalah Node.js/CommonJS dengan Express, API, konektor live chat, permainan, audio/TTS, layanan data, dan state lokal.
- Electron menjalankan server lokal dan membuka jendela desktop; ada preload bridge dan pemeriksaan identitas/health server.
- Overlay OBS merupakan halaman HTML/CSS/JavaScript tersendiri dan bergantung pada URL/API/event dari aplikasi.
- Persistensi terdiri dari file lokal dan hosted JULE API untuk autentikasi/fitur cloud tertentu; Supabase tetap berada di belakang hosted API.
- Sudah ada test suite luas untuk API, game, overlay, penyimpanan, autentikasi, dan integrasi.
- Audit penyimpanan sumber mencatat pekerjaan yang belum tuntas pada pemulihan/sinkronisasi, backup, isolasi tenant, serta verifikasi secure storage dan clean-profile Windows. Risiko ini harus dibawa ke acceptance native, bukan dianggap selesai oleh perpindahan bahasa.

## 2. Prinsip migrasi

1. **Porting bertahap, bukan rewrite sekaligus.** Pertahankan kontrak API dan perilaku yang sudah digunakan dashboard, overlay, serta klien lain.
2. **Native UI untuk aplikasi desktop.** Gunakan Qt Widgets untuk dashboard berbasis panel/form; evaluasi QML hanya bila prototipe membuktikan kebutuhan animasi/interaksi yang sulit dipenuhi Widgets.
3. **Overlay OBS tetap web.** OBS Browser Source memerlukan konten browser; pertahankan HTML/CSS/JS dan URL kompatibilitasnya. Jangan mengganti overlay dengan widget Qt.
4. **Node hanya sebagai jembatan sementara.** Boleh membungkus runtime lama sebagai sidecar saat native shell/API dasar dibuat, tetapi tetapkan modul dan tanggal keluar sidecar. Target akhir adalah runtime aplikasi native.
5. **Tidak mengubah backend/cloud sebagai bagian rewrite desktop.** Gunakan hosted API yang ada dan jangan menaruh akses database privileged di aplikasi.
6. **Data dan rahasia diperlakukan terpisah.** Migrasi data harus eksplisit, dapat diulang, memiliki backup/rollback, dan tidak menyalin `.env`, key, token, kredensial, file `state`, cache, atau data runtime ke repository/build.
7. **Fitur dipindah setelah kontrak dan uji perilakunya diketahui.** Test lama menjadi acuan perilaku; tambahkan integration/acceptance tests native yang setara.

## 3. Arsitektur target yang disarankan

```text
JULE Studio (Qt 6 / C++20)
  ├─ UI desktop (Qt Widgets, model/view, Qt Multimedia bila sesuai)
  ├─ Application services / use-cases
  ├─ Domain modules (chat, commands, games, points, media share, TTS, ...)
  ├─ Adapters
  │    ├─ TikTok / YouTube live connectors
  │    ├─ Hosted JULE API / Supabase Auth
  │    ├─ Gemini / Deepgram / provider TTS
  │    └─ Windows secure storage (DPAPI atau Windows Credential Manager)
  ├─ Local storage (versi skema, migrasi, atomic write, backup/restore)
  └─ Local HTTP + WebSocket/SSE compatibility service
       └─ static OBS overlay assets (HTML/CSS/JS)
```

- Bangun dengan CMake dan Qt 6 yang masih didukung saat implementasi dimulai; gunakan C++20, target Windows x64, dan lock versi dependency/build environment.
- Pisahkan `domain`, `application`, `infrastructure`, `desktop`, dan `tests`; jangan menaruh logika bisnis di widget atau controller UI.
- Definisikan DTO JSON dan kontrak event sebagai compatibility layer. Pertahankan endpoint seperti `/api/*`, `/overlay/*`, health/status, serta bentuk event chat/SSE yang masih dibutuhkan overlay.
- Untuk server lokal, vertical slice saat ini menggunakan `QTcpServer` dengan parser HTTP terbatas dan SSE; belum ada dukungan WebSocket. Lakukan validasi build, request fragmentation, batas ukuran, traversal, origin/host, serta kontrak overlay di CI sebelum memperluas endpoint.
- Gunakan Qt Network untuk klien HTTP/WebSocket jika cocok. Pisahkan setiap provider eksternal di belakang interface agar perubahan SDK tidak merembet ke domain.
- Simpan konfigurasi non-rahasia dalam format berversi di direktori user data Windows. Simpan kredensial hanya dengan mekanisme OS-backed; kegagalan enkripsi/dekripsi harus terlihat dan tidak boleh jatuh kembali ke plaintext.
- Gunakan OpenSSL/libsodium atau pustaka teruji yang dipilih untuk verifikasi Ed25519; jangan membuat implementasi kriptografi sendiri.

### Keputusan teknis awal yang harus dibuktikan

- Apakah API TikTok dan YouTube yang sekarang dipakai dapat diganti dengan SDK/API resmi/terpelihara untuk C++ tanpa kehilangan event yang digunakan. Jangan mengandalkan implementasi signing tidak resmi tanpa evaluasi kompatibilitas, ketentuan provider, dan risiko pemeliharaan.
- Server HTTP/SSE lokal awal sudah mengikat loopback dengan port dinamis; WebSocket dan pemeriksaan identitas runtime masih harus diputuskan dan diuji sebelum kompatibilitas penuh.
- Apakah Qt Multimedia mencukupi untuk playback dan perangkat audio target; jika tidak, pilih backend audio yang teruji sebelum port modul Singer/TTS.
- Lisensi Qt dan dependency pihak ketiga, termasuk kebutuhan distribusi komersial, harus ditinjau sebelum rilis.

## 4. Pemetaan sistem dan prioritas

| Area | Kondisi sumber | Strategi migrasi | Prioritas |
|---|---|---|---|
| Startup, lifecycle, tray, single-instance, health check | Electron main process mengelola server dan jendela | Ganti dengan Qt `QApplication`, single-instance guard, tray, shutdown terkontrol, health/identity check | P0 |
| Dashboard | React/TypeScript dengan banyak panel | Buat shell navigasi dan komponen Qt, migrasikan panel per domain; pertahankan backend contract sementara | P0-P2 |
| API dan realtime | Express, REST, SSE, WebSocket/event hub | Dokumentasikan kontrak; implementasi native service dan adapter klien/overlay secara bertahap | P0-P2 |
| Live chat | TikTok/YouTube, normalisasi pesan, reconnect, event | Proof of concept konektor lebih awal; port normalisasi/event queue/retry sesudah kelayakan provider | P0 |
| Bot, commands, points, voting, quiz, story, games | Banyak modul terpisah dan stateful | Port domain/use-case satu per satu dengan fixture dan test pembanding | P1-P3 |
| Media Share dan Throwables | Queue, provider, aturan, riwayat, overlay | Pertahankan model status/validasi; pisahkan engine dari presentasi. Throwables katalog/settings telah dimulai; lanjutkan dengan test perintah/trigger dan parity queue/persistence | P2 |
| Audio, TTS, Singer, speech captions | Beberapa provider dan streaming Deepgram | Uji playback/audio device dan streaming lebih awal; adapter per provider | P1 |
| Local settings/state | JSON lokal, penyimpanan atomik, state fitur | Implementasi reader kompatibilitas dan migrator berversi dengan backup/rollback | P0 |
| Cloud auth/points | Hosted API, session store OS-backed, sync terbatas | Panggil hosted API dari native service; port refresh/session/error/retry sesuai kontrak | P1 |
| Lisensi | Verifikasi lokal Ed25519 dan status lisensi | Pertahankan format/semantik, port verifikasi melalui library teruji dan test vector | P1 |
| OBS overlays | Static web assets + endpoint/event lokal | Tetap HTML/CSS/JS; verifikasi semua URL, SSE/WebSocket, audio, aset dan ukuran canvas | P0 |
| Packaging/update | Electron Builder, portable/installer Windows | Ganti pipeline dengan CMake + installer (WiX/Qt Installer Framework atau pilihan yang disetujui); signing dan update plan | P3 |

P0 adalah prasyarat arsitektur dan feasibility; P1 fitur dasar; P2 fitur interaktif; P3 distribusi dan pelepasan.

## 5. Rencana fase dan hasil kerja

Estimasi berikut adalah rentang kasar untuk satu engineer berpengalaman, belum termasuk review produk, penerbitan credential provider, dan waktu menunggu pihak ketiga. Perbarui setelah feasibility spike.

### Fase 0 — Baseline, kontrak, dan keamanan (1–2 minggu)

- Tetapkan versi sumber acuan dan buat inventory fitur/API/event yang masih didukung.
- Jalankan serta rekam baseline build, lint, test, startup, dan penggunaan memori dari instalasi sumber yang bersih.
- Tandai contract tests untuk API, event chat, overlay, penyimpanan, auth, lisensi, dan shutdown.
- Buat daftar data lokal yang wajib dipertahankan dan lokasi data Windows yang resmi.
- Tinjau dependency/licensing dan dokumentasikan cara membangun ulang secara konsisten.

**Exit:** versi baseline disepakati; setiap fitur prioritas memiliki pemilik, kontrak, dan test/acceptance yang dapat dijalankan.

### Fase 1 — Feasibility spikes dan desain detail (1–2 minggu)

- Buat prototipe Qt minimal: startup, tray, logging, single-instance, clean shutdown, user-data path, dan secure-storage proof pada Windows.
- Uji local HTTP, WebSocket/SSE, port binding, runtime identity, serta konsumsi overlay OBS yang ada.
- Uji konektor live chat dan streaming audio/TTS yang paling berisiko; verifikasi ketersediaan provider/dependency dan batasannya.
- Putuskan library jaringan/audio/crypto, packaging, kebijakan port, dan apakah Node sidecar diperlukan sementara.

**Gate:** bila live connector tidak punya jalur native yang dapat dipelihara, putuskan secara eksplisit antara sidecar sementara yang dibatasi, mengganti provider, atau mengurangi scope; jangan lanjut menghapus Node atas dasar asumsi.

### Fase 2 — Fondasi repository native dan aplikasi desktop (2–3 minggu)

- Inisialisasi CMake, Qt, konfigurasi Debug/Release, warning policy, formatting, test runner, dan CI Windows.
- Implementasi logging, error reporting, konfigurasi, user-data paths, shutdown/lifecycle, single-instance, tray, dan secure storage.
- Buat Qt shell navigasi dengan halaman status, koneksi, pengaturan, dan diagnosa.
- Bila dibutuhkan untuk menjaga rilis antara, jalankan server lama sebagai sidecar terbatas; UI web lama hanya menjadi jembatan sementara dan bukan target akhir.

**Exit:** clean install dapat start/stop, menyimpan preferensi non-rahasia di lokasi user data, gagal aman jika secure storage tidak tersedia, serta tidak mengambil alih server yang identitasnya tidak terverifikasi.

### Fase 3 — Compatibility service dan data lokal (2–4 minggu)

- Definisikan schema/versioning untuk settings, overlay profiles/state, game history, queue, dan instalasi.
- Port file I/O dengan atomic replace, validasi input, serialisasi operasi, backup korupsi, dan error yang terlihat.
- Implementasikan local API/realtime minimum untuk health, subset konfigurasi non-rahasia, hasil/statistik Labirin lokal, start/stop bot, dan event chat.
- Tulis migrator sumber-ke-target yang idempotent, dry-run, membuat backup sebelum perubahan, melaporkan item gagal, dan tidak menghapus data sumber.
- Verifikasi kompatibilitas endpoint serta payload yang dipakai dashboard/OBS sebelum memindahkan engine.

**Exit:** salinan data uji dari sumber dapat dibaca native tanpa kehilangan nilai; migrasi ulang aman; overlay masih bisa tersambung.

### Fase 4 — Cloud, auth, lisensi, dan integrasi provider (3–5 minggu)

- Port client hosted API, login/register/session refresh/logout, tenant authorization, retry/backoff, idempotency, serta state offline/pending yang sudah ditetapkan.
- Pastikan aplikasi tidak membuat koneksi Supabase privileged langsung dan konfigurasi runtime hanya menerima field publik yang diizinkan.
- Port license validation dengan public key yang sama formatnya dan test vectors yang sudah diverifikasi.
- Port konektor TikTok/YouTube dan event normalization jika feasibility gate lulus; jika tidak, selesaikan strategi adapter/sidecar lebih dulu.
- Port Gemini, Deepgram, TTS dan audio secara adapter; rahasia hanya masuk secure store/device-local.

**Exit:** operasi auth/points yang diwajibkan lulus test mock dan Staging dengan isolasi tenant; kredensial tidak ada di log, renderer, file biasa, maupun installer.

### Fase 5 — Domain dan dashboard per irisan (4–8 minggu)

Migrasikan vertical slice agar UI dan engine dapat diuji bersama:

1. Status sistem, pengaturan umum, start/stop bot, dan live chat.
2. Commands, points, leaderboard, voting, quiz/story, serta game (Labirin, Siapa, Warzone, TTS, Interaction War).
3. Media Share, Throwables, Singer/TTS, speech transcription/captions, statistik, dan panel manajemen lainnya.

Untuk setiap slice: definisikan model domain → adapter/persistence → use-case → UI → test parity. Hindari mem-port banyak layar tanpa backend dan acceptance criteria.

**Exit:** semua fitur yang disepakati pada inventory memiliki status `ported`, `retained web`, atau `deferred` yang disetujui; tidak ada fitur diam-diam dianggap selesai.

### Fase 6 — Cutover, installer, dan stabilisasi (2–4 minggu)

- Jalankan regression, clean-profile, restart/update, soak, reconnect, recovery, dan stress tests.
- Bangun installer/portable x64, tetapkan code signing, versioning, crash logs, update/rollback, dan uninstall/data-retention policy.
- Jalankan acceptance OBS dengan URL nyata lokal dan profile OBS bersih.
- Rilis pilot berdampingan dengan versi lama; jangan menghapus/mengubah data versi lama sebelum backup dan rollback diuji.
- Hapus sidecar Node hanya setelah semua dependency runtime yang diperlukan telah diganti dan parity gate lulus.

**Estimasi total awal: 13–28 minggu untuk satu engineer**, dengan ketidakpastian terbesar pada konektor TikTok/YouTube, audio realtime, cakupan UI, dan migrasi data. Ini bukan komitmen jadwal; revisi sesudah Fase 1.

## 6. Strategi data dan cutover

1. Pilih satu user-data root Windows (mis. `%LOCALAPPDATA%` untuk data aplikasi atau `%APPDATA%` untuk data roaming—putuskan berdasarkan kebutuhan); jangan simpan state writable di folder instalasi.
2. Inventarisasi skema dan ukuran file sumber tanpa mencetak atau mengirim isi credential.
3. Buat backup lokal berakses terbatas sebelum migrasi; simpan checksum dan versi migrator.
4. Implementasikan dry-run yang menampilkan jumlah file/record dan konflik, bukan nilai rahasia.
5. Migrasikan preferensi/state non-rahasia per kategori; pindahkan rahasia hanya melalui jalur dekripsi/enkripsi OS yang teruji.
6. Verifikasi count, checksum untuk file yang dapat dibandingkan, schema validation, dan perilaku UI. Berikan laporan sukses/gagal per item.
7. Pertahankan backup dan sumber selama masa pilot. Rollback harus bisa kembali ke build lama tanpa menulis balik format native secara tidak kompatibel.
8. Definisikan ownership tenant/profile sebelum menggabungkan atau memulihkan data lokal; jangan mencampur data beberapa streamer.

## 7. Risiko utama dan mitigasi

| Risiko | Dampak | Mitigasi / keputusan |
|---|---|---|
| Konektor live mengandalkan paket Node/provider yang tidak tersedia di C++ | Kehilangan chat/event atau biaya pemeliharaan tinggi | Feasibility spike pertama; adapter boundary dan strategi sidecar/provider harus diputuskan sebelum port penuh |
| Kontrak API/event berubah saat backend ditulis ulang | Dashboard/OBS/klien rusak | Contract tests, golden fixtures, versioning, dan kompatibilitas endpoint/payload |
| Kehilangan atau pencampuran state lokal | Histori/pengaturan streamer hilang atau bocor lintas profil | Backup, dry-run, migrator idempotent, identity binding, rollback, tes multi-profile |
| Secure storage gagal setelah restart atau pada instalasi baru | Login/API credentials tidak dapat dipakai | Uji DPAPI/Windows Credential Manager pada proses dan profil bersih; tidak ada plaintext fallback |
| Perbedaan threading/reconnect/event burst | UI macet, event hilang, atau duplikasi points | Queue berbatas, backpressure, idempotency, cancellation, stress dan soak tests |
| Perbedaan audio, device, codec, dan izin mikrofon | TTS/transcription tidak konsisten | PoC perangkat/audio lebih awal dan matriks hardware Windows |
| Ketergantungan Qt/dependency, lisensi, ukuran aplikasi | Rilis tertahan atau distribusi tidak sesuai | Review lisensi dan ukuran packaged build sebelum memilih modul |
| Fitur lama tertinggal selama port UI | Native build tampak siap tetapi belum feature-complete | Feature inventory dengan status dan sign-off per slice |
| Perbaikan audit storage lama tertutup oleh rewrite | Risiko keamanan/recovery berulang | Jadikan backup/restore, tenant isolation, restart persistence, clean-profile sebagai release gates |

## 8. Kriteria selesai (release gates)

- Build release reproducible pada Windows x64; CI menjalankan configure, build, unit tests, dan packaging checks.
- Tidak ada Node/Electron runtime yang diperlukan pada target akhir kecuali pengecualian sidecar yang disetujui dan dibatasi.
- Start/stop, single-instance, crash/shutdown, restart, serta server identity berfungsi pada clean Windows profile.
- Secure storage bertahan lintas restart/proses; tidak ada fallback plaintext dan tidak ada rahasia dalam installer, log, atau konfigurasi yang diekspos ke UI.
- Seluruh fitur prioritas yang disetujui lulus acceptance dan parity tests; endpoint/event OBS tetap kompatibel atau perubahan URL disetujui.
- Migrasi data lulus backup/restore dan rollback test, termasuk input rusak/parsial; kegagalan dilaporkan eksplisit.
- Auth/tenant separation diuji dengan fixture multi-tenant dan Staging test yang disetujui; operasi tidak pernah menuju environment yang tidak ditentukan.
- Reconnect, duplicate events, idempotent points, SSE/WebSocket disconnect, audio streaming, serta penggunaan CPU/memori memiliki baseline dan ambang yang disepakati.
- Installer/portable, update, uninstall, code signing, dan kebijakan retensi data diuji dari profil bersih.

## 9. Langkah berikutnya yang direkomendasikan

1. Pertahankan perubahan lokal sumber 3.2.2; jangan menyalin `.env`, konfigurasi Staging, secret/binary runtime, `node_modules`, output build, atau state pengguna.
2. Jalankan workflow GitHub Actions untuk memverifikasi paket portable/installer dan smoke install/uninstall; siapkan sertifikat code-signing PFX sebagai Actions secrets hanya jika ingin menandatangani dan mengunggah published release.
3. Uji dry-run migrator pada salinan yang sudah dibackup, kemudian impor hanya setelah hasil field yang cocok disetujui; importer sengaja tidak memindahkan riwayat/state yang belum punya pemetaan native.
4. Lengkapi clean-profile acceptance, audit lisensi, crash/restart serta rollback lintas versi/schema. Updater online belum diimplementasikan; rollback saat ini manual melalui installer versi sebelumnya.
5. Lanjutkan parity fitur yang masih terbuka di matriks; keberhasilan packaging tidak berarti runtime sudah feature-complete.

## Lampiran: area sumber untuk ditinjau saat membuat inventory

- Dashboard: `src/client/`
- API, runtime, domain, data, dan integrasi: `src/server/`
- Desktop shell lama: `electron/`
- OBS Browser Source: `public/overlay/`
- Kontrak perilaku: `test/`
- Database/API dan auth cloud: `supabase/` serta dokumentasi integrasi

Jangan menyalin `.env`, file konfigurasi staging lokal, `node_modules`, output build (`dist/`, `dist-electron/`), direktori state/runtime, kredensial, atau riwayat Git sumber sebagai bagian dari migrasi awal.
