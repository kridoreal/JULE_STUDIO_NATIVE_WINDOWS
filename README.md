# JULE STUDIO Native Windows

Native Windows **v0.0.1** berbasis C++20/Qt untuk migrasi JULE STUDIO dengan baseline sumber **3.2.2**. Direktori ini berisi fondasi aplikasi desktop Qt dan aset OBS yang dipertahankan dari sumber. Ini belum merupakan port fitur penuh dan belum menggantikan aplikasi 3.2.2 yang sedang digunakan.

## Status implementasi

- **Sudah ada:** executable Qt Widgets dengan penguncian single-instance dan system tray (jendela dapat disembunyikan tanpa menghentikan server), navigasi native, identitas versi native 0.0.1, direktori data pengguna, pengaturan non-rahasia dengan schema berversi/atomic save, game Labirin lokal dengan riwayat/leaderboard lokal atomik, serta compatibility server loopback untuk aset overlay, health, subset API konfigurasi aman, API Labirin, simulasi event chat/gift/member/follow, dan SSE.
- **Dipertahankan:** 78 file OBS Browser Source di `resources/overlay/`.
- **Belum ada:** WebSocket, backend/runtime umum, platform connectors, autentikasi/cloud, sinkronisasi riwayat dan reward points, audio/TTS runtime, game lain, dan port dashboard lengkap.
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

Workflow `.github/workflows/native-windows.yml` menyiapkan Qt 6.8.3 di GitHub Actions, menjalankan build dan tujuh target CTest, lalu mengunggah folder aplikasi hasil staging sebagai artifact. Build dan test tersebut berhasil pada commit `353a321` (run `50021312095`); build pada tag `v0.0.1` juga berhasil (run `50021905244`). Build lokal belum dijalankan karena CMake, Qt, dan MSVC tidak tersedia di lingkungan kerja ini. Keberhasilan CI ini hanya memvalidasi fondasi native yang ada, bukan parity fitur penuh dengan sumber 3.2.2.

## Data lokal

Shell native menyiapkan direktori aplikasi melalui `QStandardPaths::AppLocalDataLocation` dan menampilkan lokasinya pada halaman ringkasan. Pengaturan non-rahasia disimpan di `settings.json`; hasil Labirin lokal disimpan atomik di `labirin-history.json`. API key Gemini, Deepgram, dan TikTok disimpan melalui Windows Credential Manager, tidak dikembalikan dari API, dan tidak ditulis ke JSON. Endpoint `/api/config` hanya menerima subset konfigurasi yang didukung. Belum ada data sumber yang dimigrasikan.

## Overlay OBS

Aset statis berada di `resources/overlay/` dan disajikan oleh server loopback saat aplikasi berjalan. URL OBS Browser Source yang aktif (port lokal dinamis) ditampilkan pada status bar. Server menyediakan health, subset API Labirin, state/leaderboard/statistik dari riwayat lokal, simulasi event chat/gift/member/follow, recent messages, dan SSE monitor/chat; health melaporkan `degraded` sampai layanan data native tersedia. `/api/bot/simulate-chat` menerbitkan pesan ke overlay tetapi mengembalikan `botProcessed: false`, karena command router belum dipindahkan. Riwayat lokal belum disinkronkan dengan cloud. Konektor live chat, WebSocket, serta kontrak backend lainnya belum tersedia.

## Pengembangan

Port fitur dilakukan per vertical slice: kontrak API/event dan test → domain/service → persistence/adapters → UI → acceptance test. Jangan menyalin `.env`, kredensial, file `state`, `node_modules`, output build, atau data runtime dari proyek sumber.
