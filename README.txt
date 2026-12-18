AEROVEX AVX-01 / FIRMWARE 2.0
Sesuai AEROVEX_Wiring_Diagram.pdf, rancangan V1.1 — 18 Desember 2026
===================================================================

1. CARA UPLOAD
- Ekstrak ZIP. Buka AEROVEX_AVX01/AEROVEX_AVX01.ino di Arduino IDE.
- Boards Manager: pasang "esp32" by Espressif Systems versi 3.x
  (bukan 2.x). Pilih "ESP32 Dev Module" untuk ESP32-WROOM-32 klasik
  atau pilihan DevKit yang cocok dengan board aktual.
- Library Manager:
    DHT sensor library by Adafruit
    Adafruit Unified Sensor
    hd44780 by Bill Perry
  Wire, Preferences, LEDC, hardware Timer, dan Task Watchdog sudah ada
  pada board package ESP32; tidak perlu library terpisah.
- Lepas suplai 5 V eksternal dari ESP32 saat USB digunakan, kecuali
  board memiliki power-path yang sesuai. Ground kontrol/supply tetap
  bersama bila menggunakan sumber terpisah dan sesuai rancangan.
- Jangan sambung 12 V ke ESP32 / breadboard. Uji tegangan buck sebelum
  menghubungkan beban. Gunakan relay dengan kontak DC sesuai arus fan.
- Upload. Buka Serial Monitor 115200 baud, line ending Newline atau
  Both NL & CR. Ketik HELP untuk melihat perintah.

2. PIN / POLARITAS
GPIO4  : DHT22 DATA; pull-up 10k ke 3,3 V untuk sensor bare
GPIO34 : MQ135 AO melalui pembagi 10k/10k (5 V -> ~2,5 V)
GPIO21 : LCD SDA via level shifter dua arah
GPIO22 : LCD SCL via level shifter dua arah
GPIO25 : buzzer pasif PWM via Q2 BC547, sesuai rating driver
GPIO26 : Q1 BC547 -> IN relay module 5 V active-LOW; kontak COM-NO
GPIO27 : LED kuning via 330 ohm ke GND
GPIO32 : push button momentary NO ke GND (INPUT_PULLUP)
5V/VIN : hanya pin 5 V input yang benar pada board aktual (buck 5 V)
3V3    : DHT22 dan sisi LV level shifter
GND    : bersama

GPIO26 HIGH -> Q1 ON -> IN relay LOW -> fan diperintahkan ON.
GPIO26 LOW  -> Q1 OFF -> IN relay idle HIGH -> fan diperintahkan OFF.
RELAY_ACTIVE_LOW = false pada skema tersebut. Jika status fan fisik
terbalik, cek kontak COM/NO (bukan NC), tipe IN module, pin C/B/E Q1,
dan level IN saat Q1 OFF. Jangan membalik software tanpa memahami
topologi aktual. Pull-down 10k Q1/Q2 diperlukan saat boot/reset.

3. CARA KERJA
AUTO  : fan ON jika salah satu permintaan suhu/RH/MQ aktif.
BOOST : fan ON terus sampai kembali AUTO, alarm sensor tetap berlaku.
Short press: mengganti halaman DHT22/MQ135 pada LCD.
Long press >= 1 s: AUTO <-> BOOST sekali per penekanan.
LCD: A=Auto, B=Boost, T=Fan test, FAN=perintah relay (bukan RPM).
ALRM=ambang alarm, TEST=uji, ERR=sensor tidak valid, WARM=MQ warm-up.
Pada halaman MQ, '*' menunjukkan baseline demo belum dikalibrasi.
Fan memakai relay ON/OFF, bukan PWM. Hysteresis mencegah switching
berulang dekat ambang. Jika satu sensor tidak valid, sensor tersebut
tidak memicu fan/alarm ambang; sensor valid lainnya masih mengontrol
fan. Sensor fault menghasilkan pola peringatan tersendiri.

Ambang awal       ON     OFF    Alarm ON   Alarm OFF
Suhu              30 C   28 C   35 C       33 C
Kelembapan        75 %   70 %   85 %       80 %
MQ delta          250mV  120mV  600mV      400mV
Angka di atas adalah contoh parameter kendali proyek, bukan ambang
kesehatan/keselamatan atau kalibrasi konsentrasi gas.

4. PERIFERAL AKADEMIK
- GPIO: relay, button, LED, sensor.
- External interrupt CHANGE: ISR menghitung edge tombol; debounce
  35 ms dan klasifikasi long/short dilakukan di loop.
- Hardware timer 1 MHz, auto reload setiap 2.500.000 tick (2,5 s):
  ISR menambah penghitung; sampling DHT/MQ di loop. Fallback millis
  jika timer gagal/terlambat.
- Counter: IRQ timer, IRQ tombol (raw edge termasuk bounce), jumlah
  sample, jumlah perintah fan ON, dan waktu kumulatif perintah fan ON.
  Tanpa tachometer, tidak ada pengukuran RPM.
- PWM LEDC: buzzer 2 kHz, resolusi 8 bit, duty 128/256 = 50%.
  High alarm: 300 ms ON, 300 ms OFF. Sensor fault: 100 ms ON setiap
  2 s. GPIO27 LED mengikuti envelope buzzer, bukan carrier 2 kHz.
- ADC: 12-bit, attenuasi ADC_11db, rata-rata 16 pembacaan calibrated
  mV pada GPIO34. Resolusi digital bukan akurasi 12-bit absolut.
- I2C: LCD hd44780_I2Cexp auto-detect backpack, 100 kHz.
- UART: Serial Monitor 115200, telemetry CSV + perintah.
- NVS Preferences: baseline, status kalibrasi, counter fan disimpan
  sekitar setiap 5 menit jika berubah atau SAVE. Mati mendadak dapat
  kehilangan counter sejak penyimpanan terakhir. AUTO setiap boot.
- Watchdog: TWDT 5 detik, monitor loop dan idle tasks. Reset reason
  dilaporkan saat boot. Mode startup relay OFF.
- Tidak ada SPI/MicroSD, deep sleep/ECO otomatis atau kontrol RPM.
  Tidak diklaim diimplementasikan karena skema tidak membutuhkannya.

5. UJI FUNGSI (BENCH TEST)
Pertama cek wiring tanpa fan terhubung ke kontak daya. Pastikan relay
idle OFF dengan COM/NO. Setelah pengecekan, hubungkan fan dengan catu
12 V dan rating sesuai. Jangan gunakan pengujian ini di lingkungan
berbahaya/untuk keselamatan manusia.

Command        Ekspektasi
HELP           daftar perintah
STATUS         mode, nilai sensor, counter, status periferal
PAGE           ganti halaman LCD
BOOST          fan ON; LCD menunjukkan B FAN:ON
AUTO           kembali ke kondisi sensor; OFF jika semua permintaan OFF
FAN_TEST       3 s ON + 3 s OFF, kemudian kembali mode semula;
               ditolak jika belum sampling, sensor fault, alarm;
               dibatalkan jika alarm/fault terjadi saat tes
ALARM_TEST     3 s alarm buzzer + LED sinkron, tidak mengubah fan logic
CALIBRATE      hitung baseline dari 8 sampel valid dan stabil (20 s)
BASELINE 600   set baseline manual dalam mV di GPIO34, contoh saja
SAVE           simpan baseline dan counter segera
WDT_TEST       SENGAJA STOP FEED. Jalankan di bench setelah fan/buzzer
               teruji dan aman; fan/LED/buzzer diperintahkan OFF, simpan
               data, watchdog diharapkan memicu reset ~5 detik.
               Jangan lakukan saat alarm aktif. Jika target berhenti
               tanpa reboot karena pengaturan panic, reset manual.

Perintah BOOST/AUTO/PAGE juga dapat dilakukan dengan tombol. Jangan
menyentuh sensor MQ135 panas dan jangan memakai asap/gas berbahaya
untuk tes. Gunakan perubahan terkontrol atau perintah ALARM_TEST.

6. KALIBRASI MQ135
MQ135 merupakan sensor gas semikonduktor dengan respons tidak selektif.
Sinyal dibaca sebagai tegangan relatif (mV), tidak dikonversi ke ppm/AQI.
Baseline 600 mV hanyalah contoh. Sensor baru memerlukan conditioning
sesuai datasheet (Winsen: preheat >48 jam pada kondisi uji standar).
Program memakai warm-up 180 s untuk demo startup; ini tidak menggantikan
conditioning sensor baru. Biarkan sensor stabil di udara referensi bersih,
tunggu warm-up dan minimal 8 sampel stabil. Ketik CALIBRATE lalu SAVE.
CALIBRATE menolak rentang 8 pembacaan >60 mV atau di luar batas.
BASELINE <mV> tersedia bila sudah mempunyai pengukuran rujukan.
Lakukan penyesuaian ambang berdasarkan data sebenarnya.

7. STATUS VALIDASI
Sketch diperiksa dan diuji menggunakan C++17 dengan mock API Arduino /
ESP32, bukan cross-compile dengan toolchain Xtensa. Simulasi 51 assertion
lolos; setiap iterasi juga memeriksa status GPIO relay dan sinkronisasi
PWM/LED. Mencakup startup, timer & fallback, DHT/MQ hysteresis, fault,
MQ warm-up, kalibrasi, button debounce/long press, fan/alarm test,
counter runtime, NVS write, UART, dan status LCD.
Kompilasi di Arduino IDE 3.x serta pengujian perangkat fisik (termasuk
reset WDT, waveform PWM, polaritas relay, LCD backpack dan ADC) masih
harus dilakukan. WDT_TEST tidak dijalankan di simulasi karena reset
hardware tidak dapat direproduksi. Hasil simulasi bukan data uji alat.

8. DOKUMENTASI API / REFERENSI
ESP32 Arduino LEDC:
https://docs.espressif.com/projects/arduino-esp32/en/latest/api/ledc.html
ESP32 Arduino Timer:
https://docs.espressif.com/projects/arduino-esp32/en/latest/api/timer.html
ESP-IDF Task Watchdog:
https://docs.espressif.com/projects/esp-idf/en/latest/esp32/api-reference/system/wdts.html
ESP32 ADC:
https://docs.espressif.com/projects/arduino-esp32/en/latest/api/adc.html
Winsen MQ135:
https://www.winsen-sensor.com/manual/mq135.html
