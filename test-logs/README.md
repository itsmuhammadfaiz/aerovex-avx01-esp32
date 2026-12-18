# Log Pengujian

- [`RESULTS.md`](RESULTS.md): ringkasan hasil pengujian T01–T13 alat fisik.
- Log Serial Monitor asli, foto, dan video tiap pengujian disimpan di [Google Drive 01_Pengujian](https://drive.google.com/drive/folders/1RO0Ob-CyLd08psrM1e7A-BSPV8_T5c0H) (satu subfolder per kode uji).

Jika log mentah disalin ke folder ini, jangan menyunting isinya.

## Cara merekam

1. Buka Serial Monitor (115200 baud, line ending Newline), aktifkan *Show timestamp*, lalu ketik `CSV` agar keluaran berupa data CSV tiap sampel.
2. Jalankan skenario uji sesuai tabel di `RESULTS.md`.
3. Salin seluruh output (termasuk baris `#` dan header CSV) ke file teks.

## Penamaan file

`Txx_LOG_<keterangan>.txt`, contoh `T03_LOG_hysteresis-suhu.txt`.

## Format CSV

Satu baris per sampel (tiap 2,5 s):

```
time_s,temp_C,humidity_pct,mq_adc_mV,mq_delta_mV,dht_ok,mq_ready,mq_valid,mode,fan_cmd,alarm,fault,timer_irq,button_irq,fan_starts,fan_on_s
```

Baris yang diawali `#` adalah pesan status atau balasan perintah.
