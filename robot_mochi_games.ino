/*
 * ╔═══════════════════════════════════════════════════════════════════╗
 * ║             ROBOT MOCHI + 4 ARCADE GAMES (ESP32-C3)               ║
 * ║  Hardware : ESP32-C3 SuperMini                                    ║
 * ║  Display  : OLED SSD1306 128x64 I2C (SDA: GPIO 20, SCL: GPIO 21) ║
 * ║  Input    : TTP223 Capacitive Touch Sensor (GPIO 1)               ║
 * ║  Audio    : Passive Buzzer (GPIO 2)                               ║
 * ╚═══════════════════════════════════════════════════════════════════╝
 */

#include <Arduino.h>
#include <Wire.h>
#include <Preferences.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "mochi_anims.h"

// ═══════════════════════════════════════════════════════════════════
//  1. HARDWARE CONFIGURATION
// ═══════════════════════════════════════════════════════════════════
#define PIN_SDA         20
#define PIN_SCL         21
#define PIN_TOUCH        1
#define PIN_BUZZER       2

#define OLED_WIDTH     128
#define OLED_HEIGHT     64
#define OLED_RESET      -1
#define OLED_I2C_ADDR 0x3C

static Adafruit_SSD1306 oled(OLED_WIDTH, OLED_HEIGHT, &Wire, OLED_RESET);
static Preferences      prefs;

// ═══════════════════════════════════════════════════════════════════
//  2. TYPES & DATA STRUCTURES
// ═══════════════════════════════════════════════════════════════════
struct Note {
  uint16_t freq;
  uint16_t dur_ms;
  uint16_t gap_ms;
};

enum SysState : uint8_t {
  ST_ANIMATION,
  ST_MAIN_MENU,
  ST_GAME_INTRO,
  ST_GAME_PLAY,
  ST_GAME_OVER
};

struct FlPipe {
  int16_t x;
  int16_t gy;
  bool    scored;
};

struct DnObs {
  int16_t x;
  uint8_t type;
  bool    active;
};

struct AvObs {
  int16_t x;
  uint8_t lane;
  uint8_t w;
  bool    active;
};

struct StBlock {
  int16_t x;
  int16_t w;
};

// ═══════════════════════════════════════════════════════════════════
//  3. AUDIO ENGINE & SOUND PRESETS
// ═══════════════════════════════════════════════════════════════════
#define N_C4  262
#define N_E4  330
#define N_G4  392
#define N_C5  523
#define N_D5  587
#define N_E5  659
#define N_F5  698
#define N_G5  784
#define N_A5  880
#define N_B5  988
#define N_C6 1047
#define N_D6 1175
#define N_E6 1319
#define N_F6 1397
#define N_END   0

static const Note mel_opening[]  = {{N_G4,100,20},{N_C5,100,20},{N_E5,100,20},{N_G5,100,20},{N_C6,100,20},{N_D6,100,20},{N_E6,200,200},{N_END,0,0}};
static const Note snd_select[]   = {{N_G4,60,0},{N_END,0,0}};
static const Note snd_double[]   = {{N_C5,50,0},{N_E5,50,0},{N_G5,50,0},{N_END,0,0}};
static const Note snd_long[]     = {{N_C6,100,20},{N_D6,100,20},{N_E6,100,20},{N_F6,200,200},{N_END,0,0}};
static const Note snd_start[]    = {{N_E5,70,0},{N_G5,70,0},{N_C6,120,0},{N_END,0,0}};
static const Note snd_intro[]    = {{N_C5,80,20},{N_E5,80,20},{N_G5,80,20},{N_C6,150,0},{N_END,0,0}};
static const Note snd_flap[]     = {{N_A5,25,0},{N_END,0,0}};
static const Note snd_score[]    = {{N_C5,50,0},{N_G5,70,0},{N_END,0,0}};
static const Note snd_jump[]     = {{N_C5,40,0},{N_E5,40,0},{N_END,0,0}};
static const Note snd_highjump[] = {{N_C5,35,0},{N_E5,35,0},{N_G5,60,0},{N_END,0,0}};
static const Note snd_dead[]     = {{400,80,10},{300,80,10},{200,150,0},{N_END,0,0}};
static const Note snd_drop[]     = {{N_G5,50,0},{N_E5,50,0},{N_END,0,0}};
static const Note snd_perfect[]  = {{N_C5,40,0},{N_E5,40,0},{N_G5,40,0},{N_C6,80,0},{N_END,0,0}};
static const Note snd_back[]     = {{N_C6,60,0},{N_G4,100,0},{N_END,0,0}};

static const Note* aud_mel     = nullptr;
static uint8_t     aud_idx     = 0;
static uint32_t    aud_start_t = 0;
static uint32_t    aud_wait_t  = 0;
static bool        aud_gap     = false;

void aud_play(const Note* m) {
  noTone(PIN_BUZZER);
  aud_mel     = m;
  aud_idx     = 0;
  aud_wait_t  = 0;
  aud_start_t = millis();
  aud_gap     = false;
}

void aud_update() {
  if (!aud_mel) return;
  if (millis() - aud_start_t < aud_wait_t) return;

  if (aud_gap) {
    aud_gap = false;
    aud_idx++;
  }

  if (aud_mel[aud_idx].freq == N_END) {
    noTone(PIN_BUZZER);
    aud_mel = nullptr;
    return;
  }

  tone(PIN_BUZZER, aud_mel[aud_idx].freq, aud_mel[aud_idx].dur_ms);
  aud_start_t = millis();

  if (aud_mel[aud_idx].gap_ms > 0) {
    aud_wait_t = aud_mel[aud_idx].dur_ms + aud_mel[aud_idx].gap_ms;
    aud_gap    = true;
  } else {
    aud_wait_t = aud_mel[aud_idx].dur_ms;
    aud_idx++;
  }
}

// ═══════════════════════════════════════════════════════════════════
//  4. TOUCH INPUT ENGINE (DEBOUNCED + DUAL-MODE DISPATCH)
// ═══════════════════════════════════════════════════════════════════
#define T_DEBOUNCE_MS  15
#define T_DOUBLE_MS   240
#define T_LONG_MS     650

// Event Flags (dikosongkan tiap tick 50 FPS)
static bool ev_press  = false; // Instant response pada rising edge (gameplay arcade)
static bool ev_single = false; // Resolved single click (UI & navigasi aman dari bentrok double tap)
static bool ev_double = false; // Resolved double click
static bool ev_long   = false; // Long press hold (kembali / aksi khusus)
static bool tf_raw    = false; // State tombol ter-filter debounce

enum TouchFsmState : uint8_t {
  TF_IDLE,
  TF_PRESSED,
  TF_WAIT_DOUBLE,
  TF_HOLD_LOCKED
};

static TouchFsmState tf_state   = TF_IDLE;
static bool          tf_last_hw = false;
static uint32_t      tf_db_time = 0;
static uint32_t      tf_press_t = 0;
static uint32_t      tf_rel_t   = 0;

void touch_update() {
  // 1. Hardware Debounce
  bool hw_state = (digitalRead(PIN_TOUCH) == HIGH);
  uint32_t now  = millis();

  if (hw_state != tf_last_hw) {
    tf_db_time = now;
    tf_last_hw = hw_state;
  }

  if (now - tf_db_time >= T_DEBOUNCE_MS) {
    tf_raw = hw_state;
  }

  // 2. Finite State Machine
  switch (tf_state) {
    case TF_IDLE:
      if (tf_raw) {
        tf_press_t = now;
        ev_press   = true; // Instant trigger untuk game refleks cepat
        tf_state   = TF_PRESSED;
      }
      break;

    case TF_PRESSED:
      if (!tf_raw) {
        tf_rel_t = now;
        tf_state = TF_WAIT_DOUBLE;
      } else if (now - tf_press_t >= T_LONG_MS) {
        ev_long  = true;
        tf_state = TF_HOLD_LOCKED;
      }
      break;

    case TF_WAIT_DOUBLE:
      if (tf_raw) {
        ev_press  = true;
        ev_double = true;
        tf_state  = TF_HOLD_LOCKED;
      } else if (now - tf_rel_t >= T_DOUBLE_MS) {
        ev_single = true; // Hanya terpicu jika TIDAK ada tap kedua!
        tf_state  = TF_IDLE;
      }
      break;

    case TF_HOLD_LOCKED:
      if (!tf_raw) {
        tf_state = TF_IDLE;
      }
      break;
  }
}

// ═══════════════════════════════════════════════════════════════════
//  5. SYSTEM GLOBALS & NVS HIGH SCORE
// ═══════════════════════════════════════════════════════════════════
static SysState sys_st  = ST_ANIMATION;
static uint32_t g_frame = 0;

#define TOTAL_GAMES 15
#define TOTAL_MENU_ITEMS 16

static const char* const GAME_NAMES[TOTAL_GAMES] = {
  "FLAPPY", "DINO RUN", "AVOIDER", "STACK!", "STAR CATCH", "SPACE MOCHI", "MOCHI JUMP", "BREAKOUT", "SNAKE", "CROSSY", "LANDER", "DOWNWELL", "MINER", "DEFENDER", "RIVER"
};

static const char* const MENU_ITEMS[TOTAL_MENU_ITEMS] = {
  "FLAPPY", "DINO RUN", "AVOIDER", "STACK!", "STAR CATCH", "SPACE MOCHI", "MOCHI JUMP", "BREAKOUT", "SNAKE", "CROSSY", "LANDER", "DOWNWELL", "MINER", "DEFENDER", "RIVER", "< MOCHI PET"
};

static const char* const MENU_DESC[TOTAL_MENU_ITEMS] = {
  "Tap=Flap hindari pipa",
  "Tap=Lompat Di udara=Boost",
  "Tap=Turun 2x=Naik",
  "Tap=Jatuhkan balok",
  "Tap=Balik arah 2x=Dash",
  "Tap=Tembak 2x=Balik arah",
  "Tap=Balik 2x=Boost lompat",
  "Tap=Balik dayung 2x=Dash",
  "Tap=Kanan 2x=Kiri (Ular)",
  "Tap=Maju seberang jalan",
  "Tap=Gas roket 2x=Setir",
  "Tap=Tembak 2x=Balik arah",
  "Tap=Kail emas 2x=Bom",
  "Tap=Rudal 2x=Setir",
  "Tap=Tembak 2x=Setir",
  "Kembali ke animasi Mochi"
};

static int16_t sel_menu = 0;
static int16_t cur_game = 0;
static int16_t score    = 0;
static int16_t best[TOTAL_GAMES] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
static int16_t go_timer = 0;
static uint32_t intro_start = 0;

void load_highscores() {
  prefs.begin("mochi_game", false);
  for (int i = 0; i < TOTAL_GAMES; i++) {
    char key[8];
    snprintf(key, sizeof(key), "hs_%d", i);
    best[i] = prefs.getInt(key, 0);
  }
}

void save_highscore(int g, int sc) {
  if (g >= 0 && g < TOTAL_GAMES && sc > best[g]) {
    best[g] = sc;
    char key[8];
    snprintf(key, sizeof(key), "hs_%d", g);
    prefs.putInt(key, best[g]);
  }
}

// ═══════════════════════════════════════════════════════════════════
//  6. GRAPHIC PRIMITIVES & HELPER FUNCTIONS
// ═══════════════════════════════════════════════════════════════════
// Ellipse helpers (kompatibel penuh dengan semua versi Adafruit_GFX)
void gfx_draw_ellipse(int16_t cx, int16_t cy, int16_t rx, int16_t ry, uint16_t color) {
  int32_t rx2 = (int32_t)rx * rx;
  int32_t ry2 = (int32_t)ry * ry;
  int16_t x = 0, y = ry;
  int32_t px = 0, py = 2 * rx2 * y;

  // Region 1
  int32_t p = (int32_t)(ry2 - (rx2 * ry) + (0.25f * rx2));
  while (px < py) {
    oled.drawPixel(cx + x, cy + y, color);
    oled.drawPixel(cx - x, cy + y, color);
    oled.drawPixel(cx + x, cy - y, color);
    oled.drawPixel(cx - x, cy - y, color);
    x++;
    px += 2 * ry2;
    if (p < 0) {
      p += ry2 + px;
    } else {
      y--;
      py -= 2 * rx2;
      p += ry2 + px - py;
    }
  }

  // Region 2
  p = (int32_t)(ry2 * (x + 0.5f) * (x + 0.5f) + rx2 * (y - 1) * (y - 1) - rx2 * ry2);
  while (y >= 0) {
    oled.drawPixel(cx + x, cy + y, color);
    oled.drawPixel(cx - x, cy + y, color);
    oled.drawPixel(cx + x, cy - y, color);
    oled.drawPixel(cx - x, cy - y, color);
    y--;
    py -= 2 * rx2;
    if (p > 0) {
      p += rx2 - py;
    } else {
      x++;
      px += 2 * ry2;
      p += rx2 - py + px;
    }
  }
}

void gfx_fill_ellipse(int16_t cx, int16_t cy, int16_t rx, int16_t ry, uint16_t color) {
  int32_t rx2 = (int32_t)rx * rx;
  int32_t ry2 = (int32_t)ry * ry;
  for (int16_t y = -ry; y <= ry; y++) {
    int16_t x = sqrt((float)(rx2 * (ry2 - (int32_t)y * y)) / ry2);
    oled.drawFastHLine(cx - x, cy + y, 2 * x + 1, color);
  }
}

void d_body(int cx, int cy, int r) {
  oled.fillCircle(cx, cy, r,     SSD1306_WHITE);
  oled.fillCircle(cx, cy, r - 2, SSD1306_BLACK);
  oled.drawCircle(cx, cy, r,     SSD1306_WHITE);
}

void d_eyes_normal(int cx, int cy) {
  oled.fillCircle(cx - 7, cy - 4, 3, SSD1306_WHITE);
  oled.fillCircle(cx + 7, cy - 4, 3, SSD1306_WHITE);
  oled.fillCircle(cx - 7, cy - 4, 1, SSD1306_BLACK);
  oled.fillCircle(cx + 7, cy - 4, 1, SSD1306_BLACK);
}

void d_eyes_blink(int cx, int cy) {
  oled.drawLine(cx - 10, cy - 4, cx - 4,  cy - 4, SSD1306_WHITE);
  oled.drawLine(cx + 4,  cy - 4, cx + 10, cy - 4, SSD1306_WHITE);
}

void d_eyes_happy(int cx, int cy) {
  oled.drawLine(cx - 11, cy - 6, cx - 7,  cy - 3, SSD1306_WHITE);
  oled.drawLine(cx - 7,  cy - 3, cx - 3,  cy - 6, SSD1306_WHITE);
  oled.drawLine(cx + 3,  cy - 6, cx + 7,  cy - 3, SSD1306_WHITE);
  oled.drawLine(cx + 7,  cy - 3, cx + 11, cy - 6, SSD1306_WHITE);
}

void d_eyes_star(int cx, int cy) {
  oled.drawLine(cx - 10, cy - 4, cx - 6, cy - 4, SSD1306_WHITE);
  oled.drawLine(cx - 8,  cy - 6, cx - 8, cy - 2, SSD1306_WHITE);
  oled.drawPixel(cx - 10, cy - 6, SSD1306_WHITE);
  oled.drawPixel(cx - 6,  cy - 6, SSD1306_WHITE);
  oled.drawPixel(cx - 10, cy - 2, SSD1306_WHITE);
  oled.drawPixel(cx - 6,  cy - 2, SSD1306_WHITE);

  oled.drawLine(cx + 6, cy - 4, cx + 10, cy - 4, SSD1306_WHITE);
  oled.drawLine(cx + 8, cy - 6, cx + 8,  cy - 2, SSD1306_WHITE);
  oled.drawPixel(cx + 6,  cy - 6, SSD1306_WHITE);
  oled.drawPixel(cx + 10, cy - 6, SSD1306_WHITE);
  oled.drawPixel(cx + 6,  cy - 2, SSD1306_WHITE);
  oled.drawPixel(cx + 10, cy - 2, SSD1306_WHITE);
}

void d_eyes_angry(int cx, int cy) {
  oled.drawLine(cx - 11, cy - 8, cx - 4, cy - 5, SSD1306_WHITE);
  oled.drawLine(cx + 4,  cy - 5, cx + 11, cy - 8, SSD1306_WHITE);
  oled.fillCircle(cx - 7, cy - 3, 2, SSD1306_WHITE);
  oled.fillCircle(cx + 7, cy - 3, 2, SSD1306_WHITE);
}

void d_mouth_smile(int cx, int cy) {
  oled.drawLine(cx - 6, cy + 5, cx - 3, cy + 8, SSD1306_WHITE);
  oled.drawLine(cx - 3, cy + 8, cx + 3, cy + 8, SSD1306_WHITE);
  oled.drawLine(cx + 3, cy + 8, cx + 6, cy + 5, SSD1306_WHITE);
}

void d_mouth_wow(int cx, int cy)   { oled.drawCircle(cx, cy + 7, 4, SSD1306_WHITE); }
void d_mouth_angry(int cx, int cy) {
  oled.drawLine(cx - 5, cy + 8, cx - 2, cy + 6, SSD1306_WHITE);
  oled.drawLine(cx - 2, cy + 6, cx + 2, cy + 6, SSD1306_WHITE);
  oled.drawLine(cx + 2, cy + 6, cx + 5, cy + 8, SSD1306_WHITE);
}

void d_blush(int cx, int cy) {
  oled.fillCircle(cx - 13, cy + 4, 3, SSD1306_WHITE);
  oled.fillCircle(cx + 13, cy + 4, 3, SSD1306_WHITE);
  oled.fillCircle(cx - 13, cy + 4, 1, SSD1306_BLACK);
  oled.fillCircle(cx + 13, cy + 4, 1, SSD1306_BLACK);
}

void d_hint(const char* left, const char* right) {
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  if (left && left[0]) {
    oled.setCursor(0, 56);
    oled.print(left);
  }
  if (right && right[0]) {
    oled.setCursor(OLED_WIDTH - strlen(right) * 6, 56);
    oled.print(right);
  }
}

void d_score_hud(int sc) {
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  oled.setCursor(2, 2);
  oled.print(sc);
  if (tf_raw) oled.fillCircle(122, 4, 3, SSD1306_WHITE);
  else        oled.drawCircle(122, 4, 3, SSD1306_WHITE);
}

void d_bird(int x, int y, int wing, bool dead) {
  if (!dead) {
    if (wing == 1) {
      oled.drawLine(x - 3, y, x - 7, y - 4, SSD1306_WHITE);
      oled.drawLine(x + 3, y, x + 7, y - 4, SSD1306_WHITE);
      oled.fillCircle(x - 7, y - 4, 2, SSD1306_WHITE);
      oled.fillCircle(x + 7, y - 4, 2, SSD1306_WHITE);
    } else if (wing == 2) {
      oled.drawLine(x - 3, y, x - 7, y + 3, SSD1306_WHITE);
      oled.drawLine(x + 3, y, x + 7, y + 3, SSD1306_WHITE);
      oled.fillCircle(x - 7, y + 3, 2, SSD1306_WHITE);
      oled.fillCircle(x + 7, y + 3, 2, SSD1306_WHITE);
    } else {
      oled.drawLine(x - 3, y, x - 7, y - 1, SSD1306_WHITE);
      oled.drawLine(x + 3, y, x + 7, y - 1, SSD1306_WHITE);
    }
  } else {
    oled.drawLine(x - 3, y, x - 7, y + 4, SSD1306_WHITE);
    oled.drawLine(x + 3, y, x + 7, y + 4, SSD1306_WHITE);
  }
  oled.fillCircle(x, y, 5, SSD1306_WHITE);
  oled.fillCircle(x, y, 3, SSD1306_BLACK);
  oled.drawCircle(x, y, 5, SSD1306_WHITE);
  if (!dead) {
    oled.fillCircle(x + 2, y - 1, 2, SSD1306_WHITE);
    oled.fillCircle(x + 2, y - 1, 1, SSD1306_BLACK);
    oled.drawLine(x + 5, y + 1, x + 7, y + 1, SSD1306_WHITE);
    oled.fillCircle(x + 1, y + 2, 1, SSD1306_WHITE);
  } else {
    oled.drawLine(x + 1, y - 2, x + 3, y,     SSD1306_WHITE);
    oled.drawLine(x + 3, y - 2, x + 1, y,     SSD1306_WHITE);
    oled.drawLine(x - 2, y + 3, x + 2, y + 3, SSD1306_WHITE);
  }
}

void d_mochi(int x, int y, int legf, bool duck) {
  int r  = duck ? 4 : 6;
  int cy = duck ? y + 2 : y;
  oled.fillCircle(x, cy, r + 1, SSD1306_WHITE);
  oled.fillCircle(x, cy, r - 1, SSD1306_BLACK);
  oled.drawCircle(x, cy, r + 1, SSD1306_WHITE);
  oled.fillCircle(x + 3, cy - 2, 2, SSD1306_WHITE);
  oled.fillCircle(x + 3, cy - 2, 1, SSD1306_BLACK);
  if (!duck) {
    static const int8_t lg[] = {3, 1, -1, -3, -1, 1};
    oled.fillCircle(x - 3, y + r + 1 + lg[legf % 6], 2, SSD1306_WHITE);
    oled.fillCircle(x + 2, y + r + 1 - lg[legf % 6], 2, SSD1306_WHITE);
  }
}

void d_ground(int gy, int off) {
  oled.fillRect(0, gy, OLED_WIDTH, OLED_HEIGHT - gy, SSD1306_WHITE);
  oled.fillRect(0, gy + 2, OLED_WIDTH, OLED_HEIGHT - gy - 2, SSD1306_BLACK);
  oled.drawLine(0, gy, 127, gy, SSD1306_WHITE);
  for (int x = 0; x < OLED_WIDTH; x += 8) {
    int gx = (x - off % 8 + 128) % 128;
    oled.drawPixel(gx,     gy + 1, SSD1306_WHITE);
    oled.drawPixel(gx + 2, gy + 1, SSD1306_WHITE);
  }
}

void d_clouds(int off) {
  int c1 = (60 - off / 3 + 512) % 140;
  int c2 = (105 - off / 2 + 512) % 150;
  oled.fillCircle(c1, 9, 5, SSD1306_WHITE);
  oled.fillCircle(c1 + 6, 7, 6, SSD1306_WHITE);
  oled.fillCircle(c1 + 12, 9, 5, SSD1306_WHITE);
  oled.fillRect(c1, 9, 13, 5, SSD1306_WHITE);
  oled.fillCircle(c2, 7, 4, SSD1306_WHITE);
  oled.fillCircle(c2 + 5, 5, 4, SSD1306_WHITE);
  oled.fillCircle(c2 + 9, 7, 3, SSD1306_WHITE);
  oled.fillRect(c2, 7, 10, 4, SSD1306_WHITE);
}

// ═══════════════════════════════════════════════════════════════════
//  7. MOCHI CAT EXPRESSIONS ANIMATION ENGINE (8 ANIMATIONS MERGED)
// ═══════════════════════════════════════════════════════════════════
// Urutan animasi: 0: HELLO, 1: LOVE, 2: HEHE, 3: WLE, 4: HUG, 5: EMM, 6: FYUH, 7: HUHU
static uint8_t  current_anim_idx    = 0;
static uint16_t current_anim_frame  = 0;
static uint32_t last_anim_tick      = 0;

void eye_init() {
  current_anim_idx   = 0; // Mulai dari sapaan HELLO saat robot menyala / kembali dari game
  current_anim_frame = 0;
  last_anim_tick     = millis();
}

// ── State Handler Animasi Mochi Cat ──
void update_animation() {
  uint32_t now = millis();

  // Tap 1x: Langsung lompat ke animasi ekspresi berikutnya
  if (ev_single) {
    current_anim_idx   = (current_anim_idx + 1) % TOTAL_MOCHI_ANIMS;
    current_anim_frame = 0;
    aud_play(snd_select);
  }

  // Double Tap: Langsung lompat ke animasi ekspresi sebelumnya
  if (ev_double) {
    current_anim_idx   = (current_anim_idx - 1 + TOTAL_MOCHI_ANIMS) % TOTAL_MOCHI_ANIMS;
    current_anim_frame = 0;
    aud_play(snd_double);
  }

  // Hold (>650ms): Masuk ke Menu Utama Arcade
  if (ev_long) {
    aud_play(snd_long);
    sys_st = ST_MAIN_MENU;
    return;
  }

  const MochiAnimDesc& cur = MOCHI_ANIMS[current_anim_idx];

  // Putar animasi yang aktif terus-menerus (looping tanpa autoplay ganti ekspresi)
  if (now - last_anim_tick >= cur.delay_ms) {
    last_anim_tick = now;
    current_anim_frame++;

    if (current_anim_frame >= cur.frame_count) {
      current_anim_frame = 0;
    }
  }

  // Render Layar Penuh Animasi Mochi Cat (128x64)
  oled.clearDisplay();
  const uint8_t* bmp = (const uint8_t*)pgm_read_ptr(&(cur.frames[current_anim_frame]));
  oled.drawBitmap(0, 0, bmp, 128, 64, SSD1306_WHITE);
  oled.display();
}


void update_main_menu() {
  // Navigasi menu
  if (ev_single) {
    sel_menu = (sel_menu + 1) % TOTAL_MENU_ITEMS;
    aud_play(snd_select);
  }
  if (ev_double) {
    sel_menu = (sel_menu - 1 + TOTAL_MENU_ITEMS) % TOTAL_MENU_ITEMS;
    aud_play(snd_double);
  }

  // Pilih item menu
  if (ev_long) {
    if (sel_menu == TOTAL_MENU_ITEMS - 1) {
      // Kembali ke animasi Mochi!
      aud_play(snd_back);
      eye_init();
      sys_st = ST_ANIMATION;
      return;
    } else {
      // Masuk ke game terpilih
      cur_game    = sel_menu;
      score       = 0;
      intro_start = millis();
      aud_play(snd_intro);
      sys_st = ST_GAME_INTRO;
      return;
    }
  }

  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  oled.setCursor(18, 0);
  oled.print("[ MOCHI ARCADE ]");
  oled.drawLine(0, 9, 127, 9, SSD1306_WHITE);

  // Render 4 game pertama + item kembali (scrollable jika melebihi ruang)
  int start_idx = 0;
  if (sel_menu >= 3) {
    start_idx = sel_menu - 2;
    if (start_idx > TOTAL_MENU_ITEMS - 4) {
      start_idx = TOTAL_MENU_ITEMS - 4;
    }
  }
  for (int i = 0; i < 4; i++) {
    int item_idx = start_idx + i;
    if (item_idx >= TOTAL_MENU_ITEMS) break;

    int dy = 11 + i * 11;
    if (item_idx == sel_menu) {
      oled.fillRoundRect(0, dy, 127, 10, 2, SSD1306_WHITE);
      oled.setTextColor(SSD1306_BLACK);
      oled.setCursor(3, dy + 1);
      oled.print(">");
      oled.setCursor(11, dy + 1);
      oled.print(MENU_ITEMS[item_idx]);

      if (item_idx < TOTAL_GAMES) {
        char buf[12];
        snprintf(buf, sizeof(buf), "HI:%d", best[item_idx]);
        oled.setCursor(OLED_WIDTH - strlen(buf) * 6 - 2, dy + 1);
        oled.print(buf);
      }
      oled.setTextColor(SSD1306_WHITE);
    } else {
      oled.setCursor(11, dy + 1);
      oled.print(MENU_ITEMS[item_idx]);
      if (item_idx < TOTAL_GAMES && best[item_idx] > 0) {
        char buf[12];
        snprintf(buf, sizeof(buf), "%d", best[item_idx]);
        oled.setCursor(OLED_WIDTH - strlen(buf) * 6 - 2, dy + 1);
        oled.print(buf);
      }
    }
  }

  oled.drawLine(0, 55, 127, 55, SSD1306_WHITE);
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  oled.setCursor(0, 57);
  oled.print(MENU_DESC[sel_menu]);
  oled.display();
}

void update_game_intro() {
  uint32_t elapsed = millis() - intro_start;
  int frame = elapsed / 40;

  oled.clearDisplay();
  int r = 32 - frame * 2;
  if (r > 0) {
    for (int i = 0; i < 3; i++) {
      if (r - i * 4 > 0) oled.drawCircle(64, 32, r - i * 4, SSD1306_WHITE);
    }
    oled.setTextSize(2);
    oled.setTextColor(SSD1306_WHITE);
    int tw = strlen(GAME_NAMES[cur_game]) * 12;
    oled.setCursor((OLED_WIDTH - tw) / 2, 22);
    oled.print(GAME_NAMES[cur_game]);
    oled.display();
  } else {
    game_init(cur_game);
    sys_st = ST_GAME_PLAY;
  }
}

void update_game_over() {
  go_timer++;

  if (go_timer > 35) {
    // Retry instan dengan tap
    if (ev_press || ev_single) {
      score = 0;
      game_init(cur_game);
      aud_play(snd_start);
      sys_st = ST_GAME_PLAY;
      return;
    }
    // Kembali ke menu dengan hold
    if (ev_long) {
      aud_play(snd_back);
      sys_st = ST_MAIN_MENU;
      return;
    }
  }

  oled.clearDisplay();
  oled.drawRoundRect(1, 1, 126, 62, 4, SSD1306_WHITE);
  oled.setTextSize(2);
  oled.setTextColor(SSD1306_WHITE);
  oled.setCursor(10, 4);  oled.print("GAME");
  oled.setCursor(10, 20); oled.print("OVER!");
  d_bird(108, 26, 0, true);

  oled.setTextSize(1);
  oled.setCursor(6, 38); oled.print("SCORE : "); oled.print(score);
  oled.setCursor(6, 47); oled.print("BEST  : "); oled.print(best[cur_game]);

  oled.setCursor(6, 56);
  if      (score > 0 && score >= best[cur_game]) oled.print("NEW RECORD!");
  else if (score >= 20) oled.print("S RANK ***");
  else if (score >= 10) oled.print("A RANK  **");
  else if (score >=  5) oled.print("B RANK   *");
  else                  oled.print("KEEP TRY .");

  if (go_timer > 35 && (go_timer / 12) % 2 == 0) {
    d_hint("T:Retry", "H:Menu");
  }
  oled.display();
}

// ═══════════════════════════════════════════════════════════════════
//  9. ARCADE GAMES
// ═══════════════════════════════════════════════════════════════════

// ───────────────────────────────────────────────────────────────────
//  GAME 0: FLAPPY MOCHI
// ───────────────────────────────────────────────────────────────────
#define FL_GRAVITY   0.18f
#define FL_FLAP     -2.3f
#define FL_PIPE_SPD  2
#define FL_PIPE_GAP  34
#define FL_PIPE_W    8
#define FL_PIPE_SPC  90
#define FL_NPIPES    3
#define FL_GROUND    56
#define FL_BIRD_X    22
#define FL_BIRD_R    4

static float    fl_y, fl_vel;
static int16_t  fl_wing;
static FlPipe   fl_pipes[FL_NPIPES];
static int16_t  fl_bg, fl_gnd;

void flappy_init() {
  fl_y    = 28.0f;
  fl_vel  = 0.0f;
  fl_wing = 0;
  fl_bg   = 0;
  fl_gnd  = 0;
  for (int i = 0; i < FL_NPIPES; i++) {
    fl_pipes[i].x      = OLED_WIDTH + 20 + i * FL_PIPE_SPC;
    fl_pipes[i].gy     = random(8, FL_GROUND - FL_PIPE_GAP - 6);
    fl_pipes[i].scored = false;
  }
}

void flappy_update() {
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  // Instant flap pada sentuhan
  if (ev_press) {
    fl_vel  = FL_FLAP;
    fl_wing = 1;
    aud_play(snd_flap);
  }

  // Fisika gerak
  fl_vel += FL_GRAVITY;
  if (fl_vel > 4.0f) fl_vel = 4.0f;
  fl_y += fl_vel;
  if (g_frame % 5 == 0) fl_wing = (fl_wing + 1) % 3;

  int cur_spd = constrain(FL_PIPE_SPD + (score / 5), 1, 3);
  int cur_spc = FL_PIPE_SPC + ((cur_spd - 1) * 15);

  // Pergerakan pipa
  for (int i = 0; i < FL_NPIPES; i++) {
    fl_pipes[i].x -= cur_spd;
    if (!fl_pipes[i].scored && fl_pipes[i].x + FL_PIPE_W < FL_BIRD_X) {
      fl_pipes[i].scored = true;
      score++;
      save_highscore(0, score);
      aud_play(snd_score);
    }
    if (fl_pipes[i].x + FL_PIPE_W < 0) {
      int mx = 0;
      for (int j = 0; j < FL_NPIPES; j++) {
        if (fl_pipes[j].x > mx) mx = fl_pipes[j].x;
      }
      fl_pipes[i].x      = mx + cur_spc;
      fl_pipes[i].gy     = random(6, FL_GROUND - FL_PIPE_GAP - 6);
      fl_pipes[i].scored = false;
    }
  }

  fl_bg  = (fl_bg + 1) % 256;
  fl_gnd = (fl_gnd + cur_spd) % 8;

  // Deteksi tabrakan
  int by = (int)fl_y;
  bool dead = (by + FL_BIRD_R >= FL_GROUND) || (by - FL_BIRD_R <= 0);
  if (!dead) {
    for (int i = 0; i < FL_NPIPES; i++) {
      if (FL_BIRD_X + FL_BIRD_R > fl_pipes[i].x && FL_BIRD_X - FL_BIRD_R < fl_pipes[i].x + FL_PIPE_W) {
        if (by - FL_BIRD_R < fl_pipes[i].gy || by + FL_BIRD_R > fl_pipes[i].gy + FL_PIPE_GAP) {
          dead = true;
          break;
        }
      }
    }
  }

  if (dead) {
    aud_play(snd_dead);
    go_timer = 0;
    sys_st   = ST_GAME_OVER;
    return;
  }

  // Render Flappy
  oled.clearDisplay();
  d_clouds(fl_bg);
  for (int i = 0; i < FL_NPIPES; i++) {
    int px = fl_pipes[i].x, gy = fl_pipes[i].gy;
    if (px + FL_PIPE_W < 0 || px > OLED_WIDTH) continue;
    int botY = gy + FL_PIPE_GAP, botH = FL_GROUND - botY;
    oled.fillRect(px, 0, FL_PIPE_W, gy, SSD1306_WHITE);
    oled.fillRect(px - 1, gy - 4, FL_PIPE_W + 2, 4, SSD1306_WHITE);
    if (gy > 5) oled.fillRect(px + 2, 0, FL_PIPE_W - 4, gy - 5, SSD1306_BLACK);

    if (botH > 0) {
      oled.fillRect(px, botY, FL_PIPE_W, botH, SSD1306_WHITE);
      oled.fillRect(px - 1, botY, FL_PIPE_W + 2, 4, SSD1306_WHITE);
      if (botH > 5) oled.fillRect(px + 2, botY + 5, FL_PIPE_W - 4, botH - 5, SSD1306_BLACK);
    }
  }
  d_ground(FL_GROUND, fl_gnd);
  d_bird(FL_BIRD_X, constrain(by, FL_BIRD_R, FL_GROUND - FL_BIRD_R), fl_wing, false);
  d_score_hud(score);
  oled.display();
}

// ───────────────────────────────────────────────────────────────────
//  GAME 1: DINO RUN (DIPERBAIKI LOGIKA HITBOX & DOUBLE JUMP AIR)
// ───────────────────────────────────────────────────────────────────
#define DN_GROUND  52
#define DN_BIRD_X  18
#define DN_JUMP   -4.6f
#define DN_HJUMP  -5.8f
#define DN_GRAV    0.35f
#define DN_NOBS    4

static float   dn_y, dn_vel;
static bool    dn_onGnd;
static bool    dn_canDoubleJump;
static DnObs   dn_obs[DN_NOBS];
static int16_t dn_speed, dn_dist, dn_bg, dn_leg;

void dn_spawn() {
  for (int i = 0; i < DN_NOBS; i++) {
    if (!dn_obs[i].active) {
      dn_obs[i].x      = OLED_WIDTH + 4;
      dn_obs[i].type   = random(0, 4);
      dn_obs[i].active = true;
      return;
    }
  }
}

void dino_init() {
  dn_y             = DN_GROUND;
  dn_vel           = 0;
  dn_onGnd         = true;
  dn_canDoubleJump = false;
  dn_speed         = 2;
  dn_dist          = 60;
  dn_bg            = 0;
  dn_leg           = 0;
  for (int i = 0; i < DN_NOBS; i++) dn_obs[i].active = false;
}

void dino_update() {
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  // Lompat responsif instan
  if (ev_press) {
    if (dn_onGnd) {
      dn_vel           = DN_JUMP;
      dn_onGnd         = false;
      dn_canDoubleJump = true;
      aud_play(snd_jump);
    } else if (dn_canDoubleJump) {
      // High jump boost saat di udara
      dn_vel           = DN_HJUMP;
      dn_canDoubleJump = false;
      aud_play(snd_highjump);
    }
  }

  // Gravitasi & posisi
  if (!dn_onGnd) {
    dn_vel += DN_GRAV;
    dn_y   += dn_vel;
    if (dn_y >= DN_GROUND) {
      dn_y     = DN_GROUND;
      dn_vel   = 0;
      dn_onGnd = true;
    }
  }

  dn_dist--;
  if (dn_dist <= 0) {
    dn_spawn();
    dn_dist = random(40, 75);
  }
  dn_speed = constrain(2 + score / 5, 2, 4);

  // Pergerakan rintangan & deteksi tabrakan
  bool dead = false;
  int bx = DN_BIRD_X, by = (int)dn_y;

  for (int i = 0; i < DN_NOBS; i++) {
    if (!dn_obs[i].active) continue;
    dn_obs[i].x -= dn_speed;

    if (dn_obs[i].x < -16) {
      dn_obs[i].active = false;
      score++;
      save_highscore(1, score);
      aud_play(snd_score);
      continue;
    }

    int ox = dn_obs[i].x;
    bool hit = false;
    switch (dn_obs[i].type) {
      case 0: // Kaktus pendek (wajib lompat)
        hit = (bx + 5 > ox && bx - 5 < ox + 8 && by > DN_GROUND - 14);
        break;
      case 1: // Kaktus tinggi (wajib lompat presisi/double jump)
        hit = (bx + 5 > ox && bx - 5 < ox + 8 && by > DN_GROUND - 20);
        break;
      case 2: // Burung rendah (wajib melompat melewatinya!)
        hit = (bx + 5 > ox && bx - 5 < ox + 14 && by > DN_GROUND - 18);
        break;
      case 3: // Burung tinggi (tetap di tanah, JANGAN melompat!)
        hit = (bx + 5 > ox && bx - 5 < ox + 14 && by > DN_GROUND - 34 && by < DN_GROUND - 16);
        break;
    }
    if (hit) {
      dead = true;
      break;
    }
  }

  if (dead) {
    aud_play(snd_dead);
    go_timer = 0;
    sys_st   = ST_GAME_OVER;
    return;
  }

  if (dn_onGnd) dn_leg++;
  dn_bg = (dn_bg + 1) % 256;

  // Render Dino
  oled.clearDisplay();
  d_clouds(dn_bg);

  for (int i = 0; i < DN_NOBS; i++) {
    if (!dn_obs[i].active) continue;
    int ox = dn_obs[i].x;
    switch (dn_obs[i].type) {
      case 0:
        oled.fillRect(ox + 2, DN_GROUND - 14, 4, 14, SSD1306_WHITE);
        oled.fillRect(ox,     DN_GROUND - 10, 4,  4, SSD1306_WHITE);
        oled.fillRect(ox + 4, DN_GROUND - 8,  4,  4, SSD1306_WHITE);
        break;
      case 1:
        oled.fillRect(ox + 2, DN_GROUND - 20, 4, 20, SSD1306_WHITE);
        oled.fillRect(ox,     DN_GROUND - 14, 4,  4, SSD1306_WHITE);
        oled.fillRect(ox + 4, DN_GROUND - 10, 4,  4, SSD1306_WHITE);
        oled.fillRect(ox,     DN_GROUND - 8,  4,  4, SSD1306_WHITE);
        break;
      case 2: // Burung rendah
        oled.fillCircle(ox + 7, DN_GROUND - 10, 4, SSD1306_WHITE);
        oled.fillCircle(ox + 7, DN_GROUND - 10, 2, SSD1306_BLACK);
        oled.drawLine(ox + 3,  DN_GROUND - 13, ox + 7, DN_GROUND - 10, SSD1306_WHITE);
        oled.drawLine(ox + 11, DN_GROUND - 13, ox + 7, DN_GROUND - 10, SSD1306_WHITE);
        break;
      case 3: // Burung tinggi
        oled.fillCircle(ox + 7, DN_GROUND - 26, 4, SSD1306_WHITE);
        oled.fillCircle(ox + 7, DN_GROUND - 26, 2, SSD1306_BLACK);
        oled.drawLine(ox + 3,  DN_GROUND - 29, ox + 7, DN_GROUND - 26, SSD1306_WHITE);
        oled.drawLine(ox + 11, DN_GROUND - 29, ox + 7, DN_GROUND - 26, SSD1306_WHITE);
        break;
    }
  }

  // Tanah Dino
  oled.fillRect(0, DN_GROUND + 8, OLED_WIDTH, OLED_HEIGHT - DN_GROUND - 8, SSD1306_WHITE);
  oled.fillRect(0, DN_GROUND + 10, OLED_WIDTH, OLED_HEIGHT - DN_GROUND - 10, SSD1306_BLACK);
  oled.drawLine(0, DN_GROUND + 8, 127, DN_GROUND + 8, SSD1306_WHITE);
  for (int x = 0; x < OLED_WIDTH; x += 10) {
    int gx = (x - dn_bg % 10 + OLED_WIDTH) % OLED_WIDTH;
    oled.drawLine(gx, DN_GROUND + 9, gx + 4, DN_GROUND + 9, SSD1306_WHITE);
  }

  d_mochi(bx, (int)dn_y, dn_leg, false);
  d_score_hud(score);
  d_hint("T:Lompat", "Udara:Boost");
  oled.display();
}

// ───────────────────────────────────────────────────────────────────
//  GAME 2: AVOIDER (KONTROL JALUR BERSIH TANPA WORKAROUND BUG)
// ───────────────────────────────────────────────────────────────────
#define AV_LANES  3
#define AV_PLR_X  16
#define AV_NOBS   5
static const int AV_LANE_Y[AV_LANES] = {14, 32, 50};

static int16_t av_lane;
static int16_t start_lane = 1;
static float   av_move_y;
static int16_t av_target_y;
static AvObs   av_obs[AV_NOBS];
static int16_t av_speed, av_dist;

void av_spawn() {
  for (int i = 0; i < AV_NOBS; i++) {
    if (!av_obs[i].active) {
      av_obs[i].x      = OLED_WIDTH;
      av_obs[i].lane   = random(0, AV_LANES);
      av_obs[i].w      = random(8, 16);
      av_obs[i].active = true;
      return;
    }
  }
}

void avoider_init() {
  av_lane     = 1;
  start_lane  = 1;
  av_move_y   = AV_LANE_Y[1];
  av_target_y = AV_LANE_Y[1];
  av_speed    = 2;
  av_dist     = 50;
  for (int i = 0; i < AV_NOBS; i++) av_obs[i].active = false;
}

void avoider_update() {
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  if (ev_single) {
    start_lane = av_lane;
    if (av_lane < AV_LANES - 1) {
      av_lane++;
      av_target_y = AV_LANE_Y[av_lane];
      aud_play(snd_select);
    }
  }

  if (ev_double) {
    if (start_lane > 0) {
      av_lane = start_lane - 1;
    } else {
      av_lane = 0;
    }
    start_lane = av_lane;
    av_target_y = AV_LANE_Y[av_lane];
    aud_play(snd_select);
  }

  // Smooth lerp gerakan vertikal
  if (av_move_y < av_target_y) {
    av_move_y += 3.5f;
    if (av_move_y > av_target_y) av_move_y = av_target_y;
  } else if (av_move_y > av_target_y) {
    av_move_y -= 3.5f;
    if (av_move_y < av_target_y) av_move_y = av_target_y;
  }

  av_dist--;
  if (av_dist <= 0) {
    av_spawn();
    av_dist = random(25, 55);
  }
  av_speed = constrain(2 + score / 8, 2, 5);

  bool dead = false;
  int px = AV_PLR_X, py = (int)av_move_y;

  for (int i = 0; i < AV_NOBS; i++) {
    if (!av_obs[i].active) continue;
    av_obs[i].x -= av_speed;

    if (av_obs[i].x + av_obs[i].w < 0) {
      av_obs[i].active = false;
      score++;
      save_highscore(2, score);
      aud_play(snd_score);
      continue;
    }

    int oy = AV_LANE_Y[av_obs[i].lane];
    if (px + 6 > av_obs[i].x && px - 6 < av_obs[i].x + av_obs[i].w && abs(py - oy) < 9) {
      dead = true;
      break;
    }
  }

  if (dead) {
    aud_play(snd_dead);
    go_timer = 0;
    sys_st   = ST_GAME_OVER;
    return;
  }

  // Render Avoider
  oled.clearDisplay();
  for (int ln = 0; ln < AV_LANES; ln++) {
    int ly = AV_LANE_Y[ln];
    for (int x = AV_PLR_X + 14; x < OLED_WIDTH; x += 8) {
      oled.drawPixel(x, ly, SSD1306_WHITE);
    }
  }

  for (int i = 0; i < AV_NOBS; i++) {
    if (!av_obs[i].active) continue;
    int ox = av_obs[i].x, ow = av_obs[i].w, oy = AV_LANE_Y[av_obs[i].lane];
    oled.fillRoundRect(ox, oy - 6, ow, 12, 2, SSD1306_WHITE);
    oled.fillRoundRect(ox + 1, oy - 5, ow - 2, 10, 2, SSD1306_BLACK);
    oled.drawRoundRect(ox, oy - 6, ow, 12, 2, SSD1306_WHITE);
    oled.drawLine(ox + 2, oy - 4, ox + ow - 2, oy + 4, SSD1306_WHITE);
    oled.drawLine(ox + 2, oy + 4, ox + ow - 2, oy - 4, SSD1306_WHITE);
  }

  oled.fillCircle(px, py, 7, SSD1306_WHITE);
  oled.fillCircle(px, py, 5, SSD1306_BLACK);
  oled.drawCircle(px, py, 7, SSD1306_WHITE);
  oled.fillCircle(px + 3, py - 2, 2, SSD1306_WHITE);
  oled.fillCircle(px + 3, py - 2, 1, SSD1306_BLACK);
  oled.drawLine(px + 5, py + 1, px + 7, py + 1, SSD1306_WHITE);

  for (int ln = 0; ln < AV_LANES; ln++) {
    int ly = AV_LANE_Y[ln];
    if (ln == av_lane) oled.fillRect(0, ly - 3, 4, 6, SSD1306_WHITE);
    else               oled.drawRect(0, ly - 2, 4, 4, SSD1306_WHITE);
  }

  d_score_hud(score);
  d_hint("T:Turun", "2T:Naik");
  oled.display();
}

// ───────────────────────────────────────────────────────────────────
//  GAME 3: STACK TOWER (INSTANT DROP & REAL ARCADE SPAWN)
// ───────────────────────────────────────────────────────────────────
#define ST_BASE_Y    55
#define ST_BLOCK_H    6
#define ST_MAX_STACK  7

static StBlock st_stack[ST_MAX_STACK + 2];
static int16_t st_count;
static int16_t st_cur_x, st_cur_w, st_cur_dir, st_speed;
static bool    st_perfect;

void stack_init() {
  st_stack[0].x = 24;
  st_stack[0].w = 80;
  st_count      = 1;
  st_cur_x      = 0;
  st_cur_w      = 80;
  st_cur_dir    = 1;
  st_speed      = 2;
  st_perfect    = false;
}

void stack_update() {
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  // Gerakan osilasi balok
  st_cur_x += st_cur_dir * st_speed;
  if (st_cur_x < 0) {
    st_cur_x   = 0;
    st_cur_dir = 1;
  }
  if (st_cur_x + st_cur_w > OLED_WIDTH) {
    st_cur_x   = OLED_WIDTH - st_cur_w;
    st_cur_dir = -1;
  }

  // Instant response drop begitu tombol disentuh
  if (ev_press) {
    StBlock& top = st_stack[st_count - 1];
    int left    = max((int)st_cur_x, (int)top.x);
    int right   = min((int)(st_cur_x + st_cur_w), (int)(top.x + top.w));
    int overlap = right - left;

    if (overlap <= 0) {
      aud_play(snd_dead);
      go_timer = 0;
      sys_st   = ST_GAME_OVER;
      return;
    }

    // Toleransi perfect drop jika presisi di bawah 3 pixel
    st_perfect = (abs(st_cur_x - top.x) <= 2) ||
                 (overlap >= st_cur_w * 95 / 100 && overlap >= top.w * 95 / 100);

    if (st_perfect) {
      overlap = top.w;
      left    = top.x;
      aud_play(snd_perfect);
    } else {
      aud_play(snd_drop);
    }

    if (st_count <= ST_MAX_STACK) {
      st_stack[st_count].x = left;
      st_stack[st_count].w = overlap;
      st_count++;
    } else {
      for (int i = 0; i < ST_MAX_STACK; i++) {
        st_stack[i] = st_stack[i + 1];
      }
      st_stack[ST_MAX_STACK].x = left;
      st_stack[ST_MAX_STACK].w = overlap;
    }

    score++;
    save_highscore(3, score);

    st_cur_w = overlap;
    // Balok baru meluncur dari tepi layar untuk ritme arcade yang adil
    st_cur_dir = -st_cur_dir;
    st_cur_x   = (st_cur_dir > 0) ? 0 : (OLED_WIDTH - st_cur_w);
    st_speed   = constrain(2 + score / 3, 2, 5);
  }

  // Render Stack
  oled.clearDisplay();
  int vis = min((int)st_count, (int)(ST_MAX_STACK + 1));
  for (int i = 0; i < vis; i++) {
    int idx = st_count - vis + i;
    int by  = ST_BASE_Y - i * ST_BLOCK_H;
    if (by < 0 || by > OLED_HEIGHT) continue;
    oled.fillRect(st_stack[idx].x, by - ST_BLOCK_H, st_stack[idx].w, ST_BLOCK_H, SSD1306_WHITE);
    oled.fillRect(st_stack[idx].x + 1, by - ST_BLOCK_H + 1, st_stack[idx].w - 2, ST_BLOCK_H - 2, SSD1306_BLACK);
    oled.drawRect(st_stack[idx].x, by - ST_BLOCK_H, st_stack[idx].w, ST_BLOCK_H, SSD1306_WHITE);
  }

  int top_y = ST_BASE_Y - vis * ST_BLOCK_H;
  if (top_y > 4) {
    oled.fillRect(st_cur_x, top_y - ST_BLOCK_H, st_cur_w, ST_BLOCK_H, SSD1306_WHITE);
    oled.fillRect(st_cur_x + 1, top_y - ST_BLOCK_H + 1, st_cur_w - 2, ST_BLOCK_H - 2, SSD1306_BLACK);
    oled.drawRect(st_cur_x, top_y - ST_BLOCK_H, st_cur_w, ST_BLOCK_H, SSD1306_WHITE);

    if (st_cur_dir > 0 && st_cur_x + st_cur_w + 6 < OLED_WIDTH) {
      oled.fillTriangle(st_cur_x + st_cur_w + 1, top_y - 4,
                        st_cur_x + st_cur_w + 5, top_y - ST_BLOCK_H / 2,
                        st_cur_x + st_cur_w + 1, top_y - ST_BLOCK_H + 4, SSD1306_WHITE);
    } else if (st_cur_dir < 0 && st_cur_x - 6 > 0) {
      oled.fillTriangle(st_cur_x - 1, top_y - 4,
                        st_cur_x - 5, top_y - ST_BLOCK_H / 2,
                        st_cur_x - 1, top_y - ST_BLOCK_H + 4, SSD1306_WHITE);
    }
  }

  if (st_perfect && (g_frame % 6 < 3)) {
    oled.setTextSize(1);
    oled.setTextColor(SSD1306_WHITE);
    oled.setCursor(40, 2);
    oled.print("PERFECT!");
  }

  oled.drawLine(0, OLED_HEIGHT - 1, OLED_WIDTH - 1, OLED_HEIGHT - 1, SSD1306_WHITE);
  int bw = map(st_cur_w, 0, 80, 0, OLED_WIDTH - 2);
  oled.fillRect(0, OLED_HEIGHT - 3, bw, 2, SSD1306_WHITE);
  d_score_hud(score);
  d_hint("T:Drop", "");
  oled.display();
}

// ───────────────────────────────────────────────────────────────────
//  GAME 4: STAR CATCH (MOCHI CATCHER)
// ───────────────────────────────────────────────────────────────────
#define CATCH_GROUND_Y   45
#define CATCH_MAX_ITEMS  4

struct CatchItem {
  bool    active;
  float   x;
  float   y;
  float   speed;
  uint8_t type; // 0 = Star (+1), 1 = Bomb (GameOver), 2 = Heart (+3)
};

static float     mc_player_x       = 64.0f;
static int8_t    mc_player_dir     = 1;     // +1: kanan, -1: kiri
static int16_t   mc_dash_timer     = 0;
static int16_t   mc_leg_frame      = 0;
static int16_t   mc_spawn_timer    = 0;
static int16_t   mc_ground_off     = 0;
static CatchItem mc_items[CATCH_MAX_ITEMS];

static void d_catcher_mochi(int x, int y, int legf, int dir) {
  int r = 5;
  oled.fillCircle(x, y, r + 1, SSD1306_WHITE);
  oled.fillCircle(x, y, r - 1, SSD1306_BLACK);
  oled.drawCircle(x, y, r + 1, SSD1306_WHITE);

  // Mata menghadap arah berjalan
  int eye_x = (dir > 0) ? (x + 2) : (x - 2);
  oled.fillCircle(eye_x, y - 2, 2, SSD1306_WHITE);
  oled.fillCircle(eye_x, y - 2, 1, SSD1306_BLACK);

  // Kaki berlari animasi
  static const int8_t lg[] = {2, 1, -1, -2, -1, 1};
  oled.fillCircle(x - 2, y + r + 1 + lg[legf % 6], 1, SSD1306_WHITE);
  oled.fillCircle(x + 2, y + r + 1 - lg[legf % 6], 1, SSD1306_WHITE);
}

void catcher_init() {
  mc_player_x    = 64.0f;
  mc_player_dir  = 1;
  mc_dash_timer  = 0;
  mc_leg_frame   = 0;
  mc_spawn_timer = 15;
  mc_ground_off  = 0;
  for (int i = 0; i < CATCH_MAX_ITEMS; i++) {
    mc_items[i].active = false;
  }
}

void catcher_update() {
  // Hold: Keluar ke Menu Arcade
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  // Instant Tap (0ms delay pada rising edge): Langsung balik arah seketika!
  if (ev_press) {
    mc_player_dir = -mc_player_dir;
    aud_play(snd_select);
  }

  // Double Tap: Beri boost dash cepat ke arah lari
  if (ev_double) {
    mc_dash_timer = 14;
    aud_play(snd_jump);
  }

  // Kecepatan gerak Mochi (bertambah sedikit seiring naiknya skor)
  float speed = 2.0f + min((int)(score / 15), 2) * 0.4f;
  if (mc_dash_timer > 0) {
    speed *= 2.0f;
    mc_dash_timer--;
  }

  mc_player_x += mc_player_dir * speed;
  mc_ground_off += mc_player_dir * 2;

  // Batas layar (pantul otomatis di pinggir)
  if (mc_player_x < 10.0f) {
    mc_player_x   = 10.0f;
    mc_player_dir = 1;
  } else if (mc_player_x > 118.0f) {
    mc_player_x   = 118.0f;
    mc_player_dir = -1;
  }

  if (g_frame % 3 == 0) {
    mc_leg_frame++;
  }

  // Spawning item baru
  mc_spawn_timer++;
  int spawn_interval = max(16, (int)(32 - (score / 4)));
  if (mc_spawn_timer >= spawn_interval) {
    mc_spawn_timer = 0;
    for (int i = 0; i < CATCH_MAX_ITEMS; i++) {
      if (!mc_items[i].active) {
        mc_items[i].active = true;
        mc_items[i].x = (float)random(12, 116);
        mc_items[i].y = 0.0f;
        mc_items[i].speed = 1.0f + (random(0, 5) * 0.2f) + min((int)(score / 10), 3) * 0.25f;

        int r = random(0, 100);
        if (score < 3) {
          mc_items[i].type = 0; // Bintang saja di awal
        } else if (score >= 10 && r < 12) {
          mc_items[i].type = 2; // Heart bonus (+3)
        } else if (r < (25 + min((int)(score / 5), 15))) {
          mc_items[i].type = 1; // Bom berbahaya
        } else {
          mc_items[i].type = 0; // Bintang
        }
        break;
      }
    }
  }

  // Update posisi item & cek tabrakan
  for (int i = 0; i < CATCH_MAX_ITEMS; i++) {
    if (!mc_items[i].active) continue;

    mc_items[i].y += mc_items[i].speed;

    // Cek tabrakan dengan Mochi
    if (abs((int)mc_player_x - (int)mc_items[i].x) < 9 &&
        abs((int)CATCH_GROUND_Y - (int)mc_items[i].y) < 8) {
      if (mc_items[i].type == 0) {
        // Tangkap Bintang (+1 poin)
        score++;
        save_highscore(4, score);
        aud_play(snd_score);
        mc_items[i].active = false;
      } else if (mc_items[i].type == 2) {
        // Tangkap Hati Bonus (+3 poin)
        score += 3;
        save_highscore(4, score);
        aud_play(snd_perfect);
        mc_items[i].active = false;
      } else if (mc_items[i].type == 1) {
        // Kena Bom -> Game Over!
        save_highscore(4, score);
        aud_play(snd_dead);
        go_timer = 0;
        sys_st   = ST_GAME_OVER;
        return;
      }
    }

    // Item jatuh melewati tanah
    if (mc_items[i].y >= 54.0f) {
      mc_items[i].active = false;
    }
  }

  // ── Render Layar ──
  oled.clearDisplay();

  // 1. Gambar tanah dengan tekstur bergerak
  d_ground(54, mc_ground_off);

  // 2. Gambar item yang jatuh
  for (int i = 0; i < CATCH_MAX_ITEMS; i++) {
    if (!mc_items[i].active) continue;
    int ix = (int)mc_items[i].x;
    int iy = (int)mc_items[i].y;

    if (mc_items[i].type == 0) {
      // Bintang (Star)
      oled.drawPixel(ix, iy - 2, SSD1306_WHITE);
      oled.drawLine(ix - 2, iy - 1, ix + 2, iy - 1, SSD1306_WHITE);
      oled.drawLine(ix - 1, iy,     ix + 1, iy,     SSD1306_WHITE);
      oled.drawLine(ix - 2, iy + 1, ix + 2, iy + 1, SSD1306_WHITE);
      oled.drawPixel(ix - 1, iy + 2, SSD1306_WHITE);
      oled.drawPixel(ix + 1, iy + 2, SSD1306_WHITE);
    } else if (mc_items[i].type == 1) {
      // Bom (Bomb dengan sumbu api)
      oled.fillCircle(ix, iy + 1, 3, SSD1306_WHITE);
      oled.drawPixel(ix + 2, iy - 2, SSD1306_WHITE);
      if (g_frame % 4 < 2) {
        oled.drawPixel(ix + 3, iy - 3, SSD1306_WHITE);
      }
    } else if (mc_items[i].type == 2) {
      // Hati Bonus (Heart)
      oled.drawPixel(ix - 1, iy - 1, SSD1306_WHITE);
      oled.drawPixel(ix + 1, iy - 1, SSD1306_WHITE);
      oled.drawLine(ix - 2, iy, ix + 2, iy, SSD1306_WHITE);
      oled.drawLine(ix - 1, iy + 1, ix + 1, iy + 1, SSD1306_WHITE);
      oled.drawPixel(ix, iy + 2, SSD1306_WHITE);
    }
  }

  // 3. Efek Dash Ghosting
  if (mc_dash_timer > 0) {
    int ghost_x = (int)mc_player_x - mc_player_dir * 8;
    oled.drawCircle(ghost_x, CATCH_GROUND_Y, 5, SSD1306_WHITE);
  }

  // 4. Karakter Mochi
  d_catcher_mochi((int)mc_player_x, CATCH_GROUND_Y, mc_leg_frame, mc_player_dir);

  // 5. HUD Score & Petunjuk
  d_score_hud(score);
  d_hint("T:Turn", "2x:Dash");

  oled.display();
}

// ───────────────────────────────────────────────────────────────────
//  GAME 5: SPACE MOCHI (ARCADE GALAXY SHOOTER)
// ───────────────────────────────────────────────────────────────────
#define MAX_LASERS       4
#define MAX_INVADERS     5
#define MAX_STARS        6

struct SpLaser {
  bool  active;
  float x;
  float y;
};

struct SpInvader {
  bool    active;
  float   x;
  float   y;
  float   vx;
  float   vy;
  uint8_t type; // 0 = Scout (1 pt), 1 = Armored (2 pts), 2 = UFO Bonus (5 pts)
  int8_t  hp;
};

struct SpStar {
  int16_t x;
  int16_t y;
  uint8_t spd;
};

static float     sp_ship_x    = 64.0f;
static int8_t    sp_ship_dir  = 1; // +1: kanan, -1: kiri
static int16_t   sp_spawn_tmr = 0;
static SpLaser   sp_lasers[MAX_LASERS];
static SpInvader sp_invaders[MAX_INVADERS];
static SpStar    sp_stars[MAX_STARS];

static void d_space_ship(int x, int y) {
  // Body pesawat retro Mochi Shuttle
  oled.drawLine(x, y - 4, x - 5, y + 3, SSD1306_WHITE);
  oled.drawLine(x, y - 4, x + 5, y + 3, SSD1306_WHITE);
  oled.drawLine(x - 5, y + 3, x + 5, y + 3, SSD1306_WHITE);

  // Kokpit Mochi (bulat kecil di tengah)
  oled.fillCircle(x, y, 2, SSD1306_WHITE);
  oled.drawPixel(x, y, SSD1306_BLACK);

  // Sayap luar
  oled.drawLine(x - 7, y + 4, x - 5, y + 1, SSD1306_WHITE);
  oled.drawLine(x + 7, y + 4, x + 5, y + 1, SSD1306_WHITE);

  // Api roket berkedip
  if (g_frame % 2 == 0) {
    oled.drawLine(x - 2, y + 4, x, y + 7, SSD1306_WHITE);
    oled.drawLine(x + 2, y + 4, x, y + 7, SSD1306_WHITE);
  }
}

static void d_alien_scout(int x, int y, bool anim) {
  oled.fillRect(x - 3, y - 2, 7, 4, SSD1306_WHITE);
  oled.drawPixel(x - 1, y - 1, SSD1306_BLACK);
  oled.drawPixel(x + 1, y - 1, SSD1306_BLACK);
  oled.drawPixel(x - 2, y - 3, SSD1306_WHITE);
  oled.drawPixel(x + 2, y - 3, SSD1306_WHITE);
  if (anim) {
    oled.drawPixel(x - 3, y + 2, SSD1306_WHITE);
    oled.drawPixel(x + 3, y + 2, SSD1306_WHITE);
  } else {
    oled.drawPixel(x - 1, y + 2, SSD1306_WHITE);
    oled.drawPixel(x + 1, y + 2, SSD1306_WHITE);
  }
}

static void d_alien_ufo(int x, int y) {
  oled.drawRoundRect(x - 6, y - 2, 13, 5, 2, SSD1306_WHITE);
  oled.fillCircle(x, y - 2, 2, SSD1306_WHITE);
  oled.drawPixel(x - 3, y, SSD1306_BLACK);
  oled.drawPixel(x,     y, SSD1306_BLACK);
  oled.drawPixel(x + 3, y, SSD1306_BLACK);
}

void space_init() {
  sp_ship_x    = 64.0f;
  sp_ship_dir  = 1;
  sp_spawn_tmr = 20;

  for (int i = 0; i < MAX_LASERS; i++)   sp_lasers[i].active = false;
  for (int i = 0; i < MAX_INVADERS; i++) sp_invaders[i].active = false;

  for (int i = 0; i < MAX_STARS; i++) {
    sp_stars[i].x   = random(2, 126);
    sp_stars[i].y   = random(0, 64);
    sp_stars[i].spd = (uint8_t)random(1, 3);
  }
}

void space_update() {
  // Hold: Kembali ke Menu Utama Arcade
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  // Instant Tap (0ms delay): TEMBAK LASER!
  if (ev_press) {
    for (int i = 0; i < MAX_LASERS; i++) {
      if (!sp_lasers[i].active) {
        sp_lasers[i].active = true;
        sp_lasers[i].x      = sp_ship_x;
        sp_lasers[i].y      = 46.0f;
        aud_play(snd_flap); // Laser pew tone
        break;
      }
    }
  }

  // Double Tap: Balik arah gerak pesawat
  if (ev_double) {
    sp_ship_dir = -sp_ship_dir;
    aud_play(snd_select);
  }

  // Gerak pesawat (pantul otomatis di pinggir layar)
  sp_ship_x += sp_ship_dir * 2.2f;
  if (sp_ship_x < 10.0f) {
    sp_ship_x   = 10.0f;
    sp_ship_dir = 1;
  } else if (sp_ship_x > 118.0f) {
    sp_ship_x   = 118.0f;
    sp_ship_dir = -1;
  }

  // Update Laser
  for (int i = 0; i < MAX_LASERS; i++) {
    if (!sp_lasers[i].active) continue;
    sp_lasers[i].y -= 4.2f;
    if (sp_lasers[i].y < 0.0f) {
      sp_lasers[i].active = false;
    }
  }

  // Update Background Starfield
  for (int i = 0; i < MAX_STARS; i++) {
    sp_stars[i].y += sp_stars[i].spd;
    if (sp_stars[i].y >= 64) {
      sp_stars[i].y = 0;
      sp_stars[i].x = random(2, 126);
    }
  }

  // Spawning Alien & UFO secara bertahap (Incremental Difficulty)
  sp_spawn_tmr++;

  // 1. Cek jumlah musuh dan UFO aktif saat ini
  int active_count = 0;
  bool ufo_active  = false;
  for (int i = 0; i < MAX_INVADERS; i++) {
    if (sp_invaders[i].active) {
      active_count++;
      if (sp_invaders[i].type == 2) ufo_active = true;
    }
  }

  // 2. Batas maksimal musuh di layar bertahap sesuai progres skor
  int max_allowed_invaders = 1;
  int spawn_rate = 75;
  if (score >= 30) {
    max_allowed_invaders = 4;
    spawn_rate = max(25, (int)(36 - (score / 4)));
  } else if (score >= 19) {
    max_allowed_invaders = 3;
    spawn_rate = 42;
  } else if (score >= 8) {
    max_allowed_invaders = 2;
    spawn_rate = 55;
  } else {
    // Skor 0 - 7: Sangat santai & mudah, hanya 1 musuh sekaligus di layar
    max_allowed_invaders = 1;
    spawn_rate = 75;
  }

  // 3. Spawn musuh baru jika belum melebihi kuota
  if (sp_spawn_tmr >= spawn_rate && active_count < max_allowed_invaders) {
    sp_spawn_tmr = 0;
    for (int i = 0; i < MAX_INVADERS; i++) {
      if (!sp_invaders[i].active) {
        sp_invaders[i].active = true;

        // Peluang UFO bonus: hanya muncul jika skor >= 12, belum ada UFO di layar, dan terbang pelan
        if (score >= 12 && !ufo_active && random(0, 100) < (score >= 25 ? 10 : 6)) {
          sp_invaders[i].type = 2; // UFO Bonus
          sp_invaders[i].hp   = 1;
          sp_invaders[i].y    = 14.0f;
          if (random(0, 2) == 0) {
            sp_invaders[i].x  = 0.0f;
            sp_invaders[i].vx = 0.65f; // Terbang pelan melintasi langit atas (~4 detik)
          } else {
            sp_invaders[i].x  = 128.0f;
            sp_invaders[i].vx = -0.65f;
          }
          sp_invaders[i].vy   = 0.0f;
        } else {
          // Alien biasa atau Armored (Armored baru mulai muncul di skor 18 ke atas)
          bool is_armored = (score >= 18 && random(0, 10) < 3);
          sp_invaders[i].type = is_armored ? 1 : 0;
          sp_invaders[i].hp   = is_armored ? 2 : 1;
          sp_invaders[i].x    = (float)random(16, 112);
          sp_invaders[i].y    = 0.0f;

          if (score < 8) {
            // Skor 0-7: Turun sangat santai dan lurus (butuh ~5 detik sampai bawah)
            sp_invaders[i].vx = 0.0f;
            sp_invaders[i].vy = 0.20f;
          } else if (score < 19) {
            // Skor 8-18: Melayang pelan kiri/kanan
            sp_invaders[i].vx = (float)(random(-4, 5) * 0.04f);
            sp_invaders[i].vy = 0.32f;
          } else if (score < 30) {
            // Skor 19-29: Kecepatan sedang
            sp_invaders[i].vx = (float)(random(-6, 7) * 0.05f);
            sp_invaders[i].vy = 0.45f;
          } else {
            // Skor 30+: Cepat & menantang
            sp_invaders[i].vx = (float)(random(-8, 9) * 0.06f);
            sp_invaders[i].vy = 0.58f + min((int)(score / 20), 2) * 0.1f;
          }
        }
        break;
      }
    }
  }

  // Update Invaders & Collision Logic
  for (int i = 0; i < MAX_INVADERS; i++) {
    if (!sp_invaders[i].active) continue;

    sp_invaders[i].x += sp_invaders[i].vx;
    sp_invaders[i].y += sp_invaders[i].vy;

    // Batas pantul horizontal untuk scout
    if (sp_invaders[i].type != 2) {
      if (sp_invaders[i].x < 8.0f || sp_invaders[i].x > 120.0f) {
        sp_invaders[i].vx = -sp_invaders[i].vx;
      }
    }

    // Deteksi kena tembak laser pemain
    for (int l = 0; l < MAX_LASERS; l++) {
      if (!sp_lasers[l].active) continue;

      int hit_w = (sp_invaders[i].type == 2) ? 8 : 5;
      if (abs((int)sp_lasers[l].x - (int)sp_invaders[i].x) < hit_w &&
          abs((int)sp_lasers[l].y - (int)sp_invaders[i].y) < 5) {
        sp_lasers[l].active = false;
        sp_invaders[i].hp--;

        if (sp_invaders[i].hp <= 0) {
          sp_invaders[i].active = false;
          if (sp_invaders[i].type == 2) {
            score += 5; // Bonus UFO!
            aud_play(snd_perfect);
          } else if (sp_invaders[i].type == 1) {
            score += 2;
            aud_play(snd_score);
          } else {
            score += 1;
            aud_play(snd_score);
          }
          save_highscore(5, score);
        } else {
          aud_play(snd_select); // Armor hit
        }
        break;
      }
    }

    // Cek apakah alien mencapai garis pertahanan bawah atau menabrak pesawat
    if (sp_invaders[i].active) {
      if (sp_invaders[i].y >= 49.0f ||
          (abs((int)sp_ship_x - (int)sp_invaders[i].x) < 8 &&
           abs(52 - (int)sp_invaders[i].y) < 6)) {
        save_highscore(5, score);
        aud_play(snd_dead);
        go_timer = 0;
        sys_st   = ST_GAME_OVER;
        return;
      }

      // UFO lewat di sisi luar
      if (sp_invaders[i].type == 2 && (sp_invaders[i].x < -10.0f || sp_invaders[i].x > 138.0f)) {
        sp_invaders[i].active = false;
      }
    }
  }

  // ── Render Layar ──
  oled.clearDisplay();

  // 1. Gambar Bintang Latar
  for (int i = 0; i < MAX_STARS; i++) {
    oled.drawPixel(sp_stars[i].x, sp_stars[i].y, SSD1306_WHITE);
  }

  // 2. Garis Batas Pertahanan Bawah (Dotted Line)
  for (int x = 0; x < 128; x += 4) {
    oled.drawPixel(x, 56, SSD1306_WHITE);
  }

  // 3. Gambar Lasers
  for (int i = 0; i < MAX_LASERS; i++) {
    if (sp_lasers[i].active) {
      oled.drawFastVLine((int)sp_lasers[i].x, (int)sp_lasers[i].y, 4, SSD1306_WHITE);
    }
  }

  // 4. Gambar Invaders
  for (int i = 0; i < MAX_INVADERS; i++) {
    if (!sp_invaders[i].active) continue;
    int ix = (int)sp_invaders[i].x;
    int iy = (int)sp_invaders[i].y;

    if (sp_invaders[i].type == 2) {
      d_alien_ufo(ix, iy);
    } else {
      d_alien_scout(ix, iy, (g_frame / 6) % 2 == 0);
    }
  }

  // 5. Gambar Pesawat Mochi Shuttle
  d_space_ship((int)sp_ship_x, 51);

  // 6. HUD Score & Petunjuk
  d_score_hud(score);
  d_hint("T:Fire", "2x:Turn");

  oled.display();
}

// ───────────────────────────────────────────────────────────────────
//  GAME 6: MOCHI JUMP (DOODLE CLIMBER)
// ───────────────────────────────────────────────────────────────────
#define MJ_MAX_PLATFORMS 7
#define MJ_GRAVITY       0.17f
#define MJ_JUMP_STR     -3.9f

struct MjPlatform {
  float   x;
  float   y;
  uint8_t w;
  uint8_t type; // 0 = Normal, 1 = Bergerak, 2 = Pegas Super (Spring)
  float   vx;
};

static float      mj_x       = 64.0f;
static float      mj_y       = 40.0f;
static float      mj_vx      = 1.7f;
static float      mj_vy      = -3.8f;
static int8_t     mj_dir     = 1; // +1: kanan, -1: kiri
static MjPlatform mj_plats[MJ_MAX_PLATFORMS];

static void d_jump_mochi(int x, int y, int dir, float vy) {
  int r = 3; // Ukuran Mochi mungil (tampilan kamera lebih luas/jauh)
  oled.fillCircle(x, y, r + 1, SSD1306_WHITE);
  oled.fillCircle(x, y, r - 1, SSD1306_BLACK);
  oled.drawCircle(x, y, r + 1, SSD1306_WHITE);

  // Mata Mochi mungil ekspresif
  int eye_x = (dir > 0) ? (x + 1) : (x - 1);
  int eye_y = (vy < 0) ? (y - 1) : y;
  oled.drawPixel(eye_x, eye_y, SSD1306_WHITE);

  // Pipi / aksen telinga mini
  oled.drawPixel(x - 3, y, SSD1306_WHITE);
  oled.drawPixel(x + 3, y, SSD1306_WHITE);
}

void jump_init() {
  mj_x   = 64.0f;
  mj_y   = 40.0f;
  mj_vx  = 1.7f;
  mj_vy  = -3.8f;
  mj_dir = 1;

  // Platform awal di bawah Mochi
  mj_plats[0].x    = 42.0f;
  mj_plats[0].y    = 54.0f;
  mj_plats[0].w    = 44;
  mj_plats[0].type = 0;
  mj_plats[0].vx   = 0.0f;

  // Susun platform lainnya naik ke atas dengan tampilan bertingkat yang lega
  for (int i = 1; i < MJ_MAX_PLATFORMS; i++) {
    mj_plats[i].w    = 24;
    mj_plats[i].x    = (float)random(6, 128 - mj_plats[i].w - 6);
    mj_plats[i].y    = (float)(54 - i * 10);
    mj_plats[i].type = (random(0, 100) < 20) ? 1 : ((random(0, 100) < 15) ? 2 : 0);
    mj_plats[i].vx   = (mj_plats[i].type == 1) ? ((random(0, 2) == 0 ? 1 : -1) * 0.7f) : 0.0f;
  }
}

void jump_update() {
  // Hold: Keluar ke Menu Arcade
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  // Instant Tap (0ms): Balik arah gerakan horizontal
  if (ev_press) {
    mj_dir = -mj_dir;
    aud_play(snd_select);
  }

  // Double Tap: Boost dorongan ke atas di udara
  if (ev_double) {
    mj_vy = -3.8f;
    aud_play(snd_flap);
  }

  // Gerak horizontal Mochi
  mj_x += mj_dir * mj_vx;

  // Tembus layar kiri <-> kanan (Screen wrapping ala Doodle Jump)
  if (mj_x < -4.0f) {
    mj_x = 131.0f;
  } else if (mj_x > 131.0f) {
    mj_x = -4.0f;
  }

  // Gravitasi & gerak vertikal
  mj_vy += MJ_GRAVITY;
  mj_y  += mj_vy;

  // Deteksi mendarat di atas platform (hanya saat Mochi sedang jatuh ke bawah)
  if (mj_vy > 0.0f) {
    for (int i = 0; i < MJ_MAX_PLATFORMS; i++) {
      float foot_y = mj_y + 3.0f;
      // Cek apakah kaki Mochi menyentuh permukaan atas platform
      if (foot_y >= mj_plats[i].y && foot_y <= mj_plats[i].y + 5.0f) {
        if (mj_x + 3.0f >= mj_plats[i].x && mj_x - 3.0f <= mj_plats[i].x + (float)mj_plats[i].w) {
          if (mj_plats[i].type == 2) {
            // Platform Pegas Super!
            mj_vy = MJ_JUMP_STR * 1.5f;
            aud_play(snd_highjump);
          } else {
            // Pantulan Normal
            mj_vy = MJ_JUMP_STR;
            aud_play(snd_jump);
          }
          break;
        }
      }
    }
  }

  // Kamera bergulir ke atas saat Mochi naik melewati separuh layar (y < 35)
  // Menjaga Mochi tetap di area bawah-tengah sehingga area atas terlihat luas/jauh
  if (mj_y < 35.0f) {
    float scroll = 35.0f - mj_y;
    mj_y = 35.0f;

    score += (int)scroll;
    save_highscore(6, score);

    // Gulir semua platform ke bawah
    for (int i = 0; i < MJ_MAX_PLATFORMS; i++) {
      mj_plats[i].y += scroll;
      // Daur ulang platform yang keluar di bawah layar ke atas
      if (mj_plats[i].y > 64.0f) {
        mj_plats[i].y = (float)random(-14, -4);
        mj_plats[i].w = (score > 300) ? 20 : 24;
        mj_plats[i].x = (float)random(4, 128 - mj_plats[i].w - 4);

        // Jenis platform bertahap
        int r = random(0, 100);
        if (score >= 100 && r < 25) {
          mj_plats[i].type = 1; // Bergerak
          mj_plats[i].vx   = (random(0, 2) == 0 ? 1 : -1) * 0.7f;
        } else if (r < 15) {
          mj_plats[i].type = 2; // Pegas super
          mj_plats[i].vx   = 0.0f;
        } else {
          mj_plats[i].type = 0; // Biasa
          mj_plats[i].vx   = 0.0f;
        }
      }
    }
  }

  // Update platform bergerak
  for (int i = 0; i < MJ_MAX_PLATFORMS; i++) {
    if (mj_plats[i].type == 1) {
      mj_plats[i].x += mj_plats[i].vx;
      if (mj_plats[i].x <= 2.0f) {
        mj_plats[i].x  = 2.0f;
        mj_plats[i].vx = -mj_plats[i].vx;
      } else if (mj_plats[i].x + (float)mj_plats[i].w >= 126.0f) {
        mj_plats[i].x  = 126.0f - (float)mj_plats[i].w;
        mj_plats[i].vx = -mj_plats[i].vx;
      }
    }
  }

  // Mochi jatuh keluar batas bawah layar -> GAME OVER!
  if (mj_y > 68.0f) {
    save_highscore(6, score);
    aud_play(snd_dead);
    go_timer = 0;
    sys_st   = ST_GAME_OVER;
    return;
  }

  // ── Render Layar ──
  oled.clearDisplay();

  // 1. Gambar Platform
  for (int i = 0; i < MJ_MAX_PLATFORMS; i++) {
    int px = (int)mj_plats[i].x;
    int py = (int)mj_plats[i].y;
    int pw = (int)mj_plats[i].w;

    if (py >= -5 && py <= 64) {
      if (mj_plats[i].type == 0) {
        // Platform Solid Biasa
        oled.fillRoundRect(px, py, pw, 3, 1, SSD1306_WHITE);
      } else if (mj_plats[i].type == 1) {
        // Platform Bergerak (Garis bertitik)
        oled.drawRoundRect(px, py, pw, 3, 1, SSD1306_WHITE);
        oled.drawFastHLine(px + 2, py + 1, pw - 4, SSD1306_WHITE);
      } else if (mj_plats[i].type == 2) {
        // Platform Pegas Super (Ada pegas segitiga di tengah)
        oled.fillRoundRect(px, py, pw, 3, 1, SSD1306_WHITE);
        oled.drawLine(px + pw / 2 - 2, py - 2, px + pw / 2,     py,     SSD1306_WHITE);
        oled.drawLine(px + pw / 2 + 2, py - 2, px + pw / 2,     py,     SSD1306_WHITE);
        oled.drawPixel(px + pw / 2, py - 3, SSD1306_WHITE);
      }
    }
  }

  // 2. Gambar Karakter Mochi
  d_jump_mochi((int)mj_x, (int)mj_y, mj_dir, mj_vy);

  // 3. HUD Score (Ketinggian Mochi) & Petunjuk
  d_score_hud(score);
  d_hint("T:Turn", "2x:Boost");

  oled.display();
}

// ───────────────────────────────────────────────────────────────────
//  GAME 7: BREAKOUT (MOCHI BRICK BREAKER)
// ───────────────────────────────────────────────────────────────────
#define BRK_ROWS 3
#define BRK_COLS 8
#define BRK_W    13
#define BRK_H    4
#define BRK_PAD_W 24
#define BRK_PAD_Y 55

static bool    brk_grid[BRK_ROWS][BRK_COLS];
static int16_t brk_count     = 0;
static float   brk_pad_x     = 52.0f;
static int8_t  brk_pad_dir   = 1; // +1: kanan, -1: kiri
static float   brk_pad_speed = 2.0f;
static int16_t brk_dash_tmr  = 0;
static float   brk_ball_x    = 64.0f;
static float   brk_ball_y    = 44.0f;
static float   brk_ball_vx   = 0.65f;
static float   brk_ball_vy   = -0.85f;

void breakout_init() {
  brk_pad_x     = 52.0f;
  brk_pad_dir   = 1;
  brk_pad_speed = 2.0f;
  brk_dash_tmr  = 0;
  brk_ball_x    = 64.0f;
  brk_ball_y    = 44.0f;
  brk_ball_vx   = (random(0, 2) == 0 ? 1 : -1) * 0.65f;
  brk_ball_vy   = -0.85f;

  for (int r = 0; r < BRK_ROWS; r++) {
    for (int c = 0; c < BRK_COLS; c++) {
      brk_grid[r][c] = true;
    }
  }
  brk_count = BRK_ROWS * BRK_COLS;
}

void breakout_update() {
  // Hold: Keluar ke Menu Arcade
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  // Instant Tap (0ms delay): Balik arah gerak dayung seketika
  if (ev_press) {
    brk_pad_dir = -brk_pad_dir;
    aud_play(snd_select);
  }

  // Double Tap: Boost dash dayung cepat untuk mengejar bola
  if (ev_double) {
    brk_dash_tmr = 12;
    aud_play(snd_jump);
  }

  // Gerak dayung
  float pad_spd = brk_pad_speed;
  if (brk_dash_tmr > 0) {
    pad_spd *= 1.8f;
    brk_dash_tmr--;
  }
  brk_pad_x += brk_pad_dir * pad_spd;
  if (brk_pad_x < 2.0f) {
    brk_pad_x   = 2.0f;
    brk_pad_dir = 1;
  } else if (brk_pad_x + BRK_PAD_W > 126.0f) {
    brk_pad_x   = 126.0f - BRK_PAD_W;
    brk_pad_dir = -1;
  }

  // Gerak bola (kecepatan santai & nyaman)
  brk_ball_x += brk_ball_vx;
  brk_ball_y += brk_ball_vy;

  // Pantul dinding kiri & kanan
  if (brk_ball_x <= 2.0f) {
    brk_ball_x  = 2.0f;
    brk_ball_vx = -brk_ball_vx;
    aud_play(snd_flap);
  } else if (brk_ball_x >= 125.0f) {
    brk_ball_x  = 125.0f;
    brk_ball_vx = -brk_ball_vx;
    aud_play(snd_flap);
  }

  // Pantul dinding langit-langit atas
  if (brk_ball_y <= 1.0f) {
    brk_ball_y  = 1.0f;
    brk_ball_vy = -brk_ball_vy;
    aud_play(snd_flap);
  }

  // Pantulan dayung (hanya jika bola sedang meluncur ke bawah)
  if (brk_ball_vy > 0.0f && brk_ball_y >= (BRK_PAD_Y - 2.0f) && brk_ball_y <= (BRK_PAD_Y + 4.0f)) {
    if (brk_ball_x >= brk_pad_x - 1.0f && brk_ball_x <= brk_pad_x + BRK_PAD_W + 1.0f) {
      // Sudut pantul dinamis sesuai titik benturan di dayung
      float hit_offset = (brk_ball_x - (brk_pad_x + BRK_PAD_W / 2.0f)) / (BRK_PAD_W / 2.0f);
      brk_ball_vx = hit_offset * 1.1f;
      if (abs((int)(brk_ball_vx * 10)) < 2) {
        brk_ball_vx = (brk_ball_vx >= 0) ? 0.35f : -0.35f;
      }
      brk_ball_vy = -abs(brk_ball_vy);
      aud_play(snd_jump);
    }
  }

  // Tabrakan bola dengan balok (Area Y: 10 - 24)
  if (brk_ball_y >= 9.0f && brk_ball_y <= 26.0f) {
    for (int r = 0; r < BRK_ROWS; r++) {
      int ry = 10 + r * 5;
      if (brk_ball_y >= ry && brk_ball_y <= ry + BRK_H) {
        for (int c = 0; c < BRK_COLS; c++) {
          if (brk_grid[r][c]) {
            int rx = 4 + c * 15;
            if (brk_ball_x >= rx && brk_ball_x <= rx + BRK_W) {
              // Hancurkan balok!
              brk_grid[r][c] = false;
              brk_count--;
              score += 5;
              save_highscore(7, score);
              aud_play(snd_score);

              // Pantulkan bola
              brk_ball_vy = -brk_ball_vy;

              // Jika seluruh balok di layar habis, respawn ronde baru!
              if (brk_count <= 0) {
                aud_play(snd_perfect);
                for (int rr = 0; rr < BRK_ROWS; rr++) {
                  for (int cc = 0; cc < BRK_COLS; cc++) {
                    brk_grid[rr][cc] = true;
                  }
                }
                brk_count = BRK_ROWS * BRK_COLS;
                if (abs((int)(brk_ball_vy * 10)) < 14) {
                  brk_ball_vy *= 1.08f;
                }
              }
              break;
            }
          }
        }
      }
    }
  }

  // Bola jatuh meleset dari dayung -> GAME OVER!
  if (brk_ball_y > 64.0f) {
    save_highscore(7, score);
    aud_play(snd_dead);
    go_timer = 0;
    sys_st   = ST_GAME_OVER;
    return;
  }

  // ── Render Layar ──
  oled.clearDisplay();

  // 1. Gambar Balok-balok
  for (int r = 0; r < BRK_ROWS; r++) {
    int ry = 10 + r * 5;
    for (int c = 0; c < BRK_COLS; c++) {
      if (brk_grid[r][c]) {
        int rx = 4 + c * 15;
        oled.fillRect(rx, ry, BRK_W, BRK_H - 1, SSD1306_WHITE);
      }
    }
  }

  // 2. Gambar Dayung (Paddle)
  oled.fillRoundRect((int)brk_pad_x, BRK_PAD_Y, BRK_PAD_W, 3, 1, SSD1306_WHITE);
  oled.drawPixel((int)brk_pad_x + BRK_PAD_W / 2, BRK_PAD_Y + 1, SSD1306_BLACK);

  // 3. Efek Dash Trail Dayung
  if (brk_dash_tmr > 0) {
    int ghost_x = (int)brk_pad_x - brk_pad_dir * 6;
    oled.drawFastHLine(ghost_x, BRK_PAD_Y + 1, BRK_PAD_W, SSD1306_WHITE);
  }

  // 4. Gambar Bola Pantul
  oled.fillCircle((int)brk_ball_x, (int)brk_ball_y, 2, SSD1306_WHITE);

  // 5. HUD Score & Petunjuk
  d_score_hud(score);
  d_hint("T:Turn", "2x:Dash");

  oled.display();
}

// ───────────────────────────────────────────────────────────────────
//  GAME 8: MOCHI SNAKE (CLASSIC NOKIA STYLE)
// ───────────────────────────────────────────────────────────────────
#define SNK_MAX_LEN 64
#define SNK_COLS    28
#define SNK_ROWS    10
#define SNK_OX      8
#define SNK_OY      13

struct SnakePart {
  int8_t x, y;
};

static SnakePart snk_body[SNK_MAX_LEN];
static int16_t   snk_len        = 3;
static int8_t    snk_dir        = 1; // 0: ATAS, 1: KANAN, 2: BAWAH, 3: KIRI
static int8_t    snk_food_x     = 14;
static int8_t    snk_food_y     = 5;
static bool      snk_food_gold  = false;
static int16_t   snk_move_tmr   = 0;

static void snake_spawn_food() {
  bool valid = false;
  while (!valid) {
    snk_food_x = (int8_t)random(0, SNK_COLS);
    snk_food_y = (int8_t)random(0, SNK_ROWS);
    valid = true;
    for (int i = 0; i < snk_len; i++) {
      if (snk_body[i].x == snk_food_x && snk_body[i].y == snk_food_y) {
        valid = false;
        break;
      }
    }
  }
  // Setiap 5 poin, muncul apel emas berbonus (+3 poin)
  snk_food_gold = (score > 0 && score % 5 == 0);
}

void snake_init() {
  snk_len      = 4;
  snk_dir      = 1; // Mulai bergerak ke kanan
  snk_move_tmr = 0;

  // Tempatkan ular di tengah
  for (int i = 0; i < snk_len; i++) {
    snk_body[i].x = 10 - i;
    snk_body[i].y = 5;
  }
  snake_spawn_food();
}

void snake_update() {
  // Hold: Keluar ke Menu Arcade
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  // Single Tap (0ms delay): Belok Kanan relatif terhadap arah saat ini (Clockwise)
  if (ev_press) {
    snk_dir = (snk_dir + 1) % 4;
    aud_play(snd_select);
  }

  // Double Tap: Belok Kiri relatif terhadap arah semula (Counter-Clockwise)
  if (ev_double) {
    // Putar 2 langkah dari belok kanan sebelumnya agar menghasilkan belok kiri bersih
    snk_dir = (snk_dir + 2) % 4;
    aud_play(snd_jump);
  }

  // Timer langkah ular (kecepatan bertambah sedikit seiring skor)
  snk_move_tmr++;
  int step_delay = max(4, (int)(7 - (score / 15)));
  if (snk_move_tmr < step_delay) return;
  snk_move_tmr = 0;

  // Hitung posisi kepala baru
  int8_t nx = snk_body[0].x;
  int8_t ny = snk_body[0].y;
  if      (snk_dir == 0) ny--;
  else if (snk_dir == 1) nx++;
  else if (snk_dir == 2) ny++;
  else if (snk_dir == 3) nx--;

  // Cek tabrakan dinding arena
  if (nx < 0 || nx >= SNK_COLS || ny < 0 || ny >= SNK_ROWS) {
    save_highscore(8, score);
    aud_play(snd_dead);
    go_timer = 0;
    sys_st   = ST_GAME_OVER;
    return;
  }

  // Cek tabrakan badan sendiri
  for (int i = 0; i < snk_len; i++) {
    if (snk_body[i].x == nx && snk_body[i].y == ny) {
      save_highscore(8, score);
      aud_play(snd_dead);
      go_timer = 0;
      sys_st   = ST_GAME_OVER;
      return;
    }
  }

  // Cek makan apel
  bool ate = (nx == snk_food_x && ny == snk_food_y);

  // Geser badan ular
  if (ate && snk_len < SNK_MAX_LEN) {
    snk_len++;
  }
  for (int i = snk_len - 1; i > 0; i--) {
    snk_body[i] = snk_body[i - 1];
  }
  snk_body[0].x = nx;
  snk_body[0].y = ny;

  if (ate) {
    if (snk_food_gold) {
      score += 3;
      aud_play(snd_perfect);
    } else {
      score += 1;
      aud_play(snd_score);
    }
    save_highscore(8, score);
    snake_spawn_food();
  }

  // ── Render Layar ──
  oled.clearDisplay();

  // 1. Gambar Border Arena Bermain
  oled.drawRect(SNK_OX - 2, SNK_OY - 2, SNK_COLS * 4 + 4, SNK_ROWS * 4 + 4, SSD1306_WHITE);

  // 2. Gambar Makanan / Apel
  int fx = SNK_OX + snk_food_x * 4;
  int fy = SNK_OY + snk_food_y * 4;
  if (snk_food_gold) {
    // Apel Emas Berkelip
    oled.fillCircle(fx + 1, fy + 1, 2, SSD1306_WHITE);
    if (g_frame % 4 < 2) {
      oled.drawPixel(fx + 1, fy - 1, SSD1306_WHITE);
    }
  } else {
    // Apel Normal
    oled.fillRect(fx, fy, 3, 3, SSD1306_WHITE);
    oled.drawPixel(fx + 1, fy - 1, SSD1306_WHITE); // Tangkai
  }

  // 3. Gambar Badan Ular
  for (int i = 1; i < snk_len; i++) {
    int bx = SNK_OX + snk_body[i].x * 4;
    int by = SNK_OY + snk_body[i].y * 4;
    oled.fillRect(bx, by, 3, 3, SSD1306_WHITE);
  }

  // 4. Gambar Kepala Mochi Ular
  int hx = SNK_OX + snk_body[0].x * 4;
  int hy = SNK_OY + snk_body[0].y * 4;
  oled.fillRoundRect(hx - 1, hy - 1, 5, 5, 1, SSD1306_WHITE);
  // Titik mata mungil sesuai arah gerak
  if (snk_dir == 0) { // Atas
    oled.drawPixel(hx,     hy - 1, SSD1306_BLACK);
    oled.drawPixel(hx + 2, hy - 1, SSD1306_BLACK);
  } else if (snk_dir == 1) { // Kanan
    oled.drawPixel(hx + 3, hy,     SSD1306_BLACK);
    oled.drawPixel(hx + 3, hy + 2, SSD1306_BLACK);
  } else if (snk_dir == 2) { // Bawah
    oled.drawPixel(hx,     hy + 3, SSD1306_BLACK);
    oled.drawPixel(hx + 2, hy + 3, SSD1306_BLACK);
  } else if (snk_dir == 3) { // Kiri
    oled.drawPixel(hx - 1, hy,     SSD1306_BLACK);
    oled.drawPixel(hx - 1, hy + 2, SSD1306_BLACK);
  }

  // 5. HUD Score & Petunjuk
  d_score_hud(score);
  d_hint("T:Right", "2x:Left");

  oled.display();
}

// ───────────────────────────────────────────────────────────────────
//  GAME 9: CROSSY MOCHI (HIGHWAY & TRAFFIC CROSSER)
// ───────────────────────────────────────────────────────────────────
#define CR_LANES          6
#define CR_TOTAL_VEHICLES 6

// Lane 5: Start Sidewalk (y=56) - Aman
// Lane 4: Road 1 - Sedan melaju ke Kiri (y=47)
// Lane 3: Road 2 - Truk melaju ke Kanan (y=38)
// Lane 2: MEDIAN TAMAN TENGAH - Area Istirahat (y=29) - 100% AMAN!
// Lane 1: Road 3 - Mobil Balap Cepat melaju ke Kiri (y=20)
// Lane 0: Finish Sidewalk - Bintang Target (y=11)
static const int8_t CR_LANE_Y[CR_LANES] = { 11, 20, 29, 38, 47, 56 };

struct CrVehicle {
  float   x;
  float   vx;
  uint8_t w;
  uint8_t lane; // 4, 3, or 1
  uint8_t type; // 0: Sedan, 1: Truck, 2: Racecar
};

static CrVehicle cr_vehicles[CR_TOTAL_VEHICLES];
static int8_t   cr_player_lane = 5;
static float    cr_player_x    = 64.0f;
static float    cr_anim_y      = 56.0f;
static int16_t  cr_level       = 1;

void crossy_spawn_traffic() {
  float speed_mult = 1.0f + min((int)cr_level, 5) * 0.06f;

  // Lane 4: Road 1 - 2 Mobil Sedan melaju ke Kiri (vx = -0.7f)
  cr_vehicles[0].x    = 15.0f;
  cr_vehicles[0].vx   = -0.70f * speed_mult;
  cr_vehicles[0].w    = 13;
  cr_vehicles[0].lane = 4;
  cr_vehicles[0].type = 0;

  cr_vehicles[1].x    = 85.0f;
  cr_vehicles[1].vx   = -0.70f * speed_mult;
  cr_vehicles[1].w    = 13;
  cr_vehicles[1].lane = 4;
  cr_vehicles[1].type = 0;

  // Lane 3: Road 2 - 2 Truk Kargo melaju ke Kanan (vx = +0.75f)
  cr_vehicles[2].x    = 20.0f;
  cr_vehicles[2].vx   = 0.75f * speed_mult;
  cr_vehicles[2].w    = 16;
  cr_vehicles[2].lane = 3;
  cr_vehicles[2].type = 1;

  cr_vehicles[3].x    = 92.0f;
  cr_vehicles[3].vx   = 0.75f * speed_mult;
  cr_vehicles[3].w    = 16;
  cr_vehicles[3].lane = 3;
  cr_vehicles[3].type = 1;

  // Lane 1: Road 3 - 2 Mobil Balap Cepat melaju ke Kiri (vx = -0.90f)
  cr_vehicles[4].x    = 10.0f;
  cr_vehicles[4].vx   = -0.90f * speed_mult;
  cr_vehicles[4].w    = 14;
  cr_vehicles[4].lane = 1;
  cr_vehicles[4].type = 2;

  cr_vehicles[5].x    = 80.0f;
  cr_vehicles[5].vx   = -0.90f * speed_mult;
  cr_vehicles[5].w    = 14;
  cr_vehicles[5].lane = 1;
  cr_vehicles[5].type = 2;
}

void crossy_init() {
  cr_player_lane = 5;
  cr_player_x    = 64.0f;
  cr_anim_y      = 56.0f;
  cr_level       = 1;
  crossy_spawn_traffic();
}

void crossy_update() {
  // Hold: Keluar ke Menu Arcade
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  // Instant Tap (0ms): LOMPAT MAJU 1 JALUR!
  // Mendukung tap cepat beruntun tanpa ada pembatalan mundur
  if (ev_press) {
    if (cr_player_lane > 0) {
      cr_player_lane--;
      aud_play(snd_jump);

      // Cek apakah berhasil mencapai Garis Finish (Lane 0)!
      if (cr_player_lane == 0) {
        score += 10;
        save_highscore(9, score);
        aud_play(snd_perfect);
        cr_level++;
        cr_player_lane = 5;
        cr_player_x    = 64.0f;
        cr_anim_y      = 56.0f;
        crossy_spawn_traffic();
        return;
      }
    }
  }

  // Lerp halus pergerakan vertikal lompatan Mochi
  float target_y = (float)CR_LANE_Y[cr_player_lane];
  cr_anim_y += (target_y - cr_anim_y) * 0.45f;

  // Update Posisi Semua Kendaraan di Jalur Masing-Masing
  for (int i = 0; i < CR_TOTAL_VEHICLES; i++) {
    cr_vehicles[i].x += cr_vehicles[i].vx;

    // Bungkus (wrap-around) saat kendaraan keluar layar
    if (cr_vehicles[i].vx < 0.0f && cr_vehicles[i].x < -22.0f) {
      cr_vehicles[i].x = 135.0f;
    } else if (cr_vehicles[i].vx > 0.0f && cr_vehicles[i].x > 135.0f) {
      cr_vehicles[i].x = -22.0f;
    }
  }

  // ── DETEKSI TABRAKAN KENDARAAN ──
  // Jalur 5: Trotoar Awal (Aman)
  // Jalur 2: Median Taman Tengah (Aman)
  // Jalur 0: Garis Finish (Aman)
  // Tabrakan hanya diperiksa jika berada di jalur jalan aktif (4, 3, atau 1)
  if (cr_player_lane == 4 || cr_player_lane == 3 || cr_player_lane == 1) {
    for (int i = 0; i < CR_TOTAL_VEHICLES; i++) {
      if (cr_vehicles[i].lane == cr_player_lane) {
        float v_left  = cr_vehicles[i].x + 1.5f;
        float v_right = cr_vehicles[i].x + (float)cr_vehicles[i].w - 1.5f;
        if (cr_player_x + 1.5f >= v_left && cr_player_x - 1.5f <= v_right) {
          save_highscore(9, score);
          aud_play(snd_dead);
          go_timer = 0;
          sys_st   = ST_GAME_OVER;
          return;
        }
      }
    }
  }

  // ── Render Layar ──
  oled.clearDisplay();

  // 1. Garis Pembatas Aspal & Trotoar
  oled.drawFastHLine(0, 15, 128, SSD1306_WHITE); // Batas Finish (Lane 0)
  oled.drawFastHLine(0, 24, 128, SSD1306_WHITE); // Batas Atas Median (Lane 2)
  oled.drawFastHLine(0, 34, 128, SSD1306_WHITE); // Batas Bawah Median (Lane 2)
  oled.drawFastHLine(0, 52, 128, SSD1306_WHITE); // Batas Trotoar Bawah (Lane 5)

  // Garis Marka Putih Putus-Putus Jalan Raya
  for (int x = 2; x < 128; x += 10) {
    oled.drawFastHLine(x, 43, 5, SSD1306_WHITE); // Marka antara Lane 4 & Lane 3
  }

  // 2. Dekorasi Rumput di Median Tengah Aman (Lane 2)
  for (int x = 8; x < 128; x += 18) {
    oled.drawPixel(x, 28, SSD1306_WHITE);
    oled.drawPixel(x + 1, 27, SSD1306_WHITE);
    oled.drawPixel(x + 2, 28, SSD1306_WHITE);
  }

  // 3. Render Kendaraan Lalu Lintas
  for (int i = 0; i < CR_TOTAL_VEHICLES; i++) {
    int vx = (int)cr_vehicles[i].x;
    int vy = CR_LANE_Y[cr_vehicles[i].lane];

    if (cr_vehicles[i].type == 0) {
      // Sedan (Lane 4)
      oled.fillRoundRect(vx, vy - 2, 13, 6, 1, SSD1306_WHITE);
      oled.drawPixel(vx + 2, vy - 1, SSD1306_BLACK); // Kaca depan/belakang
      oled.drawPixel(vx + 9, vy - 1, SSD1306_BLACK);
    } else if (cr_vehicles[i].type == 1) {
      // Truk Kargo (Lane 3)
      oled.drawRect(vx, vy - 3, 11, 7, SSD1306_WHITE);        // Bak muatan
      oled.fillRoundRect(vx + 10, vy - 3, 6, 7, 1, SSD1306_WHITE); // Kabin sopir
      oled.drawPixel(vx + 13, vy - 2, SSD1306_BLACK);
    } else if (cr_vehicles[i].type == 2) {
      // Mobil Balap Cepat (Lane 1)
      oled.fillRoundRect(vx, vy - 2, 14, 5, 2, SSD1306_WHITE);
      oled.drawFastVLine(vx + 12, vy - 3, 3, SSD1306_WHITE); // Spoiler belakang
      oled.drawPixel(vx + 4, vy - 1, SSD1306_BLACK);
    }
  }

  // 4. Gambar Garis Finish & Bintang Target (Lane 0)
  for (int x = 16; x < 128; x += 32) {
    oled.drawPixel(x, 9, SSD1306_WHITE);
    oled.drawLine(x - 2, 10, x + 2, 10, SSD1306_WHITE);
    oled.drawLine(x - 1, 11, x + 1, 11, SSD1306_WHITE);
  }

  // 5. Gambar Karakter Mochi
  int mx = (int)cr_player_x;
  int my = (int)cr_anim_y;
  oled.fillCircle(mx, my + 3, 3, SSD1306_WHITE);
  oled.fillCircle(mx, my + 3, 2, SSD1306_BLACK);
  oled.drawCircle(mx, my + 3, 3, SSD1306_WHITE);
  // Mata Mochi menatap ke depan
  oled.drawPixel(mx - 1, my + 2, SSD1306_WHITE);
  oled.drawPixel(mx + 1, my + 2, SSD1306_WHITE);

  // 6. HUD Score & Petunjuk
  d_score_hud(score);
  d_hint("T:Maju", "Goal:^");

  oled.display();
}


// ═══════════════════════════════════════════════════════════════════
//  GAME 10: MOCHI LANDER (LUNAR MODULE DESCENT)
// ═══════════════════════════════════════════════════════════════════
static float    ldr_x         = 64.0f;
static float    ldr_y         = 10.0f;
static float    ldr_vx        = 0.35f;
static float    ldr_vy        = 0.05f;
static float    ldr_fuel      = 100.0f;
static uint8_t  ldr_thrust    = 0;
static uint8_t  ldr_level     = 1;
static int8_t   ldr_pad_seg   = 3;
static int8_t   ldr_terrain[9];
static bool     ldr_landed    = false;
static uint8_t  ldr_land_tmr  = 0;

void lander_spawn(bool new_level) {
  if (new_level) {
    ldr_pad_seg = random(1, 7);
    int pad_y = random(48, 54);
    for (int i = 0; i <= 8; i++) {
      if (i == ldr_pad_seg || i == ldr_pad_seg + 1) {
        ldr_terrain[i] = pad_y;
      } else {
        ldr_terrain[i] = random(40, 56);
      }
    }
    ldr_fuel = 100.0f;
  }

  // Posisi awal di atas, agak menjauh dari posisi pad agar pemain bermanuver
  int pad_cx = ldr_pad_seg * 16 + 8;
  if (pad_cx < 64) {
    ldr_x  = (float)random(75, 115);
    ldr_vx = -0.35f;
  } else {
    ldr_x  = (float)random(15, 55);
    ldr_vx = 0.35f;
  }
  ldr_y        = 10.0f;
  ldr_vy       = 0.05f;
  ldr_thrust   = 0;
  ldr_landed   = false;
  ldr_land_tmr = 0;
}

void lander_init() {
  score = 0;
  ldr_level = 1;
  lander_spawn(true);
}

void lander_update() {
  // Hold: Keluar ke Menu Arcade
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  // Jika sedang merayakan pendaratan sukses
  if (ldr_landed) {
    ldr_land_tmr++;
    if (ldr_land_tmr > 28) {
      ldr_level++;
      lander_spawn(true);
      return;
    }
  } else {
    // 1. Instant Tap (0ms): PENDORONG UTAMA ROKET (Thrust)
    if (ev_press && ldr_fuel > 0.0f) {
      ldr_vy -= 0.32f;
      if (ldr_vy < -1.4f) ldr_vy = -1.4f;
      ldr_fuel -= 1.6f;
      if (ldr_fuel < 0.0f) ldr_fuel = 0.0f;
      ldr_thrust = 4;
      aud_play(snd_flap);
    }

    // 2. Double Tap: PENDORONG RCS KANAN/KIRI (Balik Arah Manuver)
    if (ev_double && ldr_fuel > 0.0f) {
      ldr_vx = -ldr_vx;
      float abs_vx = (ldr_vx < 0 ? -ldr_vx : ldr_vx);
      if (abs_vx < 0.25f) ldr_vx = (ldr_vx < 0 ? -0.35f : 0.35f);
      ldr_fuel -= 1.8f;
      if (ldr_fuel < 0.0f) ldr_fuel = 0.0f;
      aud_play(snd_select);
    }

    // 3. Gravitasi Bulan Lembut & Integrasi Posisi
    ldr_vy += 0.022f;
    if (ldr_vy > 1.6f) ldr_vy = 1.6f;

    ldr_x += ldr_vx;
    ldr_y += ldr_vy;

    // Batas layar samping (pantulan lembut)
    if (ldr_x < 5.0f) {
      ldr_x = 5.0f;
      ldr_vx = -ldr_vx * 0.5f;
    } else if (ldr_x > 122.0f) {
      ldr_x = 122.0f;
      ldr_vx = -ldr_vx * 0.5f;
    }
    // Batas atas layar
    if (ldr_y < 4.0f) {
      ldr_y = 4.0f;
      if (ldr_vy < 0) ldr_vy = 0;
    }

    // 4. Deteksi Pendaratan di Permukaan Tanah
    int seg = (int)(ldr_x / 16.0f);
    seg = max(0, min((int)seg, 7));
    float t = (ldr_x - (seg * 16.0f)) / 16.0f;
    float ground_y = (float)ldr_terrain[seg] + t * (float)(ldr_terrain[seg + 1] - ldr_terrain[seg]);

    if (ldr_y + 5.0f >= ground_y) {
      // Menyentuh permukaan tanah!
      int pad_left  = ldr_pad_seg * 16;
      int pad_right = (ldr_pad_seg + 1) * 16;
      bool on_pad   = (ldr_x - 3.0f >= (float)pad_left) && (ldr_x + 3.0f <= (float)pad_right);

      float abs_vx  = (ldr_vx < 0 ? -ldr_vx : ldr_vx);
      bool speed_ok = (ldr_vy <= 0.85f) && (abs_vx <= 0.65f);

      if (on_pad && speed_ok) {
        // Mendarat Mulus di Landasan!
        ldr_y        = ground_y - 5.0f;
        ldr_vy       = 0.0f;
        ldr_vx       = 0.0f;
        ldr_landed   = true;
        ldr_land_tmr = 0;

        int bonus = 10 + (int)(ldr_fuel * 0.15f);
        score += bonus;
        save_highscore(10, score);
        aud_play(snd_perfect);
      } else {
        // Hancur menabrak tebing atau kecepatan terlalu tinggi!
        save_highscore(10, score);
        aud_play(snd_dead);
        go_timer = 0;
        sys_st   = ST_GAME_OVER;
        return;
      }
    }
  }

  // ── Render Layar ──
  oled.clearDisplay();

  // 1. Bintang di Langit Malam Bulan
  oled.drawPixel(10, 12, SSD1306_WHITE);
  oled.drawPixel(28, 6,  SSD1306_WHITE);
  oled.drawPixel(50, 15, SSD1306_WHITE);
  oled.drawPixel(75, 8,  SSD1306_WHITE);
  oled.drawPixel(98, 14, SSD1306_WHITE);
  oled.drawPixel(118, 5, SSD1306_WHITE);

  // 2. Garis Kontur Permukaan Tebing & Kawah Bulan
  for (int i = 0; i < 8; i++) {
    oled.drawLine(i * 16, ldr_terrain[i], (i + 1) * 16, ldr_terrain[i + 1], SSD1306_WHITE);
    if (i != ldr_pad_seg) {
      oled.drawFastVLine(i * 16 + 8, (ldr_terrain[i] + ldr_terrain[i + 1]) / 2 + 1, 3, SSD1306_WHITE);
    }
  }

  // 3. Landasan Pendaratan (Landing Pad)
  int px1 = ldr_pad_seg * 16;
  int px2 = (ldr_pad_seg + 1) * 16;
  int py  = ldr_terrain[ldr_pad_seg];
  oled.drawFastHLine(px1, py + 1, 16, SSD1306_WHITE);
  oled.drawFastHLine(px1, py + 2, 16, SSD1306_WHITE);
  if ((g_frame / 6) % 2 == 0) {
    oled.drawPixel(px1 + 1, py - 2, SSD1306_WHITE);
    oled.drawPixel(px2 - 2, py - 2, SSD1306_WHITE);
  }
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  oled.setCursor(px1 + 3, py + 4);
  oled.print(F("PAD"));

  // 4. Modul Kapsul Mochi Lander
  int cx = (int)ldr_x;
  int cy = (int)ldr_y;

  // Kaki pendarat
  oled.drawLine(cx - 2, cy + 3, cx - 4, cy + 5, SSD1306_WHITE);
  oled.drawLine(cx + 2, cy + 3, cx + 4, cy + 5, SSD1306_WHITE);
  oled.drawFastHLine(cx - 5, cy + 5, 3, SSD1306_WHITE);
  oled.drawFastHLine(cx + 3, cy + 5, 3, SSD1306_WHITE);

  // Badan astronaut Mochi
  oled.fillCircle(cx, cy, 3, SSD1306_WHITE);
  oled.fillCircle(cx, cy, 2, SSD1306_BLACK);

  // Mata Mochi
  oled.drawPixel(cx - 1, cy, SSD1306_WHITE);
  oled.drawPixel(cx + 1, cy, SSD1306_WHITE);

  // Antena komunikasi di atas kapsul
  oled.drawFastVLine(cx, cy - 5, 2, SSD1306_WHITE);
  oled.drawPixel(cx, cy - 5, SSD1306_WHITE);

  // Api dorongan roket
  if (ldr_thrust > 0) {
    ldr_thrust--;
    int flen = 3 + (g_frame % 3);
    oled.drawLine(cx - 1, cy + 4, cx, cy + 4 + flen, SSD1306_WHITE);
    oled.drawLine(cx + 1, cy + 4, cx, cy + 4 + flen, SSD1306_WHITE);
  }

  // Teks perayaan Touchdown
  if (ldr_landed) {
    oled.setTextSize(1);
    oled.setCursor(34, 18);
    oled.print(F("TOUCHDOWN!"));
  }

  // 5. HUD Atas: Skor, Bahan Bakar, Indikator Kecepatan
  d_score_hud(score);

  oled.setTextSize(1);
  oled.setCursor(44, 0);
  oled.print(F("F:"));
  int fw = (int)(ldr_fuel * 0.22f);
  oled.drawRect(56, 1, 24, 6, SSD1306_WHITE);
  if (fw > 0) {
    oled.fillRect(57, 2, max(0, min((int)fw, 22)), 4, SSD1306_WHITE);
  }

  oled.setCursor(88, 0);
  if (ldr_vy > 0.85f) {
    if ((g_frame / 4) % 2 == 0) {
      oled.print(F("SLOW!"));
    }
  } else {
    oled.print(F("V:OK"));
  }

  // 6. Petunjuk Kontrol Bawah
  d_hint("T:Gas", "2x:Setir");

  oled.display();
}

// ═══════════════════════════════════════════════════════════════════
//  GAME 11: DOWNWELL (VERTICAL CAVERN DIVE)
// ═══════════════════════════════════════════════════════════════════
struct DwBullet {
  bool  active;
  float x;
  float y;
};

struct DwPlatform {
  float x;
  float y;
  int8_t w;
};

struct DwEnemy {
  bool  active;
  float x;
  float y;
  float vx;
};

#define DW_MAX_BULLETS 4
#define DW_MAX_PLATS   4
#define DW_MAX_ENEMIES 3

static float       dw_x        = 64.0f;
static float       dw_y        = 10.0f;
static float       dw_vx       = 0.9f;
static float       dw_vy       = 0.0f;
static int8_t      dw_ammo     = 6;
static int32_t     dw_depth    = 0;
static DwBullet    dw_bullets[DW_MAX_BULLETS];
static DwPlatform  dw_plats[DW_MAX_PLATS];
static DwEnemy     dw_enemies[DW_MAX_ENEMIES];

void downwell_init() {
  score    = 0;
  dw_depth = 0;
  dw_x     = 64.0f;
  dw_y     = 10.0f;
  dw_vx    = 0.9f;
  dw_vy    = 0.0f;
  dw_ammo  = 6;

  for (int i = 0; i < DW_MAX_BULLETS; i++) {
    dw_bullets[i].active = false;
  }

  // 4 platform awal tersebar ke bawah
  for (int i = 0; i < DW_MAX_PLATS; i++) {
    dw_plats[i].x = (float)random(20, 80);
    dw_plats[i].y = 25.0f + i * 18.0f;
    dw_plats[i].w = random(22, 30);
  }

  // 3 musuh kelelawar
  for (int i = 0; i < DW_MAX_ENEMIES; i++) {
    dw_enemies[i].active = true;
    dw_enemies[i].x      = (float)random(25, 95);
    dw_enemies[i].y      = 40.0f + i * 24.0f;
    dw_enemies[i].vx     = (i % 2 == 0 ? 0.6f : -0.6f);
  }
}

void downwell_update() {
  // Hold: Keluar ke Menu Arcade
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  // 1. Instant Tap (0ms): TEMBAK KE BAWAH (Gunboots Blast)
  if (ev_press) {
    if (dw_ammo > 0) {
      dw_ammo--;
      dw_vy = -1.3f; // Sentakan recoil ke atas (memperlambat jatuh)

      for (int i = 0; i < DW_MAX_BULLETS; i++) {
        if (!dw_bullets[i].active) {
          dw_bullets[i].active = true;
          dw_bullets[i].x      = dw_x;
          dw_bullets[i].y      = dw_y + 4.0f;
          break;
        }
      }
      aud_play(snd_flap);
    }
  }

  // 2. Double Tap: BALIK ARAH DRIFT KIRI/KANAN DI UDARA
  if (ev_double) {
    dw_vx = -dw_vx;
    aud_play(snd_select);
  }

  // 3. Gravitasi & Integrasi Posisi Mochi
  dw_vy += 0.08f;
  if (dw_vy > 2.2f) dw_vy = 2.2f;

  dw_x += dw_vx;
  dw_y += dw_vy;

  // Pantulan di dinding lorong batu
  if (dw_x - 3.0f <= 10.0f) {
    dw_x  = 13.0f;
    dw_vx = -dw_vx;
  } else if (dw_x + 3.0f >= 117.0f) {
    dw_x  = 114.0f;
    dw_vx = -dw_vx;
  }
  if (dw_y < 4.0f) {
    dw_y = 4.0f;
    if (dw_vy < 0) dw_vy = 0;
  }

  // 4. Deteksi Mendarat di Atas Platform
  for (int i = 0; i < DW_MAX_PLATS; i++) {
    if (dw_vy > 0.0f) {
      if (dw_x >= dw_plats[i].x - 1.0f && dw_x <= dw_plats[i].x + dw_plats[i].w + 1.0f) {
        if (dw_y + 3.0f >= dw_plats[i].y && dw_y + 3.0f <= dw_plats[i].y + 4.5f) {
          dw_y    = dw_plats[i].y - 3.0f;
          dw_vy   = 0.0f;
          dw_ammo = 6; // Reload penuh saat mendarat di platform!
          break;
        }
      }
    }
  }

  // 5. Update Peluru
  for (int i = 0; i < DW_MAX_BULLETS; i++) {
    if (dw_bullets[i].active) {
      dw_bullets[i].y += 4.5f;
      if (dw_bullets[i].y > 66.0f) {
        dw_bullets[i].active = false;
      }
    }
  }

  // 6. Update Musuh & Deteksi Tabrakan
  for (int i = 0; i < DW_MAX_ENEMIES; i++) {
    if (!dw_enemies[i].active) continue;

    // Gerak patroli horizontal musuh
    dw_enemies[i].x += dw_enemies[i].vx;
    if (dw_enemies[i].x < 18.0f) {
      dw_enemies[i].x  = 18.0f;
      dw_enemies[i].vx = -dw_enemies[i].vx;
    } else if (dw_enemies[i].x > 108.0f) {
      dw_enemies[i].x  = 108.0f;
      dw_enemies[i].vx = -dw_enemies[i].vx;
    }

    // Cek apakah terkena tembakan peluru Mochi
    for (int b = 0; b < DW_MAX_BULLETS; b++) {
      if (dw_bullets[b].active) {
        float dx = dw_bullets[b].x - dw_enemies[i].x;
        float dy = dw_bullets[b].y - dw_enemies[i].y;
        float abs_dx = (dx < 0 ? -dx : dx);
        float abs_dy = (dy < 0 ? -dy : dy);
        if (abs_dx < 6.0f && abs_dy < 5.0f) {
          dw_bullets[b].active = false;
          dw_enemies[i].active = false;
          score += 5;
          save_highscore(11, score);
          aud_play(snd_score);
          break;
        }
      }
    }
    if (!dw_enemies[i].active) continue;

    // Cek tabrakan Mochi vs Musuh
    float mx_dist = dw_x - dw_enemies[i].x;
    float my_dist = dw_y - dw_enemies[i].y;
    float abs_mx = (mx_dist < 0 ? -mx_dist : mx_dist);
    float abs_my = (my_dist < 0 ? -my_dist : my_dist);

    if (abs_mx < 6.0f && abs_my < 5.0f) {
      if (dw_vy > 0.0f && dw_y < dw_enemies[i].y) {
        // Injak musuh dari atas (Stomp)!
        dw_enemies[i].active = false;
        dw_vy   = -2.0f; // Pantulan lompat tinggi ke atas!
        dw_ammo = 6;    // Bonus reload peluru penuh!
        score += 10;
        save_highscore(11, score);
        aud_play(snd_jump);
      } else {
        // Tertabrak dari samping/bawah -> Game Over!
        save_highscore(11, score);
        aud_play(snd_dead);
        go_timer = 0;
        sys_st   = ST_GAME_OVER;
        return;
      }
    }
  }

  // 7. Kamera Mengikuti Penyelaman ke Bawah (Scrolling Downward)
  if (dw_y > 28.0f) {
    float scroll = dw_y - 28.0f;
    dw_y = 28.0f;
    dw_depth += (int)scroll;
    score = max((int)score, (int)(dw_depth / 6));
    save_highscore(11, score);

    // Geser platform ke atas
    for (int i = 0; i < DW_MAX_PLATS; i++) {
      dw_plats[i].y -= scroll;
      if (dw_plats[i].y < -6.0f) {
        dw_plats[i].y = (float)random(68, 86);
        dw_plats[i].x = (float)random(18, 88);
        dw_plats[i].w = random(20, 28);
      }
    }

    // Geser musuh ke atas
    for (int i = 0; i < DW_MAX_ENEMIES; i++) {
      dw_enemies[i].y -= scroll;
      if (dw_enemies[i].y < -12.0f) {
        dw_enemies[i].active = true;
        dw_enemies[i].y      = (float)random(70, 96);
        dw_enemies[i].x      = (float)random(24, 98);
        dw_enemies[i].vx     = (random(0, 2) == 0 ? 0.65f : -0.65f);
      }
    }

    // Geser peluru ke atas
    for (int i = 0; i < DW_MAX_BULLETS; i++) {
      if (dw_bullets[i].active) {
        dw_bullets[i].y -= scroll;
      }
    }
  }

  // ── Render Layar ──
  oled.clearDisplay();

  // 1. Dinding Lorong Gua Bertekstur Batu
  oled.drawFastVLine(10, 0, 64, SSD1306_WHITE);
  oled.drawFastVLine(117, 0, 64, SSD1306_WHITE);
  int brick_shift = dw_depth % 8;
  for (int y = -brick_shift; y < 64; y += 8) {
    oled.drawFastHLine(0, y, 10, SSD1306_WHITE);
    oled.drawFastHLine(117, y, 11, SSD1306_WHITE);
  }

  // 2. Platform Pijakan Batu
  for (int i = 0; i < DW_MAX_PLATS; i++) {
    int px = (int)dw_plats[i].x;
    int py = (int)dw_plats[i].y;
    if (py >= -4 && py <= 64) {
      oled.fillRoundRect(px, py, dw_plats[i].w, 4, 1, SSD1306_WHITE);
      oled.drawFastHLine(px + 2, py + 1, dw_plats[i].w - 4, SSD1306_BLACK);
    }
  }

  // 3. Musuh Kelelawar Gua
  for (int i = 0; i < DW_MAX_ENEMIES; i++) {
    if (!dw_enemies[i].active) continue;
    int ex = (int)dw_enemies[i].x;
    int ey = (int)dw_enemies[i].y;
    if (ey >= -4 && ey <= 64) {
      oled.fillCircle(ex, ey, 2, SSD1306_WHITE);
      int wing_dir = ((g_frame / 4) % 2 == 0 ? -2 : 2);
      oled.drawLine(ex - 3, ey + wing_dir, ex - 1, ey, SSD1306_WHITE);
      oled.drawLine(ex + 3, ey + wing_dir, ex + 1, ey, SSD1306_WHITE);
    }
  }

  // 4. Peluru Tembakan
  for (int i = 0; i < DW_MAX_BULLETS; i++) {
    if (dw_bullets[i].active) {
      int bx = (int)dw_bullets[i].x;
      int by = (int)dw_bullets[i].y;
      oled.drawFastVLine(bx, by - 2, 3, SSD1306_WHITE);
    }
  }

  // 5. Karakter Mochi
  int mx = (int)dw_x;
  int my = (int)dw_y;
  oled.fillCircle(mx, my, 3, SSD1306_WHITE);
  oled.drawPixel(mx - 1, my - 1, SSD1306_BLACK);
  oled.drawPixel(mx + 1, my - 1, SSD1306_BLACK);

  // 6. HUD Skor & Sisa Peluru (Ammo)
  d_score_hud(score);

  for (int i = 0; i < dw_ammo; i++) {
    oled.fillRect(113 - i * 4, 2, 2, 4, SSD1306_WHITE);
  }

  // 7. Petunjuk Kontrol Bawah
  d_hint("T:Blast", "2x:Flip");

  oled.display();
}

// ═══════════════════════════════════════════════════════════════════
//  GAME 12: MOCHI MINER (GOLD DIGGER & CABLE WINCH)
// ═══════════════════════════════════════════════════════════════════
enum MinerItemType {
  MI_NONE = 0,
  MI_DIAMOND,
  MI_GOLD_L,
  MI_GOLD_S,
  MI_ROCK
};

struct MinerItem {
  bool          active;
  MinerItemType type;
  int8_t        x;
  int8_t        y;
  int8_t        r;
  int8_t        val;
  float         spd;
};

enum MinerState {
  MN_AIMING = 0,
  MN_SHOOTING,
  MN_REELING
};

#define MN_MAX_ITEMS 8

static MinerItem  mn_items[MN_MAX_ITEMS];
static MinerState mn_state     = MN_AIMING;
static float      mn_angle     = 0.0f;
static float      mn_angle_dir = 0.038f;
static float      mn_claw_x    = 64.0f;
static float      mn_claw_y    = 13.0f;
static float      mn_claw_vx   = 0.0f;
static float      mn_claw_vy   = 0.0f;
static int8_t     mn_grabbed   = -1;
static int8_t     mn_dynamite  = 2;
static int16_t    mn_timer     = 1250;
static uint8_t    mn_round     = 1;
static int16_t    mn_target    = 120;

void miner_spawn_items() {
  // 1 Diamond (+100 poin, tarik cepat)
  mn_items[0].active = true;
  mn_items[0].type   = MI_DIAMOND;
  mn_items[0].x      = random(28, 100);
  mn_items[0].y      = random(42, 58);
  mn_items[0].r      = 2;
  mn_items[0].val    = 100;
  mn_items[0].spd    = 3.6f;

  // 2 Gold Large (+50 poin, tarik lambat)
  for (int i = 1; i <= 2; i++) {
    mn_items[i].active = true;
    mn_items[i].type   = MI_GOLD_L;
    mn_items[i].x      = (i == 1 ? random(18, 48) : random(80, 110));
    mn_items[i].y      = random(34, 52);
    mn_items[i].r      = 5;
    mn_items[i].val    = 50;
    mn_items[i].spd    = 1.3f;
  }

  // 3 Gold Small (+25 poin, tarik sedang)
  for (int i = 3; i <= 5; i++) {
    mn_items[i].active = true;
    mn_items[i].type   = MI_GOLD_S;
    mn_items[i].x      = (float)(24 + (i - 3) * 36 + random(-6, 6));
    mn_items[i].y      = random(22, 38);
    mn_items[i].r      = 3;
    mn_items[i].val    = 25;
    mn_items[i].spd    = 2.4f;
  }

  // 2 Batu Berat (+5 poin, tarik lambat menghalangi)
  for (int i = 6; i <= 7; i++) {
    mn_items[i].active = true;
    mn_items[i].type   = MI_ROCK;
    mn_items[i].x      = (i == 6 ? random(35, 60) : random(68, 95));
    mn_items[i].y      = random(30, 48);
    mn_items[i].r      = 4;
    mn_items[i].val    = 5;
    mn_items[i].spd    = 0.8f;
  }
}

void miner_init() {
  score        = 0;
  mn_round     = 1;
  mn_target    = 120;
  mn_dynamite  = 2;
  mn_timer     = 1250;
  mn_state     = MN_AIMING;
  mn_angle     = 0.0f;
  mn_angle_dir = 0.038f;
  mn_claw_x    = 64.0f;
  mn_claw_y    = 13.0f;
  mn_grabbed   = -1;
  miner_spawn_items();
}

void miner_update() {
  // Hold: Keluar ke Menu Arcade
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  // Timer hitung mundur ronde
  mn_timer--;
  if (mn_timer <= 0) {
    if (score >= mn_target) {
      // Lolos Target Ronde! Naik Ronde berikutnya
      mn_round++;
      mn_target += 150;
      mn_dynamite = min(4, (int)(mn_dynamite + 1));
      mn_timer    = 1250;
      mn_state    = MN_AIMING;
      mn_claw_x   = 64.0f;
      mn_claw_y   = 13.0f;
      mn_grabbed  = -1;
      miner_spawn_items();
      aud_play(snd_perfect);
      return;
    } else {
      // Gagal capai target ronde -> Game Over
      save_highscore(12, score);
      aud_play(snd_dead);
      go_timer = 0;
      sys_st   = ST_GAME_OVER;
      return;
    }
  }

  // Cek apakah semua emas dan permata sudah habis diambil
  bool has_valuable = false;
  for (int i = 0; i < MN_MAX_ITEMS; i++) {
    if (mn_items[i].active && mn_items[i].type != MI_ROCK) {
      has_valuable = true;
      break;
    }
  }
  if (!has_valuable && mn_state == MN_AIMING) {
    // Bersih semua emas/permata! Bonus +50 dan lanjut ronde
    score += 50;
    save_highscore(12, score);
    mn_round++;
    mn_target = max((int)(score + 100), (int)(mn_target + 120));
    mn_dynamite = min(4, (int)(mn_dynamite + 1));
    mn_timer    = 1250;
    miner_spawn_items();
    aud_play(snd_perfect);
    return;
  }

  // State Machine Kail Mochi Miner
  if (mn_state == MN_AIMING) {
    // Ayunan pendulum kail otomatis kiri-kanan
    mn_angle += mn_angle_dir;
    if (mn_angle > 1.15f)  { mn_angle =  1.15f; mn_angle_dir = -mn_angle_dir; }
    if (mn_angle < -1.15f) { mn_angle = -1.15f; mn_angle_dir = -mn_angle_dir; }

    // Instant Tap (0ms): TEMBAKKAN KAIL!
    if (ev_press) {
      mn_state    = MN_SHOOTING;
      mn_claw_x   = 64.0f;
      mn_claw_y   = 13.0f;
      mn_claw_vx  = sin(mn_angle) * 3.3f;
      mn_claw_vy  = cos(mn_angle) * 3.3f;
      mn_grabbed  = -1;
      aud_play(snd_flap);
    }
  } else if (mn_state == MN_SHOOTING) {
    // Kail meluncur ke bawah
    mn_claw_x += mn_claw_vx;
    mn_claw_y += mn_claw_vy;

    // Cek tabrakan kail dengan item bawah tanah
    for (int i = 0; i < MN_MAX_ITEMS; i++) {
      if (!mn_items[i].active) continue;
      float dx = mn_claw_x - (float)mn_items[i].x;
      float dy = mn_claw_y - (float)mn_items[i].y;
      float dist_sq = dx * dx + dy * dy;
      float hit_r   = (float)mn_items[i].r + 3.0f;
      if (dist_sq <= hit_r * hit_r) {
        // Berhasil menjepit item!
        mn_grabbed = i;
        mn_items[i].active = false;
        mn_state = MN_REELING;
        aud_play(snd_score);
        break;
      }
    }

    // Cek batas dinding / dasar tanah jika meleset
    if (mn_state == MN_SHOOTING) {
      if (mn_claw_x < 3.0f || mn_claw_x > 124.0f || mn_claw_y > 61.0f) {
        mn_state   = MN_REELING;
        mn_grabbed = -1;
      }
    }
  } else if (mn_state == MN_REELING) {
    // Double Tap: LEDAKKAN BATU DENGAN DINAMIT!
    if (ev_double && mn_grabbed >= 0 && mn_dynamite > 0) {
      mn_dynamite--;
      mn_grabbed = -1; // Item batu hancur lebur!
      aud_play(snd_drop);
    }

    // Kecepatan gulung kail tergantung berat item yang ditarik
    float spd = 3.6f;
    if (mn_grabbed >= 0) {
      spd = mn_items[mn_grabbed].spd;
    }

    // Vektor menuju winch poros di (64, 13)
    float dx = 64.0f - mn_claw_x;
    float dy = 13.0f - mn_claw_y;
    float dist = sqrt(dx * dx + dy * dy);

    if (dist <= spd + 1.2f) {
      // Kail sampai kembali ke atas!
      mn_claw_x = 64.0f;
      mn_claw_y = 13.0f;
      mn_state  = MN_AIMING;

      if (mn_grabbed >= 0) {
        score += mn_items[mn_grabbed].val;
        save_highscore(12, score);
        aud_play(snd_perfect);
        mn_grabbed = -1;
      }
    } else {
      mn_claw_x += (dx / dist) * spd;
      mn_claw_y += (dy / dist) * spd;
    }
  }

  // ── Render Layar ──
  oled.clearDisplay();

  // 1. Garis Permukaan Tanah & Dekorasi Tanah
  oled.drawFastHLine(0, 13, 128, SSD1306_WHITE);
  for (int x = 4; x < 128; x += 16) {
    oled.drawPixel(x, 15, SSD1306_WHITE);
    oled.drawPixel(x + 8, 17, SSD1306_WHITE);
  }

  // 2. Karakter Mochi Penambang (Lengkap dengan Helm Proyek)
  oled.fillCircle(64, 7, 3, SSD1306_WHITE);
  oled.drawPixel(63, 7, SSD1306_BLACK);
  oled.drawPixel(65, 7, SSD1306_BLACK);
  // Helm & Lampu Senter Kepala
  oled.drawFastHLine(61, 3, 7, SSD1306_WHITE);
  oled.drawPixel(64, 2, SSD1306_WHITE);

  // 3. Tali Kawat & Kail
  int wx = 64;
  int wy = 13;
  int cx = (int)mn_claw_x;
  int cy = (int)mn_claw_y;

  if (mn_state == MN_AIMING) {
    cx = wx + (int)(sin(mn_angle) * 11.0f);
    cy = wy + (int)(cos(mn_angle) * 11.0f);
    oled.drawLine(wx, wy, cx, cy, SSD1306_WHITE);
    // Rahang kail terbuka
    oled.drawCircle(cx, cy, 2, SSD1306_WHITE);
  } else {
    oled.drawLine(wx, wy, cx, cy, SSD1306_WHITE);
    // Rahang kail menjepit
    oled.drawCircle(cx, cy, 2, SSD1306_WHITE);

    // Jika sedang menarik item, gambar item menempel di ujung kail
    if (mn_grabbed >= 0) {
      MinerItemType gt = mn_items[mn_grabbed].type;
      if (gt == MI_DIAMOND) {
        oled.drawPixel(cx, cy - 2, SSD1306_WHITE);
        oled.drawLine(cx - 2, cy, cx, cy - 2, SSD1306_WHITE);
        oled.drawLine(cx + 2, cy, cx, cy - 2, SSD1306_WHITE);
        oled.drawLine(cx - 2, cy, cx, cy + 2, SSD1306_WHITE);
        oled.drawLine(cx + 2, cy, cx, cy + 2, SSD1306_WHITE);
      } else if (gt == MI_GOLD_L) {
        oled.fillRoundRect(cx - 4, cy - 3, 9, 7, 2, SSD1306_WHITE);
        oled.drawPixel(cx - 1, cy - 1, SSD1306_BLACK);
      } else if (gt == MI_GOLD_S) {
        oled.fillCircle(cx, cy, 3, SSD1306_WHITE);
        oled.drawPixel(cx, cy, SSD1306_BLACK);
      } else if (gt == MI_ROCK) {
        oled.drawRect(cx - 3, cy - 3, 7, 7, SSD1306_WHITE);
        oled.drawLine(cx - 2, cy - 2, cx + 2, cy + 2, SSD1306_WHITE);
      }
    }
  }

  // 4. Render Item Bawah Tanah yang Belum Diambil
  for (int i = 0; i < MN_MAX_ITEMS; i++) {
    if (!mn_items[i].active) continue;
    int ix = mn_items[i].x;
    int iy = mn_items[i].y;

    if (mn_items[i].type == MI_DIAMOND) {
      // Permata berkilau
      oled.drawPixel(ix, iy - 2, SSD1306_WHITE);
      oled.drawLine(ix - 2, iy, ix, iy - 2, SSD1306_WHITE);
      oled.drawLine(ix + 2, iy, ix, iy - 2, SSD1306_WHITE);
      oled.drawLine(ix - 2, iy, ix, iy + 2, SSD1306_WHITE);
      oled.drawLine(ix + 2, iy, ix, iy + 2, SSD1306_WHITE);
      if ((g_frame / 6) % 2 == 0) {
        oled.drawPixel(ix, iy - 3, SSD1306_WHITE);
      }
    } else if (mn_items[i].type == MI_GOLD_L) {
      // Bongkahan emas besar
      oled.fillRoundRect(ix - 5, iy - 4, 11, 9, 2, SSD1306_WHITE);
      oled.drawPixel(ix - 2, iy - 2, SSD1306_BLACK);
      oled.drawPixel(ix + 2, iy + 1, SSD1306_BLACK);
    } else if (mn_items[i].type == MI_GOLD_S) {
      // Bongkahan emas kecil
      oled.fillCircle(ix, iy, 3, SSD1306_WHITE);
      oled.drawPixel(ix, iy, SSD1306_BLACK);
    } else if (mn_items[i].type == MI_ROCK) {
      // Batu hitam berat
      oled.drawRect(ix - 4, iy - 4, 9, 9, SSD1306_WHITE);
      oled.drawLine(ix - 3, iy - 3, ix + 3, iy + 3, SSD1306_WHITE);
    }
  }

  // 5. HUD Atas: Skor, Waktu, Target Skor, Sisa Dinamit
  d_score_hud(score);

  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);

  // Waktu tersisa dalam detik
  int sec = mn_timer / 50;
  oled.setCursor(44, 0);
  oled.print(F("T:"));
  oled.print(sec);

  // Target ronde
  oled.setCursor(80, 0);
  oled.print(F("G:"));
  oled.print(mn_target);

  // Sisa dinamit di pojok kanan atas
  for (int d = 0; d < mn_dynamite; d++) {
    oled.drawFastVLine(124 - d * 3, 1, 5, SSD1306_WHITE);
  }

  // 6. Petunjuk Kontrol Bawah
  d_hint("T:Kail", "2x:Bom");

  oled.display();
}

// ═══════════════════════════════════════════════════════════════════
//  GAME 13: DEFENDER (MISSILE COMMAND & METEOR DEFENSE)
// ═══════════════════════════════════════════════════════════════════
struct DefMeteor {
  bool   active;
  float  x;
  float  y;
  float  vx;
  float  vy;
  int8_t base;
};

struct DefMissile {
  bool  active;
  float x;
  float y;
  float tx;
  float ty;
  float vx;
  float vy;
};

struct DefBlast {
  bool   active;
  float  x;
  float  y;
  int8_t r;
  int8_t tmr;
};

#define DEF_MAX_METEORS  4
#define DEF_MAX_MISSILES 2
#define DEF_MAX_BLASTS   3

static float      def_reticle_x   = 64.0f;
static float      def_reticle_vx  = 1.5f;
static float      def_reticle_y   = 26.0f;
static bool       def_base[3];
static uint8_t    def_wave        = 1;
static int8_t     def_m_left      = 8;
static uint8_t    def_spawn_tmr   = 0;
static DefMeteor  def_meteors[DEF_MAX_METEORS];
static DefMissile def_missiles[DEF_MAX_MISSILES];
static DefBlast   def_blasts[DEF_MAX_BLASTS];

void defender_spawn_meteor() {
  if (def_m_left <= 0) return;

  // Batasi jumlah meteor aktif di layar secara bertahap (incremental)
  // Wave 1-2: Maksimal 1 meteor aktif di layar (sangat mudah & santai)
  // Wave 3-4: Maksimal 2 meteor
  // Wave 5-6: Maksimal 3 meteor
  // Wave 7+:  Maksimal 4 meteor
  int max_allowed = min(4, 1 + (int)(def_wave - 1) / 2);
  int current_active = 0;
  for (int i = 0; i < DEF_MAX_METEORS; i++) {
    if (def_meteors[i].active) current_active++;
  }
  if (current_active >= max_allowed) return;

  for (int i = 0; i < DEF_MAX_METEORS; i++) {
    if (!def_meteors[i].active) {
      def_meteors[i].active = true;
      def_meteors[i].x      = (float)random(15, 113);
      def_meteors[i].y      = 0.0f;

      // Pilih target base yang masih hidup jika ada
      int8_t target = 1; // Wave 1 default ke markas tengah agar mudah diincar
      if (def_wave > 1 || !def_base[1]) {
        target = random(0, 3);
        if (!def_base[target]) {
          for (int b = 0; b < 3; b++) {
            if (def_base[b]) { target = b; break; }
          }
        }
      }
      def_meteors[i].base = target;

      float target_x = (target == 0 ? 20.0f : (target == 1 ? 64.0f : 108.0f));
      float dx = target_x - def_meteors[i].x;
      float dy = 56.0f - 0.0f;
      float dist = sqrt(dx * dx + dy * dy);

      // Kecepatan sangat lambat di awal (0.22f), naik bertahap per wave
      float spd = 0.22f + min((int)(def_wave - 1), 6) * 0.035f;
      def_meteors[i].vx = (dx / dist) * spd;
      def_meteors[i].vy = (dy / dist) * spd;

      def_m_left--;
      break;
    }
  }
}

void defender_init() {
  score          = 0;
  def_wave       = 1;
  def_m_left     = 4; // Wave 1 hanya 4 meteor total (mudah diselesaikan)
  def_spawn_tmr  = 0;
  def_reticle_x  = 64.0f;
  def_reticle_vx = 1.3f;
  def_reticle_y  = 26.0f;

  for (int b = 0; b < 3; b++) {
    def_base[b] = true;
  }
  for (int i = 0; i < DEF_MAX_METEORS; i++) {
    def_meteors[i].active = false;
  }
  for (int i = 0; i < DEF_MAX_MISSILES; i++) {
    def_missiles[i].active = false;
  }
  for (int i = 0; i < DEF_MAX_BLASTS; i++) {
    def_blasts[i].active = false;
  }
}

void defender_update() {
  // Hold: Keluar ke Menu Arcade
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  // 1. Ayunan Bidik Silang (Reticle) Kiri-Kanan
  def_reticle_x += def_reticle_vx;
  if (def_reticle_x <= 14.0f) {
    def_reticle_x  = 14.0f;
    def_reticle_vx = -def_reticle_vx;
  } else if (def_reticle_x >= 114.0f) {
    def_reticle_x  = 114.0f;
    def_reticle_vx = -def_reticle_vx;
  }

  // 2. Double Tap: BALIK ARAH AYUNAN RETICLE
  if (ev_double) {
    def_reticle_vx = -def_reticle_vx;
    aud_play(snd_select);
  }

  // 3. Instant Tap (0ms): TEMBAK RUDAL PENCEGAT (Interceptor)
  if (ev_press) {
    for (int i = 0; i < DEF_MAX_MISSILES; i++) {
      if (!def_missiles[i].active) {
        def_missiles[i].active = true;
        // Luncurkan dari markas yang masih hidup
        float launch_x = 64.0f;
        if (def_base[1]) launch_x = 64.0f;
        else if (def_base[0]) launch_x = 20.0f;
        else if (def_base[2]) launch_x = 108.0f;

        def_missiles[i].x  = launch_x;
        def_missiles[i].y  = 54.0f;
        def_missiles[i].tx = def_reticle_x;
        def_missiles[i].ty = def_reticle_y;

        float dx = def_missiles[i].tx - def_missiles[i].x;
        float dy = def_missiles[i].ty - def_missiles[i].y;
        float dist = sqrt(dx * dx + dy * dy);

        def_missiles[i].vx = (dx / dist) * 4.6f;
        def_missiles[i].vy = (dy / dist) * 4.6f;

        aud_play(snd_flap);
        break;
      }
    }
  }

  // 4. Update Rudal & Picu Ledakan Flak di Titik Target
  for (int i = 0; i < DEF_MAX_MISSILES; i++) {
    if (!def_missiles[i].active) continue;

    def_missiles[i].x += def_missiles[i].vx;
    def_missiles[i].y += def_missiles[i].vy;

    // Cek apakah sudah sampai target ketinggian
    if (def_missiles[i].y <= def_missiles[i].ty) {
      def_missiles[i].active = false;

      // Buat ledakan lingkaran di posisi target
      for (int b = 0; b < DEF_MAX_BLASTS; b++) {
        if (!def_blasts[b].active) {
          def_blasts[b].active = true;
          def_blasts[b].x      = def_missiles[i].tx;
          def_blasts[b].y      = def_missiles[i].ty;
          def_blasts[b].r      = 2;
          def_blasts[b].tmr    = 0;
          aud_play(snd_drop);
          break;
        }
      }
    }
  }

  // 5. Update Ledakan Flak & Deteksi Hancurnya Meteor
  for (int b = 0; b < DEF_MAX_BLASTS; b++) {
    if (!def_blasts[b].active) continue;

    def_blasts[b].tmr++;
    if (def_blasts[b].tmr < 6) {
      def_blasts[b].r = 2 + def_blasts[b].tmr;
    } else if (def_blasts[b].tmr < 13) {
      def_blasts[b].r = 9;
    } else if (def_blasts[b].tmr < 18) {
      def_blasts[b].r = max(1, (int)(9 - (def_blasts[b].tmr - 13) * 2));
    } else {
      def_blasts[b].active = false;
      continue;
    }

    // Cek tabrakan ledakan terhadap meteor
    for (int m = 0; m < DEF_MAX_METEORS; m++) {
      if (!def_meteors[m].active) continue;

      float dx = def_meteors[m].x - def_blasts[b].x;
      float dy = def_meteors[m].y - def_blasts[b].y;
      float dist_sq = dx * dx + dy * dy;
      float hit_r = (float)def_blasts[b].r + 3.5f;

      if (dist_sq <= hit_r * hit_r) {
        // Meteor hancur meledak!
        def_meteors[m].active = false;
        score += 10;
        save_highscore(13, score);
        aud_play(snd_score);
      }
    }
  }

  // 6. Spawn Meteor Baru Berkala (jeda santai di awal, makin cepat bertahap)
  def_spawn_tmr++;
  int spawn_delay = max(38, 65 - min((int)(def_wave - 1), 5) * 5);
  if (def_spawn_tmr >= spawn_delay) {
    def_spawn_tmr = 0;
    defender_spawn_meteor();
  }

  // 7. Update Meteor & Cek Benturan dengan Markas
  for (int m = 0; m < DEF_MAX_METEORS; m++) {
    if (!def_meteors[m].active) continue;

    def_meteors[m].x += def_meteors[m].vx;
    def_meteors[m].y += def_meteors[m].vy;

    // Meteor menyentuh tanah / markas
    if (def_meteors[m].y >= 55.0f) {
      def_meteors[m].active = false;
      int8_t b = def_meteors[m].base;

      if (b >= 0 && b < 3 && def_base[b]) {
        def_base[b] = false; // Markas hancur!
        aud_play(snd_dead);

        // Cek apakah semua markas hancur
        if (!def_base[0] && !def_base[1] && !def_base[2]) {
          save_highscore(13, score);
          go_timer = 0;
          sys_st   = ST_GAME_OVER;
          return;
        }
      }
    }
  }

  // 8. Cek Apakah Gelombang (Wave) Selesai
  bool active_threat = (def_m_left > 0);
  for (int m = 0; m < DEF_MAX_METEORS; m++) {
    if (def_meteors[m].active) { active_threat = true; break; }
  }
  for (int i = 0; i < DEF_MAX_MISSILES; i++) {
    if (def_missiles[i].active) { active_threat = true; break; }
  }

  if (!active_threat) {
    // Wave Cleared!
    int alive_count = 0;
    for (int b = 0; b < 3; b++) {
      if (def_base[b]) alive_count++;
    }
    score += alive_count * 20;
    save_highscore(13, score);

    // Bangun kembali 1 markas jika ada yang rusak
    for (int b = 0; b < 3; b++) {
      if (!def_base[b]) { def_base[b] = true; break; }
    }

    def_wave++;
    def_m_left = 4 + min((int)def_wave, 8) * 2;
    aud_play(snd_perfect);
  }

  // ── Render Layar ──
  oled.clearDisplay();

  // 1. Garis Permukaan Tanah
  oled.drawFastHLine(0, 58, 128, SSD1306_WHITE);

  // 2. Gambar 3 Markas Pertahanan
  // Markas Kiri (x=20)
  if (def_base[0]) {
    oled.drawCircle(20, 56, 4, SSD1306_WHITE);
    oled.drawFastVLine(20, 50, 3, SSD1306_WHITE);
  } else {
    oled.drawFastHLine(17, 57, 7, SSD1306_WHITE);
  }

  // Markas Tengah / HQ Mochi Silo (x=64)
  if (def_base[1]) {
    oled.fillRoundRect(60, 53, 9, 6, 1, SSD1306_WHITE);
    oled.drawPixel(64, 51, SSD1306_WHITE);
  } else {
    oled.drawFastHLine(61, 57, 7, SSD1306_WHITE);
  }

  // Markas Kanan (x=108)
  if (def_base[2]) {
    oled.drawCircle(108, 56, 4, SSD1306_WHITE);
    oled.drawFastVLine(108, 50, 3, SSD1306_WHITE);
  } else {
    oled.drawFastHLine(105, 57, 7, SSD1306_WHITE);
  }

  // 3. Gambar Jejak Meteor Jatuh
  for (int m = 0; m < DEF_MAX_METEORS; m++) {
    if (!def_meteors[m].active) continue;
    int mx = (int)def_meteors[m].x;
    int my = (int)def_meteors[m].y;
    int tx = mx - (int)(def_meteors[m].vx * 6.0f);
    int ty = my - (int)(def_meteors[m].vy * 6.0f);
    oled.drawLine(tx, ty, mx, my, SSD1306_WHITE);
    oled.fillCircle(mx, my, 1, SSD1306_WHITE);
  }

  // 4. Gambar Rudal Pencegat yang Sedang Meluncur
  for (int i = 0; i < DEF_MAX_MISSILES; i++) {
    if (!def_missiles[i].active) continue;
    int px = (int)def_missiles[i].x;
    int py = (int)def_missiles[i].y;
    oled.drawLine(px, py, px - (int)(def_missiles[i].vx * 2.0f), py - (int)(def_missiles[i].vy * 2.0f), SSD1306_WHITE);
    oled.drawPixel(px, py, SSD1306_WHITE);
  }

  // 5. Gambar Ledakan Flak di Langit
  for (int b = 0; b < DEF_MAX_BLASTS; b++) {
    if (!def_blasts[b].active) continue;
    int bx = (int)def_blasts[b].x;
    int by = (int)def_blasts[b].y;
    int r  = def_blasts[b].r;
    oled.drawCircle(bx, by, r, SSD1306_WHITE);
    if (r > 3) {
      oled.drawPixel(bx - 2, by, SSD1306_WHITE);
      oled.drawPixel(bx + 2, by, SSD1306_WHITE);
      oled.drawPixel(bx, by - 2, SSD1306_WHITE);
      oled.drawPixel(bx, by + 2, SSD1306_WHITE);
    }
  }

  // 6. Gambar Bidikan Silang (Reticle)
  int rx = (int)def_reticle_x;
  int ry = (int)def_reticle_y;
  oled.drawFastHLine(rx - 3, ry, 7, SSD1306_WHITE);
  oled.drawFastVLine(rx, ry - 3, 7, SSD1306_WHITE);

  // 7. HUD Atas: Skor, Wave, Status Markas
  d_score_hud(score);

  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  oled.setCursor(48, 0);
  oled.print(F("W:"));
  oled.print(def_wave);

  // Indikator 3 Markas di Pojok Kanan Atas
  for (int b = 0; b < 3; b++) {
    if (def_base[b]) {
      oled.fillCircle(114 + b * 5, 3, 1, SSD1306_WHITE);
    } else {
      oled.drawPixel(114 + b * 5, 3, SSD1306_WHITE);
    }
  }

  // 8. Petunjuk Kontrol Bawah
  d_hint("T:Rudal", "2x:Setir");

  oled.display();
}

// ═══════════════════════════════════════════════════════════════════
//  GAME 14: MOCHI RIVER (RIVER RAID CANYON JET)
// ═══════════════════════════════════════════════════════════════════
struct RivEnemy {
  bool   active;
  int8_t type;
  float  x;
  float  y;
  float  vx;
};

struct RivBullet {
  bool  active;
  float x;
  float y;
};

#define RIV_MAX_ENEMIES 4
#define RIV_MAX_BULLETS 2

static float      riv_jet_x      = 64.0f;
static float      riv_jet_vx     = 1.15f;
static float      riv_fuel       = 100.0f;
static float      riv_scroll_y   = 0.0f;
static int16_t    riv_dist       = 0;
static float      riv_bridge_y   = -100.0f;
static bool       riv_bridge_act = false;
static uint8_t    riv_section    = 1;
static RivEnemy   riv_enemies[RIV_MAX_ENEMIES];
static RivBullet  riv_bullets[RIV_MAX_BULLETS];

int riv_get_left_bank(int y) {
  float wave = sin((riv_scroll_y + (float)y) * 0.045f) * 11.0f;
  return 18 + (int)wave;
}

int riv_get_right_bank(int y) {
  float wave = sin((riv_scroll_y + (float)y) * 0.045f) * 11.0f;
  return 110 + (int)wave;
}

void river_spawn_enemy(int i, float spawn_y) {
  riv_enemies[i].active = true;
  riv_enemies[i].y      = spawn_y;

  int r = random(0, 10);
  if (r < 4)      riv_enemies[i].type = 0;
  else if (r < 7) riv_enemies[i].type = 1;
  else            riv_enemies[i].type = 2;

  int lb = riv_get_left_bank((int)spawn_y);
  int rb = riv_get_right_bank((int)spawn_y);
  riv_enemies[i].x  = (float)random(lb + 12, rb - 12);
  riv_enemies[i].vx = (riv_enemies[i].type == 2 ? 0.0f : (random(0, 2) == 0 ? 0.65f : -0.65f));
}

void river_init() {
  score          = 0;
  riv_section    = 1;
  riv_dist       = 0;
  riv_scroll_y   = 0.0f;
  riv_jet_x      = 64.0f;
  riv_jet_vx     = 1.15f;
  riv_fuel       = 100.0f;
  riv_bridge_act = false;
  riv_bridge_y   = -100.0f;

  for (int i = 0; i < RIV_MAX_BULLETS; i++) {
    riv_bullets[i].active = false;
  }
  for (int i = 0; i < RIV_MAX_ENEMIES; i++) {
    river_spawn_enemy(i, (float)random(-50, -5 - i * 18));
  }
}

void river_update() {
  // Hold: Keluar ke Menu Arcade
  if (ev_long) {
    aud_play(snd_back);
    sys_st = ST_MAIN_MENU;
    return;
  }

  // 1. Gulir Sungai & Konsumsi Bahan Bakar
  float spd = 1.0f + min((int)riv_section, 5) * 0.08f;
  riv_scroll_y += spd;
  riv_dist     += (int)spd;
  riv_fuel     -= 0.075f;

  if (riv_fuel <= 0.0f) {
    save_highscore(14, score);
    aud_play(snd_dead);
    go_timer = 0;
    sys_st   = ST_GAME_OVER;
    return;
  }

  if (riv_dist % 24 == 0) {
    score++;
    save_highscore(14, score);
  }

  // 2. Munculkan Jembatan Penyeberangan Sungai Berkala
  if (!riv_bridge_act && (riv_dist % 320 >= 310)) {
    riv_bridge_act = true;
    riv_bridge_y   = -10.0f;
  }

  if (riv_bridge_act) {
    riv_bridge_y += spd;
    if (riv_bridge_y > 66.0f) {
      riv_bridge_act = false;
    }
  }

  // 3. Kontrol Pesawat Jet Mochi
  riv_jet_x += riv_jet_vx;

  // Instant Tap (0ms): TEMBAKKAN MISIL KE DEPAN
  if (ev_press) {
    for (int i = 0; i < RIV_MAX_BULLETS; i++) {
      if (!riv_bullets[i].active) {
        riv_bullets[i].active = true;
        riv_bullets[i].x      = riv_jet_x;
        riv_bullets[i].y      = 47.0f;
        aud_play(snd_flap);
        break;
      }
    }
  }

  // Double Tap: BALIK ARAH BELOK JET KIRI/KANAN
  if (ev_double) {
    riv_jet_vx = -riv_jet_vx;
    aud_play(snd_select);
  }

  // Cek tabrakan jet dengan tebing pinggir sungai (Riverbank)
  int cur_lb = riv_get_left_bank(52);
  int cur_rb = riv_get_right_bank(52);
  if (riv_jet_x - 3.5f <= (float)cur_lb || riv_jet_x + 3.5f >= (float)cur_rb) {
    save_highscore(14, score);
    aud_play(snd_dead);
    go_timer = 0;
    sys_st   = ST_GAME_OVER;
    return;
  }

  // Cek tabrakan jet dengan jembatan melintang
  if (riv_bridge_act) {
    float dy = 52.0f - riv_bridge_y;
    float abs_dy = (dy < 0 ? -dy : dy);
    if (abs_dy < 4.0f) {
      save_highscore(14, score);
      aud_play(snd_dead);
      go_timer = 0;
      sys_st   = ST_GAME_OVER;
      return;
    }
  }

  // 4. Update Peluru Misil
  for (int i = 0; i < RIV_MAX_BULLETS; i++) {
    if (!riv_bullets[i].active) continue;
    riv_bullets[i].y -= 4.3f;
    if (riv_bullets[i].y < -4.0f) {
      riv_bullets[i].active = false;
      continue;
    }

    if (riv_bridge_act) {
      float dy = riv_bullets[i].y - riv_bridge_y;
      float abs_dy = (dy < 0 ? -dy : dy);
      if (abs_dy < 4.0f) {
        riv_bridge_act        = false;
        riv_bullets[i].active = false;
        score += 50;
        riv_section++;
        save_highscore(14, score);
        aud_play(snd_perfect);
        continue;
      }
    }

    for (int e = 0; e < RIV_MAX_ENEMIES; e++) {
      if (!riv_enemies[e].active) continue;
      float dx = riv_bullets[i].x - riv_enemies[e].x;
      float dy = riv_bullets[i].y - riv_enemies[e].y;
      float abs_dx = (dx < 0 ? -dx : dx);
      float abs_dy = (dy < 0 ? -dy : dy);

      if (abs_dx < 6.0f && abs_dy < 5.0f) {
        riv_bullets[i].active = false;
        riv_enemies[e].active = false;
        score += (riv_enemies[e].type == 2 ? 20 : (riv_enemies[e].type == 1 ? 15 : 10));
        save_highscore(14, score);
        aud_play(snd_score);
        break;
      }
    }
  }

  // 5. Update Musuh & Depo Bahan Bakar
  for (int i = 0; i < RIV_MAX_ENEMIES; i++) {
    if (!riv_enemies[i].active) {
      river_spawn_enemy(i, (float)random(-30, -5));
      continue;
    }

    riv_enemies[i].y += spd;
    riv_enemies[i].x += riv_enemies[i].vx;

    int elb = riv_get_left_bank((int)riv_enemies[i].y);
    int erb = riv_get_right_bank((int)riv_enemies[i].y);
    if (riv_enemies[i].x <= (float)(elb + 5)) {
      riv_enemies[i].x  = (float)(elb + 5);
      riv_enemies[i].vx = -riv_enemies[i].vx;
    } else if (riv_enemies[i].x >= (float)(erb - 5)) {
      riv_enemies[i].x  = (float)(erb - 5);
      riv_enemies[i].vx = -riv_enemies[i].vx;
    }

    float dx = riv_jet_x - riv_enemies[i].x;
    float dy = 52.0f - riv_enemies[i].y;
    float abs_dx = (dx < 0 ? -dx : dx);
    float abs_dy = (dy < 0 ? -dy : dy);

    if (abs_dx < 6.0f && abs_dy < 5.0f) {
      if (riv_enemies[i].type == 2) {
        riv_fuel = min(100.0f, (float)(riv_fuel + 35.0f));
        riv_enemies[i].active = false;
        aud_play(snd_score);
      } else {
        save_highscore(14, score);
        aud_play(snd_dead);
        go_timer = 0;
        sys_st   = ST_GAME_OVER;
        return;
      }
    }

    if (riv_enemies[i].y > 68.0f) {
      river_spawn_enemy(i, (float)random(-30, -5));
    }
  }

  // ── Render Layar ──
  oled.clearDisplay();

  // 1. Gambar Kontur Tebing Sungai
  for (int y = 0; y < 64; y += 4) {
    int lb1 = riv_get_left_bank(y);
    int lb2 = riv_get_left_bank(y + 4);
    oled.drawLine(lb1, y, lb2, y + 4, SSD1306_WHITE);

    int rb1 = riv_get_right_bank(y);
    int rb2 = riv_get_right_bank(y + 4);
    oled.drawLine(rb1, y, rb2, y + 4, SSD1306_WHITE);
  }

  for (int y = (int)(riv_scroll_y) % 8; y < 64; y += 8) {
    int lb = riv_get_left_bank(y);
    int rb = riv_get_right_bank(y);
    if (lb > 0) oled.drawFastHLine(0, y, lb, SSD1306_WHITE);
    if (rb < 128) oled.drawFastHLine(rb, y, 128 - rb, SSD1306_WHITE);
  }

  // 2. Gambar Jembatan Penyeberangan
  if (riv_bridge_act) {
    int by = (int)riv_bridge_y;
    int bl = riv_get_left_bank(by);
    int br = riv_get_right_bank(by);
    oled.fillRect(bl, by - 2, br - bl, 5, SSD1306_WHITE);
    oled.drawFastHLine(bl, by, br - bl, SSD1306_BLACK);
  }

  // 3. Gambar Musuh & Depo Bahan Bakar
  for (int i = 0; i < RIV_MAX_ENEMIES; i++) {
    if (!riv_enemies[i].active) continue;
    int ex = (int)riv_enemies[i].x;
    int ey = (int)riv_enemies[i].y;
    if (ey < -4 || ey > 64) continue;

    if (riv_enemies[i].type == 0) {
      oled.fillRoundRect(ex - 4, ey - 2, 9, 4, 1, SSD1306_WHITE);
      oled.drawPixel(ex, ey - 3, SSD1306_WHITE);
    } else if (riv_enemies[i].type == 1) {
      oled.fillCircle(ex, ey, 2, SSD1306_WHITE);
      oled.drawFastHLine(ex - 4, ey - 3, 9, SSD1306_WHITE);
      oled.drawFastHLine(ex - 3, ey + 3, 7, SSD1306_WHITE);
    } else if (riv_enemies[i].type == 2) {
      oled.drawRect(ex - 5, ey - 3, 11, 7, SSD1306_WHITE);
      oled.setCursor(ex - 3, ey - 2);
      oled.setTextSize(1);
      oled.setTextColor(SSD1306_WHITE);
      oled.print(F("F"));
    }
  }

  // 4. Gambar Peluru Misil
  for (int i = 0; i < RIV_MAX_BULLETS; i++) {
    if (riv_bullets[i].active) {
      int bx = (int)riv_bullets[i].x;
      int by = (int)riv_bullets[i].y;
      oled.drawFastVLine(bx, by, 3, SSD1306_WHITE);
    }
  }

  // 5. Gambar Pesawat Jet Mochi
  int jx = (int)riv_jet_x;
  oled.drawPixel(jx, 48, SSD1306_WHITE);
  oled.fillCircle(jx, 51, 2, SSD1306_WHITE);
  oled.drawLine(jx - 5, 54, jx + 5, 54, SSD1306_WHITE);
  oled.drawFastVLine(jx, 53, 3, SSD1306_WHITE);

  // 6. HUD Atas: Skor, Bahan Bakar, Tahap (Section)
  d_score_hud(score);

  oled.setTextSize(1);
  oled.setTextColor(SSD1306_WHITE);
  oled.setCursor(44, 0);
  oled.print(F("F:"));
  int fw = (int)(riv_fuel * 0.22f);
  oled.drawRect(56, 1, 24, 6, SSD1306_WHITE);
  if (fw > 0) {
    oled.fillRect(57, 2, max(0, min((int)fw, 22)), 4, SSD1306_WHITE);
  }

  oled.setCursor(88, 0);
  oled.print(F("S:"));
  oled.print(riv_section);

  // 7. Petunjuk Kontrol Bawah
  d_hint("T:Tembak", "2x:Setir");

  oled.display();
}

// ═══════════════════════════════════════════════════════════════════
//  10. GAME DISPATCHER
// ═══════════════════════════════════════════════════════════════════
void game_init(int g) {
  switch (g) {
    case 0: flappy_init();   break;
    case 1: dino_init();     break;
    case 2: avoider_init();  break;
    case 3: stack_init();    break;
    case 4: catcher_init();  break;
    case 5: space_init();    break;
    case 6: jump_init();     break;
    case 7: breakout_init(); break;
    case 8: snake_init();    break;
    case 9: crossy_init();   break;
    case 10: lander_init();  break;
    case 11: downwell_init();break;
    case 12: miner_init();   break;
    case 13: defender_init();break;
    case 14: river_init();   break;
  }
}

void game_update(int g) {
  switch (g) {
    case 0: flappy_update();   break;
    case 1: dino_update();     break;
    case 2: avoider_update();  break;
    case 3: stack_update();    break;
    case 4: catcher_update();  break;
    case 5: space_update();    break;
    case 6: jump_update();     break;
    case 7: breakout_update(); break;
    case 8: snake_update();    break;
    case 9: crossy_update();   break;
    case 10: lander_update();  break;
    case 11: downwell_update();break;
    case 12: miner_update();   break;
    case 13: defender_update();break;
    case 14: river_update();   break;
  }
}

// ═══════════════════════════════════════════════════════════════════
//  11. SETUP
// ═══════════════════════════════════════════════════════════════════
void setup() {
  Serial.begin(115200);

  pinMode(PIN_TOUCH,  INPUT);
  pinMode(PIN_BUZZER, OUTPUT);
  randomSeed(esp_random());

  // Setup I2C untuk ESP32-C3
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(400000);

  if (!oled.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDR)) {
    Serial.println(F("[ERROR] OLED tidak terdeteksi! Periksa jalur SDA/SCL."));
    for (;;);
  }
  oled.setTextWrap(false);
  oled.cp437(true);

  load_highscores();

  // Langsung masuk ke animasi mata Mochi Xero
  sys_st = ST_ANIMATION;
  eye_init();
}

// ═══════════════════════════════════════════════════════════════════
//  12. MAIN LOOP (LOCKED 50 FPS FIXED TICK RATE)
// ═══════════════════════════════════════════════════════════════════
void loop() {
  touch_update();
  aud_update();

  static uint32_t last_tick = 0;
  uint32_t now = millis();

  // Tick tetap 20ms (50 FPS bebas stutter)
  if (now - last_tick >= 20) {
    last_tick = now;
    g_frame++;

    switch (sys_st) {
      case ST_ANIMATION:  update_animation();   break;
      case ST_MAIN_MENU:  update_main_menu();   break;
      case ST_GAME_INTRO: update_game_intro();  break;
      case ST_GAME_PLAY:  game_update(cur_game);break;
      case ST_GAME_OVER:  update_game_over();   break;
    }

    // Reset sinyal event sekali pakai setelah diproses oleh frame
    ev_press  = false;
    ev_single = false;
    ev_double = false;
    ev_long   = false;
  }
}
