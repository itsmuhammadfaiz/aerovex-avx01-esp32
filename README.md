<div align="center">

# AEROVEX AVX-01

**Sistem Pemantauan Kondisi Udara dan Ventilasi Otomatis Berbasis ESP32**

![Platform](https://img.shields.io/badge/platform-ESP32--WROOM--32-E7352C)
![Framework](https://img.shields.io/badge/Arduino--ESP32-3.3.12-00979D)
![Firmware](https://img.shields.io/badge/firmware-2.1-blue)
[![Compile firmware](https://github.com/itsmuhammadfaiz/aerovex-avx01-esp32/actions/workflows/compile.yml/badge.svg)](https://github.com/itsmuhammadfaiz/aerovex-avx01-esp32/actions/workflows/compile.yml)
![Pengujian](https://img.shields.io/badge/pengujian-12%2F13%20berhasil-brightgreen)

<img src="docs/images/foto-sistem-lengkap.jpg" alt="AEROVEX AVX-01: control box dan filter box" width="720">

*Control box (kiri) dan filter box dengan kipas 12 V (kanan).*

</div>

Tugas Akhir Mikroprosesor dan Mikrokontroler (CCE61307), Teknik Komputer, Fakultas Ilmu Komputer, Universitas Brawijaya, 2026.

AEROVEX AVX-01 membaca suhu dan kelembapan (DHT22) serta respons gas relatif (MQ135), lalu menyalakan kipas 12 V di filter box melalui relay jika salah satu parameter melewati ambang. Kontrol memakai hysteresis agar kipas tidak sering berganti status di sekitar ambang. Alarm suara (buzzer piezo pasif, PWM) dan cahaya (LED kuning) aktif saat ambang alarm terlampaui. Data tampil di LCD 16×2 dan dikirim ke Serial Monitor sebagai dashboard, event log, atau CSV.

> [!NOTE]
> Prototipe edukasi. Nilai MQ135 berupa tegangan relatif (mV) terhadap baseline, **bukan** ppm, AQI, atau CO2. Alat ini bukan alarm gas atau alat keselamatan bersertifikat.

## Tautan

| | |
|---|---|
| Video presentasi dan demo | [Folder Google Drive](https://drive.google.com/drive/folders/12VtrbGOKc91c_P3vDOiRh-LhOcXnNOBL) |
| Bukti pengujian (log, foto, video T01–T13) | [Folder Google Drive 01_Pengujian](https://drive.google.com/drive/folders/1RO0Ob-CyLd08psrM1e7A-BSPV8_T5c0H) |
| Laporan akhir | [Google Docs: Laporan Proyek Akhir AEROVEX AVX-01](https://docs.google.com/document/d/1uSBrMcBViFickcKCEq5_uRnGx4nXZSOj4LgaQFlLJrA/edit?usp=sharing) |
| Ringkasan hasil uji | [`test-logs/RESULTS.md`](test-logs/RESULTS.md) |

## Daftar Isi

- [Fitur](#fitur)
- [Arsitektur Sistem](#arsitektur-sistem)
- [Perangkat Keras](#perangkat-keras)
- [Wiring](#wiring)
- [Casing](#casing)
- [Software dan Library](#software-dan-library)
- [Cara Build dan Upload](#cara-build-dan-upload)
- [Cara Pakai](#cara-pakai)
- [Fitur Mikrokontroler yang Dipakai](#fitur-mikrokontroler-yang-dipakai)
- [Hasil Pengujian](#hasil-pengujian)
- [Keterbatasan dan Pengembangan](#keterbatasan-dan-pengembangan)
- [Struktur Repository](#struktur-repository)
- [Tim](#tim)
- [Referensi](#referensi)

## Fitur

- Mode **AUTO** (kipas mengikuti sensor) dan **BOOST** (kipas selalu ON).
- Hysteresis terpisah untuk suhu, kelembapan, dan delta MQ135.
- Alarm audiovisual: buzzer PWM 2 kHz dan LED kuning sefase (300 ms ON / 300 ms OFF).
- Deteksi sensor tidak valid (fault) dengan pola peringatan tersendiri (100 ms tiap 2 s).
- Tombol MODE berbasis external interrupt: tekan singkat ganti halaman LCD, tekan lama ≥ 1 s ganti AUTO/BOOST.
- Sampling 2,5 s dijadwalkan hardware timer, dengan cadangan `millis()`.
- Kalibrasi baseline MQ135 serta penyimpanan baseline dan counter kipas di NVS (Preferences).
- Task Watchdog Timer 5 s dengan laporan reset reason saat boot.
- Konsol UART berbahasa Indonesia: menu angka, dashboard, event log, CSV 16 kolom, dan perintah uji.

## Arsitektur Sistem

![Diagram blok AEROVEX AVX-01](docs/images/blok-diagram.png)

Alur program utama ada di [`docs/images/flowchart.png`](docs/images/flowchart.png), dan pola timing alarm PWM/LED di [`docs/images/timing-alarm.png`](docs/images/timing-alarm.png).

## Perangkat Keras

| Komponen | Jumlah | Fungsi |
|---|---|---|
| ESP32 DevKit (ESP32-WROOM-32) | 1 | Mikrokontroler utama |
| DHT22 (versi 3 pin) | 1 | Sensor suhu dan kelembapan |
| MQ135 (modul) | 1 | Sensor gas, dibaca sebagai tegangan relatif |
| LCD 16×2 + backpack I2C PCF8574 | 1 | Tampilan |
| Level shifter I2C dua arah BSS138 3,3/5 V | 1 | Jalur SDA/SCL ke LCD |
| Modul relay 5 V 1 kanal SRD-05VDC-SL-C, active-LOW, tanpa jumper JD-VCC | 1 | Saklar daya kipas |
| BC547 + R 4,7 kΩ + R 10 kΩ (pull-down basis) | 1 set | Q1, driver input relay |
| BC547 + R 1 kΩ + R 10 kΩ (pull-down basis) | 1 set | Q2, driver buzzer |
| Resistor 10 kΩ | 2 | Pembagi tegangan AO MQ135 |
| Resistor 10 kΩ | 1 | Pull-up DATA DHT22 ke 3,3 V |
| Buzzer piezo pasif | 1 | Alarm suara (PWM) |
| LED kuning + R 330 Ω | 1 set | Alarm visual |
| Push button | 1 | Tombol MODE |
| Kipas DC 12 V 120 × 120 mm (Hanaya FAN12025DC, 0,20 A) | 1 | Aktuator ventilasi di filter box |
| Adaptor 12 V 2 A + kabel | 1 | Catu daya kipas 12 V (tanpa fuse) |
| Kabel USB ke laptop/adaptor USB | 1 | Daya 5 V ESP32 dan modul 5 V (lewat pin 5V/VIN) |

### Skematik

![Skematik rangkaian](docs/images/skematik.png)

Detail driver relay dan kipas: [`docs/images/driver-relay.png`](docs/images/driver-relay.png). Wiring diagram rancangan awal: [`docs/AEROVEX_Wiring_Diagram.pdf`](docs/AEROVEX_Wiring_Diagram.pdf) (V1.1). Bagian buck converter 12 V → 5 V pada diagram itu **tidak dipakai** di alat final.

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
| GND | Ground bersama | Termasuk negatif adaptor 12 V |

Rangkaian driver: GPIO26 → R5 4,7 kΩ → basis Q1 (pull-down R6 10 kΩ). GPIO25 → R3 1 kΩ → basis Q2 (pull-down R4 10 kΩ).

Logika relay: GPIO26 HIGH → Q1 ON → IN relay LOW → kipas ON. GPIO26 LOW → Q1 OFF → IN relay HIGH → kipas OFF (`RELAY_ACTIVE_LOW = false` di firmware, karena inversi sudah dilakukan Q1).

> [!WARNING]
> Jangan sambungkan 12 V ke ESP32 atau breadboard logika. Jalur 12 V hanya melewati kontak relay ke kipas.

## Casing

Casing dirancang di Fusion 360 dan dicetak dengan Bambu Lab X1 (filamen PLA). Control box (rancangan 210 × 150 × 90 mm) berisi elektronik. Filter box (rancangan 200 × 200 × 200 mm) berisi filter silinder Ø187 mm dengan kipas di tutup atas. Kipas menarik udara masuk dari atas, lalu udara keluar melalui slot samping.

| Rancangan CAD | Prototipe |
|---|---|
| <img src="docs/images/cad-control-box.jpg" alt="CAD control box" width="380"> | <img src="docs/images/foto-control-box-depan.jpg" alt="Control box tampak depan" width="380"> |
| <img src="docs/images/cad-filter-box.jpg" alt="CAD filter box" width="380"> | <img src="docs/images/foto-filter-box.jpg" alt="Filter box" width="380"> |

| Panel belakang | Bagian dalam control box |
|---|---|
| <img src="docs/images/foto-control-box-belakang.jpg" alt="Panel belakang: FAN OUT 12V DC, POWER IN 12V DC, USB 5V" width="380"> | <img src="docs/images/foto-control-box-dalam.jpg" alt="Wiring di dalam control box" width="380"> |

## Software dan Library

| Komponen | Versi |
|---|---|
| Arduino IDE | 2.3.10 |
| Board package *esp32 by Espressif Systems* | 3.3.12 (core 2.x **tidak didukung**, sketch berhenti dengan `#error`) |
| Board yang dipilih | ESP32 Dev Module |
| DHT sensor library by Adafruit | 1.4.7 |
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

Alternatif lewat [arduino-cli](https://arduino.github.io/arduino-cli/):

```bash
arduino-cli core install esp32:esp32@3.3.12 \
  --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
arduino-cli lib install "DHT sensor library@1.4.7" "Adafruit Unified Sensor@1.1.15" "hd44780@1.3.2"
arduino-cli compile --fqbn esp32:esp32:esp32 firmware/AEROVEX_AVX01_Console
arduino-cli upload  --fqbn esp32:esp32:esp32 -p <PORT> firmware/AEROVEX_AVX01_Console
```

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

MQ135 baru dipakai untuk kontrol setelah warm-up 180 s. Untuk kalibrasi: biarkan sensor stabil di udara bersih, ketik `CALIBRATE` lalu `SAVE`. Ambang ada di konstanta awal sketch dan tidak disimpan di NVS. Catatan lengkap firmware ada di [`docs/FIRMWARE_NOTES.txt`](docs/FIRMWARE_NOTES.txt).

## Fitur Mikrokontroler yang Dipakai

| Fitur | Penerapan |
|---|---|
| GPIO | Relay, LED, tombol |
| ADC | GPIO34, 12 bit, atenuasi 11 dB, rata-rata 16 sampel |
| Hardware timer + interrupt | 1 MHz, alarm 2,5 s untuk penjadwalan sampling |
| External interrupt | Tombol MODE (CHANGE), debounce 35 ms di loop |
| PWM (LEDC) | Buzzer piezo pasif 2 kHz, duty 50 % |
| I2C | LCD 16×2 (hd44780_I2Cexp), 100 kHz |
| UART | Konsol menu, dashboard, event log, dan CSV, 115200 baud; buffer TX 8 KB non-blocking |
| NVS (Preferences) | Baseline MQ135, runtime dan jumlah start kipas |
| Task Watchdog | Timeout 5 s, reset reason saat boot |

Tidak dipakai: SPI/SD card, Wi-Fi, sleep mode, pengukuran RPM kipas.

## Hasil Pengujian

Pengujian alat fisik dilakukan pada 18 Desember 2026 di ruang ber-AC (Ruang A2.24, Gedung A FILKOM). Data diambil dari Serial Monitor (timestamp aktif), LCD, foto, dan video. Tidak ada alat ukur eksternal (osiloskop, logic analyzer, termometer referensi).

**Hasil: 12 dari 13 pengujian Berhasil, 1 Sebagian (T06).**

| Kode | Pengujian | Hasil utama | Status |
|---|---|---|---|
| T01 | Pembacaan DHT22 dan MQ135 | 30 sampel/72,5 s: 25,5–25,6 °C, RH 54,6–55,3 %, MQ135 323–336 mV | Berhasil |
| T02 | Driver relay (FAN_TEST) | ON 3,00 s, OFF 2,96–3,00 s, kembali ke AUTO | Berhasil |
| T03 | Hysteresis suhu | Kipas ON pada 30,0 °C, OFF pada 28,0 °C, tanpa start ulang | Berhasil |
| T04 | Respons delta MQ135 | Kipas ON +517 mV, alarm ON +601 mV, alarm OFF +394 mV, kipas OFF +118 mV | Berhasil |
| T05 | Tombol MODE | Tekan singkat/lama masing-masing satu event | Berhasil |
| T06 | PWM buzzer dan LED | Pola 300/300 ms sefase (log + video slow-motion); 2 kHz tidak diukur | Sebagian |
| T07 | Interval sampling | Rata-rata 2,501 s (sd 0,022 s), `timer_irq` +1 per sampel | Berhasil |
| T08 | Counter runtime kipas | `fan_starts` +2, `fan_on_s` +33 s untuk BOOST total 32,5 s | Berhasil |
| T09 | Penyimpanan NVS | Counter dan baseline pulih setelah USB dicabut | Berhasil |
| T10 | Watchdog | Reset 5,02 s setelah `WDT_CONFIRM`, reset reason Task watchdog, output awal OFF | Berhasil |
| T11 | Kegagalan DHT22/LCD | Fault terdeteksi dalam 1 sampel; boot tanpa LCD tetap berjalan | Berhasil |
| T12 | UART dan LCD | Perintah diproses, perintah salah ditolak, 0 baris TX terlewat | Berhasil |
| T13 | Integrasi control box + filter box | Kipas ON pada +560 mV, ON 57,4 s, OFF pada +118 mV; arah aliran sesuai rancangan (uji tisu) | Berhasil |

Rincian skenario, angka, dan analisis ada di [`test-logs/RESULTS.md`](test-logs/RESULTS.md) dan BAB V laporan.

<img src="docs/images/uji-T13-tisu-kipas.jpg" alt="Uji tisu T13: tisu tertarik ke grill kipas" width="480">

*T13: tisu di atas kipas tertarik ke arah grill, menandakan kipas menarik udara masuk ke filter box.*

## Keterbatasan dan Pengembangan

- Frekuensi dan duty cycle PWM belum diukur langsung karena tidak ada osiloskop/logic analyzer (T06).
- Akurasi absolut DHT22 dan MQ135 belum dibandingkan dengan alat referensi.
- Efek filter terhadap penurunan delta MQ135 belum dibuktikan karena belum ada uji pembanding tanpa kipas, dan kebocoran udara (bypass) belum diukur.
- Counter interrupt tombol naik ribuan edge saat buzzer aktif walaupun tombol tidak ditekan (dugaan: kopling sinyal PWM ke kabel GPIO32). Debounce mencegah event palsu, tetapi jalur kabel tombol sebaiknya dipisah dari kabel buzzer dan diberi filter RC.
- Jalur 12 V belum memakai fuse.

## Struktur Repository

```
aerovex-avx01-esp32/
├── README.md
├── firmware/
│   └── AEROVEX_AVX01_Console/
│       └── AEROVEX_AVX01_Console.ino     # sketch utama (firmware 2.1)
├── docs/
│   ├── README.md                         # daftar dokumen dan gambar
│   ├── FIRMWARE_NOTES.txt                # catatan firmware 2.1 (UART console)
│   ├── Preview_Serial_Monitor_SIMULASI.txt  # contoh tampilan, hasil simulasi
│   ├── AEROVEX_Wiring_Diagram.pdf        # wiring diagram rancangan V1.1
│   └── images/                           # diagram, skematik, CAD, foto alat
├── test-logs/
│   ├── README.md                         # cara merekam dan menamai log uji
│   └── RESULTS.md                        # ringkasan hasil pengujian T01–T13
└── .github/workflows/compile.yml         # cek kompilasi sketch otomatis
```

## Tim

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
