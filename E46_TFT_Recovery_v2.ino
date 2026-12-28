// E46 330Ci | ST7735 | recuperación periódica por software
// Conserva las constantes de la copia original, incluido el descuento de 10 PSI.
// Calibración pendiente de verificar. No usar como única alarma de lubricación.
// El comando T de banco simula la pérdida de estado, no una caída de alimentación.
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>
#include <math.h>

#define TFT_CS 1
#define TFT_RST 2
#define TFT_DC 40
#define TFT_MOSI 41
#define TFT_SCK 42
#define PIN_TEMP 4
#define PIN_PRESSURE 5
#define BUZZER_PIN 16
#define BUZZER_ON LOW
#define BUZZER_OFF HIGH
const bool BUZZER_ENABLED = false;

SPIClass spiTFT(FSPI);
Adafruit_ST7735 tft(&spiTFT, TFT_CS, TFT_DC, TFT_RST);
uint16_t BMW_AMBER, BMW_AMBER_DIM, BMW_AMBER_DARK, BMW_BLUE;

const float R_FIXED = 10000.0;
const float R0 = 47000.0;
const float BETA = 3800.0;
const float TEMP0_K = 298.15;
const int TEMP_OVERSAMPLE = 100;
const float TEMP_ALPHA = 0.2;
float tempFiltered = NAN;
bool tempSensorValid = false;

const float V_DIVIDER_RATIO = 0.7297;
const float PRESS_PSI_MIN = 0.0;
const float PRESS_PSI_MAX = 150.0;
const float PRESS_VOLT_MIN = 0.5;
const float PRESS_VOLT_MAX = 4.5;
const float PRESS_OFFSET_PSI = 0.0;
const float PSI_TO_BAR = 0.0689476;
bool pressureSensorValid = false;
float oilTempC = NAN, oilPressureBar = NAN;
int tempAdcRaw = 0, pressureAdcRaw = 0;

const float TEMP_ALARM_ON = 120.0;
const float TEMP_ALARM_OFF = 117.0;
const float PRESS_ALARM = 0.5;
const unsigned long WARNING_INTERVAL_MS = 1800;
bool tempAlarmActive = false, pressureAlarmActive = false;
bool previousTempAlarm = false, previousPressureAlarm = false;
bool alarmsInitialized = false;
unsigned long lastSustainedWarning = 0;
unsigned long lastSensorRead = 0, lastScreenUpdate = 0, lastSerialUpdate = 0;
const unsigned long SENSOR_INTERVAL_MS = 200;
const unsigned long SCREEN_INTERVAL_MS = 200;
const unsigned long SERIAL_INTERVAL_MS = 1000;

void buzzerOff() { digitalWrite(BUZZER_PIN, BUZZER_OFF); }
void playTone(int frequency, int durationMs) {
  if (!BUZZER_ENABLED) { buzzerOff(); return; }
  int halfPeriodUs = 1000000 / frequency / 2;
  unsigned long startTime = millis();
  while (millis() - startTime < durationMs) {
    digitalWrite(BUZZER_PIN, BUZZER_ON);
    delayMicroseconds(halfPeriodUs);
    digitalWrite(BUZZER_PIN, BUZZER_OFF);
    delayMicroseconds(halfPeriodUs);
  }
  buzzerOff();
}
void limitReachedSound() {
  if (!BUZZER_ENABLED) return;
  playTone(2000, 180);
}
void sustainedWarningSound() {
  if (!BUZZER_ENABLED) return;
  playTone(1000, 120);
  delay(110);
  playTone(1000, 120);
}

float readTempC() {
  long adcSum = 0;
  for (int i = 0; i < TEMP_OVERSAMPLE; i++) {
    adcSum += analogRead(PIN_TEMP);
    delayMicroseconds(100);
  }
  float adc = (float)adcSum / TEMP_OVERSAMPLE;
  tempAdcRaw = (int)adc;
  float v = adc * 3.3 / 4095.0;
  if (v < 0.05 || v > 3.25) return NAN;
  float rNTC = R_FIXED * (3.3 / v - 1.0);
  if (rNTC < 100.0 || rNTC > 1000000.0) return NAN;
  float tempK = 1.0 / ((1.0 / TEMP0_K) + (1.0 / BETA) * log(rNTC / R0));
  float tempC = tempK - 273.15;
  if (tempC < -20.0 || tempC > 200.0) return NAN;
  return tempC;
}
float readPressureBar() {
  pressureAdcRaw = analogRead(PIN_PRESSURE);
  float v_adc = pressureAdcRaw * 3.3 / 4095.0;
  float v_sensor = v_adc / V_DIVIDER_RATIO;
  if (v_sensor < 0.3 || v_sensor > 5.0) return NAN;
  float psi = PRESS_PSI_MIN + (v_sensor - PRESS_VOLT_MIN) *
    (PRESS_PSI_MAX - PRESS_PSI_MIN) / (PRESS_VOLT_MAX - PRESS_VOLT_MIN);
  psi -= PRESS_OFFSET_PSI;
  if (psi < 0.0) psi = 0.0;
  return psi * PSI_TO_BAR;
}
void updateSensors() {
  float newTemp = readTempC();
  tempSensorValid = !isnan(newTemp);
  if (tempSensorValid) {
    if (isnan(tempFiltered)) tempFiltered = newTemp;
    else tempFiltered = TEMP_ALPHA * newTemp + (1.0 - TEMP_ALPHA) * tempFiltered;
    oilTempC = tempFiltered;
  } else {
    oilTempC = NAN;
    tempFiltered = NAN;
  }
  float newPressure = readPressureBar();
  pressureSensorValid = !isnan(newPressure);
  if (pressureSensorValid) oilPressureBar = newPressure;
  else oilPressureBar = NAN;
}
void updateAlarms() {
  if (!tempSensorValid) tempAlarmActive = false;
  else {
    if (!tempAlarmActive && oilTempC >= TEMP_ALARM_ON) tempAlarmActive = true;
    if (tempAlarmActive && oilTempC <= TEMP_ALARM_OFF) tempAlarmActive = false;
  }
  if (!pressureSensorValid) pressureAlarmActive = false;
  else pressureAlarmActive = oilPressureBar < PRESS_ALARM;
  if (!alarmsInitialized) {
    previousTempAlarm = tempAlarmActive;
    previousPressureAlarm = pressureAlarmActive;
    alarmsInitialized = true;
    if (tempAlarmActive || pressureAlarmActive) lastSustainedWarning = millis();
    return;
  }
  bool newTempAlarm = tempAlarmActive && !previousTempAlarm;
  bool newPressureAlarm = pressureAlarmActive && !previousPressureAlarm;
  if (newTempAlarm || newPressureAlarm) {
    limitReachedSound();
    lastSustainedWarning = millis();
  }
  previousTempAlarm = tempAlarmActive;
  previousPressureAlarm = pressureAlarmActive;
}
void updateSustainedWarning() {
  if (!BUZZER_ENABLED) return;
  bool anyAlarm = tempAlarmActive || pressureAlarmActive;
  if (!anyAlarm) return;
  unsigned long now = millis();
  if (now - lastSustainedWarning >= WARNING_INTERVAL_MS) {
    lastSustainedWarning = now;
    sustainedWarningSound();
  }
}

// Imagen completa en RAM. Si falta memoria, dibujar directamente.
GFXcanvas16 frame(160, 128);
Adafruit_GFX &panel = frame.getBuffer() ? static_cast<Adafruit_GFX&>(frame)
                                       : static_cast<Adafruit_GFX&>(tft);
void drawRoundDot(int cx, int cy, uint16_t color) {
  panel.drawPixel(cx, cy - 1, color);
  panel.drawFastHLine(cx - 1, cy, 3, color);
  panel.drawPixel(cx, cy + 1, color);
}
#define SEG_A 0b0000001
#define SEG_B 0b0000010
#define SEG_C 0b0000100
#define SEG_D 0b0001000
#define SEG_E 0b0010000
#define SEG_F 0b0100000
#define SEG_G 0b1000000
const uint8_t DIGITS[10] = {
  SEG_A | SEG_B | SEG_C | SEG_D | SEG_E | SEG_F,
  SEG_B | SEG_C,
  SEG_A | SEG_B | SEG_D | SEG_E | SEG_G,
  SEG_A | SEG_B | SEG_C | SEG_D | SEG_G,
  SEG_B | SEG_C | SEG_F | SEG_G,
  SEG_A | SEG_C | SEG_D | SEG_F | SEG_G,
  SEG_A | SEG_C | SEG_D | SEG_E | SEG_F | SEG_G,
  SEG_A | SEG_B | SEG_C,
  SEG_A | SEG_B | SEG_C | SEG_D | SEG_E | SEG_F | SEG_G,
  SEG_A | SEG_B | SEG_C | SEG_D | SEG_F | SEG_G
};
void horizontalDots(int x, int y, uint16_t color) {
  for (int i = 0; i < 4; i++) drawRoundDot(x + i * 4, y, color);
}
void verticalDots(int x, int y, uint16_t color) {
  for (int i = 0; i < 4; i++) drawRoundDot(x, y + i * 4, color);
}
void draw7SegmentChar(char c, int x, int y, uint16_t color) {
  if (c == '.') { drawRoundDot(x + 1, y + 28, color); return; }
  if (c == '-') { horizontalDots(x + 2, y + 14, color); return; }
  if (c < '0' || c > '9') return;
  uint8_t segments = DIGITS[c - '0'];
  int left = x, right = x + 15;
  int top = y, middle = y + 14, bottom = y + 28;
  if (segments & SEG_A) horizontalDots(x + 2, top, color);
  if (segments & SEG_B) verticalDots(right, y + 2, color);
  if (segments & SEG_C) verticalDots(right, middle + 2, color);
  if (segments & SEG_D) horizontalDots(x + 2, bottom, color);
  if (segments & SEG_E) verticalDots(left, middle + 2, color);
  if (segments & SEG_F) verticalDots(left, y + 2, color);
  if (segments & SEG_G) horizontalDots(x + 2, middle, color);
}
void draw7SegmentText(const char* text, int x, int y, uint16_t color) {
  int cursorX = x;
  while (*text) {
    draw7SegmentChar(*text, cursorX, y, color);
    if (*text == '.') cursorX += 6;
    else cursorX += 21;
    text++;
  }
}
void drawBMWLogo(int cx, int cy, int r) {
  if (r < 10) return;
  tft.fillCircle(cx, cy, r, ST77XX_WHITE);
  tft.fillCircle(cx, cy, r - 2, ST77XX_BLACK);
  int innerR = r - 9;
  for (int y = -innerR; y <= innerR; y++) {
    for (int x = -innerR; x <= innerR; x++) {
      if (x * x + y * y <= innerR * innerR) {
        uint16_t color;
        if ((x < 0 && y < 0) || (x >= 0 && y >= 0)) color = BMW_BLUE;
        else color = ST77XX_WHITE;
        tft.drawPixel(cx + x, cy + y, color);
      }
    }
  }
  tft.drawFastVLine(cx, cy - innerR, innerR * 2, ST77XX_BLACK);
  tft.drawFastHLine(cx - innerR, cy, innerR * 2, ST77XX_BLACK);
  tft.drawCircle(cx, cy, innerR, ST77XX_WHITE);
  tft.drawCircle(cx, cy, r, ST77XX_WHITE);
}
void showSplash() {
  tft.fillScreen(ST77XX_BLACK);
  for (int r = 10; r <= 28; r += 2) {
    tft.fillScreen(ST77XX_BLACK);
    drawBMWLogo(80, 42, r);
    delay(35);
  }
  tft.setTextColor(BMW_AMBER);
  tft.setTextSize(2);
  const char* splashText = "BMW";
  int16_t x1, y1;
  uint16_t w, h;
  tft.getTextBounds(splashText, 0, 0, &x1, &y1, &w, &h);
  tft.setCursor((tft.width() - w) / 2 - x1, 82);
  tft.print(splashText);
  for (int width = 0; width <= 100; width += 4) {
    tft.drawFastHLine(30, 108, width, BMW_AMBER);
    delay(10);
  }
  delay(800);
  tft.fillScreen(ST77XX_BLACK);
}
void drawStaticScreen() {
  panel.fillScreen(ST77XX_BLACK);
  panel.setTextColor(BMW_AMBER_DIM);
  panel.setTextSize(1);
  panel.setCursor(8, 7);
  panel.print("OIL TEMP");
  panel.drawCircle(85, 27, 2, BMW_AMBER);
  panel.setTextColor(BMW_AMBER);
  panel.setTextSize(2);
  panel.setCursor(92, 31);
  panel.print("C");
  panel.drawFastHLine(8, 61, 144, BMW_AMBER_DARK);
  panel.setTextColor(BMW_AMBER_DIM);
  panel.setTextSize(1);
  panel.setCursor(8, 65);
  panel.print("OIL PRESS");
  panel.setCursor(105, 106);
  panel.print("BAR");
  panel.drawFastHLine(8, 117, 144, BMW_AMBER_DARK);
}
void drawAlarmIndicators() {
  panel.fillRect(130, 6, 28, 10, ST77XX_BLACK);
  panel.fillRect(130, 64, 28, 10, ST77XX_BLACK);
  panel.setTextSize(1);
  panel.setTextColor(BMW_AMBER);
  if (tempAlarmActive) { panel.setCursor(139, 7); panel.print("!"); }
  if (pressureAlarmActive) { panel.setCursor(139, 65); panel.print("!"); }
}
void updateScreen() {
  panel.fillRect(0, 19, 82, 40, ST77XX_BLACK);
  char tempBuffer[8];
  if (!tempSensorValid || isnan(oilTempC)) strcpy(tempBuffer, "---");
  else snprintf(tempBuffer, sizeof(tempBuffer), "%d", (int)lroundf(oilTempC));
  draw7SegmentText(tempBuffer, 8, 26, BMW_AMBER);
  panel.fillRect(0, 76, 100, 39, ST77XX_BLACK);
  char pressureBuffer[10];
  if (!pressureSensorValid || isnan(oilPressureBar)) strcpy(pressureBuffer, "---");
  else snprintf(pressureBuffer, sizeof(pressureBuffer), "%.1f", oilPressureBar);
  draw7SegmentText(pressureBuffer, 8, 80, BMW_AMBER);
  drawAlarmIndicators();
}
void printDebug() {
  Serial.print("TEMP ADC="); Serial.print(tempAdcRaw);
  Serial.print(" | TEMP V="); Serial.print(tempAdcRaw * 3.3 / 4095.0, 3);
  Serial.print(" | TEMP=");
  if (tempSensorValid) { Serial.print(oilTempC, 1); Serial.print(" C"); }
  else Serial.print("ERR");
  Serial.print(" | PRESS ADC="); Serial.print(pressureAdcRaw);
  Serial.print(" | PRESS V="); Serial.print(pressureAdcRaw * 3.3 / 4095.0, 3);
  Serial.print(" | PRESS=");
  if (pressureSensorValid) { Serial.print(oilPressureBar, 2); Serial.print(" bar"); }
  else Serial.print("ERR");
  Serial.print(" | TEMP_ALARM="); Serial.print(tempAlarmActive ? "ON" : "OFF");
  Serial.print(" | PRESS_ALARM="); Serial.println(pressureAlarmActive ? "ON" : "OFF");
}
// Recuperación sin lectura SPI. LED conectado permanentemente a 3V3.
// No se puede detectar un panel blanco ni verificar que acepte los comandos.
// La cadencia de 1 s coincide con cinco ciclos de pantalla de 200 ms.
const uint32_t TFT_SYNC_MS = 1000;
const uint32_t TFT_WAKE_MS = 150;
uint32_t tftWakeStart = 0;
uint32_t tftReadyAt = 0;
bool tftWaiting = false;
bool testReset = false;

void paintPanel(bool full) {
  if (full || frame.getBuffer()) drawStaticScreen();
  updateScreen();
  if (frame.getBuffer()) tft.drawRGBBitmap(0, 0, frame.getBuffer(), 160, 128);
}

void servicePanel(uint32_t now) {
  // Prueba de banco opcional. Enviar T a 115200 para resetear solo la TFT.
  if (Serial.available() && Serial.read() == 'T' && !testReset && !tftWaiting) {
    digitalWrite(TFT_RST, LOW);
    testReset = true;
    tftReadyAt = now;
    return;
  }
  if (testReset) {
    if (uint32_t(now - tftReadyAt) < 30) return;
    digitalWrite(TFT_RST, HIGH);
    testReset = false;
    tftReadyAt = now;
    tftWakeStart = now - TFT_SYNC_MS;
    return;
  }
  if (uint32_t(now - tftReadyAt) < TFT_WAKE_MS) return;
  if (tftWaiting) {
    if (uint32_t(now - tftWakeStart) < TFT_WAKE_MS) return;
    // Salir del modo parcial y de bajo color. Restaurar RGB565 y orientación.
    tft.sendCommand(0x13, static_cast<uint8_t *>(nullptr), 0); // NORON
    tft.sendCommand(0x38, static_cast<uint8_t *>(nullptr), 0); // IDMOFF
    tft.sendCommand(0x20, static_cast<uint8_t *>(nullptr), 0); // INVOFF
    uint8_t format = 0x05;
    tft.sendCommand(0x3A, &format, 1);
    tft.setRotation(1);
    paintPanel(true);
    tft.sendCommand(0x29, static_cast<uint8_t *>(nullptr), 0); // DISPON después de enviar la imagen
    tftWaiting = false;
    lastScreenUpdate = now;
    return;
  }
  if (uint32_t(now - tftWakeStart) >= TFT_SYNC_MS) {
    tft.sendCommand(0x11, static_cast<uint8_t *>(nullptr), 0); // SLPOUT, ignorado si ya está despierta
    tftWakeStart = now;
    tftWaiting = true;
    return;
  }
  if (uint32_t(now - lastScreenUpdate) >= SCREEN_INTERVAL_MS) {
    lastScreenUpdate = now;
    paintPanel(false);
  }
}

void setup() {
  pinMode(BUZZER_PIN, OUTPUT);
  buzzerOff();
  Serial.begin(115200);
  delay(1200);
  pinMode(PIN_TEMP, INPUT);
  pinMode(PIN_PRESSURE, INPUT);
  analogReadResolution(12);
  analogSetPinAttenuation(PIN_TEMP, ADC_11db);
  analogSetPinAttenuation(PIN_PRESSURE, ADC_11db);
  pinMode(TFT_RST, OUTPUT);
  digitalWrite(TFT_RST, HIGH); delay(100);
  digitalWrite(TFT_RST, LOW); delay(250);
  digitalWrite(TFT_RST, HIGH); delay(500);
  spiTFT.begin(TFT_SCK, -1, TFT_MOSI, TFT_CS);
  tft.initR(INITR_BLACKTAB);
  tft.setRotation(1);
  tft.setTextWrap(false);
  BMW_AMBER = tft.color565(255, 80, 0);
  BMW_AMBER_DIM = tft.color565(170, 53, 0);
  BMW_AMBER_DARK = tft.color565(90, 28, 0);
  BMW_BLUE = tft.color565(0, 95, 180);
  showSplash();
  updateSensors();
  updateAlarms();
  panel.setTextWrap(false);
  paintPanel(true);
  tftReadyAt = tftWakeStart = millis();
  unsigned long now = millis();
  lastSensorRead = now;
  lastScreenUpdate = now;
  lastSerialUpdate = now;
}
void loop() {
  unsigned long now = millis();
  if (now - lastSensorRead >= SENSOR_INTERVAL_MS) {
    lastSensorRead = now;
    updateSensors();
    updateAlarms();
  }
  updateSustainedWarning();
  servicePanel(millis());
  if (now - lastSerialUpdate >= SERIAL_INTERVAL_MS) {
    lastSerialUpdate = now;
    printDebug();
  }
}
