// BirdLU on the Waveshare ESP32-S3-Touch-ePaper-1.54: the board sings messages with its own synthesizer.
// At power-on it builds the 36 sounds and the two calls from their numbers (voice_data.h), then waits, silent.
//
// From a phone (step 1, 20 Nov): the board makes its own Wi-Fi, "BirdLU-xxxx" (the last digits of its chip's
// address) with a password of its own, kept in its memory. The screen has three faces, a tap moves to the next
// (Gab's choice): the bird; a QR code that opens the Listen page (the website: the microphone needs https, which
// the board cannot serve); a QR code that joins the board's Wi-Fi, where the phone opens the Send page (captive
// portal). A message sent is sung at once, in order, and kept for ever in the board's memory (history.cpp); then,
// like a forest (Gab, 20 Nov), every 5 to 15 minutes the board sings one message of the history at random.
// On the board (step 2, Gab's choices): the side button BOOT steps the volume, loud, medium, quiet, silent (kept after
// power-off), with the closing call at the new level and a sign on the bird face; holding the screen for a second
// sings the last message again; a short tap still changes the face.
// Over USB (115200), one line at a time (device/say.py; opening the port can restart the board):
//   a sentence | /dump <sentence> (sound sent back: DUMP <n>, n mono int16 at 44.1 kHz, END) |
//   /punct 0|1 | /frames 0|1 | /vol 0-100 | /info | /forest (sing a random one now) | /history
// Wiring: the brain's note knowledge/hardware/waveshare-esp32-s3-epaper-1.54.md. From Waveshare's examples: the codec
// code (lcd_init.c and audio_codec_ctrl_spi.c left out: unused, and they do not build with esp32 core 4.0.0) and
// the e-paper driver.
#include <Preferences.h>
#include "esp_mac.h"
#include "synth.h"
#include "screen.h"
#include "net.h"
#include "history.h"
#include <sys/time.h>
#include "src/codec_board/codec_board.h"
#include "src/codec_board/codec_init.h"
#include "src/esp_codec_dev/include/esp_codec_dev.h"
#include "driver/i2c_master.h"

#define AUDIO_PWR_PIN 42   // low = audio powered
#define TP_RST_PIN 7       // FT6336 touch: reset; on the I2C bus at 0x38
#define VBAT_HOLD_PIN 17   // high = stay on when on battery
#define PWR_BUTTON_PIN 18  // low = pressed
#define LED_G_PIN 3        // green LED, low = on; the red one is the charger's own
#define BOOT_BUTTON_PIN 0  // the side button BOOT, low = pressed
#define BAT_ADC_PIN 4      // battery voltage through a 200k/200k divider (Waveshare's 01_ADC_Test: x 2)
#define CHUNK 512          // stereo frames per write
// the Meshtastic node (Seeed XIAO nRF52840 + Wio-SX1262, "Aphrodite"), serial module in TEXTMSG mode: its D6 (TX) is
// wired to the 2x6 header's GP2, grounds joined. Each text it receives comes out as "SHORT: text" at 38400 8N1.
// The board only listens: nothing is wired back, so nothing can reach the mesh from here.
#define MESH_RX_PIN 2
#define MESH_BAUD 38400

static Voice voice;
static bool voiceReady = false;
static esp_codec_dev_handle_t playback = NULL;
static i2c_master_dev_handle_t touch = NULL;
static QueueHandle_t messages;
static bool punct = true, frames = true;
static int vol = 100;      // the codec maps 0-100 to -50..0 dB: 60 was -20 dB, far too quiet (Gab, 20 Nov)
// the volume steps: 0 dB, -7.5 dB, -15 dB, and silent (nothing is sung, the forest stays quiet)
static const int STEPS[] = {100, 85, 70, 0};
static const char* STEP_NAMES[] = {"loud", "medium", "quiet", "silent"};
static int volStep = 0;
static uint32_t stepShownUntil = 0;
static String lastText;                          // what to sing again on a long press
static int batteryBars = -1;                     // 0-4 quarters, shown in the bird face's top-right corner
static int batteryPct = -1;

// the battery: a lithium cell's voltage to percent (4.2 V full, 3.3 V empty; on USB it reads full)
static int readBattery() {
  uint32_t mv = 0;
  for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(BAT_ADC_PIN);
  float v = mv / 16.f * 2 / 1000.f;
  static const float V[] = {3.30f, 3.40f, 3.50f, 3.60f, 3.70f, 3.80f, 3.90f, 4.00f, 4.10f, 4.20f};
  static const float P[] = {0, 3, 7, 15, 32, 50, 65, 78, 90, 100};
  if (v <= V[0]) return 0;
  for (int i = 1; i < 10; i++)
    if (v <= V[i]) return (int)(P[i - 1] + (P[i] - P[i - 1]) * (v - V[i - 1]) / (V[i] - V[i - 1]));
  return 100;
}
static uint32_t buildMs = 0;
static char ssid[16], password[12], qrText[64];
// the Listen page. For now the laptop's test server (lab/serve_https.py, home Wi-Fi only); once the Listen page is
// on GitHub Pages: "https://msieur-gab.github.io/BirdLU/listen-bird.html?voice=v9"
static const char* LISTEN_URL = "https://192.168.86.51:8443/listen-bird.html?voice=v9";
static char sendCaption[32];
static int face = 0;                            // 0 the bird, 1 listen, 2 send

static void showFace() {
  if (face == 0) screenBird(-1, batteryBars);
  else if (face == 1) screenQr(LISTEN_URL, "scan to listen");
  else screenQr(qrText, sendCaption);
}

// the forest: after each song, the next random one comes 5 to 15 minutes later
static const uint32_t FOREST_MIN_MS = 5 * 60 * 1000, FOREST_MAX_MS = 15 * 60 * 1000;
static volatile bool singing = false;
static volatile uint32_t nextForestAt = 0;
static int lastForest = -1;
static uint32_t forestDelay() { return FOREST_MIN_MS + esp_random() % (FOREST_MAX_MS - FOREST_MIN_MS + 1); }

// ---------- sound ----------

static void play(const Sound& s) {
  static int16_t pcm[CHUNK * 2];
  for (int i = 0; i < s.n; i += CHUNK) {
    int m = s.n - i < CHUNK ? s.n - i : CHUNK;
    for (int j = 0; j < m; j++) {
      float v = s.x[i + j] * 32767.f;
      int16_t q = v > 32767.f ? 32767 : v < -32768.f ? -32768 : (int16_t)lrintf(v);
      pcm[2 * j] = q;
      pcm[2 * j + 1] = q;
    }
    esp_codec_dev_write(playback, pcm, m * 4);
  }
  memset(pcm, 0, sizeof pcm);                     // a little silence so the amplifier ends cleanly
  for (int k = 0; k < 8; k++) esp_codec_dev_write(playback, pcm, CHUNK * 4);
}

static void dump(const Sound& s) {
  static int16_t pcm[CHUNK];
  Serial.printf("DUMP %d\n", s.n);
  for (int i = 0; i < s.n; i += CHUNK) {
    int m = s.n - i < CHUNK ? s.n - i : CHUNK;
    for (int j = 0; j < m; j++) {
      float v = s.x[i + j] * 32767.f;
      pcm[j] = v > 32767.f ? 32767 : v < -32768.f ? -32768 : (int16_t)lrintf(v);
    }
    Serial.write((const uint8_t*)pcm, m * 2);
  }
  Serial.flush();
  Serial.println("END");
}

static void sing(const char* text, bool toLaptop) {
  if (!toLaptop && volStep == 3) { Serial.printf("silent: not sung: %s\n", text); return; }
  char* sung = (char*)bird_alloc(2048);
  uint32_t t0 = millis();
  Sound s = singText(voice, text, punct, frames, sung, 2048);
  Serial.printf("SUNG %s\t%.2f s, made in %u ms\n", sung, (double)s.n / SR, (unsigned)(millis() - t0));
  if (toLaptop) dump(s); else play(s);
  bird_free(s.x);
  bird_free(sung);
  Serial.println("done");
}

// messages from the phone (or USB) wait here and are sung one after the other
static void singer(void*) {
  char* text;
  for (;;)
    if (xQueueReceive(messages, &text, portMAX_DELAY) == pdTRUE) {
      singing = true;
      if (text[0] == '\x01') play(voice.close);    // the volume step's call
      else sing(text, false);
      free(text);
      nextForestAt = millis() + forestDelay();
      singing = false;
    }
}

static bool queueMessage(const char* text) {
  char* t = strdup(text);
  if (t && xQueueSend(messages, &t, 0) == pdTRUE) return true;
  free(t);
  return false;
}

static void onSay(const String& text, uint32_t when, String& reply) {
  if (when > 1700000000 && time(nullptr) < 1700000000) {      // the board learns the time from the first phone
    struct timeval tv = {(time_t)when, 0};
    settimeofday(&tv, nullptr);
  }
  if (!historyAdd(text, time(nullptr) > 1700000000 ? (uint32_t)time(nullptr) : when))
    Serial.println("history: memory full, message not kept");
  if (!queueMessage(text.c_str())) { reply = "The bird is busy: try again in a moment."; return; }
  int waiting = uxQueueMessagesWaiting(messages);
  reply = !voiceReady ? "Sent. The bird is waking up and will sing it in a few seconds."
        : waiting > 1 ? "Sent. The bird will sing it after " + String(waiting - 1) + " other message" + (waiting > 2 ? "s." : ".")
        : "Sent. The bird is singing it.";
  if (volStep == 3) reply = "Kept. The bird is silent now: its side button wakes it.";
  reply += " It joins the " + String(historyCount()) + " messages the bird keeps.";
  lastText = text;
  Serial.printf("from the phone: %s\n", text.c_str());
}

// a message from the mesh: kept and sung like one from a phone
static void onMesh(const String& line) {
  int sep = line.indexOf(": ");
  if (sep < 1 || sep > 12) return;                     // not "SHORT: text": noise on the wire, ignored
  String from = line.substring(0, sep), text = line.substring(sep + 2);
  text.trim();
  if (!text.length()) return;
  if (!historyAdd(text, time(nullptr) > 1700000000 ? (uint32_t)time(nullptr) : 0))
    Serial.println("history: memory full, message not kept");
  if (!queueMessage(text.c_str())) { Serial.println("mesh: the bird is busy, message kept but not sung"); return; }
  lastText = text;
  Serial.printf("from the mesh (%s): %s\n", from.c_str(), text.c_str());
}

static void meshLoop() {
  static char buf[256];
  static int n = 0;
  while (Serial1.available()) {
    int c = Serial1.read();
    if (c == '\n' || c == '\r') {
      if (n) { buf[n] = 0; onMesh(String(buf)); n = 0; }
    } else if (c >= 0x20) {                          // printable, UTF-8 included
      if (n < (int)sizeof(buf) - 1) buf[n++] = (char)c;
    }
  }
}

// ---------- volume, replay ----------

static void applyVolume() {
  vol = STEPS[volStep];
  esp_codec_dev_set_out_mute(playback, volStep == 3);
  esp_codec_dev_set_out_vol(playback, vol ? vol : 1);
}

static void nextVolume() {
  volStep = (volStep + 1) % 4;
  applyVolume();
  Preferences p;
  p.begin("birdlu", false);
  p.putUChar("vol_step", volStep);
  p.end();
  Serial.printf("volume: %s\n", STEP_NAMES[volStep]);
  if (volStep != 3 && voiceReady && !singing) queueMessage("\x01");   // hear the new level
  face = 0;
  screenBird(3 - volStep, batteryBars);        // 3 bars loud ... 0 silent
  stepShownUntil = millis() + 3000;
}

static void replay() {
  String text = lastText;
  if (!text.length() && historyCount()) text = historyAt(esp_random() % historyCount());
  if (!text.length()) return;
  Serial.printf("replay: %s\n", text.c_str());
  queueMessage(text.c_str());
}

// ---------- touch, power, identity ----------

static bool touched() {
  if (!touch) return false;
  uint8_t reg = 0x02, n = 0;
  if (i2c_master_transmit_receive(touch, &reg, 1, &n, 1, 50) != ESP_OK) return false;
  return (n & 0x0F) > 0;
}

// On battery the board stays on only while the program holds GPIO 17 high (Waveshare's 07_BATT_PWR_Test): the PWR
// button starts it, the program keeps it on. A long press on PWR (once released after power-on) switches it off.
static bool pwrArmed = false;
static uint32_t pwrDown = 0;
static void powerButton() {
  bool pressed = digitalRead(PWR_BUTTON_PIN) == LOW;
  if (!pressed) { pwrArmed = true; pwrDown = 0; return; }
  if (!pwrArmed) return;                        // still the press that switched it on
  if (!pwrDown) pwrDown = millis();
  if (millis() - pwrDown > 1500) {
    Serial.println("power off");
    digitalWrite(LED_G_PIN, HIGH);
    delay(100);
    digitalWrite(VBAT_HOLD_PIN, LOW);           // on USB power the board keeps running
    pwrArmed = false;
  }
}

// the board's name and Wi-Fi password: made once, kept in its memory
static void identity() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);          // ac:27:6e:d3:73:48 -> BirdLU-7348
  snprintf(ssid, sizeof ssid, "BirdLU-%02X%02X", mac[4], mac[5]);
  Preferences p;
  p.begin("birdlu", false);
  String pw = p.getString("wifi_pw", "");
  if (pw.length() != 10) {
    const char* A = "abcdefghjkmnpqrstuvwxyz23456789";   // no 0/o, 1/l/i
    pw = "";
    for (int i = 0; i < 10; i++) pw += A[esp_random() % strlen(A)];
    p.putString("wifi_pw", pw);
  }
  p.end();
  strlcpy(password, pw.c_str(), sizeof password);
  snprintf(qrText, sizeof qrText, "WIFI:T:WPA;S:%s;P:%s;;", ssid, password);
  snprintf(sendCaption, sizeof sendCaption, "scan to send");
}

static void info() {
  int n = 0;
  for (int c = 0; c < 128; c++) n += voice.letter[c].n > 0;
  Serial.printf("BirdLU board %s: %d sounds and two calls built in %u ms; punctuation %d, calls %d, volume %d; free PSRAM %u KB; battery %d%%; "
                "%d messages kept, %u KB free for more; next forest song in %d s\n",
                ssid, n, (unsigned)buildMs, punct, frames, vol, (unsigned)(ESP.getFreePsram() / 1024), batteryPct,
                historyCount(), (unsigned)(historyFreeBytes() / 1024), (int)((int32_t)(nextForestAt - millis()) / 1000));
}

void setup() {
  pinMode(VBAT_HOLD_PIN, OUTPUT);
  digitalWrite(VBAT_HOLD_PIN, HIGH);            // first thing: keep the battery power on
  pinMode(PWR_BUTTON_PIN, INPUT_PULLUP);
  pinMode(BOOT_BUTTON_PIN, INPUT_PULLUP);
  pinMode(LED_G_PIN, OUTPUT);
  digitalWrite(LED_G_PIN, LOW);                 // green light: the board is on
  Serial.begin(115200);
  Serial.setTimeout(200);

  pinMode(AUDIO_PWR_PIN, OUTPUT);
  digitalWrite(AUDIO_PWR_PIN, LOW);
  delay(50);
  set_codec_board_type("S3_ePaper_1_54");
  codec_init_cfg_t cfg = {};
  cfg.in_mode = CODEC_I2S_MODE_STD;
  cfg.out_mode = CODEC_I2S_MODE_STD;
  init_codec(&cfg);
  playback = get_playback_handle();
  {
    Preferences p;
    p.begin("birdlu", true);
    volStep = p.getUChar("vol_step", 0) % 4;
    p.end();
  }
  applyVolume();
  esp_codec_dev_sample_info_t fs = {};
  fs.sample_rate = SR;
  fs.channel = 2;
  fs.bits_per_sample = 16;
  esp_codec_dev_open(playback, &fs);

  screenBegin();                                // also powers the touch layer
  pinMode(TP_RST_PIN, OUTPUT);
  digitalWrite(TP_RST_PIN, HIGH); delay(100);
  digitalWrite(TP_RST_PIN, LOW); delay(100);
  digitalWrite(TP_RST_PIN, HIGH); delay(100);
  i2c_device_config_t tc = {};
  tc.dev_addr_length = I2C_ADDR_BIT_LEN_7;
  tc.device_address = 0x38;
  tc.scl_speed_hz = 400000;
  i2c_master_bus_handle_t bus = (i2c_master_bus_handle_t)get_i2c_bus_handle(0);
  if (!bus || i2c_master_bus_add_device(bus, &tc, &touch) != ESP_OK) touch = NULL;
  Serial.printf("touch %s\n", touch ? "ready" : "not found");

  messages = xQueueCreate(8, sizeof(char*));
  Serial1.begin(MESH_BAUD, SERIAL_8N1, MESH_RX_PIN, -1);   // receive only
  gpio_pullup_en((gpio_num_t)MESH_RX_PIN);                // quiet line when no node is plugged
  Serial.printf("history: %s, %d messages\n", historyBegin() ? "ready" : "NOT MOUNTED", historyCount());
  identity();
  batteryPct = readBattery();
  batteryBars = (batteryPct + 12) / 25;
  showFace();
  netBegin(ssid, password, onSay);              // phones can join while the voice is being built

  uint32_t t0 = millis();
  buildVoice(voice);                            // always from the numbers: the board keeps no sound, only text
  buildMs = millis() - t0;
  voiceReady = true;
  nextForestAt = millis() + forestDelay();
  xTaskCreatePinnedToCore(singer, "singer", 16384, NULL, 2, NULL, 1);
  info();
  Serial.println("ready");
}

void loop() {
  powerButton();
  netLoop();
  meshLoop();
  // the screen: a short tap changes the face, holding it for a second sings the last message again
  static bool wasTouched = false, longDone = false;
  static uint32_t touchStart = 0;
  bool t = touched();
  if (t && !wasTouched) { touchStart = millis(); longDone = false; }
  if (t && !longDone && millis() - touchStart >= 900) { longDone = true; replay(); }
  if (!t && wasTouched && !longDone) { face = (face + 1) % 3; stepShownUntil = 0; showFace(); }
  wasTouched = t;

  // the side button BOOT: the next volume step
  static bool bootWas = false;
  static uint32_t bootChanged = 0;
  bool boot = digitalRead(BOOT_BUTTON_PIN) == LOW;
  if (boot != bootWas && millis() - bootChanged > 40) {
    bootChanged = millis();
    bootWas = boot;
    if (boot) nextVolume();
  }
  if (stepShownUntil && (int32_t)(millis() - stepShownUntil) >= 0) {   // the volume sign goes away
    stepShownUntil = 0;
    if (face == 0) showFace();
  }

  // the battery, once a minute; the screen changes only when a quarter is gained or lost
  static uint32_t batteryAt = 0;
  if (millis() - batteryAt > 60000) {
    batteryAt = millis();
    batteryPct = readBattery();
    int bars = (batteryPct + 12) / 25;
    if (bars != batteryBars) { batteryBars = bars; if (face == 0 && !stepShownUntil) showFace(); }
  }

  // the forest: a random message of the history, when nothing else is being sung
  if (voiceReady && !singing && historyCount() > 0 && uxQueueMessagesWaiting(messages) == 0 &&
      (int32_t)(millis() - nextForestAt) >= 0) {
    int i = esp_random() % historyCount();
    if (historyCount() > 1 && i == lastForest) i = (i + 1) % historyCount();
    lastForest = i;
    String text = historyAt(i);
    Serial.printf("forest: message %d of %d\n", i + 1, historyCount());
    nextForestAt = millis() + forestDelay();      // until the singer sets it again after the song
    queueMessage(text.c_str());
    lastText = text;
  }

  if (Serial.available()) {
    String line = Serial.readStringUntil('\n');
    line.trim();
    if (!line.length()) return;
    if (line.startsWith("/punct ")) { punct = line.substring(7).toInt() != 0; info(); return; }
    if (line.startsWith("/frames ")) { frames = line.substring(8).toInt() != 0; info(); return; }
    if (line.startsWith("/vol ")) { vol = constrain(line.substring(5).toInt(), 0, 100); esp_codec_dev_set_out_vol(playback, vol); info(); return; }
    if (line == "/next-volume") { nextVolume(); return; }
    if (line == "/replay") { replay(); return; }
    if (line == "/info") { info(); return; }
    if (line == "/forest") { nextForestAt = millis(); return; }
    if (line == "/history") { for (int i = 0; i < historyCount(); i++) Serial.printf("%d\t%s\n", i + 1, historyAt(i).c_str()); return; }
    if (line.startsWith("/dump ")) { sing(line.c_str() + 6, true); return; }
    queueMessage(line.c_str());
    lastText = line;
  }
  delay(10);
}
