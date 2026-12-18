# Log Pengujian

Folder ini berisi log Serial Monitor **asli** dari pengujian alat fisik. Jangan menyunting isi log.

## Cara merekam

1. Buka Serial Monitor (115200 baud, line ending Newline), lalu ketik `CSV` agar keluaran berupa data CSV tiap sampel.
2. Jalankan skenario uji sesuai Tabel 5.1 laporan.
3. Salin seluruh output (termasuk baris `#` dan header CSV) ke file teks.

## Penamaan file

`Txx_<deskripsi>_<YYYYMMDD>.csv`, contoh `T03_hysteresis_suhu_20261218.csv`.

## Format CSV

Satu baris per sampel (tiap 2,5 s):

```
time_s,temp_C,humidity_pct,mq_adc_mV,mq_delta_mV,dht_ok,mq_ready,mq_valid,mode,fan_cmd,alarm,fault,timer_irq,button_irq,fan_starts,fan_on_s
```

Baris yang diawali `#` adalah pesan status atau balasan perintah.
