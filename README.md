# ESP32-C3 Mochi 🤖🎮

Firmware **Robot Mochi + 15 Mini-Game Arcade** berbasis **ESP32-C3 SuperMini** dengan layar OLED SSD1306 128×64, input satu tombol (TTP223 atau Push Button), dan passive buzzer.

---

## ✨ Fitur Utama

- **8 Ekspresi Animasi Mochi** (137 frame bitmap 128×64, tersimpan di `PROGMEM` pada `mochi_anims.h`)
  - Looping terus-menerus pada ekspresi aktif (tanpa *autoplay* ganti ekspresi otomatis)
  - Pergantian ekspresi manual menggunakan *single tap* / *double tap*
- **15 Mini-Game Arcade** dengan kontrol 1 tombol ultra-responsif (50 FPS fixed tick 20 ms)
- **Penyimpanan Skor Tinggi Permanen** menggunakan NVS ESP32 (`Preferences`)
- **Efek Suara Chiptune** non-blocking melalui passive buzzer (`tone()`)

---

## 🎭 Daftar Animasi Mochi

| No | Ekspresi | Jumlah Frame | Kecepatan |
| :---: | :--- | :---: | :---: |
| 1 | `HELLO` | 40 | 67 ms/frame |
| 2 | `LOVE` | 19 | 67 ms/frame |
| 3 | `HEHE` | 6 | 67 ms/frame |
| 4 | `WLE` | 15 | 67 ms/frame |
| 5 | `HUG` | 20 | 67 ms/frame |
| 6 | `EMM` | 8 | 67 ms/frame |
| 7 | `FYUH` | 20 | 67 ms/frame |
| 8 | `HUHU` | 9 | 67 ms/frame |

---

## 🕹️ Daftar 15 Game Arcade

| No | Game | Kontrol (1 Tombol) |
| :---: | :--- | :--- |
| 1 | `FLAPPY` | Tap = Flap hindari pipa |
| 2 | `DINO RUN` | Tap = Lompat, di udara = Boost |
| 3 | `AVOIDER` | Tap = Turun, 2x Tap = Naik |
| 4 | `STACK!` | Tap = Jatuhkan balok |
| 5 | `STAR CATCH` | Tap = Balik arah, 2x Tap = Dash |
| 6 | `SPACE MOCHI` | Tap = Tembak, 2x Tap = Balik arah |
| 7 | `MOCHI JUMP` | Tap = Balik arah, 2x Tap = Boost lompat |
| 8 | `BREAKOUT` | Tap = Balik dayung, 2x Tap = Dash |
| 9 | `SNAKE` | Tap = Kanan, 2x Tap = Kiri |
| 10 | `CROSSY` | Tap = Maju seberang jalan |
| 11 | `LANDER` | Tap = Gas roket, 2x Tap = Setir |
| 12 | `DOWNWELL` | Tap = Tembak, 2x Tap = Balik arah |
| 13 | `MINER` | Tap = Kail emas, 2x Tap = Bom |
| 14 | `DEFENDER` | Tap = Rudal, 2x Tap = Setir |
| 15 | `RIVER` | Tap = Tembak, 2x Tap = Setir |

> Tahan tombol (**Hold > 650 ms**) kapan saja saat bermain untuk kembali ke Menu Arcade.

---

## 🎮 Navigasi Sistem

| Mode | Tap 1x | Double Tap (2x cepat) | Hold (> 650 ms) |
| :--- | :--- | :--- | :--- |
| **Animasi Mochi** | Ekspresi berikutnya | Ekspresi sebelumnya | Masuk Menu Arcade |
| **Menu Arcade** | Item berikutnya | Item sebelumnya | Mulai game / `< MOCHI PET` |
| **Dalam Game** | Aksi utama (instant 0 ms) | Aksi kedua | Keluar ke Menu Arcade |

Parameter input default: debounce `15 ms`, window double tap `240 ms`, long press `650 ms`.

---

## 🔌 Wiring Hardware

| Komponen | Pin Modul | Pin ESP32-C3 SuperMini |
| :--- | :--- | :--- |
| **OLED SSD1306 (0.96" I2C, `0x3C`)** | SDA | `GPIO 20` |
| | SCL | `GPIO 21` |
| | VCC / GND | `3.3V` / `GND` |
| **TTP223 Touch Sensor** | I/O (SIG) | `GPIO 1` |
| | VCC / GND | `3.3V` / `GND` |
| **Passive Buzzer** | `+` | `GPIO 2` |
| | `-` | `GND` |

### Opsional: Ganti TTP223 ke Push Button Mekanik
Pasang push button di antara **`GPIO 1`** dan **`GND`**, lalu ubah konfigurasi di `robot_mochi_games.ino`:
1. Di `setup()`: ubah `pinMode(PIN_TOUCH, INPUT);` menjadi `pinMode(PIN_TOUCH, INPUT_PULLUP);`
2. Di `touch_update()`: ubah `digitalRead(PIN_TOUCH) == HIGH` menjadi `digitalRead(PIN_TOUCH) == LOW`
3. *(Opsional)* Naikkan `T_DEBOUNCE_MS` dari `15` ke `25` jika tombol terasa memantul.

---

## 🚀 Cara Upload (Arduino IDE)

1. Clone atau download repository ini.
   > **Catatan Arduino IDE:** Pastikan file `robot_mochi_games.ino` dan `mochi_anims.h` berada di dalam folder bernama **`robot_mochi_games`** (rename folder hasil clone bila perlu agar sesuai nama file `.ino`).
2. Install **ESP32 Board Package** melalui Boards Manager.
3. Install library berikut melalui Library Manager:
   - `Adafruit GFX Library`
   - `Adafruit SSD1306`
4. Buka `robot_mochi_games.ino` di Arduino IDE.
5. Pilih board: **ESP32C3 Dev Module** (aktifkan `USB CDC On Boot: Enabled` jika ingin melihat log Serial di `115200` baud).
6. Pilih port COM yang sesuai lalu klik **Upload**.

---

## 📁 Struktur Repository

```text
.
├── robot_mochi_games.ino   # Firmware utama (Animasi Mochi + 15 Game Arcade)
├── mochi_anims.h           # Data bitmap 8 ekspresi animasi (137 frame, PROGMEM)
├── .gitignore
└── README.md
```
