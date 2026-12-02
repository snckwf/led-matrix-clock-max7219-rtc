/*
  MAX7219_RTC_Button_Clock
  Clock on a 32x8 LED matrix (4 MAX7219 modules) with a DS1307 or DS3231 RTC and 2 push buttons.
  Massimiliano Sandrin - www.emgi.it
  Last updated: 02/12/2026

  WIRING
    MAX7219   DIN -> D12   CLK -> D11   CS/LOAD -> D10   VCC -> 5V   GND -> GND
    RTC       SDA -> A4    SCL -> A5    VCC -> 5V        GND -> GND   (Uno / Nano)
              DS1307 or DS3231 (see USE_DS3231 in the configuration)
    MENU button (A) -> D2 to GND
    SET button  (B) -> D3 to GND
    (the pull-up resistors are the Arduino's internal ones)

  LIBRARIES (IDE Library Manager)
    LedControl (Eberhard Fahle), RTClib (Adafruit)
    The FontLEDClock.h font is in the sketch folder.

  USAGE
    In clock mode:  MENU = mode menu     SET = show the date (scrolling)
    In the menus:   MENU = next item     SET = confirm now (or wait 2.5 s)
    While setting a value: SET = +1 (hold to run fast)   MENU = confirm

  SERIAL MONITOR COMMANDS (9600 baud, line ending "Newline")
    T2026-10-08 18:30:00   set date and time (local time)
    ?                      print the current date and time

  FEATURES
    - modes: Base (big HH:MM), Mini (HH:MM:SS), Slide (rolling digits),
      Text (English word clock), plus a scrolling date
    - automatic daylight saving time (EU rules): the RTC keeps standard time and
      the display shows the right time all year. On/off from Setup > "DST"
    - DS1307 or DS3231 RTC with a single #define
    - date shown automatically every DATE_AUTO_MIN minutes (0 = never)
    - night mode, random mode change, 12/24 h, settings saved in EEPROM
    - debounced buttons; waits never lose a button press
*/

#include <Wire.h>
#include <EEPROM.h>
#include "LedControl.h"
#include "RTClib.h"
#include "FontLEDClock.h"

// ---------------- CONFIGURATION ----------------
#define PIN_DIN        12
#define PIN_CLK        11
#define PIN_CS         10
#define PIN_BTN_A       2     // MENU
#define PIN_BTN_B       3     // SET
#define PIN_LED        13
#define NUM_MATRICES    4

#define USE_DS3231      0     // 0 = DS1307 RTC, 1 = DS3231 RTC (same I2C wiring)
#define STARTUP_TEXT   "Hello!"  // text shown at power-on (max 8 characters)
#define DEBOUNCE_MS    30     // button debounce
#define SLIDE_DELAY    25     // ms per frame of the slide effect
#define SCROLL_DELAY   25     // ms per pixel of the scrolling text
#define MENU_TIMEOUT 2500     // ms of inactivity after which the menu confirms
#define NIGHT_START    22     // night mode start hour
#define NIGHT_END       7     // night mode end hour
#define NIGHT_LEVEL     0     // brightness in night mode (0-15)
#define SECONDS_BAR     1     // 1 = seconds dot on the bottom row in Base mode
#define DATE_AUTO_MIN   5     // show the date every N minutes, at second 30 (0 = never)

#define FONT_NORMAL     0     // 5x7
#define FONT_SMALL      1     // 3x5

#define EE_MAGIC     0xA8     // change this value to reset the saved settings

enum { MODE_BASE = 0, MODE_MINI, MODE_SLIDE, MODE_TEXT, MODE_SETUP };
#define NUM_CLOCK_MODES   4   // real clock modes (Setup excluded)

enum { ITEM_RAND = 0, ITEM_1224, ITEM_NIGHT, ITEM_DST, ITEM_DATE, ITEM_LIGHT, ITEM_EXIT };
#define NUM_SETUP_ITEMS   7

// ---------------- OBJECTS ----------------
LedControl lc = LedControl(PIN_DIN, PIN_CLK, PIN_CS, NUM_MATRICES);
#if USE_DS3231
RTC_DS3231 rtc;
#define RTC_STOPPED() (rtc.lostPower())
#else
RTC_DS1307 rtc;
#define RTC_STOPPED() (!rtc.isrunning())
#endif

// ---------------- DEBOUNCED BUTTON ----------------
class Button {
  public:
    Button(byte p) : pin(p) {}

    void begin() {
      pinMode(pin, INPUT_PULLUP);
      state = reading = digitalRead(pin);
      tChange = millis();
      event = false;
      locked = false;
      nextRepeat = 0;
    }

    void update() {
      bool r = digitalRead(pin);
      if (r != reading) {
        reading = r;
        tChange = millis();
      }
      if (r != state && millis() - tChange >= DEBOUNCE_MS) {
        state = r;
        if (state == LOW) event = true;   // press edge
      }
      if (state == HIGH) locked = false;
    }

    // true only once for each press
    bool uniquePress() {
      update();
      if (event) {
        event = false;
        return true;
      }
      return false;
    }

    // true if there is a press not yet read (does not consume it)
    bool pending() {
      update();
      return event;
    }

    bool isPressed() {
      update();
      return state == LOW;
    }

    // discards pending presses; if the button is still held down
    // it is ignored until it is released
    void clear() {
      update();
      event = false;
      locked = (state == LOW);
    }

    // true on press, then repeats while held (400 ms, then every 120 ms)
    bool withRepeat() {
      update();
      if (locked) return false;
      if (uniquePress()) {
        nextRepeat = millis() + 400;
        return true;
      }
      if (state == LOW && (long)(millis() - nextRepeat) >= 0) {
        nextRepeat = millis() + 120;
        return true;
      }
      return false;
    }

  private:
    byte pin;
    bool state;
    bool reading;
    bool event;
    bool locked;
    unsigned long tChange;
    unsigned long nextRepeat;
};

Button btnA(PIN_BTN_A);
Button btnB(PIN_BTN_B);

// ---------------- GLOBAL VARIABLES ----------------
byte intensity   = 2;          // brightness setting (0-15)
byte clock_mode  = MODE_BASE;
byte old_mode    = MODE_BASE;
bool ampm        = false;      // false = 24h, true = 12h
bool random_mode = false;      // change mode every 1-4 hours
bool night_mode  = false;      // reduced brightness at night
bool dst_auto    = true;       // automatic DST (the RTC keeps standard time)
byte change_mode_time = 0;
byte current_level    = 255;   // brightness actually applied

// current local time (already corrected for DST)
int  t_year  = 2026;
byte t_month = 1, t_day = 1, t_dow = 0, t_hour = 0, t_min = 0, t_sec = 0;
bool t_dst = false;
unsigned long lastRTC = 0;
byte lastHour = 255;
byte lastAutoDate = 255;

// framebuffer: one column per byte, bit 0 = top row
byte fb[32];
byte shadow[NUM_MATRICES][8];

// serial command buffer
char serBuf[28];
byte serLen = 0;

// ---------------- TEXTS IN FLASH ----------------
const char g0[] PROGMEM = "Sunday";
const char g1[] PROGMEM = "Monday";
const char g2[] PROGMEM = "Tuesday";
const char g3[] PROGMEM = "Wednesday";
const char g4[] PROGMEM = "Thursday";
const char g5[] PROGMEM = "Friday";
const char g6[] PROGMEM = "Saturday";
const char* const day_names[] PROGMEM = { g0, g1, g2, g3, g4, g5, g6 };

const char me0[]  PROGMEM = "January";
const char me1[]  PROGMEM = "February";
const char me2[]  PROGMEM = "March";
const char me3[]  PROGMEM = "April";
const char me4[]  PROGMEM = "May";
const char me5[]  PROGMEM = "June";
const char me6[]  PROGMEM = "July";
const char me7[]  PROGMEM = "August";
const char me8[]  PROGMEM = "September";
const char me9[]  PROGMEM = "October";
const char me10[] PROGMEM = "November";
const char me11[] PROGMEM = "December";
const char* const month_names[] PROGMEM = { me0, me1, me2, me3, me4, me5, me6, me7, me8, me9, me10, me11 };

const char mo0[] PROGMEM = "Base";
const char mo1[] PROGMEM = "Mini";
const char mo2[] PROGMEM = "Slide";
const char mo3[] PROGMEM = "Text";
const char mo4[] PROGMEM = "Setup";
const char* const mode_names[] PROGMEM = { mo0, mo1, mo2, mo3, mo4 };

const char w00[] PROGMEM = "zero";
const char w01[] PROGMEM = "one";
const char w02[] PROGMEM = "two";
const char w03[] PROGMEM = "three";
const char w04[] PROGMEM = "four";
const char w05[] PROGMEM = "five";
const char w06[] PROGMEM = "six";
const char w07[] PROGMEM = "seven";
const char w08[] PROGMEM = "eight";
const char w09[] PROGMEM = "nine";
const char w10[] PROGMEM = "ten";
const char w11[] PROGMEM = "eleven";
const char w12[] PROGMEM = "twelve";
const char w13[] PROGMEM = "thirteen";
const char w14[] PROGMEM = "fourteen";
const char w15[] PROGMEM = "fifteen";
const char w16[] PROGMEM = "sixteen";
const char w17[] PROGMEM = "seventeen";
const char w18[] PROGMEM = "eighteen";
const char w19[] PROGMEM = "nineteen";
const char* const number_words[] PROGMEM = {
  w00, w01, w02, w03, w04, w05, w06, w07, w08, w09,
  w10, w11, w12, w13, w14, w15, w16, w17, w18, w19
};


// =====================================================================
//  SETUP / LOOP
// =====================================================================
void setup() {
  Serial.begin(9600);

  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, HIGH);

  btnA.begin();
  btnB.begin();

  bool first_start = load_settings();

  for (byte a = 0; a < NUM_MATRICES; a++) {
    lc.shutdown(a, false);          // the MAX7219 starts in power-save mode
    lc.setIntensity(a, intensity);
    lc.clearDisplay(a);
  }
  memset(shadow, 0, sizeof(shadow));
  memset(fb, 0, sizeof(fb));
  current_level = intensity;

  Wire.begin();
  while (!rtc.begin()) {
    Serial.println(F("RTC not found! Check SDA/SCL and power."));
    showCentered("RTC KO", FONT_NORMAL);
    delay(2000);
  }
  if (RTC_STOPPED()) {
    Serial.println(F("RTC stopped: setting the compile date/time"));
    write_rtc(DateTime(F(__DATE__), F(__TIME__)));
  } else if (first_start && dst_auto) {
    // first start (empty EEPROM): the RTC may hold local time written by
    // another sketch -> convert it to standard time
    write_rtc(rtc.now());
  }

  read_rtc();
  randomSeed(rtc.now().unixtime());
  if (random_mode) set_next_random();

  startup_screen();

  Serial.println(F("Commands: T2026-10-08 18:30:00 = set time   ? = show time"));
  printTime();
}

void loop() {
  switch (clock_mode) {
    case MODE_BASE:  basic_mode();  break;
    case MODE_MINI:  small_mode();  break;
    case MODE_SLIDE: slide();       break;
    case MODE_TEXT:  word_clock();  break;
    case MODE_SETUP: setup_menu();  break;
    default:         clock_mode = MODE_BASE; break;
  }
}


// =====================================================================
//  DISPLAY: FRAMEBUFFER
// =====================================================================

// turns a dot on/off (off-screen dots are ignored)
void plot(int x, int y, bool on) {
  if (x < 0 || x > 31 || y < 0 || y > 7) return;
  if (on) fb[x] |= (1 << y);
  else    fb[x] &= ~(1 << y);
}

void cls_buffer() {
  memset(fb, 0, sizeof(fb));
}

// sends only the changed rows to the display
// Mirrored or reversed text? Some 4-in-1 modules have the matrices mounted the
// other way round: if the modules are in reverse order, replace
// (NUM_MATRICES - 1 - addr) * 8 with addr * 8
void refresh() {
  for (byte addr = 0; addr < NUM_MATRICES; addr++) {
    byte xbase = (NUM_MATRICES - 1 - addr) * 8;   // x 0-7 = module 3, x 24-31 = module 0
    for (byte row = 0; row < 8; row++) {
      byte v = 0;
      for (byte col = 0; col < 8; col++) {
        if (fb[xbase + col] & (1 << row)) v |= (0x80 >> col);
      }
      if (shadow[addr][row] != v) {
        lc.setRow(addr, row, v);
        shadow[addr][row] = v;
      }
    }
  }
}

void cls() {
  cls_buffer();
  refresh();
}

void setLevel(byte l) {
  for (byte a = 0; a < NUM_MATRICES; a++) lc.setIntensity(a, l);
}

bool isNight() {
  if (NIGHT_START > NIGHT_END) return (t_hour >= NIGHT_START || t_hour < NIGHT_END);
  return (t_hour >= NIGHT_START && t_hour < NIGHT_END);
}

void applyBrightness() {
  byte l = (night_mode && isNight()) ? NIGHT_LEVEL : intensity;
  if (l != current_level) {
    setLevel(l);
    current_level = l;
  }
}

// wait that keeps reading buttons and serial (no press is lost)
void pause_ms(unsigned long ms) {
  unsigned long t0 = millis();
  while (millis() - t0 < ms) {
    btnA.update();
    btnB.update();
    serviceSerial();
  }
}

// fade out
void fade_down() {
  for (int i = current_level; i > 0; i--) {
    setLevel(i);
    pause_ms(30);
  }
  cls();
  setLevel(current_level);
}

// all-LED test + startup text
void startup_screen() {
  memset(fb, 0xFF, sizeof(fb));
  refresh();
  pause_ms(800);
  fade_down();

  showCentered(STARTUP_TEXT, FONT_SMALL);
  pause_ms(900);
  fade_down();

  btnA.clear();   // presses during startup do not count
  btnB.clear();
}


// =====================================================================
//  CHARACTERS AND TEXT
// =====================================================================
byte normalIndex(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A' + 1;
  if (c >= 'a' && c <= 'z') return c - 'a' + 41;
  if (c >= '0' && c <= '9') return c - '0' + 31;
  switch (c) {
    case '.':  return 27;
    case '\'': return 28;
    case ':':  return 29;
    case '>':  return 30;
  }
  return 0;   // space or character not available
}

byte tinyIndex(char c) {
  if (c >= 'A' && c <= 'Z') return c - 'A' + 1;
  if (c >= 'a' && c <= 'z') return c - 'a' + 1;
  if (c >= '0' && c <= '9') return c - '0' + 32;
  switch (c) {
    case '.':  return 27;
    case ':':  return 28;
    case '\'': return 29;
    case '!':  return 30;
    case '?':  return 31;
  }
  return 0;
}

// 5x7 character
void putnormalchar(int x, int y, char c) {
  byte idx = normalIndex(c);
  for (byte col = 0; col < 5; col++) {
    byte dots = pgm_read_byte(&myfont[idx][col]);
    for (byte row = 0; row < 7; row++) {
      plot(x + col, y + row, dots & (0x40 >> row));
    }
  }
}

// 3x5 character
void puttinychar(int x, int y, char c) {
  byte idx = tinyIndex(c);
  for (byte col = 0; col < 3; col++) {
    byte dots = (byte)pgm_read_word(&mytinyfont[idx][col]);
    for (byte row = 0; row < 5; row++) {
      plot(x + col, y + row, dots & (0x10 >> row));
    }
  }
}

byte charW(byte f) {
  return (f == FONT_NORMAL) ? 6 : 4;
}

int textWidth(const char* s, byte f) {
  int n = strlen(s);
  return n ? n * charW(f) - 1 : 0;
}

void drawText(int x, int y, const char* s, byte f) {
  while (*s) {
    if (f == FONT_NORMAL) putnormalchar(x, y, *s);
    else                  puttinychar(x, y, *s);
    x += charW(f);
    s++;
  }
}

// centered text (if wider than 32 px it starts from the left)
void showCentered(const char* s, byte f) {
  cls_buffer();
  int x = (32 - textWidth(s, f)) / 2;
  if (x < 0) x = 0;
  drawText(x, (f == FONT_NORMAL) ? 0 : 1, s, f);
  refresh();
}

// waits ms milliseconds; returns true if a button was pressed meanwhile
bool waitOrButton(unsigned long ms) {
  unsigned long t0 = millis();
  while (millis() - t0 < ms) {
    serviceSerial();
    if (btnA.pending() || btnB.pending()) return true;
  }
  return false;
}

// text scrolling from right to left; returns false if interrupted by a button
bool scrollText(const char* s, byte f) {
  int w = textWidth(s, f);
  int y = (f == FONT_NORMAL) ? 0 : 1;
  for (int x = 32; x >= -w; x--) {
    cls_buffer();
    drawText(x, y, s, f);
    refresh();
    if (waitOrButton(SCROLL_DELAY)) return false;
  }
  return true;
}


// =====================================================================
//  RTC, DAYLIGHT SAVING TIME, SERIAL
// =====================================================================

// true if the instant s (in STANDARD time) falls within EU daylight saving time:
// from the last Sunday of March at 02:00 to the last Sunday of October at 02:00 (standard time)
bool isDST(const DateTime& s) {
  byte m = s.month();
  if (m < 3 || m > 10) return false;
  if (m > 3 && m < 10) return true;
  byte lastSunday = 31 - DateTime(s.year(), m, 31, 12, 0, 0).dayOfTheWeek();
  if (m == 3) return (s.day() > lastSunday) || (s.day() == lastSunday && s.hour() >= 2);
  return (s.day() < lastSunday) || (s.day() == lastSunday && s.hour() < 2);
}

// reads the RTC and computes the local time
void read_rtc() {
  lastRTC = millis();
  DateTime now = rtc.now();
  t_dst = dst_auto && isDST(now);
  if (t_dst) now = now + TimeSpan(3600L);

  t_year  = now.year();
  t_month = now.month();
  t_day   = now.day();
  t_dow   = now.dayOfTheWeek();   // 0 = Sunday
  t_hour  = now.hour();
  t_min   = now.minute();
  t_sec   = now.second();

  if (t_hour != lastHour) {
    lastHour = t_hour;
    applyBrightness();
  }
}

// sets the RTC from a LOCAL time (with DST active it converts it back to standard time)
void write_rtc(const DateTime& local) {
  DateTime s = local;
  if (dst_auto) {
    DateTime minus1 = local - TimeSpan(3600L);
    if (isDST(minus1)) s = minus1;
  }
  rtc.adjust(s);
  read_rtc();
}

// reads the RTC at most every 100 ms and handles the serial port
void get_time() {
  serviceSerial();
  if (millis() - lastRTC >= 100) read_rtc();
}

byte hour12(byte h) {
  h = h % 12;
  return h == 0 ? 12 : h;
}

byte displayHour() {
  return ampm ? hour12(t_hour) : t_hour;
}

void printTime() {
  char b[24];
  sprintf(b, "%04d-%02d-%02d %02d:%02d:%02d", t_year, t_month, t_day, t_hour, t_min, t_sec);
  Serial.print(b);
  if (dst_auto) Serial.println(t_dst ? F("  (summer time)") : F("  (standard time)"));
  else          Serial.println();
}

void serviceSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      serBuf[serLen] = 0;
      runCommand(serBuf);
      serLen = 0;
    } else if (serLen < sizeof(serBuf) - 1) {
      serBuf[serLen++] = c;
    }
  }
}

void runCommand(char* s) {
  if (s[0] == 'T' || s[0] == 't') {
    int Y, M, D, h, m, sec = 0;
    int n = sscanf(s + 1, "%d-%d-%d %d:%d:%d", &Y, &M, &D, &h, &m, &sec);
    if (n >= 5 && Y >= 2000 && Y <= 2099 && M >= 1 && M <= 12 &&
        D >= 1 && D <= days_in_month(M, Y) && h >= 0 && h <= 23 &&
        m >= 0 && m <= 59 && sec >= 0 && sec <= 59) {
      write_rtc(DateTime(Y, M, D, h, m, sec));
      Serial.print(F("OK, time set: "));
      printTime();
    } else {
      Serial.println(F("Invalid format. Example: T2026-10-08 18:30:00"));
    }
  } else if (s[0] == '?') {
    read_rtc();
    printTime();
  }
}

byte days_in_month(byte m, int y) {
  static const byte g[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
  if (m < 1 || m > 12) return 31;
  if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) return 29;
  return g[m - 1];
}


// =====================================================================
//  EEPROM
// =====================================================================
// returns true on the first start (empty EEPROM or written by another sketch)
bool load_settings() {
  if (EEPROM.read(0) != EE_MAGIC) {
    save_settings();               // first start: writes the default values
    return true;
  }
  byte v = EEPROM.read(1);
  if (v <= 15) intensity = v;
  v = EEPROM.read(2);
  if (v < NUM_CLOCK_MODES) clock_mode = v;
  old_mode    = clock_mode;
  ampm        = (EEPROM.read(3) == 1);
  random_mode = (EEPROM.read(4) == 1);
  night_mode  = (EEPROM.read(5) == 1);
  dst_auto    = (EEPROM.read(6) == 1);
  return false;
}

void save_settings() {
  EEPROM.update(0, EE_MAGIC);
  EEPROM.update(1, intensity);
  EEPROM.update(2, (clock_mode < NUM_CLOCK_MODES) ? clock_mode : old_mode);
  EEPROM.update(3, ampm ? 1 : 0);
  EEPROM.update(4, random_mode ? 1 : 0);
  EEPROM.update(5, night_mode ? 1 : 0);
  EEPROM.update(6, dst_auto ? 1 : 0);
}


// =====================================================================
//  MODE HANDLING
// =====================================================================

// returns true if the current mode must exit
bool handle_buttons() {
  if (btnA.uniquePress()) {
    switch_mode();
    return true;
  }
  if (btnB.uniquePress()) {
    display_date();
    return true;
  }
  return false;
}

// shows the date automatically every DATE_AUTO_MIN minutes (at second 30)
bool auto_date() {
#if DATE_AUTO_MIN > 0
  if (t_sec == 30 && (t_min % DATE_AUTO_MIN) == 0 && t_min != lastAutoDate) {
    lastAutoDate = t_min;
    display_date();
    return true;
  }
#endif
  return false;
}

// in random mode, changes mode at the scheduled hour
bool run_mode() {
  if (random_mode && t_hour == change_mode_time) {
    byte n;
    do {
      n = random(0, NUM_CLOCK_MODES);
    } while (n == clock_mode);
    clock_mode = n;
    set_next_random();
    return false;
  }
  return true;
}

// next change in 1 to 4 hours
void set_next_random() {
  change_mode_time = (t_hour + random(1, 5)) % 24;
}


// ---------------- BASE MODE: big HH:MM ----------------
void draw_base(bool colon) {
  cls_buffer();
  byte h = displayHour();
  byte offset = 0;

  if (ampm && h < 10) {
    offset = 2;                       // 3 digits: center the display
  } else {
    putnormalchar(1, 0, '0' + h / 10);
  }
  putnormalchar(7 - offset,  0, '0' + h % 10);
  putnormalchar(19 - offset, 0, '0' + t_min / 10);
  putnormalchar(25 - offset, 0, '0' + t_min % 10);

  if (colon) {
    plot(15 - offset, 2, 1);
    plot(15 - offset, 5, 1);
  }
#if SECONDS_BAR
  plot((t_sec * 32) / 60, 7, 1);
#endif
  refresh();
}

void basic_mode() {
  cls();
  byte last_sec = 255;
  bool colon_on = false;
  unsigned long t_colon = 0;
  bool redraw = true;

  while (run_mode()) {
    get_time();
    if (handle_buttons()) return;
    if (auto_date()) return;

    if (t_sec != last_sec) {          // new second: colon on
      last_sec = t_sec;
      colon_on = true;
      t_colon = millis();
      redraw = true;
    }
    if (colon_on && millis() - t_colon >= 500) {   // colon off after half a second
      colon_on = false;
      redraw = true;
    }
    if (redraw) {
      redraw = false;
      draw_base(colon_on);
    }
  }
  fade_down();
}


// ---------------- MINI MODE: small HH:MM:SS ----------------
void small_mode() {
  cls();
  byte last_sec = 255;

  while (run_mode()) {
    get_time();
    if (handle_buttons()) return;
    if (auto_date()) return;

    if (t_sec != last_sec) {
      last_sec = t_sec;
      char b[10];
      byte h = displayHour();
      if (ampm) sprintf(b, "%2d:%02d:%02d", h, t_min, t_sec);
      else      sprintf(b, "%02d:%02d:%02d", h, t_min, t_sec);
      cls_buffer();
      drawText(0, 1, b, FONT_SMALL);
      refresh();
    }
  }
  fade_down();
}


// ---------------- SLIDE MODE: rolling digits ----------------
char digitChar(byte d, byte i) {
  if (d > 9) return ' ';
  if (ampm && i == 3 && d == 0) return ' ';   // no leading zero in 12h
  return '0' + d;
}

// frame seq (0-8): the old character moves down, the new one enters from the top
void slideanim(int x, int y, byte seq, char cur, char nxt) {
  byte ci = normalIndex(cur);
  byte ni = normalIndex(nxt);
  for (byte col = 0; col < 5; col++) {
    byte cd = pgm_read_byte(&myfont[ci][col]);
    byte nd = pgm_read_byte(&myfont[ni][col]);
    for (byte r = 0; r < 7; r++) {
      bool on;
      if (r >= seq)          on = cd & (0x40 >> (r - seq));
      else if (r + 1 == seq) on = false;                       // blank separator row
      else                   on = nd & (0x40 >> (r + 8 - seq));
      plot(x + col, y + r, on);
    }
  }
}

void slide() {
  byte old_d[4] = { 99, 99, 99, 99 };
  byte new_d[4];
  const byte xs[4] = { 25, 19, 7, 1 };   // minute units, minute tens, hour units, hour tens

  cls();
  byte last_sec = 255;
  bool colon_on = false;
  unsigned long t_colon = 0;

  while (run_mode()) {
    get_time();
    if (handle_buttons()) return;
    if (auto_date()) return;

    // colon off after half a second
    if (colon_on && millis() - t_colon >= 500) {
      colon_on = false;
      putnormalchar(13, 0, ' ');
      refresh();
    }
    if (t_sec == last_sec) continue;

    // new second: colon on
    last_sec = t_sec;
    colon_on = true;
    t_colon = millis();
    putnormalchar(13, 0, ':');

    byte h = displayHour();
    new_d[0] = t_min % 10;
    new_d[1] = t_min / 10;
    new_d[2] = h % 10;
    new_d[3] = h / 10;

    bool changed = false;
    for (byte i = 0; i < 4; i++) {
      if (old_d[i] != new_d[i]) changed = true;
    }
    if (!changed) {
      refresh();
      continue;
    }

    // all changed digits roll together
    for (byte seq = 0; seq <= 8; seq++) {
      for (byte i = 0; i < 4; i++) {
        if (old_d[i] != new_d[i]) {
          slideanim(xs[i], 0, seq, digitChar(old_d[i], i), digitChar(new_d[i], i));
        }
      }
      refresh();
      pause_ms(SLIDE_DELAY);
    }
    memcpy(old_d, new_d, 4);
  }
  fade_down();
}


// ---------------- TEXT MODE: English word clock ----------------
// The word clock always uses the 12-hour words of spoken English
// ("It's twenty past six"), with "midnight" and "noon".
// The 5x7 font has no hyphen: "twenty five" is written with a space.

// appends n (0-29) in words
void append_number_words(byte n, char* out) {
  char tmp[12];
  if (n < 20) {
    strcpy_P(tmp, (PGM_P)pgm_read_word(&number_words[n]));
    strcat(out, tmp);
    return;
  }
  strcat_P(out, PSTR("twenty"));
  if (n > 20) {
    strcat_P(out, PSTR(" "));
    strcpy_P(tmp, (PGM_P)pgm_read_word(&number_words[n - 20]));
    strcat(out, tmp);
  }
}

// appends the name of hour h (0-23): "midnight", "noon" or one..eleven
void append_hour_name(byte h, char* out) {
  h = h % 24;
  if (h == 0)       strcat_P(out, PSTR("midnight"));
  else if (h == 12) strcat_P(out, PSTR("noon"));
  else              append_number_words(hour12(h), out);
}

// examples: "It's six o'clock", "It's five past six", "It's a quarter past six",
// "It's half past six", "It's twenty five to seven", "It's a quarter to seven",
// "It's seven minutes past six", "It's one minute to seven", "Midnight", "Noon"
void build_phrase(char* f) {
  if (t_min == 0) {
    if (t_hour == 0)       strcpy_P(f, PSTR("Midnight"));
    else if (t_hour == 12) strcpy_P(f, PSTR("Noon"));
    else {
      strcpy_P(f, PSTR("It's "));
      append_hour_name(t_hour, f);
      strcat_P(f, PSTR(" o'clock"));
    }
    return;
  }

  bool past = (t_min <= 30);
  byte n = past ? t_min : 60 - t_min;   // minutes past this hour or to the next one

  strcpy_P(f, PSTR("It's "));
  if (n == 15)      strcat_P(f, PSTR("a quarter"));
  else if (n == 30) strcat_P(f, PSTR("half"));
  else {
    append_number_words(n, f);
    if (n == 1)          strcat_P(f, PSTR(" minute"));
    else if (n % 5 != 0) strcat_P(f, PSTR(" minutes"));
  }

  if (past) {
    strcat_P(f, PSTR(" past "));
    append_hour_name(t_hour, f);
  } else {
    strcat_P(f, PSTR(" to "));
    append_hour_name(t_hour + 1, f);
  }
}

void word_clock() {
  cls();
  char phrase[48];   // longest: "It's twenty seven minutes past midnight" (39 characters)

  while (run_mode()) {
    get_time();
    if (handle_buttons()) return;

    build_phrase(phrase);
    if (!scrollText(phrase, FONT_NORMAL)) continue;   // button: handled on the next loop
    waitOrButton(500);
  }
  fade_down();
}


// ---------------- SCROLLING DATE ----------------
// example: "Friday 9 October 2026"
void display_date() {
  read_rtc();
  char s[40];
  char tmp[16];

  strcpy_P(s, (PGM_P)pgm_read_word(&day_names[t_dow % 7]));
  sprintf(tmp, " %d ", t_day);
  strcat(s, tmp);
  byte m = (t_month >= 1 && t_month <= 12) ? t_month - 1 : 0;
  strcpy_P(tmp, (PGM_P)pgm_read_word(&month_names[m]));
  strcat(s, tmp);
  sprintf(tmp, " %d", t_year);
  strcat(s, tmp);

  cls();
  scrollText(s, FONT_NORMAL);
  cls();
}


// =====================================================================
//  MENUS
// =====================================================================

// MENU = next item, SET = confirm now, timeout = confirm the item shown
byte menu(byte n, byte start, void (*show)(byte)) {
  byte sel = start;
  show(sel);
  btnB.clear();
  unsigned long t0 = millis();
  while (millis() - t0 < MENU_TIMEOUT) {
    serviceSerial();
    if (btnA.uniquePress()) {
      sel = (sel + 1) % n;
      show(sel);
      t0 = millis();
    }
    if (btnB.uniquePress()) break;
  }
  return sel;
}

void show_mode(byte i) {
  char b[8];
  strcpy_P(b, (PGM_P)pgm_read_word(&mode_names[i]));
  showCentered(b, FONT_NORMAL);
}

void switch_mode() {
  if (clock_mode < NUM_CLOCK_MODES) old_mode = clock_mode;
  clock_mode = menu(NUM_CLOCK_MODES + 1, clock_mode, show_mode);
  if (clock_mode < NUM_CLOCK_MODES) save_settings();
  cls();
}

void show_setup_item(byte i) {
  switch (i) {
    case ITEM_RAND:  showCentered("Rand", FONT_NORMAL); break;
    case ITEM_1224:  showCentered(ampm ? "12h" : "24h", FONT_NORMAL); break;
    case ITEM_NIGHT: showCentered("Night", FONT_NORMAL); break;
    case ITEM_DST:   showCentered("DST", FONT_NORMAL); break;
    case ITEM_DATE:  showCentered("Date", FONT_NORMAL); break;
    case ITEM_LIGHT: showCentered("Light", FONT_NORMAL); break;
    case ITEM_EXIT:  showCentered("Exit", FONT_NORMAL); break;
  }
}

void show_on_off(bool v) {
  showCentered(v ? "On" : "Off", FONT_NORMAL);
  pause_ms(1200);
}

void setup_menu() {
  // starts from "Exit": if nothing is touched, nothing changes
  byte sel = menu(NUM_SETUP_ITEMS, ITEM_EXIT, show_setup_item);

  switch (sel) {
    case ITEM_RAND:
      random_mode = !random_mode;
      if (random_mode) set_next_random();
      show_on_off(random_mode);
      break;
    case ITEM_1224:
      ampm = !ampm;
      showCentered(ampm ? "12h" : "24h", FONT_NORMAL);
      pause_ms(1200);
      break;
    case ITEM_NIGHT:
      night_mode = !night_mode;
      applyBrightness();
      show_on_off(night_mode);
      break;
    case ITEM_DST: {
      // the displayed time does not change: only the way it is stored in the RTC
      read_rtc();
      DateTime local(t_year, t_month, t_day, t_hour, t_min, t_sec);
      dst_auto = !dst_auto;
      write_rtc(local);
      show_on_off(dst_auto);
      break;
    }
    case ITEM_DATE:
      set_time();
      break;
    case ITEM_LIGHT:
      set_intensity();
      break;
    default:
      break;
  }

  clock_mode = old_mode;
  save_settings();
  cls();
}


// ---------------- BRIGHTNESS SETTING ----------------
void set_intensity() {
  btnA.clear();
  btnB.clear();
  setLevel(intensity);
  bool redraw = true;

  while (true) {
    serviceSerial();
    if (redraw) {
      redraw = false;
      char b[10];
      sprintf(b, "Light %d", intensity);
      cls_buffer();
      drawText(0, 0, b, FONT_SMALL);
      for (byte x = 0; x < (intensity + 1) * 2; x++) {   // bar 2..32 px
        plot(x, 6, 1);
        plot(x, 7, 1);
      }
      refresh();
    }
    if (btnA.uniquePress()) break;
    if (btnB.withRepeat()) {
      intensity = (intensity + 1) % 16;
      setLevel(intensity);
      redraw = true;
    }
  }
  current_level = 255;   // forces it to be applied again (takes night mode into account)
  applyBrightness();
}


// ---------------- DATE AND TIME SETTING ----------------
// shows the label, then the value: SET = +1 (with repeat), MENU = confirm
int set_value(PGM_P label, int v, int vmin, int vmax) {
  char b[10];
  strcpy_P(b, label);
  showCentered(b, FONT_SMALL);
  pause_ms(1000);

  btnA.clear();
  btnB.clear();
  bool redraw = true;

  while (true) {
    serviceSerial();
    if (redraw) {
      redraw = false;
      itoa(v, b, 10);
      showCentered(b, FONT_NORMAL);
    }
    if (btnA.uniquePress()) break;
    if (btnB.withRepeat()) {
      v = (v >= vmax) ? vmin : v + 1;
      redraw = true;
    }
  }
  return v;
}

void set_time() {
  read_rtc();

  int  year    = set_value(PSTR("Year"),    constrain(t_year, 2020, 2099), 2020, 2099);
  byte month   = set_value(PSTR("Month"),   constrain(t_month, 1, 12), 1, 12);
  byte maxd    = days_in_month(month, year);
  byte day     = set_value(PSTR("Day"),     constrain(t_day, 1, maxd), 1, maxd);
  byte hour    = set_value(PSTR("Hours"),   t_hour % 24, 0, 23);
  byte minutes = set_value(PSTR("Minutes"), t_min % 60, 0, 59);

  write_rtc(DateTime(year, month, day, hour, minutes, 0));
  printTime();

  showCentered("OK", FONT_NORMAL);
  pause_ms(800);
}
