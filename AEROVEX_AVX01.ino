/*
 * AEROVEX AVX-01 / Smart Ventilating System
 * Firmware 2.0 | Arduino IDE, classic ESP32 DevKit (ESP32-WROOM-32)
 * Arduino-ESP32 core 3.x (IDF 5.x) | Wiring Diagram V1.1, 18 Dec 2026
 *
 * DHT22: GPIO4; MQ135 AO via 10k/10k divider: GPIO34
 * LCD 16x2 I2C through 3.3/5V level shifter: SDA21/SCL22
 * GPIO26 -> BC547 Q1 -> active-LOW relay IN, COM-NO -> 12V fan
 * GPIO25 -> BC547 Q2 -> passive buzzer; GPIO27 -> yellow LED
 * GPIO32 -> push button NO -> GND (INPUT_PULLUP)
 *
 * ADC readings are relative mV measured at GPIO34, NOT ppm or AQI.
 * This educational prototype is not a certified gas/safety alarm.
 */

#include <Arduino.h>
#include <Wire.h>
#include <DHT.h>
#include <hd44780.h>
#include <hd44780ioClass/hd44780_I2Cexp.h>
#include <Preferences.h>
#include <esp_arduino_version.h>
#include <esp_task_wdt.h>
#include <esp_system.h>
#include <esp_err.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#if ESP_ARDUINO_VERSION_MAJOR < 3
#error "Use ESP32 by Espressif Systems board package 3.x, not 2.x."
#endif

// ================= 1. KONFIGURASI =================
constexpr uint8_t PIN_DHT = 4;
constexpr uint8_t PIN_MQ = 34;
constexpr uint8_t PIN_SDA = 21;
constexpr uint8_t PIN_SCL = 22;
constexpr uint8_t PIN_RELAY = 26;
constexpr uint8_t PIN_BUZZER = 25;
constexpr uint8_t PIN_LED = 27;
constexpr uint8_t PIN_BUTTON = 32;

// Diagram V1.1: GPIO HIGH -> Q1 ON -> module IN LOW -> COM-NO closes.
// Change only after verifying the actual hardware topology.
constexpr bool RELAY_ACTIVE_LOW = false;

// Hysteresis: ON at upper threshold; OFF at lower threshold.
constexpr float TEMP_ON = 30.0f, TEMP_OFF = 28.0f;
constexpr float TEMP_ALARM = 35.0f, TEMP_ALARM_OFF = 33.0f;
constexpr float HUM_ON = 75.0f, HUM_OFF = 70.0f;
constexpr float HUM_ALARM = 85.0f, HUM_ALARM_OFF = 80.0f;
constexpr int32_t MQ_DEFAULT_BASELINE_MV = 600; // DEMO, must calibrate
constexpr int32_t MQ_ON_DELTA = 250, MQ_OFF_DELTA = 120;
constexpr int32_t MQ_ALARM_DELTA = 600, MQ_ALARM_OFF_DELTA = 400;
constexpr int32_t MQ_MIN_VALID_MV = 1, MQ_MAX_VALID_MV = 2700;
constexpr int32_t MQ_BASELINE_MIN_MV = 1, MQ_BASELINE_MAX_MV = 2500;
constexpr uint32_t MQ_WARMUP_MS = 180000UL; // demo boot warm-up only
constexpr uint8_t ADC_SAMPLES = 16;
constexpr uint8_t CAL_SAMPLES = 8;
constexpr int32_t CAL_MAX_SPREAD_MV = 60;

constexpr uint32_t TIMER_HZ = 1000000UL; // 1 MHz, 1 tick = 1 us
constexpr uint32_t SAMPLE_MS = 2500UL;
constexpr uint64_t TIMER_ALARM_TICKS = uint64_t(TIMER_HZ) * SAMPLE_MS / 1000;
constexpr uint32_t LCD_REFRESH_MS = 500;
constexpr uint32_t BUTTON_DEBOUNCE_MS = 35;
constexpr uint32_t BUTTON_LONG_MS = 1000;
constexpr uint32_t PWM_HZ = 2000;
constexpr uint8_t PWM_BITS = 8;
constexpr uint32_t PWM_DUTY = 128; // 50% of 256 ticks
constexpr uint32_t ALARM_ON_MS = 300, ALARM_PERIOD_MS = 600;
constexpr uint32_t FAULT_ON_MS = 100, FAULT_PERIOD_MS = 2000;
constexpr uint32_t NVS_SAVE_MS = 300000; // 5 minutes; not every sample
constexpr uint32_t WDT_TIMEOUT_MS = 5000;
constexpr uint32_t TEST_ALARM_MS = 3000;
constexpr uint32_t FAN_TEST_HALF_MS = 3000;

// ================= 2. STATE =================
enum class Mode : uint8_t { AUTO, BOOST };
enum class AlarmPattern : uint8_t { QUIET, FAULT, HAZARD };

struct StoredState {
  uint32_t magic;
  int32_t baselineMv;
  uint64_t fanRuntimeMs;
  uint32_t fanStarts;
  uint8_t baselineCalibrated;
  uint8_t reserved[3];
};
constexpr uint32_t NVS_MAGIC = 0x41565832UL; // AVX2
StoredState stored = {NVS_MAGIC, MQ_DEFAULT_BASELINE_MV, 0, 0, 0, {0,0,0}};
Preferences prefs;
bool nvsOK = false, nvsDirty = false;
uint32_t lastNvsAttempt = 0;

DHT dht(PIN_DHT, DHT22);
hd44780_I2Cexp lcd;
bool lcdOK = false, pwmOK = false, wdtOK = false;
bool dhtOK = false, mqReady = false, mqValid = false, sampled = false;
bool tempReq = false, humReq = false, mqReq = false;
bool tempHigh = false, humHigh = false, mqHigh = false;
bool fanOn = false, alarmOn = false, sensorFault = false;
float temperature = NAN, humidity = NAN;
int32_t mqMv = 0, mqDelta = 0;
int32_t calWindow[CAL_SAMPLES] = {};
uint8_t calCount = 0, calHead = 0;

Mode mode = Mode::AUTO;
bool mqPage = false, displayDirty = true;
char lastLCD[2][17] = {{0}, {0}};
uint32_t bootAt = 0, lastSampleAt = 0, lastDisplayAt = 0;
uint32_t lastRuntimeAt = 0;
uint32_t sampleCount = 0;
bool timerFallbackLogged = false;

hw_timer_t* sampleTimer = nullptr;
portMUX_TYPE timerMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t timerInterruptCount = 0;
uint32_t lastHandledTimerCount = 0;

portMUX_TYPE buttonMux = portMUX_INITIALIZER_UNLOCKED;
volatile uint32_t buttonInterruptCount = 0;
uint32_t handledButtonCount = 0;
bool buttonRaw = HIGH, buttonStable = HIGH;
bool buttonDebouncing = false, buttonTracking = false, longFired = false;
uint32_t buttonChangedAt = 0, buttonPressedAt = 0;

AlarmPattern currentPattern = AlarmPattern::QUIET;
uint32_t patternStartedAt = 0, alarmTestAt = 0, fanTestAt = 0;
bool alarmPhase = false, alarmTest = false, fanTest = false;

char rxLine[64];
size_t rxLen = 0;
bool rxOverflow = false;

// Explicit prototypes avoid Arduino's automatic prototype edge cases.
void refreshControl(uint32_t now);
void setMode(Mode newMode);
void showHelp();
void logStatus();
bool saveState(bool announce);

// ================= 3. INTERRUPTS =================
// No Serial/LCD/DHT/ADC/delay inside either ISR.
void IRAM_ATTR onSampleTimer() {
  portENTER_CRITICAL_ISR(&timerMux);
  ++timerInterruptCount;
  portEXIT_CRITICAL_ISR(&timerMux);
}
void IRAM_ATTR onButtonChange() {
  portENTER_CRITICAL_ISR(&buttonMux);
  ++buttonInterruptCount;
  portEXIT_CRITICAL_ISR(&buttonMux);
}
uint32_t getTimerCount() {
  portENTER_CRITICAL(&timerMux);
  uint32_t count = timerInterruptCount;
  portEXIT_CRITICAL(&timerMux);
  return count;
}
uint32_t getButtonCount() {
  portENTER_CRITICAL(&buttonMux);
  uint32_t count = buttonInterruptCount;
  portEXIT_CRITICAL(&buttonMux);
  return count;
}
void initSampleTimer() {
  sampleTimer = timerBegin(TIMER_HZ);
  if (!sampleTimer) {
    Serial.println("# TIMER init failed; millis fallback active");
    return;
  }
  timerAttachInterrupt(sampleTimer, &onSampleTimer);
  timerAlarm(sampleTimer, TIMER_ALARM_TICKS, true, 0);
  Serial.println("# Hardware timer: 1 MHz, alarm every 2500 ms");
}

// ================= 4. NVS / COUNTER =================
void loadState() {
  nvsOK = prefs.begin("aerovex", false);
  if (!nvsOK) {
    Serial.println("# NVS unavailable; defaults used, saving disabled");
    return;
  }
  StoredState candidate = {};
  if (prefs.getBytesLength("state") == sizeof(candidate) &&
      prefs.getBytes("state", &candidate, sizeof(candidate)) == sizeof(candidate) &&
      candidate.magic == NVS_MAGIC &&
      candidate.baselineMv >= MQ_BASELINE_MIN_MV &&
      candidate.baselineMv <= MQ_BASELINE_MAX_MV &&
      candidate.baselineCalibrated <= 1) {
    stored = candidate;
    Serial.println("# Stored calibration and fan counters loaded");
  } else {
    Serial.println("# No compatible saved data; demo baseline 600 mV");
  }
}
bool saveState(bool announce) {
  if (!nvsOK) {
    if (announce) Serial.println("# SAVE FAIL: NVS unavailable");
    return false;
  }
  if (!nvsDirty) {
    if (announce) Serial.println("# SAVE: no new data");
    return true;
  }
  lastNvsAttempt = millis();
  bool ok = prefs.putBytes("state", &stored, sizeof(stored)) == sizeof(stored);
  if (ok) nvsDirty = false;
  if (announce || !ok) Serial.println(ok ? "# SAVE OK" : "# SAVE FAIL");
  return ok;
}
// Counts elapsed command-ON time, not measured fan RPM or airflow.
void accountRuntime(uint32_t now) {
  const uint32_t elapsed = now - lastRuntimeAt; // rollover-safe
  lastRuntimeAt = now;
  if (fanOn && elapsed != 0) {
    stored.fanRuntimeMs += elapsed;
    nvsDirty = true;
  }
}

// ================= 5. SENSOR & ADC =================
bool hysteresis(bool previous, float value, float high, float low) {
  if (value >= high) return true;
  if (value <= low) return false;
  return previous;
}
void readSensors(uint32_t now) {
  temperature = dht.readTemperature();
  humidity = dht.readHumidity();
  dhtOK = isfinite(temperature) && isfinite(humidity) &&
          temperature >= -40.0f && temperature <= 80.0f &&
          humidity >= 0.0f && humidity <= 100.0f;

  uint32_t totalMv = 0;
  for (uint8_t i = 0; i < ADC_SAMPLES; ++i) {
    totalMv += analogReadMilliVolts(PIN_MQ);
  }
  mqMv = int32_t((totalMv + ADC_SAMPLES / 2) / ADC_SAMPLES);
  mqDelta = mqMv - stored.baselineMv;
  // Invalid range is a plausibility check, not proof of sensor disconnection.
  mqValid = mqMv >= MQ_MIN_VALID_MV && mqMv <= MQ_MAX_VALID_MV;
  mqReady = mqReady || (uint32_t)(now - bootAt) >= MQ_WARMUP_MS;
  if (mqReady && mqValid) {
    calWindow[calHead] = mqMv;
    calHead = (calHead + 1) % CAL_SAMPLES;
    if (calCount < CAL_SAMPLES) ++calCount;
  } else {
    calCount = 0;
    calHead = 0;
  }
  sampled = true;
  ++sampleCount;
}

void evaluateSensors() {
  if (dhtOK) {
    tempReq = hysteresis(tempReq, temperature, TEMP_ON, TEMP_OFF);
    humReq = hysteresis(humReq, humidity, HUM_ON, HUM_OFF);
    tempHigh = hysteresis(tempHigh, temperature, TEMP_ALARM, TEMP_ALARM_OFF);
    humHigh = hysteresis(humHigh, humidity, HUM_ALARM, HUM_ALARM_OFF);
  } else {
    tempReq = humReq = tempHigh = humHigh = false;
  }
  if (mqReady && mqValid) {
    mqReq = hysteresis(mqReq, mqDelta, MQ_ON_DELTA, MQ_OFF_DELTA);
    mqHigh = hysteresis(mqHigh, mqDelta, MQ_ALARM_DELTA, MQ_ALARM_OFF_DELTA);
  } else {
    mqReq = mqHigh = false;
  }
  alarmOn = tempHigh || humHigh || mqHigh;
  sensorFault = sampled && (!dhtOK || (mqReady && !mqValid));
}

// ================= 6. RELAY / MODE / FAN TEST =================
void applyRelay(bool on) {
  digitalWrite(PIN_RELAY, (on != RELAY_ACTIVE_LOW) ? HIGH : LOW);
}
void setFan(bool on, uint32_t now) {
  if (fanOn == on) return;
  accountRuntime(now);
  fanOn = on;
  applyRelay(on);
  if (on) {
    ++stored.fanStarts;
    nvsDirty = true;
  }
  displayDirty = true;
}
// An alarm or invalid sensor cancels an active manual fan test.
void refreshControl(uint32_t now) {
  if (fanTest && (alarmOn || sensorFault || (uint32_t)(now - fanTestAt) >= 2 * FAN_TEST_HALF_MS)) {
    fanTest = false;
    displayDirty = true;
  }
  const bool autoDemand = tempReq || humReq || mqReq || alarmOn;
  bool demand = mode == Mode::BOOST || autoDemand;
  if (fanTest) demand = (uint32_t)(now - fanTestAt) < FAN_TEST_HALF_MS;
  setFan(demand, now);
}
void setMode(Mode newMode) {
  mode = newMode;
  fanTest = false;
  displayDirty = true;
  refreshControl(millis());
  Serial.println(mode == Mode::AUTO ? "# MODE AUTO" : "# MODE BOOST");
}

// ================= 7. PUSH BUTTON / DEBOUNCE =================
void serviceButton(uint32_t now) {
  const uint32_t observed = getButtonCount();
  if (observed != handledButtonCount) {
    handledButtonCount = observed;
    buttonRaw = digitalRead(PIN_BUTTON);
    buttonChangedAt = now;
    buttonDebouncing = true;
  }
  if (buttonDebouncing && (uint32_t)(now - buttonChangedAt) >= BUTTON_DEBOUNCE_MS) {
    const bool level = digitalRead(PIN_BUTTON);
    if (level != buttonRaw) {
      buttonRaw = level;
      buttonChangedAt = now;
    } else {
      buttonDebouncing = false;
      if (level != buttonStable) {
        buttonStable = level;
        if (level == LOW) {
          buttonPressedAt = now;
          buttonTracking = true;
          longFired = false;
        } else if (buttonTracking) {
          // If loop resumed only on release, classify by duration too.
          if (!longFired && (uint32_t)(now - buttonPressedAt) >= BUTTON_LONG_MS) {
            setMode(mode == Mode::AUTO ? Mode::BOOST : Mode::AUTO);
          } else if (!longFired) {
            mqPage = !mqPage;
            displayDirty = true;
            Serial.println(mqPage ? "# LCD PAGE MQ135" : "# LCD PAGE DHT22");
          }
          buttonTracking = false;
        }
      }
    }
  }
  if (buttonTracking && buttonStable == LOW && !longFired &&
      !buttonDebouncing && (uint32_t)(now - buttonPressedAt) >= BUTTON_LONG_MS) {
    longFired = true; // once per long hold; release won't change LCD page
    setMode(mode == Mode::AUTO ? Mode::BOOST : Mode::AUTO);
  }
}

// ================= 8. PWM + YELLOW LED =================
void setAlarmPhase(bool on) {
  if (on == alarmPhase) return;
  alarmPhase = on;
  if (pwmOK) {
    // Hardware LEDC produces a 2 kHz waveform during the ON interval.
    // With duty=0, Q2 base remains LOW. The fan never receives PWM.
    ledcWrite(PIN_BUZZER, on ? PWM_DUTY : 0);
  }
  digitalWrite(PIN_LED, on ? HIGH : LOW);
}
void serviceAlarm(uint32_t now) {
  if (alarmTest && (uint32_t)(now - alarmTestAt) >= TEST_ALARM_MS) {
    alarmTest = false;
    displayDirty = true;
  }
  AlarmPattern desired = AlarmPattern::QUIET;
  if (alarmOn || alarmTest) desired = AlarmPattern::HAZARD;
  else if (sensorFault) desired = AlarmPattern::FAULT;
  if (desired != currentPattern) {
    currentPattern = desired;
    patternStartedAt = now;
    displayDirty = true;
  }
  const uint32_t elapsed = now - patternStartedAt;
  if (desired == AlarmPattern::HAZARD) {
    setAlarmPhase((elapsed % ALARM_PERIOD_MS) < ALARM_ON_MS);
  } else if (desired == AlarmPattern::FAULT) {
    setAlarmPhase((elapsed % FAULT_PERIOD_MS) < FAULT_ON_MS);
  } else {
    setAlarmPhase(false);
  }
}

// ================= 9. LCD I2C =================
void lcdLine(uint8_t row, const char* str) {
  if (!lcdOK) return;
  char line[17];
  snprintf(line, sizeof(line), "%-16.16s", str);
  if (strcmp(line, lastLCD[row]) == 0) return; // no needless I2C traffic
  lcd.setCursor(0, row);
  lcd.print(line);
  memcpy(lastLCD[row], line, sizeof(line));
}
void updateDisplay(uint32_t now) {
  if (!lcdOK) return;
  char line[40];
  if (!mqPage) {
    if (!sampled) lcdLine(0, "AEROVEX AVX-01");
    else if (!dhtOK) lcdLine(0, "DHT22 ERROR");
    else {
      snprintf(line, sizeof(line), "T:%4.1fC H:%3.0f%%", temperature, humidity);
      lcdLine(0, line);
    }
  } else if (!mqReady) {
    uint32_t elapsed = now - bootAt;
    uint32_t remain = elapsed >= MQ_WARMUP_MS ? 0 : (MQ_WARMUP_MS - elapsed + 999) / 1000;
    snprintf(line, sizeof(line), "MQ WARM:%3lus", (unsigned long)remain);
    lcdLine(0, line);
  } else if (!mqValid) {
    lcdLine(0, "MQ ADC ERROR");
  } else {
    // '*' marks the uncalibrated example baseline. Reading is at GPIO34.
    snprintf(line, sizeof(line), "MQ:%4ldmV%c%+4ld",
             (long)mqMv, stored.baselineCalibrated ? ' ' : '*', (long)mqDelta);
    lcdLine(0, line);
  }
  const char* status = alarmOn ? "ALRM" : fanTest || alarmTest ? "TEST" :
                       sensorFault ? "ERR" : !mqReady ? "WARM" : "OK";
  char modeChar = fanTest ? 'T' : mode == Mode::AUTO ? 'A' : 'B';
  snprintf(line, sizeof(line), "%c FAN:%-3s %s", modeChar, fanOn ? "ON" : "OFF", status);
  lcdLine(1, line);
}

// ================= 10. UART / CALIBRATION =================
void logSample(uint32_t now) {
  Serial.printf("%lu,%.1f,%.1f,%ld,%ld,%d,%d,%d,%s,%d,%d,%d,%lu,%lu,%lu,%llu\n",
                (unsigned long)((now - bootAt) / 1000), temperature, humidity,
                (long)mqMv, (long)mqDelta, (int)dhtOK, (int)mqReady, (int)mqValid,
                mode == Mode::AUTO ? "AUTO" : "BOOST", (int)fanOn, (int)alarmOn,
                (int)sensorFault, (unsigned long)getTimerCount(),
                (unsigned long)getButtonCount(), (unsigned long)stored.fanStarts,
                (unsigned long long)(stored.fanRuntimeMs / 1000));
}
void logStatus() {
  accountRuntime(millis());
  Serial.printf("# mode=%s fan_cmd=%s alarm=%s fault=%d lcd=%d pwm=%d wdt=%d nvs=%d\n",
                mode == Mode::AUTO ? "AUTO" : "BOOST", fanOn ? "ON" : "OFF",
                alarmOn ? "HIGH" : "no", (int)sensorFault, (int)lcdOK, (int)pwmOK,
                (int)wdtOK, (int)nvsOK);
  Serial.printf("# T=%.1f C H=%.1f %% DHT_OK=%d MQ=%ld mV baseline=%ld mV delta=%ld mV calibrated=%d ready=%d valid=%d\n",
                temperature, humidity, (int)dhtOK, (long)mqMv, (long)stored.baselineMv,
                (long)mqDelta, (int)stored.baselineCalibrated, (int)mqReady, (int)mqValid);
  Serial.printf("# temp_req=%d hum_req=%d mq_req=%d | timer_irq=%lu button_irq=%lu samples=%lu fan_starts=%lu fan_on_s=%llu\n",
                (int)tempReq, (int)humReq, (int)mqReq, (unsigned long)getTimerCount(),
                (unsigned long)getButtonCount(), (unsigned long)sampleCount,
                (unsigned long)stored.fanStarts, (unsigned long long)(stored.fanRuntimeMs / 1000));
}
void showHelp() {
  Serial.println("# Commands: HELP | STATUS | AUTO | BOOST | PAGE");
  Serial.println("# ALARM_TEST (3s) | FAN_TEST (3s ON + 3s OFF, then restore mode)");
  Serial.println("# CALIBRATE (after warm-up, 8 stable clean-air samples)");
  Serial.println("# BASELINE <mV> (1..2500) | SAVE | WDT_TEST (forces reset)");
  Serial.println("# Button: short press = LCD page, hold >=1 s = AUTO/BOOST");
}
void applyBaseline(int32_t value) {
  stored.baselineMv = value;
  stored.baselineCalibrated = 1;
  nvsDirty = true;
  mqDelta = mqMv - stored.baselineMv;
  mqReq = mqHigh = false;
  evaluateSensors();
  refreshControl(millis());
  displayDirty = true;
  Serial.printf("# Baseline now %ld mV (ADC node); SAVE for immediate persistence\n", (long)value);
}
void calibrate() {
  if (!mqReady || !mqValid || calCount != CAL_SAMPLES) {
    Serial.println("# CALIBRATE rejected: wait for warm-up + 8 valid samples");
    return;
  }
  int32_t minMv = calWindow[0], maxMv = calWindow[0], sum = 0;
  for (uint8_t i = 0; i < CAL_SAMPLES; ++i) {
    if (calWindow[i] < minMv) minMv = calWindow[i];
    if (calWindow[i] > maxMv) maxMv = calWindow[i];
    sum += calWindow[i];
  }
  int32_t ref = (sum + CAL_SAMPLES / 2) / CAL_SAMPLES;
  if (maxMv - minMv > CAL_MAX_SPREAD_MV ||
      ref < MQ_BASELINE_MIN_MV || ref > MQ_BASELINE_MAX_MV) {
    Serial.println("# CALIBRATE rejected: unstable / out-of-range signal");
    return;
  }
  // Human operator must ensure known clean reference air.
  applyBaseline(ref);
}
void processCommand(char* cmd) {
  // Trim and uppercase ASCII safely.
  while (*cmd == ' ' || *cmd == '\t') ++cmd;
  size_t len = strlen(cmd);
  while (len && (cmd[len-1] == ' ' || cmd[len-1] == '\t')) cmd[--len] = '\0';
  for (size_t i = 0; i < len; ++i) cmd[i] = (char)toupper((unsigned char)cmd[i]);
  if (!len) return;
  const uint32_t now = millis();
  if (!strcmp(cmd, "HELP")) showHelp();
  else if (!strcmp(cmd, "STATUS")) logStatus();
  else if (!strcmp(cmd, "AUTO")) setMode(Mode::AUTO);
  else if (!strcmp(cmd, "BOOST")) setMode(Mode::BOOST);
  else if (!strcmp(cmd, "PAGE")) {
    mqPage = !mqPage;
    displayDirty = true;
  }
  else if (!strcmp(cmd, "ALARM_TEST")) {
    alarmTest = true;
    alarmTestAt = now;
    currentPattern = AlarmPattern::QUIET;
    displayDirty = true;
    Serial.println("# Alarm test 3 s: buzzer and LED; fan logic unchanged");
  }
  else if (!strcmp(cmd, "FAN_TEST")) {
    if (!sampled || alarmOn || sensorFault) Serial.println("# FAN_TEST rejected: wait for valid sample, no alarm/fault");
    else {
      fanTest = true;
      fanTestAt = now;
      displayDirty = true;
      refreshControl(now);
      Serial.println("# Fan test 3 s ON, 3 s OFF; restores mode automatically");
    }
  }
  else if (!strcmp(cmd, "CALIBRATE")) calibrate();
  else if (!strncmp(cmd, "BASELINE ", 9)) {
    char* end = nullptr;
    long v = strtol(cmd + 9, &end, 10);
    if (end == cmd + 9 || *end != '\0' ||
        v < MQ_BASELINE_MIN_MV || v > MQ_BASELINE_MAX_MV) {
      Serial.println("# Invalid baseline: use BASELINE 600, range 1..2500");
    } else applyBaseline((int32_t)v);
  }
  else if (!strcmp(cmd, "SAVE")) {
    accountRuntime(now);
    saveState(true);
  }
  else if (!strcmp(cmd, "WDT_TEST")) {
    if (!wdtOK) {
      Serial.println("# WDT_TEST rejected: WDT unavailable");
      return;
    }
    if (alarmOn) {
      Serial.println("# WDT_TEST rejected: high alarm active");
      return;
    }
    fanTest = alarmTest = false;
    setFan(false, now);
    setAlarmPhase(false);
    saveState(true);
    Serial.println("# WDT_TEST: outputs OFF, intentionally stop feeding WDT; reset expected");
    Serial.flush();
    while (true) delay(20); // deliberate test only; do NOT feed WDT
  }
  else Serial.println("# Unknown command. Type HELP");
}
void serviceSerial() {
  // Bounded work, no readStringUntil / blocking serial parser.
  for (uint8_t budget = 0; budget < 64 && Serial.available(); ++budget) {
    int b = Serial.read();
    if (b < 0) break;
    char ch = (char)b;
    if (ch == '\r' || ch == '\n') {
      if (!rxOverflow && rxLen) {
        rxLine[rxLen] = '\0';
        processCommand(rxLine);
      } else if (rxOverflow) Serial.println("# Command too long; discarded");
      rxLen = 0;
      rxOverflow = false;
    } else if (!rxOverflow) {
      if (rxLen < sizeof(rxLine) - 1) rxLine[rxLen++] = ch;
      else rxOverflow = true;
    }
  }
}

// ================= 11. WATCHDOG / RESET =================
void initWatchdog() {
  esp_task_wdt_config_t config = {};
  config.timeout_ms = WDT_TIMEOUT_MS;
  config.idle_core_mask = (1U << portNUM_PROCESSORS) - 1U;
  config.trigger_panic = true;
  esp_err_t err = esp_task_wdt_init(&config);
  if (err == ESP_ERR_INVALID_STATE) err = esp_task_wdt_reconfigure(&config);
  if (err != ESP_OK) {
    Serial.printf("# WDT config failed: %s\n", esp_err_to_name(err));
    return;
  }
  err = esp_task_wdt_status(nullptr);
  if (err == ESP_ERR_NOT_FOUND) err = esp_task_wdt_add(nullptr);
  wdtOK = err == ESP_OK;
  Serial.printf("# WDT %s, timeout %lu ms\n",
                wdtOK ? "active" : esp_err_to_name(err), (unsigned long)WDT_TIMEOUT_MS);
}

// ================= 12. SETUP =================
void setup() {
  // Default outputs are inactive. Physical 10k base pull-downs on Q1/Q2
  // are essential while the ESP32 pins are high-impedance at boot/reset.
  pinMode(PIN_RELAY, OUTPUT);
  applyRelay(false);
  pinMode(PIN_BUZZER, OUTPUT);
  digitalWrite(PIN_BUZZER, LOW);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, LOW);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  pinMode(PIN_MQ, INPUT);

  Serial.begin(115200);
  Serial.println("\n# AEROVEX AVX-01 firmware 2.0");
  Serial.printf("# reset_reason=%d | power-up mode AUTO, relay OFF\n", (int)esp_reset_reason());
  loadState();

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_MQ, ADC_11db);
  dht.begin();
  pwmOK = ledcAttach(PIN_BUZZER, PWM_HZ, PWM_BITS);
  if (pwmOK) ledcWrite(PIN_BUZZER, 0);
  else Serial.println("# PWM init failed; buzzer disabled, LED still available");

  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(100000);
  Wire.setTimeOut(50); // ms per I2C transaction
  lcdOK = lcd.begin(16, 2) == 0;
  if (lcdOK) {
    lcd.backlight();
    lcdLine(0, "AEROVEX AVX-01");
    lcdLine(1, "ESP32 STARTING");
  } else Serial.println("# LCD init failed; control continues without LCD");

  // Ignore a button already held at boot until it has been released.
  buttonRaw = buttonStable = digitalRead(PIN_BUTTON);
  attachInterrupt(digitalPinToInterrupt(PIN_BUTTON), &onButtonChange, CHANGE);

  bootAt = millis();
  lastRuntimeAt = lastSampleAt = lastDisplayAt = lastNvsAttempt = bootAt;
  initSampleTimer();
  initWatchdog();
  showHelp();
  Serial.println("# MQ135 initial aging per datasheet; boot warm-up 180 s is only a demo");
  Serial.println("time_s,temp_C,humidity_pct,mq_adc_mV,mq_delta_mV,dht_ok,mq_ready,mq_valid,mode,fan_cmd,alarm,fault,timer_irq,button_irq,fan_starts,fan_on_s");
}

// ================= 13. MAIN LOOP =================
void loop() {
  uint32_t now = millis();
  accountRuntime(now);
  serviceButton(now);
  serviceSerial();
  now = millis();
  const uint32_t ticks = getTimerCount();
  const uint32_t elapsed = now - lastSampleAt;
  const bool timerDue = ticks != lastHandledTimerCount && elapsed >= 2000UL;
  // Secondary schedule keeps control alive if timer initialization/IRQ fails.
  const bool fallbackDue = elapsed >= (sampleTimer ? SAMPLE_MS + 500 : SAMPLE_MS);
  if (timerDue || fallbackDue) {
    if (fallbackDue && !timerDue && sampleTimer && !timerFallbackLogged) {
      Serial.println("# Timer event missing/late; millis fallback used");
      timerFallbackLogged = true;
    }
    lastHandledTimerCount = ticks;
    lastSampleAt = now;
    readSensors(now);
    evaluateSensors();
    now = millis();
    refreshControl(now);
    displayDirty = true;
    logSample(now);
  }

  now = millis();
  refreshControl(now);
  serviceAlarm(now);
  if (displayDirty || (uint32_t)(now - lastDisplayAt) >= LCD_REFRESH_MS) {
    lastDisplayAt = now;
    updateDisplay(now);
    displayDirty = false;
  }
  if (nvsDirty && (uint32_t)(now - lastNvsAttempt) >= NVS_SAVE_MS) {
    accountRuntime(millis());
    lastNvsAttempt = millis();
    saveState(false);
  }
  if (wdtOK) esp_task_wdt_reset(); // only after the normal loop completes
  delay(1); // yield CPU; no blocking alarm/button delays
}
