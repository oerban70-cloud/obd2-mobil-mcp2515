// ============================================================
//  Baca Kode Error Mobil Sendiri — OBD-II + MCP2515 + OLED
//  ESP32 meminta data lewat bus CAN (500 kbps) ke ECU mobil,
//  lalu menampilkan RPM, kecepatan, suhu coolant, dan jumlah
//  kode error (DTC) di layar OLED SSD1306 128x64.
//
//  Colokan OBD-II ada di bawah setir (semua mobil bensin
//  tahun 2001 ke atas dan diesel 2004 ke atas di Indonesia
//  umumnya sudah OBD-II). Modul MCP2515 menerjemahkan sinyal
//  CAN mobil menjadi SPI yang dibaca ESP32.
//
//  Library yang dipakai:
//    - mcp_can 1.5.1 (Cory J. Fowler) — driver MCP2515
//    - Adafruit_SSD1306 2.5.18 + Adafruit_GFX 2.0.0 — layar OLED
//    - SPI dan Wire (bawaan ESP32 core 4.0.0)
//
//  Terverifikasi compile: arduino-cli 1.6.0, ESP32 core 4.0.0.
// ============================================================

#include <SPI.h>
#include <Wire.h>
#include <mcp_can.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

// ---------------- Konfigurasi pin ----------------
// SPI bawaan ESP32 (VSPI): MOSI GPIO23, MISO GPIO19, SCK GPIO18.
// MCP2515 hanya butuh CS dan INT tambahan.
const uint8_t PIN_CAN_CS  = 5;   // Chip Select MCP2515
const uint8_t PIN_CAN_INT = 4;   // Interupsi MCP2515 (aktif LOW saat ada pesan)

// OLED SSD1306 128x64 I2C: SDA GPIO21, SCL GPIO22 (bawaan Wire ESP32).
const uint8_t PIN_OLED_SDA = 21;
const uint8_t PIN_OLED_SCL = 22;
const uint8_t ALAMAT_OLED  = 0x3C;

// ---------------- Konfigurasi CAN / OBD-II ----------------
// Modul MCP2515 yang umum dijual memakai kristal 8 MHz.
// Kalau modulmu berkristal 16 MHz, ganti MCP_8MHZ menjadi MCP_16MHZ.
const uint8_t KRISTAL_MCP2515 = MCP_8MHZ;
const uint32_t KECEPATAN_CAN  = CAN_500KBPS;  // standar OBD-II

const uint32_t ID_PERMINTAAN = 0x7DF;  // ID broadcast ke semua ECU
const uint32_t ID_JAWABAN    = 0x7E8;  // ID jawaban ECU mesin

// PID Mode 01 (data live) yang dibaca, bergiliran.
const uint8_t PID_SUHU_COOLANT = 0x05;  // suhu cairan pendingin
const uint8_t PID_RPM          = 0x0C;  // putaran mesin
const uint8_t PID_KECEPATAN    = 0x0D;  // kecepatan kendaraan
const uint8_t MODE_DATA_LIVE  = 0x01;
const uint8_t MODE_BACA_DTC   = 0x03;   // Mode 03 = baca kode error tersimpan

// ---------------- Pewaktuan ----------------
const uint32_t INTERVAL_PERMINTAAN_MS = 250;   // jeda antar permintaan PID
const uint32_t INTERVAL_TAMPIL_MS     = 500;   // jeda refresh layar OLED
const uint32_t BATAS_TUNGGU_JAWABAN_MS = 200;  // tunggu jawaban tiap PID
const uint8_t  JUMLAH_PID = 3;

// ---------------- Objek perangkat ----------------
MCP_CAN canBus(PIN_CAN_CS);
Adafruit_SSD1306 oled(128, 64, &Wire, -1);  // tanpa pin reset

// ---------------- Data kendaraan ----------------
struct DataMobil {
  int16_t rpm;            // putaran mesin (RPM), -1 = belum ada data
  int16_t kecepatanKmh;   // kecepatan (km/jam), -1 = belum ada data
  int16_t suhuCoolant;    // suhu coolant (derajat C), -127 = belum ada data
  uint8_t jumlahDtc;      // jumlah kode error tersimpan
  char    dtcPertama[6];  // kode DTC pertama, mis. "P0300"
  bool    terhubung;      // ada jawaban dari ECU
};

DataMobil mobil = {-1, -1, -127, 0, "-----", false};

// ---------------- Prototipe fungsi ----------------
void kirimPermintaan(uint8_t mode, uint8_t pid);
bool tungguJawaban(uint8_t mode, uint8_t pid, uint8_t data[8], uint8_t &panjang);
bool bacaSatuPid(uint8_t pid, int16_t &nilai);
void bacaJumlahDtc();
void tampilkanLayar();
void tampilkanNilai(int16_t nilai, const char *satuan, int16_t nilaiKosong);
char hurufDtc(uint8_t duaBitTinggi);

// ============================================================
//  SETUP
// ============================================================
void setup() {
  Serial.begin(115200);
  Serial.println("OBD-II + MCP2515 + OLED — mulai");

  // OLED dulu supaya pesan status langsung terlihat.
  Wire.begin(PIN_OLED_SDA, PIN_OLED_SCL);
  if (!oled.begin(SSD1306_SWITCHCAPVCC, ALAMAT_OLED)) {
    Serial.println("OLED tidak ditemukan di alamat 0x3C!");
    while (true) { delay(1000); }  // tidak bisa lanjut tanpa layar
  }
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  oled.setCursor(0, 0);
  oled.println("OBD-II Scanner");
  oled.println("Menghubungkan CAN...");
  oled.display();

  // MCP2515: terima semua ID standar, CAN 500 kbps.
  if (canBus.begin(MCP_ANY, KECEPATAN_CAN, KRISTAL_MCP2515) != CAN_OK) {
    Serial.println("MCP2515 gagal init! Cek kabel SPI dan CS.");
    oled.clearDisplay();
    oled.setCursor(0, 0);
    oled.println("MCP2515 GAGAL!");
    oled.println("Cek kabel SPI");
    oled.display();
    while (true) { delay(1000); }
  }
  canBus.setMode(MCP_NORMAL);
  pinMode(PIN_CAN_INT, INPUT);
  Serial.println("MCP2515 OK — CAN 500 kbps");

  oled.clearDisplay();
  oled.setCursor(0, 0);
  oled.println("CAN siap.");
  oled.println("Tunggu data ECU...");
  oled.display();
}

// ============================================================
//  LOOP — baca 3 PID bergiliran, lalu jumlah DTC, lalu tampil.
// ============================================================
void loop() {
  static const uint8_t daftarPid[JUMLAH_PID] =
      {PID_RPM, PID_KECEPATAN, PID_SUHU_COOLANT};
  static uint8_t giliranPid = 0;
  static uint32_t waktuPermintaanTerakhir = 0;
  static uint32_t waktuTampilTerakhir = 0;
  static bool giliranDtc = false;

  uint32_t sekarang = millis();

  // Minta satu PID tiap INTERVAL_PERMINTAAN_MS (bergiliran).
  if (sekarang - waktuPermintaanTerakhir >= INTERVAL_PERMINTAAN_MS) {
    waktuPermintaanTerakhir = sekarang;
    if (giliranDtc) {
      bacaJumlahDtc();          // setelah 3 PID, sekali baca DTC
      giliranDtc = false;
    } else {
      uint8_t pid = daftarPid[giliranPid];
      int16_t nilai = 0;
      if (bacaSatuPid(pid, nilai)) {
        mobil.terhubung = true;
        if (pid == PID_RPM)          mobil.rpm = nilai;
        if (pid == PID_KECEPATAN)    mobil.kecepatanKmh = nilai;
        if (pid == PID_SUHU_COOLANT) mobil.suhuCoolant = nilai;
      }
      giliranPid++;
      if (giliranPid >= JUMLAH_PID) {
        giliranPid = 0;
        giliranDtc = true;      // putaran berikutnya: baca DTC
      }
    }
  }

  // Refresh layar OLED tiap INTERVAL_TAMPIL_MS.
  if (sekarang - waktuTampilTerakhir >= INTERVAL_TAMPIL_MS) {
    waktuTampilTerakhir = sekarang;
    tampilkanLayar();
  }
}

// ============================================================
//  Kirim permintaan OBD-II: [panjang, mode, pid, 0, 0, 0, 0, 0]
// ============================================================
void kirimPermintaan(uint8_t mode, uint8_t pid) {
  uint8_t pesan[8] = {0x02, mode, pid, 0x00, 0x00, 0x00, 0x00, 0x00};
  canBus.sendMsgBuf(ID_PERMINTAAN, 0, 8, pesan);
}

// ============================================================
//  Tunggu jawaban dari ECU (ID 0x7E8, mode+0x40) sampai batas waktu.
//  Mengisi `data` dengan 8 byte jawaban, `panjang` = byte data[0].
// ============================================================
bool tungguJawaban(uint8_t mode, uint8_t pid, uint8_t data[8],
                   uint8_t &panjang) {
  uint32_t mulai = millis();
  while (millis() - mulai < BATAS_TUNGGU_JAWABAN_MS) {
    if (!digitalRead(PIN_CAN_INT)) {  // ada pesan masuk
      uint32_t idPesan = 0;
      uint8_t panjangPesan = 0;
      uint8_t isi[8] = {0};
      canBus.readMsgBuf(&idPesan, &panjangPesan, isi);
      // Jawaban yang dicari: dari ECU mesin, mode jawaban, PID sama.
      if (idPesan == ID_JAWABAN && isi[1] == mode + 0x40 &&
          isi[2] == pid) {
        memcpy(data, isi, 8);
        panjang = isi[0];
        return true;
      }
      // Pesan lain (mis. dari ECU lain) diabaikan, lanjut menunggu.
    }
  }
  return false;  // tidak ada jawaban dalam batas waktu
}

// ============================================================
//  Baca satu PID Mode 01, ubah byte jawaban jadi nilai.
//  Rumus SAE J1979: RPM = (A*256+B)/4, kecepatan = A,
//  suhu coolant = A - 40.
// ============================================================
bool bacaSatuPid(uint8_t pid, int16_t &nilai) {
  kirimPermintaan(MODE_DATA_LIVE, pid);
  uint8_t data[8] = {0};
  uint8_t panjang = 0;
  if (!tungguJawaban(MODE_DATA_LIVE, pid, data, panjang)) {
    return false;
  }
  if (pid == PID_RPM && panjang >= 4) {
    nilai = (int16_t)((data[3] * 256 + data[4]) / 4);
  } else if (pid == PID_KECEPATAN && panjang >= 3) {
    nilai = (int16_t)data[3];
  } else if (pid == PID_SUHU_COOLANT && panjang >= 3) {
    nilai = (int16_t)data[3] - 40;
  } else {
    return false;  // jawaban terlalu pendek, abaikan
  }
  Serial.print("PID 0x");
  Serial.print(pid, HEX);
  Serial.print(" = ");
  Serial.println(nilai);
  return true;
}

// ============================================================
//  Baca jumlah DTC tersimpan (Mode 03).
//  Jawaban: [panjang, 0x43, DTC1-hi, DTC1-lo, DTC2-hi, ...]
//  Jumlah DTC = (panjang - 1) / 2. Kode pertama diubah ke teks.
// ============================================================
void bacaJumlahDtc() {
  uint8_t pesan[8] = {0x01, MODE_BACA_DTC, 0x00, 0x00,
                      0x00, 0x00, 0x00, 0x00};
  canBus.sendMsgBuf(ID_PERMINTAAN, 0, 8, pesan);

  uint32_t mulai = millis();
  while (millis() - mulai < BATAS_TUNGGU_JAWABAN_MS) {
    if (!digitalRead(PIN_CAN_INT)) {
      uint32_t idPesan = 0;
      uint8_t panjangPesan = 0;
      uint8_t isi[8] = {0};
      canBus.readMsgBuf(&idPesan, &panjangPesan, isi);
      if (idPesan == ID_JAWABAN && isi[1] == MODE_BACA_DTC + 0x40) {
        uint8_t jumlah = (isi[0] >= 1) ? (isi[0] - 1) / 2 : 0;
        mobil.jumlahDtc = jumlah;
        if (jumlah > 0) {
          // Dua byte pertama = kode DTC pertama.
          uint8_t hi = isi[2];
          uint8_t lo = isi[3];
          mobil.dtcPertama[0] = hurufDtc(hi >> 6);
          mobil.dtcPertama[1] = '0' + ((hi >> 4) & 0x03);
          mobil.dtcPertama[2] = '0' + (hi & 0x0F);
          mobil.dtcPertama[3] = '0' + (lo >> 4);
          mobil.dtcPertama[4] = '0' + (lo & 0x0F);
          mobil.dtcPertama[5] = '\0';
        } else {
          strcpy(mobil.dtcPertama, "-----");
        }
        Serial.print("DTC tersimpan: ");
        Serial.print(mobil.jumlahDtc);
        Serial.print(" (pertama: ");
        Serial.print(mobil.dtcPertama);
        Serial.println(")");
        return;
      }
    }
  }
  // Tidak ada jawaban — biarkan nilai DTC lama, jangan nol-kan.
}

// Huruf depan kode DTC dari 2 bit tertinggi byte pertama:
// 00 = P (powertrain), 01 = C (chassis), 10 = B (body), 11 = U (network).
char hurufDtc(uint8_t duaBitTinggi) {
  const char huruf[4] = {'P', 'C', 'B', 'U'};
  return huruf[duaBitTinggi & 0x03];
}

// ============================================================
//  Tampilkan semua data di OLED 128x64.
// ============================================================
void tampilkanLayar() {
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);

  oled.setCursor(0, 0);
  if (mobil.terhubung) {
    oled.print("OBD-II  CAN 500k  OK");
  } else {
    oled.print("OBD-II  menunggu ECU..");
  }
  oled.drawLine(0, 10, 127, 10, SSD1306_WHITE);

  oled.setTextSize(2);
  oled.setCursor(0, 16);
  oled.print("RPM ");
  tampilkanNilai(mobil.rpm, "", -1);
  oled.setCursor(0, 34);
  oled.print("KM/J ");
  tampilkanNilai(mobil.kecepatanKmh, "", -1);
  oled.setCursor(0, 52);
  oled.print("SUHU ");
  tampilkanNilai(mobil.suhuCoolant, "C", -127);

  // Kolom kanan: jumlah DTC + kode pertama.
  oled.setTextSize(1);
  oled.setCursor(92, 16);
  oled.print("DTC:");
  oled.setCursor(92, 26);
  oled.print(mobil.jumlahDtc);
  oled.setCursor(92, 40);
  oled.print(mobil.dtcPertama);

  oled.display();
}

// Tampilkan angka + satuan, atau "----" kalau belum ada data.
void tampilkanNilai(int16_t nilai, const char *satuan,
                    int16_t nilaiKosong) {
  if (nilai == nilaiKosong) {
    oled.print("----");
  } else {
    oled.print(nilai);
    oled.print(satuan);
  }
}
