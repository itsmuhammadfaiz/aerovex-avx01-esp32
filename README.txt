AEROVEX AVX-01 | UART CONSOLE
Firmware 2.1 -- Bahasa Indonesia, Arduino ESP32 Core 3.x
======================================================

1. CARA MENGGUNAKAN
Ekstrak paket ZIP, buka AEROVEX_AVX01_Console.ino di Arduino IDE.
Board: ESP32 Dev Module (ESP32-WROOM-32 klasik).
Board package: esp32 by Espressif Systems 3.x.
Libraries: DHT sensor library (Adafruit), Adafruit Unified Sensor,
hd44780 (Bill Perry). Library lainnya berasal dari board package.
Serial Monitor: 115200 baud, Newline atau Both NL & CR.
Tampilan menggunakan ASCII biasa; tidak memerlukan dukungan ANSI.
Wiring, pin, threshold kontrol, mode, timer, PWM dan NVS tetap sama
dengan firmware 2.0. Tidak ada perubahan komponen.

2. MENU UTAMA
Ketik angka atau perintah, lalu tekan Enter.

0 / HELP atau MENU : menampilkan menu
1 / STATUS          : dashboard kondisi sistem sekarang
2 / AUTO            : mode otomatis
3 / BOOST           : kipas diperintahkan menyala terus
4 / PAGE            : ganti halaman LCD
5 / FAN_TEST        : fan ON 3 detik, OFF 3 detik, kembali mode
6 / ALARM_TEST      : uji buzzer dan LED selama 3 detik
7 / DETAIL          : diagnosis periferal, reset, counter, NVS
8 / THRESHOLD       : daftar ambang fan dan alarm
9 / LIVE            : dashboard otomatis tiap sekitar 5 detik
                      (sensor tetap sampling tiap sekitar 2,5 detik)

3. PERINTAH TAMBAHAN
CSV             : data CSV tiap sampel; kolom tetap seperti versi 2.0.
                  Baris berawalan # adalah komentar, bukan data.
PAUSE           : hentikan laporan berkala; kendali, alarm, pengiriman
                  event serta pemrosesan perintah tetap berjalan.
                  Ketik LIVE/9 atau CSV untuk memulai lagi.
CALIBRATE       : tentukan baseline dengan 8 sampel stabil setelah
                  warm-up, hanya di udara referensi yang sesuai.
BASELINE <mV>   : contoh BASELINE 600; nilai contoh bukan kalibrasi.
SAVE            : simpan baseline dan counter sekarang.
WDT_TEST        : siapkan uji watchdog; hanya dilakukan di bench aman.
WDT_CONFIRM     : konfirmasi dalam 15 detik. Output diperintahkan OFF
                  dan loop sengaja tidak memberi feed watchdog.
CANCEL          : membatalkan konfirmasi uji watchdog.

PERUBAHAN UJI WATCHDOG:
Berbeda dengan firmware 2.0, WDT_TEST tidak langsung menghentikan
loop. Perintah WDT_CONFIRM diperlukan untuk mencegah reset tak sengaja.
WDT_TEST atau konfirmasi ditolak jika alarm ambang sedang aktif atau
watchdog tidak aktif. Pengujian reset sebenarnya dilakukan di hardware.

4. PENJELASAN DASHBOARD
- Kondisi udara: nilai suhu, RH, pembacaan ADC MQ135 dan delta.
- "Meminta ventilasi" artinya keadaan request hasil hysteresis aktif,
  bukan klaim kualitas udara baik/buruk atau peringatan kesehatan.
- Referensi 600 mV bersifat contoh sebelum baseline dikalibrasi.
  MQ135 membaca mV relatif, bukan AQI atau konsentrasi ppm.
- "Kipas ON/OFF" merupakan perintah relay; tidak ada tachometer
  atau sensor konfirmasi aliran udara.
- Alarm menampilkan penyebab, status pengujian, alarm ambang atau
  fault sensor. Buzzer PWM (2 kHz) dan LED mengikuti envelope:
  300 ms ON/OFF saat alarm, 100 ms setiap 2 s saat fault sensor.
- DETAIL menampilkan status inisialisasi periferal, bukan jaminan
  keberhasilan fisik. Counter IRQ tombol mengandung bounce.
- Event hanya dicetak saat kejadian penting, tidak tiap fase PWM.

5. IMPLEMENTASI UART
UART tetap 115200 baud. Dashboard diperbarui tiap sekitar 5 detik;
CSV pada tiap pembacaan 2,5 detik. Parser input non-blocking, maksimum
63 karakter. Antrian TX statis 8192 byte, pengiriman per iterasi
dibatasi hingga 96 byte dan kapasitas availableForWrite().
Bila antrean penuh, baris log dapat terlewat; jumlahnya dilaporkan.
ISR tidak melakukan komunikasi Serial.
ESP32 classic melalui USB-to-UART. Tidak ada perubahan periferal.

6. VALIDASI
Pengujian menggunakan g++ C++17 dengan mock API Arduino/ESP32:
51 assertion kontrol yang lama lolos, 43 assertion console lolos
(termasuk menu numerik, CSV 16 kolom, jeda, event, diagnosis, alarm,
verifikasi kondisi sensor, konfirmasi WDT dan antrean TX penuh).
Setiap loop di simulasi juga diuji konsistensi perintah relay dan
sinkronisasi PWM/LED. Ini bukan kompilasi toolchain ESP32 asli,
bukan pengukuran hardware atau uji WDT reset sungguhan.
Periksa kompilasi Arduino IDE dan perangkat fisik sebelum demo.

7. CATATAN PERAKITAN
Ikuti diagram wiring sebelumnya. Lepaskan catu 5 V eksternal dari
ESP32 ketika menghubungkan USB, kecuali board memiliki power-path
yang sesuai. Jangan memasukkan tegangan 12 V ke GPIO/rail breadboard.
