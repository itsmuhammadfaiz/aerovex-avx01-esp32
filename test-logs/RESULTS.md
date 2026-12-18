# Hasil Pengujian AEROVEX AVX-01

Ringkasan ini disalin dari BAB V laporan akhir. Semua angka berasal dari log Serial Monitor, foto, dan video pengujian alat fisik.

- **Tanggal:** 18 Desember 2026, 18.30–21.00 WIB
- **Lokasi:** Ruang A2.24, Gedung A FILKOM (ber-AC)
- **Firmware:** 2.1 (`firmware/AEROVEX_AVX01_Console`)
- **Sumber data:** Serial Monitor Arduino IDE (opsi *Show timestamp* aktif), LCD, foto, video
- **Alat ukur eksternal:** tidak ada (tanpa osiloskop, logic analyzer, atau termometer referensi)
- **Bukti lengkap:** [Google Drive 01_Pengujian](https://drive.google.com/drive/folders/1RO0Ob-CyLd08psrM1e7A-BSPV8_T5c0H), satu subfolder per kode uji (T07 memakai log T01)

**Rekap: 12 Berhasil, 1 Sebagian (T06), 0 Gagal.**

## Skenario dan hasil

| Kode | Tujuan | Skenario | Hasil aktual | Status |
|---|---|---|---|---|
| T01 | DHT22 dan MQ135 terbaca | Sensor dibiarkan stabil di ruangan, nilai dibaca dari LCD dan Serial Monitor | 30 sampel CSV selama 72,5 s (MQ135 masih pemanasan). Suhu 25,5–25,6 °C, RH 54,6–55,3 %, ADC MQ135 323–336 mV (delta −7 sampai +6 mV), `dht_ok = 1` di semua baris. LCD `T:25.6C H: 55%`, status WARM | Berhasil |
| T02 | GPIO26 mengendalikan kipas lewat BC547 dan relay | `FAN_TEST` (HIGH 3 s, LOW 3 s) | Tiga kali `FAN_TEST`: relay ON 3,00 s lalu OFF 2,96–3,00 s, kendali kembali ke AUTO. Kipas terekam pada video | Berhasil |
| T03 | Hysteresis suhu | Udara hangat exhaust laptop ke DHT22 melewati 30 °C (dijaga < 35 °C), lalu dibiarkan turun | Kipas ON pada 30,0 °C (sampel sebelumnya 29,6 °C), tetap ON tanpa start ulang (`fan_starts` tetap 36) sampai 28,1 °C, OFF pada 28,0 °C. Alarm suhu tidak aktif | Berhasil |
| T04 | Kipas dan alarm mengikuti delta MQ135 | Setelah warm-up 180 s dan baseline tersimpan, tisu beralkohol didekatkan ke MQ135 | Baseline 330 mV. Kipas ON pada +517 mV, alarm ON pada +601 mV (pola 300/300 ms), alarm OFF pada +394 mV, kipas OFF pada +118 mV. Kipas ON 35,1 s | Berhasil |
| T05 | Short/long press dikenali tepat sekali | Tombol ditekan < 1 s dan ≥ 1 s saat sampling | Tekan singkat mengganti halaman LCD, tekan lama mengganti AUTO↔BOOST, satu event per tekanan (dua siklus) | Berhasil |
| T06 | Frekuensi PWM dan sinkronisasi LED | Perintah `6` (`ALARM_TEST`), direkam video slow-motion | Pola 3,03 s dengan 300/300 ms menurut log, buzzer dan LED menyala/mati bersamaan di video. Frekuensi 2 kHz **tidak diukur langsung** | Sebagian |
| T07 | Sampling tiap 2,5 s | Timestamp Serial Monitor dari baris CSV berurutan, kolom `timer_irq` diamati | Dari 30 baris CSV T01: rata-rata 2,501 s, simpangan baku 0,022 s, min 2,444 s, maks 2,534 s. `timer_irq` naik tepat 1 per sampel (32 → 61) | Berhasil |
| T08 | `fan_on_s` dan `fan_starts` benar | `DETAIL` sebelum/sesudah, BOOST dua kali ±15 s | Sebelum: 43 start, 6638 s. BOOST 16,6 s + 15,8 s (32,5 s). Sesudah: 45 start (+2), 6671 s (+33 s) | Berhasil |
| T09 | Data tersimpan setelah daya mati | `SAVE`, USB dicabut 10 s lalu dipasang lagi | Reset reason power-on (kode 1). `fan_starts` 45 dan `fan_on_s` 6671 s dipulihkan, referensi MQ135 330 mV tetap terpakai | Berhasil |
| T10 | Pulih saat program macet | `WDT_TEST` lalu `WDT_CONFIRM` tanpa alarm aktif | Output OFF dan NVS disimpan, reset 5,02 s kemudian (`rst:0xc SW_CPU_RESET`). Setelah boot: `Reset terakhir : Task watchdog (kode 6)`, mode AUTO, kipas OFF, referensi dan counter pulih | Berhasil |
| T11 | Tetap berjalan saat DHT22/LCD gagal | Kabel DATA DHT22 dicabut saat berjalan; LCD dilepas sebelum boot | Sampel berikutnya `dht_ok = 0`, nilai `nan`, `fault = 1`, pola 100 ms tiap 2 s, MQ135 tetap valid. Boot tanpa LCD: `LCD : Gagal inisialisasi`, sensor dan kontrol tetap berjalan | Berhasil |
| T12 | Perintah serial dan LCD konsisten | `STATUS`, `AUTO`, `BOOST`, `DETAIL`, `CSV` (angka atau nama) | `STATUS`: 26,2 °C, RH 64,9 %, MQ135 345 mV (+15 mV), AUTO, kipas OFF. Mode/relay berubah sesuai perintah, perintah tidak dikenal ditolak, UART TX 0 baris terlewat | Berhasil |
| T13 | Control box dan filter box bekerja sebagai satu sistem | Kedua box dihubungkan, respons kipas dan aliran udara diamati (uji tisu) | Delta naik +45 → +560 mV dan kipas ON pada sampel itu. Puncak +585 mV (alarm tidak aktif). Kipas ON 57,4 s sampai +118 mV lalu OFF. Tisu di atas kipas tertarik ke grill, tisu di slot samping terdorong keluar | Berhasil |

## Cuplikan data T04

Kolom waktu adalah `time_s` (detik sejak ESP32 menyala). Delta terhadap baseline 330 mV.

| time_s | T (°C) | RH (%) | MQ (mV) | Delta (mV) | Mode | Kipas | Alarm |
|---|---|---|---|---|---|---|---|
| 4482 | 24,9 | 56,3 | 847 | +517 | AUTO | ON | OFF |
| 4485 | 24,8 | 56,3 | 931 | +601 | AUTO | ON | ON |
| 4487 | 24,9 | 56,3 | 724 | +394 | AUTO | ON | OFF |
| 4517 | 24,9 | 55,7 | 448 | +118 | AUTO | OFF | OFF |

## Catatan analisis

- Interval sampling dari tiga log CSV (T01, T04, T13; total 80 sampel) rata-rata 2,500–2,501 s, simpangan baku 0,022–0,033 s. `timer_irq` selalu +1 per sampel, jadi variasi berasal dari timestamp laptop dan antrean USB, bukan timer hardware.
- Perubahan relay dan alarm terjadi pada sampel yang sama saat ambang terlewati (T03, T04, T13), sehingga latensi maksimum satu periode sampling (2,5 s).
- T06 berstatus Sebagian karena 2 kHz dan duty 50 % hanya berasal dari konfigurasi program. Perbaikan: ukur GPIO25 dengan osiloskop atau multimeter mode Hz.
- Counter tombol IRQ naik saat buzzer aktif walaupun tombol tidak ditekan (12154 → 14608 saat alarm T04, 0 → 1688 selama pola fault T11, tetap 0 di T13 tanpa alarm). Tidak muncul event palsu karena debounce. Perbaikan: pisahkan kabel tombol dari kabel buzzer, tambah filter RC, rapikan ground.
- T13 hanya kualitatif. Penurunan delta selama kipas ON belum bisa diklaim sebagai efek filter karena belum ada uji pembanding, dan bypass udara tidak diukur.
