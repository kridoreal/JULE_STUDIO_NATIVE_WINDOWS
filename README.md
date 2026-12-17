# JULE STUDIO Native Windows

Native Windows **v0.0.1** berbasis C++20/Qt untuk migrasi JULE STUDIO dengan baseline sumber **3.2.2**. Direktori ini berisi fondasi aplikasi desktop Qt dan aset OBS yang dipertahankan dari sumber. Ini belum merupakan port fitur penuh dan belum menggantikan aplikasi 3.2.2 yang sedang digunakan.

## Status implementasi

- **Sudah ada:** executable Qt Widgets dengan penguncian single-instance dan system tray (jendela dapat disembunyikan tanpa menghentikan server), navigasi native, direktori data pengguna, pengaturan non-rahasia dengan schema berversi/atomic save, Labirin lokal dengan riwayat/leaderboard atomik dan hadiah poin join/finish melalui Hosted API, Voting lokal, Quiz lokal dengan generator soal Gemini opsional dan hadiah poin jawaban benar melalui Hosted API, game survival Siapa dengan lobby, round schedule, eliminasi, scoring sesi, hadiah poin join/hasil melalui Hosted API, serta riwayat/leaderboard lokal atomik, antrean Media Share lokal untuk URL YouTube/TikTok/Spotify, serta katalog item, pengaturan overlay, roster pemain simulasi, posisi custom pemain dan riwayat test Throwables yang divalidasi dan disimpan atomik. Login JULE Cloud Staging, pemulihan/refresh sesi, logout, ganti kata sandi, leaderboard, dan pembacaan saldo akun platform tersedia; sesi disimpan melalui Windows Credential Manager. Perintah simulasi `!saldo` memerlukan sesi cloud aktif dan ID platform stabil (untuk TikTok/YouTube). Throwables juga dapat mengirim test throw ke overlay lokal dengan posisi custom atau slot arena deterministik. UI, API lokal, chat simulasi, dan subset state overlay tersedia untuk fitur yang telah dipindahkan.
- Windows SAPI tersedia melalui endpoint loopback untuk enumerasi voice dan sintesis WAV; antrean Singer native memutar hasil sintesis dengan pause, resume, skip, dan clear.
- Engine Warzone native tersedia untuk lobby, deploy, fase eliminasi, dan champion.
- Fondasi Interaction War dan Story native tersedia melalui API/state lokal.
- Fondasi Singer native tersedia untuk antrean prioritas, pengumuman event live yang dinormalisasi, filter kata kasar/dedup chat dasar, dan pemutaran audio Windows; event toggles, konfigurasi, dedup combo, dan perilaku sumber lainnya belum dipindahkan.
- Speech transcription native dasar tersedia melalui Qt microphone capture dan relay Node/Deepgram; API key disimpan via Windows Credential Manager.
- Fondasi konektor TikTok/YouTube tersedia melalui sidecar Node lokal yang dikontrol Native C++; memerlukan Node.js dan dependency npm. Koneksi live nyata dan normalisasi seluruh event belum diverifikasi.
- Engine TTS native mencakup tema/ronde, crossword lokal, generator puzzle Gemini dengan validasi dan fallback offline, rak huruf bersama 4–10 huruf, timer, jawaban chat, leaderboard, transisi otomatis, regenerate/reset, serta pengaturan lokal persisten termasuk jumlah kata 5–8. Fallback menghindari pengulangan selama kata unik masih tersedia; reward cloud dan verifikasi generator Gemini end-to-end masih tertinggal.
- **Dipertahankan:** 78 file OBS Browser Source di `resources/overlay/`.
- **Belum ada:** WebSocket, backend/runtime umum, koneksi live TikTok/YouTube yang terverifikasi end-to-end, bot/command router umum, reward points untuk game selain Labirin, Quiz, dan Siapa, sinkronisasi points umum, parity penuh audio/TTS dan provider, playback/provider metadata/moderasi/pembayaran Media Share, trigger live/pemain dan riwayat live Throwables, serta game selain Labirin, Voting, Quiz, dan Siapa. Konfigurasi Hosted API dikunci ke project Staging yang disetujui dan menolak Production, privileged key, serta URL database langsung. Throwables menerima lemparan berbayar dari chat simulasi setelah saldo cloud didebit; belum ada konektor untuk trigger live. Quiz Gemini memerlukan API key dan koneksi internet; chat game masih simulasi, sedangkan riwayat dan statistik Siapa masih lokal.
- **Jangan uninstall atau menghapus instalasi lama.** Belum ada migrasi data yang dijalankan.

Rencana dan release gates lengkap ada di [MIGRATION_PLAN.md](MIGRATION_PLAN.md).

## Build di Windows

Persyaratan:

- Windows 10/11 x64
- Visual Studio 2022 dengan workload **Desktop development with C++**
- CMake 3.21 atau lebih baru
- Qt 6.6 atau lebih baru, komponen **Qt Widgets** dan **Qt Network**, dengan kit MSVC x64 yang sesuai
- Komponen **Qt Test** untuk membangun dan menjalankan test

Contoh jika Qt terpasang di `C:\Qt\6.8.3\msvc2022_64`:

```powershell
cmake -S . -B build -DCMAKE_PREFIX_PATH="C:\Qt\6.8.3\msvc2022_64"
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
.\build\Release\JuleStudioNative.exe
```

Jika Qt berada di lokasi lain, sesuaikan `CMAKE_PREFIX_PATH`. Buka Developer PowerShell for VS 2022 agar toolchain MSVC tersedia.

Workflow `.github/workflows/native-windows.yml` menyiapkan Qt 6.8.3 di GitHub Actions, menjalankan build dan seluruh target CTest yang dikonfigurasi, lalu mengunggah folder aplikasi hasil staging sebagai artifact. Build tag `v0.0.1` pada commit fondasi sebelumnya berhasil pada run `50021905244`. Hasil CI untuk perubahan terbaru perlu dikonfirmasi pada Actions; keberhasilan CI hanya memvalidasi fitur native yang telah dipindahkan, bukan parity fitur penuh dengan sumber 3.2.2.

## Hosted API Staging

Build native menggunakan URL, publishable key, dan JWKS URL Staging yang diberikan untuk proyek ini. Environment `JULE_SUPABASE_ENVIRONMENT=staging`, `SUPABASE_URL_STAGING`, `SUPABASE_PUBLISHABLE_KEY_STAGING`, dan `SUPABASE_JWKS_URL_STAGING` dapat mengoverride konfigurasi saat aplikasi dijalankan. Target selain project Staging yang disetujui, key privileged, dan URL database langsung ditolak. Publishable key memang untuk aplikasi client; kata sandi tidak disimpan, sementara access/refresh token disimpan di Windows Credential Manager. Login, pemulihan sesi, ganti kata sandi, leaderboard, `!saldo`, debit `!lempar` dari chat simulasi, hadiah poin Labirin, jawaban Quiz, dan join SIAPA idempotent tersedia; finish Labirin serta hasil/stop SIAPA dikirim sebagai batch Hosted API maksimal 50 transaksi. Live connector dan sinkronisasi batch game lain belum disambungkan.

## Data lokal

Shell native menyiapkan direktori aplikasi melalui `QStandardPaths::AppLocalDataLocation` dan menampilkan lokasinya pada halaman ringkasan. Pengaturan non-rahasia disimpan di `settings.json`; hasil Labirin dan Siapa disimpan atomik di `labirin-history.json` dan `siapa-history.json`, antrean/riwayat Media Share di `media-share.json`, katalog/pengaturan, posisi custom, serta riwayat test Throwables di `throwables.json` (schema 3), sementara soal Gemini disimpan di `quiz-questions.json`. Leaderboard dan statistik pemain Siapa tersedia melalui `/api/siapa/leaderboard` dan `/api/siapa/stats/:username`; data menyimpan agregat lokal terbatas, bukan cloud points. API key Gemini, Deepgram, TikTok, serta sesi JULE Cloud disimpan melalui Windows Credential Manager dan tidak ditulis ke JSON. Endpoint `/api/config` hanya menerima subset konfigurasi yang didukung. Belum ada data sumber yang dimigrasikan.

## Overlay OBS

Aset statis berada di `resources/overlay/` dan disajikan oleh server loopback saat aplikasi berjalan. URL OBS Browser Source yang aktif (port lokal dinamis) ditampilkan pada status bar. Server menyediakan health, subset API Labirin, state/leaderboard/statistik lokal, simulasi event chat/gift/member/follow, recent messages, state Voting/Quiz/Siapa/Media Share/Throwables, dan SSE monitor/chat/Media Share/Throwables. Voting dikendalikan melalui `POST /api/voting/action`; Quiz melalui `POST /api/quiz/action`; Siapa melalui `POST /api/siapa/action`; Windows SAPI voice tersedia melalui `GET /api/tts/sapi/voices` dan sintesis WAV melalui `POST /api/tts/sapi/synthesize`; antrean Media Share dasar melalui `GET /api/mediashare/state`, `GET /api/mediashare/history`, `POST /api/mediashare/submit`, `POST /api/mediashare/control/:action`, dan `DELETE /api/mediashare/queue/:id`. Katalog/pengaturan Throwables tersedia melalui `GET /api/throwables/state`, `GET /api/throwables/items`, `GET /api/throwables/history`, `GET /api/throwables/players`, `POST /api/throwables/positions`, `DELETE /api/throwables/positions`, `POST /api/throwables/items`, `POST /api/throwables/items/reset`, `PUT /api/throwables/items/:id`, `DELETE /api/throwables/items/:id`, `POST /api/throwables/settings`, `POST /api/throwables/test`, dan `GET /api/throwables/stream` (event `throwable-init`, `throwable`, `throwable-settings`). Snapshot platform di state/SSE dan panel native melaporkan TikTok/YouTube disconnected; event simulasi hanya memperbarui `lastEventAt`. Roster pemain aktif untuk saat ini hanya diisi oleh chat simulasi; perintah `!items`/`!iteminfo` tersedia pada endpoint simulasi. `!saldo` membaca saldo Hosted API pada sesi cloud aktif; event TikTok/YouTube harus menyertakan `platformUserId` stabil. `!lempar` pada chat simulasi menggunakan debit points idempotent dan reservasi kapasitas/cooldown; item berbayar memerlukan `platformUserId` serta `eventId` stabil. Posisi landscape/portrait dibatasi pada 8–92%, disimpan pada schema 3, dan diterapkan ke event throw. Media Share native saat ini memvalidasi domain dan format URL YouTube/TikTok/Spotify, lalu menyimpan antrean lokal; playback OBS, moderasi, pembayaran/refund, dan metadata provider belum dipindahkan. Throwables native mendukung katalog, pengaturan, antrean bounded, riwayat throw persisten, test throw overlay, roster simulasi, dan pengelolaan posisi custom di UI/API. Konektor/identitas live, reward points game, serta riwayat lemparan live belum dipindahkan. Pesan chat simulasi melalui `/api/chat/simulate` atau `/api/bot/simulate-chat` mengirimkan suara voting, jawaban Quiz, atau input game aktif; endpoint bot tidak menjalankan router umum dan tidak memberikan hak owner/mod kepada author simulasi. Health masih `degraded` sampai layanan data native tersedia. Riwayat lokal belum disinkronkan dengan cloud. Konektor live chat, WebSocket, serta kontrak backend lainnya belum tersedia.

Pengaturan TTS lokal dikirim dengan `POST /api/tts/settings` menggunakan objek `{"settings": {...}}`. Engine menerima `roundSeconds` (10–3600), `collectionSeconds` dan `votingSeconds` (5–300), `roundTransitionSeconds` (3–15), `votingEnabled`, `preferredTheme`, dan rentang reward easy/medium/hard (1–1000); konfigurasi disimpan di `settings.json`, dan tidak dapat diubah saat sesi aktif. `GET /api/tts/state` mengembalikan pengaturan yang berlaku.

Kontrol Singer tersedia melalui `GET /api/singer/state` dan `POST /api/singer/action` dengan aksi `enqueue`, `pause`, `resume`, `skip`, dan `clear`. Pengumuman chat/gift/follow/share/like/member yang masuk dari bridge live dinormalisasi dan difilter sebelum masuk antrean; pengumuman antrean disintesis oleh Windows SAPI lalu diputar oleh Qt Multimedia.

## Pengembangan

Port fitur dilakukan per vertical slice: kontrak API/event dan test → domain/service → persistence/adapters → UI → acceptance test. Jangan menyalin `.env`, kredensial, file `state`, `node_modules`, output build, atau data runtime dari proyek sumber.
