# AEROVEX AVX-01

**Sistem Pemantauan Kondisi Udara dan Ventilasi Otomatis Berbasis ESP32**

Tugas Akhir Mikroprosesor dan Mikrokontroler (CCE61307), Teknik Komputer, Fakultas Ilmu Komputer, Universitas Brawijaya, 2026.

AEROVEX AVX-01 membaca suhu dan kelembapan (DHT22) serta respons gas relatif (MQ135), lalu menyalakan kipas 12 V melalui relay jika salah satu parameter melewati ambang. Sistem memakai hysteresis agar kipas tidak sering berganti status di sekitar ambang. Alarm suara (buzzer pasif PWM) dan cahaya (LED kuning) aktif saat ambang alarm terlampaui. Data tampil di LCD 16×2 dan dikirim ke Serial Monitor dalam format CSV.

> Prototipe edukasi. Nilai MQ135 berupa tegangan relatif (mV), **bukan** ppm, AQI, atau CO2. Alat ini bukan alarm gas/keselamatan bersertifikat.

- Video presentasi dan demo: [isi tautan video]
- Laporan: [isi tautan laporan, opsional]

## Fitur

- Mode **AUTO** (kipas mengikuti sensor) dan **BOOST** (kipas selalu ON).
- Hysteresis terpisah untuk suhu, kelembapan, dan MQ135.
- Alarm audiovisual: buzzer PWM 2 kHz dan LED kuning sefase (300 ms ON / 300 ms OFF).
- Deteksi sensor tidak valid (fault) dengan pola bunyi tersendiri.
- Tombol MODE berbasis external interrupt (short press = ganti halaman LCD, long press ≥ 1 s = AUTO/BOOST).
- Sampling 2,5 s dengan hardware timer, plus cadangan `millis()`.
- Kalibrasi baseline MQ135 dan penyimpanan di NVS (Preferences).
- Task Watchdog Timer 5 s.
- Perintah serial untuk pengujian (STATUS, FAN_TEST, ALARM_TEST, CALIBRATE, dll.).

## Struktur Repository

```
aerovex-avx01-esp32/
├── README.md
├── firmware/
│   └── AEROVEX_AVX01_Console/
│       └── AEROVEX_AVX01_Console.ino   # sketch utama (firmware 2.1)
├── docs/
│   ├── README.md               # daftar dokumen dan gambar
│   ├── FIRMWARE_NOTES.txt      # catatan lengkap firmware 2.1 (UART console)
│   ├── Preview_Serial_Monitor_SIMULASI.txt  # contoh tampilan, hasil simulasi
│   ├── AEROVEX_Wiring_Diagram.pdf
│   └── images/                 # diagram blok, skematik, flowchart, foto
└── test-logs/
    └── README.md               # format dan penamaan log serial hasil uji
```

## Perangkat Keras

| Komponen | Jumlah | Fungsi |
|---|---|---|
| ESP32 DevKit (ESP32-WROOM-32) | 1 | Mikrokontroler utama |
| DHT22 (versi 3 pin) | 1 | Sensor suhu dan kelembapan |
| MQ135 (modul) | 1 | Sensor gas, dibaca sebagai tegangan relatif |
| LCD 16×2 + backpack I2C | 1 | Tampilan |
| Level shifter I2C dua arah 3,3/5 V | 1 | Jalur SDA/SCL ke LCD |
| Modul relay 5 V 1 kanal SRD-05VDC-SL-C, active-LOW, tanpa jumper JD-VCC | 1 | Saklar daya kipas |
| BC547 + R 4,7 kΩ + R 10 kΩ (pull-down basis) | 1 set | Q1, driver input relay |
| BC547 + R 1 kΩ + R 10 kΩ (pull-down basis) | 1 set | Q2, driver buzzer |
| Resistor 10 kΩ | 2 | Pembagi tegangan AO MQ135 |
| Resistor 10 kΩ | 1 | Pull-up DATA DHT22 ke 3,3 V |
| Buzzer piezo pasif | 1 | Alarm suara (PWM) |
| LED kuning + R 330 Ω | 1 set | Alarm visual |
| Push button | 1 | Tombol MODE |
| Kipas DC 12 V 120 × 120 mm | 1 | Aktuator ventilasi |
| Adaptor 12 V 2 A + kabel | 1 | Catu daya kipas 12 V (tanpa fuse) |
| Kabel USB ke laptop/adaptor USB | 1 | Daya 5 V ESP32 dan modul 5 V (lewat pin 5V/VIN) |

## Wiring

| ESP32 | Terhubung ke | Catatan |
|---|---|---|
| GPIO4 | DHT22 DATA | DHT22 versi 3 pin; pull-up eksternal 10 kΩ dari DATA ke 3,3 V |
| GPIO34 | MQ135 AO lewat pembagi 10k/10k | AO 5 V menjadi ±2,5 V; jangan sambung AO langsung |
| GPIO21 | LCD SDA (via level shifter) | I2C 100 kHz |
| GPIO22 | LCD SCL (via level shifter) | |
| GPIO25 | Basis Q2 BC547, buzzer piezo pasif | LEDC PWM 2 kHz, 8 bit |
| GPIO26 | Basis Q1 BC547, IN relay | HIGH = kipas ON; kontak relay COM–NO |
| GPIO27 | LED kuning + 330 Ω ke GND | |
| GPIO32 | Push button NO ke GND | INPUT_PULLUP, interrupt CHANGE |
| 3V3 | DHT22, sisi LV level shifter | |
| 5V/VIN | MQ135, LCD (sisi HV shifter), relay, buzzer | 5 V berasal dari USB ESP32; tidak memakai buck converter |
| GND | Ground bersama | |

Rangkaian driver: GPIO26 → R5 4,7 kΩ → basis Q1 (pull-down R6 10 kΩ). GPIO25 → R3 1 kΩ → basis Q2 (pull-down R4 10 kΩ). Level shifter I2C: modul BSS138 dua arah.

Logika relay: GPIO26 HIGH → Q1 ON → IN relay LOW → kipas ON. GPIO26 LOW → Q1 OFF → IN relay HIGH → kipas OFF (`RELAY_ACTIVE_LOW = false`).

> Jangan sambungkan 12 V ke ESP32 atau breadboard logika. Jalur arus kipas dipasang di luar breadboard.

Wiring diagram lengkap: `docs/AEROVEX_Wiring_Diagram.pdf` (rancangan V1.1). Catatan: bagian buck converter 12 V → 5 V pada diagram tidak dipakai di alat final.

## Software dan Library

| Komponen | Versi |
|---|---|
| Arduino IDE | 2.3.10 |
| Board package *esp32 by Espressif Systems* | 3.3.12 (core 2.x **tidak didukung**) |
| Board yang dipilih | ESP32 Dev Module |
| DHT sensor library (Adafruit) | 1.4.7 |
| Adafruit Unified Sensor | 1.1.15 |
| hd44780 by Bill Perry | 1.3.2 |
| Wire, Preferences, esp_task_wdt | bawaan board package |

## Cara Build dan Upload

1. Install Arduino IDE 2.3.10.
2. Buka **File > Preferences**, tambahkan URL Boards Manager: `https://espressif.github.io/arduino-esp32/package_esp32_index.json`.
3. Buka **Tools > Board > Boards Manager**, install **esp32 by Espressif Systems** versi 3.3.12.
4. Buka **Library Manager**, install: *DHT sensor library* by Adafruit 1.4.7, *Adafruit Unified Sensor* 1.1.15, dan *hd44780* by Bill Perry 1.3.2.
5. Clone repo ini, lalu buka `firmware/AEROVEX_AVX01_Console/AEROVEX_AVX01_Console.ino`.
6. Pilih **Tools > Board > ESP32 Dev Module** dan port yang sesuai.
7. Klik **Upload**.
8. Buka Serial Monitor 115200 baud, line ending *Newline*. Ketik `0` untuk menu.

## Cara Pakai

**Tombol MODE**
- Tekan singkat (< 1 s): ganti halaman LCD (DHT22 / MQ135).
- Tekan lama (≥ 1 s): ganti mode AUTO ↔ BOOST.

**Tampilan LCD**
- Baris 1: `T:28.5C H: 65%` atau `MQ: 600mV*+250` (`*` = baseline belum dikalibrasi), `MQ WARM:...s` saat pemanasan.
- Baris 2: `A FAN:ON  OK`. Huruf awal: A = AUTO, B = BOOST, T = fan test. Status: OK, ALRM, TEST, ERR, WARM.

**Konsol Serial (UART)**

Saat boot, Serial Monitor menampilkan dashboard berbahasa Indonesia tiap ±5 detik (sampling sensor tetap 2,5 detik). Ketik angka atau nama perintah, lalu Enter.

| Angka | Perintah | Fungsi |
|---|---|---|
| 0 | `HELP` / `MENU` | Tampilkan menu |
| 1 | `STATUS` | Dashboard kondisi udara, ventilasi, dan alarm |
| 2 | `AUTO` | Mode otomatis |
| 3 | `BOOST` | Kipas diperintahkan menyala terus |
| 4 | `PAGE` | Ganti halaman LCD |
| 5 | `FAN_TEST` | Kipas 3 s ON + 3 s OFF, lalu kembali ke mode semula |
| 6 | `ALARM_TEST` | Buzzer dan LED 3 s, logika kipas tidak berubah |
| 7 | `DETAIL` | Diagnosis: reset reason, timer, counter, I2C, PWM, watchdog, NVS |
| 8 | `THRESHOLD` | Tabel ambang ON/OFF |
| 9 | `LIVE` | Dashboard berkala tiap ±5 s |
| – | `CSV` | Data CSV tiap sampel (16 kolom) untuk log pengujian |
| – | `PAUSE` | Jeda tampilan berkala; kontrol tetap berjalan |
| – | `CALIBRATE` | Baseline MQ135 dari 8 sampel stabil (setelah warm-up) |
| – | `BASELINE <mV>` | Set baseline manual (1–2500 mV) |
| – | `SAVE` | Simpan baseline dan counter ke NVS |
| – | `WDT_TEST` lalu `WDT_CONFIRM` | Uji reset watchdog (konfirmasi dalam 15 s, `CANCEL` untuk batal). Hanya di bench |

**Ambang awal** (parameter proyek, bukan standar kesehatan)

| Parameter | Kipas ON | Kipas OFF | Alarm ON | Alarm OFF |
|---|---|---|---|---|
| Suhu | ≥ 30 °C | ≤ 28 °C | ≥ 35 °C | ≤ 33 °C |
| Kelembapan | ≥ 75 % | ≤ 70 % | ≥ 85 % | ≤ 80 % |
| Delta MQ135 dari baseline | ≥ 250 mV | ≤ 120 mV | ≥ 600 mV | ≤ 400 mV |

MQ135 baru dipakai untuk kontrol setelah warm-up 180 s. Untuk kalibrasi: biarkan sensor stabil di udara bersih, ketik `CALIBRATE` lalu `SAVE`. Detail lengkap ada di `docs/FIRMWARE_NOTES.txt`.

## Fitur Mikrokontroler yang Dipakai

| Fitur | Penerapan |
|---|---|
| GPIO | Relay, LED, tombol |
| ADC | GPIO34, 12 bit, atenuasi 11 dB, rata-rata 16 sampel |
| Hardware timer + interrupt | 1 MHz, alarm 2,5 s untuk penjadwalan sampling |
| External interrupt | Tombol MODE (CHANGE), debounce 35 ms di loop |
| PWM (LEDC) | Buzzer pasif 2 kHz, duty 50 % |
| I2C | LCD 16×2 (hd44780_I2Cexp), 100 kHz |
| UART | Konsol menu, dashboard, event log, dan CSV, 115200 baud; buffer TX 8 KB non-blocking |
| NVS (Preferences) | Baseline MQ135, runtime dan jumlah start kipas |
| Task Watchdog | Timeout 5 s, reset reason saat boot |

Tidak dipakai: SPI/SD card, Wi-Fi, sleep mode, pengukuran RPM kipas.

## Status Pengujian

Hasil pengujian alat fisik dicatat di `test-logs/` dan di laporan BAB V. [isi ringkasan setelah pengujian]

## Anggota Kelompok

| Nama | NIM |
|---|---|
| Dhiya Alannafs | 255150300111027 |
| Fathir Rachman Wicaksono | 255150300111029 |
| Muhammad Haidar Abiyyah Yahya | 255150301111017 |
| Muhammad Faiz | 255150301111018 |
| Bradley Reynandes | 255150301111020 |

## Referensi

- Espressif, Arduino-ESP32 LEDC API: https://docs.espressif.com/projects/arduino-esp32/en/latest/api/ledc.html
- Espressif, Arduino-ESP32 Timer API: https://docs.espressif.com/projects/arduino-esp32/en/latest/api/timer.html
- Espressif, Arduino-ESP32 ADC API: https://docs.espressif.com/projects/arduino-esp32/en/latest/api/adc.html
- Espressif, ESP-IDF Watchdogs: https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/system/wdts.html
- Adafruit, DHT sensor library: https://github.com/adafruit/DHT-sensor-library
- Adafruit, Adafruit Unified Sensor: https://github.com/adafruit/Adafruit_Sensor
- Bill Perry, hd44780 library: https://github.com/duinoWitchery/hd44780
- Winsen, MQ135 datasheet: https://www.winsen-sensor.com/manual/mq135.html
