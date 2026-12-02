/*
  ระบบวัดระดับน้ำ ESP32 + HC-SR04 + LCD I2C 16x2 + LED 3 สี + Buzzer

  การต่อสาย
  Buzzer module : I/O->GPIO2, VCC->3V3, GND->GND
  HC-SR04       : VCC->5V(VIN), TRIG->GPIO5, ECHO->GPIO18 (ผ่านตัวแบ่งแรงดัน!), GND->GND
  LCD I2C       : VCC->5V(VIN), GND->GND, SDA->GPIO21, SCL->GPIO22
  LED เขียว     : GPIO25 -> R 220Ω -> LED -> GND
  LED เหลือง    : GPIO26 -> R 220Ω -> LED -> GND
  LED แดง       : GPIO27 -> R 220Ω -> LED -> GND

  หมายเหตุ: ขา ECHO ของ HC-SR04 ส่งสัญญาณ 5V แต่ ESP32 ทนได้ 3.3V
  ให้ต่อ R 1kΩ จาก ECHO -> GPIO18 และ R 2kΩ จาก GPIO18 -> GND
  (หรือใช้ HC-SR04 รุ่น 3.3V)
*/

#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// ---------- ขาที่ใช้ ----------
const uint8_t PIN_BUZZER = 2;
const uint8_t PIN_TRIG   = 5;
const uint8_t PIN_ECHO   = 18;
const uint8_t PIN_SDA    = 21;
const uint8_t PIN_SCL    = 22;
const uint8_t PIN_GREEN  = 25;
const uint8_t PIN_YELLOW = 26;
const uint8_t PIN_RED    = 27;

// โมดูล buzzer 3 ขา (I/O, VCC, GND) ส่วนใหญ่ทำงานเมื่อสัญญาณ LOW (active-low)
// ถ้า buzzer ดังตลอดตอนปลอดภัย และเงียบตอนน้ำสูง ให้เปลี่ยนเป็น false
const bool BUZZER_ACTIVE_LOW = true;

// ---------- ค่าที่ต้องปรับให้ตรงกับถังของคุณ ----------
const float TANK_HEIGHT_CM = 30.0;  // ระยะจากเซนเซอร์ถึงก้นถัง (ถังว่าง)
const float LEVEL_YELLOW   = 15.0;  // ระดับน้ำ (ซม.) เริ่มเตือน = เหลือง
const float LEVEL_RED      = 24.0;  // ระดับน้ำ (ซม.) สูงเกินไป = แดง + buzzer
const float HYSTERESIS     = 1.0;   // กันสถานะกระพริบที่ขอบเขต (ซม.)

const unsigned long MEASURE_INTERVAL = 500;
const unsigned long BEEP_INTERVAL    = 250;

LiquidCrystal_I2C lcd(0x27, 16, 2);  // บางรุ่นใช้ 0x3F

enum State { SAFE, MEDIUM, HIGH_LEVEL };
State state = SAFE;

unsigned long lastMeasure = 0;
unsigned long lastBeep = 0;
bool beepOn = false;

void buzzer(bool on) {
  digitalWrite(PIN_BUZZER, BUZZER_ACTIVE_LOW ? !on : on);
}

float readDistanceOnce() {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);

  unsigned long duration = pulseIn(PIN_ECHO, HIGH, 30000UL);
  if (duration == 0) return -1;
  return duration * 0.0343 / 2.0;
}

float readDistanceMedian() {
  const uint8_t N = 5;
  float v[N];
  uint8_t n = 0;
  for (uint8_t i = 0; i < N; i++) {
    float d = readDistanceOnce();
    if (d > 0) v[n++] = d;
    delay(30);
  }
  if (n == 0) return -1;
  for (uint8_t i = 0; i < n; i++)
    for (uint8_t j = i + 1; j < n; j++)
      if (v[j] < v[i]) { float t = v[i]; v[i] = v[j]; v[j] = t; }
  return v[n / 2];
}

State classify(float level) {
  switch (state) {
    case HIGH_LEVEL:
      if (level >= LEVEL_RED - HYSTERESIS) return HIGH_LEVEL;
      break;
    case MEDIUM:
      if (level >= LEVEL_RED) return HIGH_LEVEL;
      if (level >= LEVEL_YELLOW - HYSTERESIS) return MEDIUM;
      return SAFE;
    case SAFE:
      break;
  }
  if (level >= LEVEL_RED) return HIGH_LEVEL;
  if (level >= LEVEL_YELLOW) return MEDIUM;
  return SAFE;
}

void setLeds(State s) {
  digitalWrite(PIN_GREEN,  s == SAFE);
  digitalWrite(PIN_YELLOW, s == MEDIUM);
  digitalWrite(PIN_RED,    s == HIGH_LEVEL);
}

void printLine(uint8_t row, const char *text) {
  char buf[17];
  snprintf(buf, sizeof(buf), "%-16s", text);
  lcd.setCursor(0, row);
  lcd.print(buf);
}

void showSensorError() {
  digitalWrite(PIN_GREEN, LOW);
  digitalWrite(PIN_YELLOW, LOW);
  digitalWrite(PIN_RED, LOW);
  buzzer(false);
  printLine(0, "Sensor error!");
  printLine(1, "Check wiring");
}

void setup() {
  pinMode(PIN_BUZZER, OUTPUT);
  buzzer(false);                       // ปิดเสียงทันทีตอนบูต
  pinMode(PIN_TRIG, OUTPUT);
  pinMode(PIN_ECHO, INPUT);
  pinMode(PIN_GREEN, OUTPUT);
  pinMode(PIN_YELLOW, OUTPUT);
  pinMode(PIN_RED, OUTPUT);

  Wire.begin(PIN_SDA, PIN_SCL);
  lcd.init();
  lcd.backlight();
  printLine(0, "Water Level");
  printLine(1, "Starting...");
  delay(1000);
}

void loop() {
  unsigned long now = millis();

  if (now - lastMeasure >= MEASURE_INTERVAL) {
    lastMeasure = now;

    float distance = readDistanceMedian();
    if (distance < 0) {
      showSensorError();
      state = SAFE;
      return;
    }

    float level = TANK_HEIGHT_CM - distance;
    level = constrain(level, 0, TANK_HEIGHT_CM);
    int percent = (int)(level * 100.0 / TANK_HEIGHT_CM + 0.5);

    state = classify(level);
    setLeds(state);

    char line1[17];
    int whole = (int)level;
    int tenth = (int)((level - whole) * 10);
    snprintf(line1, sizeof(line1), "Lv:%d.%dcm %d%%", whole, tenth, percent);
    printLine(0, line1);

    if (state == SAFE)        printLine(1, "Status: SAFE");
    else if (state == MEDIUM) printLine(1, "Status: MEDIUM");
    else                      printLine(1, "!! TOO HIGH !!");
  }

  if (state == HIGH_LEVEL) {
    if (now - lastBeep >= BEEP_INTERVAL) {
      lastBeep = now;
      beepOn = !beepOn;
      buzzer(beepOn);
    }
  } else {
    beepOn = false;
    buzzer(false);
  }
}
