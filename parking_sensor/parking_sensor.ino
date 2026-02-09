#include <M5Unified.h>
#include <HardwareSerial.h>
#include <Preferences.h>
#include <Adafruit_NeoPixel.h>

HardwareSerial TFM(1);
Preferences prefs;

// Core2 AWS PORT.C: Yellow=G13, White=G14
static const int TFM_RX = 13;  // ESP32 RX (connect to TFmini TX)
static const int TFM_TX = 14;  // ESP32 TX (connect to TFmini RX)

// 10x SK6812 on GPIO25
static const int LED_PIN = 25;
static const int LED_COUNT = 10;

// If LED colors are wrong, try NEO_RGB / NEO_BRG / NEO_RBG
Adafruit_NeoPixel leds(LED_COUNT, LED_PIN, NEO_GRB + NEO_KHZ800);

// Calibration values (cm)
int stop_cm = 100;
int slow_cm = 150;
int far_cm  = 1200;   // sensor max

// Beep state
uint32_t lastBeep = 0;
bool stopToneOn = false;

// Beep timeout - stop beeping after this duration
uint32_t beepStartTime = 0;
const uint32_t BEEP_DURATION = 2000;  // 2 seconds of beeping
bool beepTimedOut = false;
int lastBeepDist = 0;  // Track distance to restart beeping if it changes significantly

// Non-blocking timing
uint32_t lastUpdate = 0;
const uint32_t UPDATE_INTERVAL = 50;  // ms between display updates

// Track previous display values to avoid unnecessary redraws
static int prev_dist = -1;
static int prev_strength = -1;
static const char* prev_state = nullptr;
static int prev_stop_cm = -1;
static int prev_slow_cm = -1;
static bool firstDraw = true;  // Flag to clear splash screen on first draw

// LCD colors (RGB565)
uint16_t LCD_RED, LCD_GREEN, LCD_AMBER, LCD_GREY, LCD_WHITE, LCD_BLACK;

bool readTFMini(int &dist_cm, int &strength, float &temp_c) {
  static uint8_t buf[9];

  while (TFM.available() >= 9) {
    if (TFM.peek() != 0x59) { TFM.read(); continue; }
    TFM.readBytes(buf, 9);

    if (buf[0] != 0x59 || buf[1] != 0x59) continue;

    uint8_t sum = 0;
    for (int i = 0; i < 8; i++) sum += buf[i];
    if (sum != buf[8]) continue;

    dist_cm  = buf[2] | (buf[3] << 8);
    strength = buf[4] | (buf[5] << 8);
    int temp = buf[6] | (buf[7] << 8);
    temp_c   = (temp / 8.0f) - 256.0f;

    return true;
  }
  return false;
}

uint32_t rgbw(uint8_t r, uint8_t g, uint8_t b, uint8_t w=0) {
  return leds.Color(r, g, b, w);
}

void setAll(uint8_t r, uint8_t g, uint8_t b, uint8_t w=0) {
  for (int i = 0; i < LED_COUNT; i++) leds.setPixelColor(i, rgbw(r,g,b,w));
  leds.show();
}

void setAllByState(const char* state) {
  if (strcmp(state, "GO") == 0) {
    setAll(0, 255, 0);
  } else if (strcmp(state, "SLOW") == 0) {
    setAll(255, 120, 0);
  } else if (strcmp(state, "STOP") == 0) {
    setAll(255, 0, 0);
  } else {
    setAll(0, 0, 0);
  }
}

void loadCal() {
  prefs.begin("park", true);
  stop_cm = prefs.getInt("stop", stop_cm);
  slow_cm = prefs.getInt("slow", slow_cm);
  prefs.end();

  stop_cm = constrain(stop_cm, 5, far_cm - 5);
  slow_cm = constrain(slow_cm, stop_cm + 5, far_cm);
}

void saveCal() {
  prefs.begin("park", false);
  prefs.putInt("stop", stop_cm);
  prefs.putInt("slow", slow_cm);
  prefs.end();
}

void resetCal() {
  stop_cm = 30;
  slow_cm = 60;
  stop_cm = constrain(stop_cm, 5, far_cm - 5);
  slow_cm = constrain(slow_cm, stop_cm + 5, far_cm);
  saveCal();
}

// Just stop the speaker without resetting timeout (for zone transitions)
void speakerQuiet() {
  if (stopToneOn) {
    M5.Speaker.stop();
    stopToneOn = false;
  }
}

void speakerStop() {
  speakerQuiet();
  // Reset beep timeout when leaving beep zones (GO or NO TARGET)
  beepTimedOut = false;
  beepStartTime = 0;
}

// Check if beeping should restart (distance changed significantly - getting closer)
void checkBeepRestart(int dist_cm) {
  // Restart beeping if distance decreased by more than 10cm (getting closer)
  if (lastBeepDist > 0 && dist_cm < lastBeepDist - 10) {
    beepTimedOut = false;
    beepStartTime = 0;
  }
  lastBeepDist = dist_cm;
}

void speakerStopTone(int dist_cm) {
  checkBeepRestart(dist_cm);
  
  uint32_t now = millis();
  
  // Start timer if not started
  if (beepStartTime == 0) {
    beepStartTime = now;
  }
  
  // Check if timed out
  if (now - beepStartTime > BEEP_DURATION) {
    beepTimedOut = true;
    speakerStop();
    beepTimedOut = true;  // Keep it timed out even after speakerStop resets it
    return;
  }
  
  if (beepTimedOut) return;
  
  if (!stopToneOn) {
    M5.Speaker.tone(880);
    stopToneOn = true;
  }
}

void speakerSlowBeep(int dist_cm) {
  checkBeepRestart(dist_cm);
  
  uint32_t now = millis();
  
  // Start timer if not started
  if (beepStartTime == 0) {
    beepStartTime = now;
  }
  
  // Check if timed out
  if (now - beepStartTime > BEEP_DURATION) {
    beepTimedOut = true;
    return;
  }
  
  if (beepTimedOut) return;
  
  int interval = map(dist_cm, stop_cm, slow_cm, 120, 700);
  interval = constrain(interval, 120, 700);

  if (now - lastBeep > (uint32_t)interval) {
    M5.Speaker.tone(660, 60);
    lastBeep = now;
  }
}

void drawButtons() {
  int w = M5.Display.width();
  int headerH = 50;

  M5.Display.fillRect(0, 0, w, headerH, LCD_BLACK);
  M5.Display.drawLine(w/3, 0, w/3, headerH, LCD_GREY);
  M5.Display.drawLine(2*w/3, 0, 2*w/3, headerH, LCD_GREY);
  M5.Display.drawLine(0, headerH, w, headerH, LCD_GREY);

  M5.Display.setTextDatum(middle_center);
  M5.Display.setTextSize(3);
  M5.Display.setTextColor(LCD_WHITE);
  M5.Display.drawString("SET",   w/6, headerH / 2);   // BtnC (physical right = visual left)
  M5.Display.drawString("RESET", w/2, headerH / 2);   // BtnB (middle)
}

void drawUI(int dist_cm, int strength, const char* state, uint16_t stateColor, const char* msg=nullptr) {
  int w = M5.Display.width();
  int headerH = 50;  // Space taken by buttons at top

  // On first draw, clear entire screen to remove splash screen
  if (firstDraw) {
    M5.Display.fillScreen(LCD_BLACK);
    drawButtons();
    firstDraw = false;
    // Force redraw by not returning early
  } else {
    // Check if anything changed
    bool changed = (dist_cm != prev_dist) || 
                   (strength != prev_strength) || 
                   (state != prev_state) ||
                   (stop_cm != prev_stop_cm) ||
                   (slow_cm != prev_slow_cm) ||
                   (msg != nullptr);

    if (!changed) return;  // Skip redraw if nothing changed
  }

  // Update previous values
  prev_dist = dist_cm;
  prev_strength = strength;
  prev_state = state;
  prev_stop_cm = stop_cm;
  prev_slow_cm = slow_cm;

  // Only clear specific areas where text changes, using fillRect
  // Calibration line
  M5.Display.fillRect(0, headerH + 2, w, 22, LCD_BLACK);
  // State area
  M5.Display.fillRect(0, headerH + 35, w, 70, LCD_BLACK);
  // Distance area
  M5.Display.fillRect(0, headerH + 110, w, 50, LCD_BLACK);
  // Strength area
  M5.Display.fillRect(0, headerH + 165, w, 25, LCD_BLACK);

  M5.Display.setTextDatum(top_center);
  M5.Display.setTextSize(2);
  M5.Display.setTextColor(LCD_GREY);
  char top[64];
  snprintf(top, sizeof(top), "STOP %dcm   SLOW %dcm   MAX %d", stop_cm, slow_cm, far_cm);
  M5.Display.drawString(top, w/2, headerH + 6);

  M5.Display.setTextDatum(middle_center);
  M5.Display.setTextSize(8);
  M5.Display.setTextColor(stateColor);
  M5.Display.drawString(state, w/2, headerH + 70);

  M5.Display.setTextSize(5);
  M5.Display.setTextColor(LCD_WHITE);
  char d[32];
  snprintf(d, sizeof(d), "%d cm", dist_cm);
  M5.Display.drawString(d, w/2, headerH + 135);

  M5.Display.setTextSize(2);
  M5.Display.setTextColor(LCD_GREY);
  char s[32];
  snprintf(s, sizeof(s), "STR %d", strength);
  M5.Display.drawString(s, w/2, headerH + 175);

  if (msg) {
    M5.Display.setTextColor(LCD_WHITE);
    M5.Display.drawString(msg, w/2, headerH + 30);
  }
}

void confirmSet() {
  setAll(0,0,255);
  M5.Speaker.tone(1200, 80);
  delay(120);
}

void confirmReset() {
  setAll(255,255,255);
  M5.Speaker.tone(900, 60);  delay(80);
  M5.Speaker.tone(600, 60);  delay(120);
}

void setup() {
  auto cfg = M5.config();
  M5.begin(cfg);

  // Increase touch sensitivity (lower threshold = more sensitive)
  M5.Touch.setHoldThresh(100);  // shorter hold time detection

  LCD_RED   = M5.Display.color565(255,   0,   0);
  LCD_GREEN = M5.Display.color565(  0, 255,   0);
  LCD_AMBER = M5.Display.color565(255, 140,   0);
  LCD_GREY  = M5.Display.color565(120, 120, 120);
  LCD_WHITE = M5.Display.color565(255, 255, 255);
  LCD_BLACK = M5.Display.color565(  0,   0,   0);

  M5.Display.setRotation(3);  // Flipped 180° from rotation 1

  leds.begin();
  leds.setBrightness(80);
  setAll(0,0,0);

  M5.Speaker.setVolume(160);
  speakerStop();

  TFM.begin(115200, SERIAL_8N1, TFM_RX, TFM_TX);

  loadCal();

  M5.Display.fillScreen(LCD_BLACK);
  drawButtons();
  M5.Display.setTextDatum(middle_center);
  M5.Display.setTextSize(3);
  M5.Display.setTextColor(LCD_WHITE);
  M5.Display.drawString("TFmini Plus", 160, 110);
  M5.Display.drawString("Parking Sensor", 160, 150);
  delay(500);
}

// Static variables to hold last known sensor values
static int last_dist_cm = 0;
static int last_strength = 0;
static const char* last_msg = nullptr;

void loop() {
  M5.update();

  // Capture button state ONCE right after M5.update() before any early returns
  // Use wasPressed() instead of wasClicked() for more responsive touch
  // Note: With rotation 3, physical BtnC is under visual left (SET), BtnB stays middle (RESET)
  bool btnSet_clicked = M5.BtnC.wasPressed();    // Physical right = visual left (SET)
  bool btnReset_clicked = M5.BtnB.wasPressed();  // Physical middle = visual middle (RESET)

  int dist_cm, strength;
  float temp_c;

  // Try to read sensor
  bool sensorOk = readTFMini(dist_cm, strength, temp_c);
  
  // Use last known values if no new data
  if (sensorOk) {
    last_dist_cm = dist_cm;
    last_strength = strength;
  } else {
    dist_cm = last_dist_cm;
    strength = last_strength;
  }

  // Handle RESET button - doesn't depend on sensor reading
  if (btnReset_clicked) {
    resetCal();
    confirmReset();
    last_msg = "RESET!";
  }

  // Handle SET button - requires valid distance
  if (btnSet_clicked && dist_cm > 5 && dist_cm <= far_cm) {
    stop_cm = dist_cm;
    slow_cm = stop_cm + 30;
    slow_cm = constrain(slow_cm, stop_cm + 5, far_cm);
    if (stop_cm >= far_cm - 5) {
      stop_cm = far_cm - 5;
      slow_cm = far_cm;
    }
    saveCal();
    confirmSet();
    last_msg = "SET!";
  }

  // Only update display at intervals (non-blocking)
  uint32_t now = millis();
  if (now - lastUpdate < UPDATE_INTERVAL) {
    return;  // Skip display update, but buttons were already processed above
  }
  lastUpdate = now;

  // Clear message after displaying once
  const char* msg = last_msg;
  last_msg = nullptr;

  bool valid = (dist_cm > 0 && dist_cm <= far_cm && strength > 20);

  const char* state = "NO TARGET";
  uint16_t color = LCD_GREY;

  if (!valid) {
    setAllByState("NO TARGET");
    speakerStop();
    drawUI(dist_cm, strength, state, color, msg);
    return;
  }

  if (dist_cm <= stop_cm) {
    state = "STOP";
    color = LCD_RED;
    speakerStopTone(dist_cm);
  } else if (dist_cm <= slow_cm) {
    state = "SLOW";
    color = LCD_AMBER;
    // Stop the continuous tone if transitioning from STOP zone (but keep timeout)
    speakerQuiet();
    speakerSlowBeep(dist_cm);
  } else {
    state = "GO";
    color = LCD_GREEN;
    speakerStop();
  }

  setAllByState(state);

  drawUI(dist_cm, strength, state, color, msg);
}
