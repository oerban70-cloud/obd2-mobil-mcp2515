# Baca Kode Error Mobil Sendiri — OBD-II + MCP2515 + OLED

Lampu check engine menyala, tapi bengkel bilang tidak ada apa-apa? Alat
ini membaca sendiri kode error mobilmu, langsung dari colokan OBD-II di
bawah setir. Mobilmu sudah bicara lewat jalur CAN — dua kabel, 500 kilobit
per detik — alat ini yang mendengarkannya.

Video penjelasan (60 detik):
https://youtube.com/shorts/YymGfQRr8Dg

## Yang ditampilkan di OLED

| Layar | Arti |
|---|---|
| RPM | Putaran mesin (PID 0x0C) |
| KM/J | Kecepatan kendaraan (PID 0x0D) |
| SUHU | Suhu cairan pendingin, derajat C (PID 0x05) |
| DTC | Jumlah kode error tersimpan + kode pertama (Mode 03) |

## Komponen

| Bagian | Keterangan |
|---|---|
| ESP32 DevKit | Otak alat, kirim permintaan PID lewat SPI |
| Modul MCP2515 | CAN controller + transceiver, kristal 8 MHz |
| OLED SSD1306 128x64 | Layar I2C, alamat 0x3C |
| Port OBD-II mobil | Colokan di bawah setir (semua mobil bensin 2001 ke atas dan diesel 2004 ke atas umumnya sudah OBD-II) |

## Wiring

| Dari | Ke |
|---|---|
| OBD-II CAN-H (pin 6) | MCP2515 CANH |
| OBD-II CAN-L (pin 14) | MCP2515 CANL |
| OBD-II GND (pin 4/5) | GND |
| MCP2515 CS | ESP32 GPIO5 |
| MCP2515 INT | ESP32 GPIO4 |
| MCP2515 MOSI (SI) | ESP32 GPIO23 |
| MCP2515 MISO (SO) | ESP32 GPIO19 |
| MCP2515 SCK | ESP32 GPIO18 |
| MCP2515 VCC | ESP32 VIN 5V |
| MCP2515 GND | GND |
| OLED SDA | ESP32 GPIO21 |
| OLED SCL | ESP32 GPIO22 |
| OLED VCC | ESP32 VIN 5V |
| OLED GND | GND |

Pin 12V OBD-II (pin 16) TIDAK dipakai — ESP32 dicatu lewat USB 5V, dan
VIN 5V memberi daya ke MCP2515 + OLED.

## Cara kerja

1. ESP32 mengirim permintaan OBD-II (Mode 01 + nomor PID) ke ID 0x7DF,
   ID broadcast yang didengar semua ECU di mobil.
2. ECU mesin menjawab lewat ID 0x7E8. ESP32 menunggu jawabannya
   maksimal 200 ms, lalu mengubah byte jawaban jadi angka sesuai
   rumus SAE J1979: RPM = (A×256+B)÷4, kecepatan = A,
   suhu coolant = A−40.
3. Tiga PID dibaca bergiliran tiap 250 ms: RPM, kecepatan, suhu coolant.
4. Setelah satu putaran PID, ESP32 mengirim Mode 03 (baca kode error).
   Jawabannya berisi jumlah DTC tersimpan dan kode pertamanya,
   mis. P0300 (misfire silinder acak).
5. Semua data tampil di OLED tiap 500 ms dan dikirim juga ke Serial
   Monitor (115200 baud) untuk dicatat.

## Konfigurasi

| Pengaturan | Nilai |
|---|---|
| Kecepatan CAN | 500 kbps (standar OBD-II) |
| ID permintaan | 0x7DF |
| ID jawaban ECU | 0x7E8 |
| Kristal MCP2515 | 8 MHz — kalau modulmu berkristal 16 MHz, ganti `MCP_8MHZ` menjadi `MCP_16MHZ` di sketch |
| Interval permintaan PID | 250 ms |
| Batas tunggu jawaban | 200 ms |
| Refresh OLED | 500 ms |

## Library yang dipakai

| Library | Versi | Keterangan |
|---|---|---|
| mcp_can (Cory J. Fowler) | 1.5.1 | Driver MCP2515 |
| Adafruit_SSD1306 | 2.5.18 | Layar OLED |
| Adafruit_GFX | 2.0.0 | Grafis OLED (dependensi SSD1306) |
| Adafruit_BusIO | 1.17.4 | Bus I2C/SPI (dependensi SSD1306) |

File ZIP library ada di folder `libraries/` repo ini. SPI dan Wire
bawaan ESP32 core, tidak perlu diinstal.

## Hasil compile terverifikasi

- arduino-cli 1.6.0, ESP32 core 4.0.0
- Sketch: 333.033 byte (25% dari 1.310.720 byte)
- RAM: 24.840 byte (7% dari 327.680 byte)

## Catatan

- Colokkan alat saat kunci kontak ON (mesin boleh mati, tapi ECU harus
  bangun). Kalau OLED menampilkan "menunggu ECU", cek kabel CAN-H/CAN-L
  dan pastikan mobilmu memang OBD-II.
- Kode DTC yang tampil hanya kode PERTAMA. Untuk daftar lengkap, baca
  lewat Serial Monitor atau alat scan penuh.
- Alat ini hanya MEMBACA — tidak menghapus kode error dan tidak mengubah
  apa pun di ECU mobilmu.

## Lisensi

MIT — lihat file LICENSE.
