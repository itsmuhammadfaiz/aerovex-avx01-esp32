/*
 * AEROVEX AVX-01 / Smart Ventilating System
 * Firmware 2.1 (UART Console) | Arduino IDE, classic ESP32 DevKit (ESP32-WROOM-32)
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
#include <stdarg.h>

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

// ================= UART TX BUFFER =================
// All normal telemetry is produced in loop/setup, never inside ISR.
// A fixed ring buffer and availableForWrite() avoid long Serial.print waits.
// Full queue drops whole lines; controller operation takes priority.
enum SerialStream : uint8_t { STREAM_LIVE, STREAM_CSV, STREAM_PAUSED };
SerialStream serialStream = STREAM_LIVE;
constexpr uint32_t SERIAL_DASHBOARD_MS = 5000;
constexpr uint32_t WDT_CONFIRM_MS = 15000;
constexpr size_t TX_CAPACITY = 8192;
char txBuffer[TX_CAPACITY];
size_t txHead = 0, txTail = 0, txCount = 0;
uint32_t txDroppedTotal = 0, txDroppedPending = 0;
uint32_t lastDashboardAt = 0, wdtConfirmAt = 0;
bool wdtConfirmPending = false;

void serialLine(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void serialRaw(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void serialEvent(const char* topic, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void serviceSerialTx();

void enqueueText(const char* str) {
  for (size_t i = 0; str[i]; ++i) {
    txBuffer[txHead] = str[i];
    txHead = (txHead + 1) % TX_CAPACITY;
    ++txCount;
  }
}
void enqueueLine(const char* str, bool comment) {
  const size_t n = strlen(str) + (comment ? 2 : 0) + 2;
  if (n > TX_CAPACITY - txCount) {
    ++txDroppedTotal;
    ++txDroppedPending;
    return;
  }
  if (comment) enqueueText("# ");
  enqueueText(str);
  enqueueText("\r\n");
}
void serialLine(const char* fmt, ...) {
  char row[256];
  va_list args;
  va_start(args, fmt);
  vsnprintf(row, sizeof(row), fmt, args);
  va_end(args);
  enqueueLine(row, serialStream == STREAM_CSV);
}
void serialRaw(const char* fmt, ...) {
  char row[256];
  va_list args;
  va_start(args, fmt);
  vsnprintf(row, sizeof(row), fmt, args);
  va_end(args);
  enqueueLine(row, false);
}
void serialEvent(const char* topic, const char* fmt, ...) {
  char detail[192];
  va_list args;
  va_start(args, fmt);
  vsnprintf(detail, sizeof(detail), fmt, args);
  va_end(args);
  unsigned long sec = (unsigned long)((millis() - bootAt) / 1000);
  serialLine("[%02lu:%02lu:%02lu] [%s] %s", sec / 3600, (sec / 60) % 60, sec % 60, topic, detail);
}
void serviceSerialTx() {
  if (txCount) {
    const int room = Serial.availableForWrite();
    if (room > 0) {
      size_t chunk = txCount;
      size_t contiguous = TX_CAPACITY - txTail;
      if (chunk > contiguous) chunk = contiguous;
      if (chunk > (size_t)room) chunk = (size_t)room;
      if (chunk > 96) chunk = 96; // bounded work per iteration
      size_t sent = Serial.write((const uint8_t*)txBuffer + txTail, chunk);
      if (sent > chunk) sent = chunk;
      txTail = (txTail + sent) % TX_CAPACITY;
      txCount -= sent;
    }
  }
  if (txDroppedPending && TX_CAPACITY - txCount >= 256) {
    uint32_t lost = txDroppedPending;
    txDroppedPending = 0;
    serialLine("[UART] %lu baris log terlewat karena buffer penuh; kontrol tetap berjalan.", (unsigned long)lost);
  }
}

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
    serialEvent("TIMER", "Gagal inisialisasi; penjadwalan cadangan millis digunakan.");
    return;
  }
  timerAttachInterrupt(sampleTimer, &onSampleTimer);
  timerAlarm(sampleTimer, TIMER_ALARM_TICKS, true, 0);
  serialEvent("TIMER", "Hardware timer 1 MHz, sampling setiap 2,5 detik.");
}

// ================= 4. NVS / COUNTER =================
void loadState() {
  nvsOK = prefs.begin("aerovex", false);
  if (!nvsOK) {
    serialEvent("NVS", "Penyimpanan tidak tersedia; konfigurasi default digunakan.");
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
    serialEvent("NVS", "Referensi MQ135 dan counter fan dipulihkan.");
  } else {
    serialEvent("NVS", "Belum ada data kompatibel; referensi contoh 600 mV.");
  }
}
bool saveState(bool announce) {
  if (!nvsOK) {
    if (announce) serialEvent("NVS", "Gagal menyimpan: penyimpanan tidak tersedia.");
    return false;
  }
  if (!nvsDirty) {
    if (announce) serialEvent("NVS", "Tidak ada perubahan baru untuk disimpan.");
    return true;
  }
  lastNvsAttempt = millis();
  bool ok = prefs.putBytes("state", &stored, sizeof(stored)) == sizeof(stored);
  if (ok) nvsDirty = false;
  if (announce || !ok) serialEvent("NVS", "%s", ok ? "Data berhasil disimpan." : "Gagal menyimpan data.");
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
  serialEvent("FAN", "Perintah relay: %s.", on ? "ON / MENYALA" : "OFF / MATI");
  if (on) {
    ++stored.fanStarts;
    nvsDirty = true;
  }
  displayDirty = true;
}
// An alarm or invalid sensor cancels an active manual fan test.
void refreshControl(uint32_t now) {
  if (fanTest && (alarmOn || sensorFault || (uint32_t)(now - fanTestAt) >= 2 * FAN_TEST_HALF_MS)) {
    serialEvent("UJI FAN", "%s", (alarmOn || sensorFault) ? "Dibatalkan: alarm/kesalahan sensor." : "Selesai; kendali kembali ke mode sebelumnya.");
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
  serialEvent("MODE", "%s", mode == Mode::AUTO ? "AUTO: kendali kipas mengikuti data sensor." : "BOOST: kipas diperintahkan terus menyala.");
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
            serialEvent("TOMBOL", "Tekan singkat: halaman %s.", mqPage ? "MQ135" : "DHT22");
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
    serialEvent("UJI ALARM", "Selesai; alarm kembali mengikuti sensor.");
  }
  AlarmPattern desired = AlarmPattern::QUIET;
  if (alarmOn || alarmTest) desired = AlarmPattern::HAZARD;
  else if (sensorFault) desired = AlarmPattern::FAULT;
  if (desired != currentPattern) {
    currentPattern = desired;
    serialEvent("ALARM", "%s", desired == AlarmPattern::HAZARD ? (alarmOn ? "Ambang alarm aktif; pola 300/300 ms." : "Pola pengujian 300/300 ms.") : desired == AlarmPattern::FAULT ? "Kesalahan sensor; peringatan 100 ms setiap 2 detik." : "Pola alarm tidak aktif.");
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

// ================= 10. UART CONSOLE / CALIBRATION =================
const char* resetReasonText() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "Catu daya dinyalakan";
    case ESP_RST_EXT: return "Reset eksternal";
    case ESP_RST_SW: return "Restart software";
    case ESP_RST_PANIC: return "Kesalahan program / panic";
    case ESP_RST_INT_WDT: return "Interrupt watchdog";
    case ESP_RST_TASK_WDT: return "Task watchdog";
    case ESP_RST_WDT: return "Watchdog lainnya";
    case ESP_RST_BROWNOUT: return "Tegangan suplai turun (brownout)";
    case ESP_RST_DEEPSLEEP: return "Bangun dari deep sleep";
    default: return "Reset lain / tidak diketahui";
  }
}

const char* requestText(bool valid, bool request, bool high) {
  if (!valid) return "Tidak tersedia";
  if (high) return "Ambang alarm aktif";
  if (request) return "Meminta ventilasi";
  return "Tidak meminta ventilasi";
}
void listFanReasons() {
  if (fanTest) {
    serialLine("  Alasan     : Pengujian fan - tahap %s.", fanOn ? "ON" : "OFF");
  } else if (mode == Mode::BOOST) {
    serialLine("  Alasan     : BOOST dipilih; kipas diperintahkan menyala terus.");
  } else if (!sampled) {
    serialLine("  Alasan     : Menunggu pembacaan sensor pertama.");
  } else if (fanOn) {
    // More than one condition may remain active because of hysteresis.
    if (tempReq || tempHigh) serialLine("  Penyebab   : Permintaan suhu DHT22.");
    if (humReq || humHigh) serialLine("  Penyebab   : Permintaan kelembapan DHT22.");
    if (mqReq || mqHigh) serialLine("  Penyebab   : Permintaan respons relatif MQ135.");
  } else {
    serialLine("  Alasan     : Tidak ada permintaan dari sensor yang digunakan.");
    if (sensorFault) serialLine("               Ada sensor tidak valid; lihat peringatan.");
  }
}

void printAlarmInfo() {
  if (alarmOn) {
    serialLine("  Status     : ALARM AMBANG AKTIF (parameter prototipe).");
    if (tempHigh) serialLine("  Pemicu     : Ambang alarm suhu.");
    if (humHigh) serialLine("  Pemicu     : Ambang alarm kelembapan.");
    if (mqHigh) serialLine("  Pemicu     : Ambang respons relatif MQ135.");
  } else if (alarmTest) {
    serialLine("  Status     : SIMULASI UJI ALARM (bukan kondisi sensor).");
  } else if (sensorFault) {
    serialLine("  Status     : PERINGATAN KESALAHAN SENSOR.");
  } else if (!sampled) {
    serialLine("  Status     : Menunggu pembacaan sensor.");
  } else {
    serialLine("  Status     : Tidak ada alarm ambang aktif.");
  }

  if (alarmOn || alarmTest) {
    serialLine("  Buzzer     : %s", pwmOK ? "PWM 2 kHz; bunyi 300 ms / diam 300 ms" : "PWM gagal inisialisasi");
    serialLine("  LED kuning : Berkedip 300 ms ON / 300 ms OFF (perintah).");
  } else if (sensorFault) {
    serialLine("  Buzzer     : %s", pwmOK ? "PWM 2 kHz; bunyi 100 ms setiap 2 s" : "PWM gagal inisialisasi");
    serialLine("  LED kuning : Kedip singkat setiap 2 detik (perintah).");
  } else {
    serialLine("  Buzzer     : OFF%s", pwmOK ? "" : " (PWM gagal inisialisasi)");
    serialLine("  LED kuning : OFF");
  }
  if (sensorFault) {
    if (!dhtOK) serialLine("  Catatan    : DHT22 tidak valid; tidak dipakai untuk kontrol.");
    if (mqReady && !mqValid) serialLine("  Catatan    : ADC MQ135 tidak valid; tidak dipakai untuk kontrol.");
  }
}

// Human-readable snapshot, default update every 5 s; sampling is still 2.5 s.
void logStatus() {
  const uint32_t now = millis();
  accountRuntime(now);
  lastDashboardAt = now;
  const unsigned long sec = (unsigned long)((now - bootAt) / 1000);
  serialLine("%s", "");
  serialLine("+------------------------------------------------------------+");
  serialLine("|              AEROVEX AVX-01 | MONITOR SISTEM               |");
  serialLine("+------------------------------------------------------------+");
  serialLine("  Waktu aktif : %02lu:%02lu:%02lu  |  Sampel: %lu",
             sec / 3600, (sec / 60) % 60, sec % 60, (unsigned long)sampleCount);
  serialLine("%s", "");
  serialLine("[1] KONDISI UDARA");
  if (!sampled) {
    serialLine("  Suhu       : Menunggu data DHT22");
    serialLine("  Kelembapan : Menunggu data DHT22");
  } else if (!dhtOK) {
    serialLine("  Suhu       : ERROR - pembacaan DHT22 tidak valid");
    serialLine("  Kelembapan : ERROR - pembacaan DHT22 tidak valid");
  } else {
    serialLine("  Suhu       : %5.1f C  |  %s", temperature, requestText(dhtOK, tempReq, tempHigh));
    serialLine("  Kelembapan : %5.1f %%RH |  %s", humidity, requestText(dhtOK, humReq, humHigh));
  }
  if (!mqReady) {
    uint32_t elapsed = now - bootAt;
    unsigned long remaining = elapsed >= MQ_WARMUP_MS ? 0 : (MQ_WARMUP_MS - elapsed + 999) / 1000;
    serialLine("  MQ135      : PEMANASAN - sisa %lu detik; belum mengontrol fan.", remaining);
    if (sampled) serialLine("  ADC awal   : %ld mV (sementara, belum dipakai).", (long)mqMv);
  } else if (!mqValid) {
    serialLine("  MQ135      : ERROR - ADC di luar rentang pemeriksaan.");
  } else {
    serialLine("  MQ135      : %ld mV (ADC), delta %+ld mV | %s",
               (long)mqMv, (long)mqDelta, requestText(mqValid, mqReq, mqHigh));
  }
  serialLine("  Referensi  : %ld mV (%s)", (long)stored.baselineMv,
             stored.baselineCalibrated ? "referensi telah ditetapkan" : "CONTOH - perlu kalibrasi");
  serialLine("  Informasi  : MQ135 relatif, bukan ppm/AQI atau jaminan udara aman.");
  serialLine("%s", "");
  serialLine("[2] SISTEM VENTILASI");
  serialLine("  Mode       : %s", mode == Mode::AUTO ? "AUTO - kendali otomatis" : "BOOST - kipas terus menyala");
  serialLine("  Kipas      : %s (perintah relay, bukan pengukuran RPM/aliran)",
             fanOn ? "ON / MENYALA" : "OFF / MATI");
  listFanReasons();
  serialLine("  LCD        : %s", lcdOK ? (mqPage ? "Halaman MQ135" : "Halaman suhu & kelembapan") : "Gagal inisialisasi");
  serialLine("%s", "");
  serialLine("[3] ALARM DAN INDIKATOR");
  printAlarmInfo();
  serialLine("--------------------------------------------------------------");
  serialLine("  Ketik 0 untuk MENU | 7 untuk DIAGNOSIS | PAUSE untuk jeda log");
  serialLine("--------------------------------------------------------------");
}

void printDiagnostics() {
  accountRuntime(millis());
  serialLine("%s", "");
  serialLine("============== DIAGNOSIS TEKNIS AEROVEX ==============");
  serialLine("  Reset terakhir        : %s (kode %d)", resetReasonText(), (int)esp_reset_reason());
  serialLine("  Sampling sensor       : target %lu ms", (unsigned long)SAMPLE_MS);
  serialLine("  Timer hardware        : %s, %lu Hz",
             sampleTimer ? (timerFallbackLogged ? "Terpasang; fallback pernah digunakan" : "Terpasang") : "Gagal; fallback millis",
             (unsigned long)TIMER_HZ);
  serialLine("  Counter timer IRQ     : %lu", (unsigned long)getTimerCount());
  serialLine("  Counter tombol IRQ    : %lu edge (termasuk bounce)", (unsigned long)getButtonCount());
  serialLine("  Sampel sensor         : %lu", (unsigned long)sampleCount);
  serialLine("  Aktivasi fan          : %lu kali (perintah ON)", (unsigned long)stored.fanStarts);
  serialLine("  Akumulasi fan ON      : %llu detik (perintah, bukan RPM)", (unsigned long long)(stored.fanRuntimeMs / 1000));
  serialLine("  I2C LCD 100 kHz       : %s", lcdOK ? "Inisialisasi OK" : "Gagal inisialisasi");
  serialLine("  PWM buzzer GPIO25     : %s", pwmOK ? "Inisialisasi OK, 2 kHz / 8 bit / 50%" : "Gagal inisialisasi");
  serialLine("  Watchdog 5 detik      : %s", wdtOK ? "Aktif" : "Tidak aktif / gagal");
  serialLine("  NVS / penyimpanan     : %s", nvsOK ? (nvsDirty ? "Tersedia; ada perubahan belum disimpan" : "Tersedia; data tersimpan/tidak berubah") : "Tidak tersedia");
  serialLine("  Kalibrasi MQ135       : %u/%u sampel referensi valid", (unsigned)calCount, (unsigned)CAL_SAMPLES);
  serialLine("  UART TX               : %lu baris terlewat sejak boot", (unsigned long)txDroppedTotal);
  serialLine("  Catatan: status periferal bukan bukti pengujian fisik.");
  serialLine("=======================================================");
}

void showThresholds() {
  serialLine("%s", "");
  serialLine("============== AMBANG KONTROL (HYSTERESIS) ==============");
  serialLine("  Parameter          Fan ON    Fan OFF   Alarm ON  Alarm OFF");
  serialLine("  Suhu (C)           %6.1f    %6.1f    %6.1f    %6.1f", TEMP_ON, TEMP_OFF, TEMP_ALARM, TEMP_ALARM_OFF);
  serialLine("  Kelembapan (%%RH)   %6.1f    %6.1f    %6.1f    %6.1f", HUM_ON, HUM_OFF, HUM_ALARM, HUM_ALARM_OFF);
  serialLine("  Delta MQ135 (mV)   %6ld    %6ld    %6ld    %6ld",
             (long)MQ_ON_DELTA, (long)MQ_OFF_DELTA, (long)MQ_ALARM_DELTA, (long)MQ_ALARM_OFF_DELTA);
  serialLine("  Di antara batas ON/OFF, permintaan sebelumnya dipertahankan.");
  serialLine("  Ambang prototipe; bukan standar kesehatan atau keselamatan.");
  serialLine("==========================================================");
}

void showHelp() {
  serialLine("%s", "");
  serialLine("============== MENU AEROVEX AVX-01 ==============");
  serialLine("  Ketik angka ATAU nama perintah, lalu tekan Enter.");
  serialLine("  1  STATUS      - Lihat kondisi sensor, fan, dan alarm");
  serialLine("  2  AUTO        - Kendalikan fan otomatis");
  serialLine("  3  BOOST       - Perintahkan fan menyala terus");
  serialLine("  4  PAGE        - Ganti halaman LCD");
  serialLine("  5  FAN_TEST    - Uji fan: ON 3 s, OFF 3 s, kembali ke mode");
  serialLine("  6  ALARM_TEST  - Uji buzzer + LED 3 detik");
  serialLine("  7  DETAIL      - Counter, timer, PWM, NVS, watchdog");
  serialLine("  8  THRESHOLD   - Tampilkan ambang ON/OFF");
  serialLine("  9  LIVE        - Dashboard otomatis setiap 5 detik");
  serialLine("  0  HELP / MENU - Tampilkan menu ini");
  serialLine("%s", "");
  serialLine("  CSV            - Data tiap sampel 2,5 s untuk laporan");
  serialLine("  PAUSE          - Jeda log berkala, kontrol tetap berjalan");
  serialLine("  CALIBRATE      - Tetapkan referensi MQ135 di udara rujukan");
  serialLine("  BASELINE <mV>  - Set referensi manual 1..2500 mV");
  serialLine("  SAVE           - Simpan konfigurasi dan counter");
  serialLine("  WDT_TEST       - Minta uji reset; perlu WDT_CONFIRM");
  serialLine("  Tombol fisik: tekan singkat = halaman; tahan >=1 s = mode.");
  serialLine("==================================================");
}

void printCsvHeader() {
  serialRaw("time_s,temp_C,humidity_pct,mq_adc_mV,mq_delta_mV,dht_ok,mq_ready,mq_valid,mode,fan_cmd,alarm,fault,timer_irq,button_irq,fan_starts,fan_on_s");
}
void logSample(uint32_t now) {
  if (serialStream == STREAM_CSV) {
    serialRaw("%lu,%.1f,%.1f,%ld,%ld,%d,%d,%d,%s,%d,%d,%d,%lu,%lu,%lu,%llu",
              (unsigned long)((now - bootAt) / 1000), temperature, humidity,
              (long)mqMv, (long)mqDelta, (int)dhtOK, (int)mqReady, (int)mqValid,
              mode == Mode::AUTO ? "AUTO" : "BOOST", (int)fanOn, (int)alarmOn,
              (int)sensorFault, (unsigned long)getTimerCount(),
              (unsigned long)getButtonCount(), (unsigned long)stored.fanStarts,
              (unsigned long long)(stored.fanRuntimeMs / 1000));
  } else if (serialStream == STREAM_LIVE && (sampleCount == 1 || (uint32_t)(now - lastDashboardAt) >= SERIAL_DASHBOARD_MS)) {
    logStatus();
  }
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
  serialEvent("MQ135", "Referensi ditetapkan %ld mV. Ketik SAVE untuk menyimpan sekarang.", (long)value);
}
void calibrate() {
  if (!mqReady || !mqValid || calCount != CAL_SAMPLES) {
    serialLine("[DITOLAK] Tunggu pemanasan selesai dan %u sampel valid (%u/%u).",
               (unsigned)CAL_SAMPLES, (unsigned)calCount, (unsigned)CAL_SAMPLES);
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
    serialLine("[DITOLAK] ADC belum stabil: rentang %ld mV (maks %ld mV) atau di luar batas.",
               (long)(maxMv-minMv), (long)CAL_MAX_SPREAD_MV);
    return;
  }
  // Operator must ensure the selected reference air is suitable.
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
  if (!strcmp(cmd, "0") || !strcmp(cmd, "HELP") || !strcmp(cmd, "MENU")) showHelp();
  else if (!strcmp(cmd, "1") || !strcmp(cmd, "STATUS")) logStatus();
  else if (!strcmp(cmd, "2") || !strcmp(cmd, "AUTO")) setMode(Mode::AUTO);
  else if (!strcmp(cmd, "3") || !strcmp(cmd, "BOOST")) setMode(Mode::BOOST);
  else if (!strcmp(cmd, "4") || !strcmp(cmd, "PAGE")) {
    mqPage = !mqPage;
    displayDirty = true;
    serialEvent("LCD", "Halaman %s dipilih.", mqPage ? "MQ135" : "DHT22");
  }
  else if (!strcmp(cmd, "5") || !strcmp(cmd, "FAN_TEST")) {
    if (!sampled || alarmOn || sensorFault) serialLine("[DITOLAK] Tunggu pembacaan valid tanpa alarm/kesalahan sensor.");
    else {
      fanTest = true;
      fanTestAt = now;
      displayDirty = true;
      serialEvent("UJI FAN", "ON 3 detik, OFF 3 detik; lalu kembali ke mode sebelumnya.");
      refreshControl(now);
    }
  }
  else if (!strcmp(cmd, "6") || !strcmp(cmd, "ALARM_TEST")) {
    alarmTest = true;
    alarmTestAt = now;
    currentPattern = AlarmPattern::QUIET;
    displayDirty = true;
    serialEvent("UJI ALARM", "Buzzer + LED diuji 3 detik. Kendali fan tidak diubah.");
  }
  else if (!strcmp(cmd, "7") || !strcmp(cmd, "DETAIL") || !strcmp(cmd, "DIAGNOSIS")) printDiagnostics();
  else if (!strcmp(cmd, "8") || !strcmp(cmd, "THRESHOLD")) showThresholds();
  else if (!strcmp(cmd, "9") || !strcmp(cmd, "LIVE") || !strcmp(cmd, "DASH")) {
    serialStream = STREAM_LIVE;
    serialLine("[OK] Dashboard berkala aktif; sampling sensor tetap 2,5 detik.");
    logStatus();
  }
  else if (!strcmp(cmd, "CSV")) {
    serialStream = STREAM_CSV;
    serialLine("[OK] Mode CSV. Baris diawali # adalah komentar/diagnosis.");
    printCsvHeader();
  }
  else if (!strcmp(cmd, "PAUSE") || !strcmp(cmd, "STOP")) {
    // Keep ASCII comments compatible when pausing from CSV.
    serialLine("[OK] Tampilan berkala dijeda. Kontrol, event, dan perintah tetap aktif.");
    serialStream = STREAM_PAUSED;
  }
  else if (!strcmp(cmd, "CALIBRATE")) calibrate();
  else if (!strncmp(cmd, "BASELINE ", 9)) {
    char* end = nullptr;
    long v = strtol(cmd + 9, &end, 10);
    if (end == cmd + 9 || *end != '\0' ||
        v < MQ_BASELINE_MIN_MV || v > MQ_BASELINE_MAX_MV) {
      serialLine("[DITOLAK] Format: BASELINE <mV>, rentang 1..2500. Contoh: BASELINE 600");
    } else applyBaseline((int32_t)v);
  }
  else if (!strcmp(cmd, "SAVE")) {
    accountRuntime(now);
    saveState(true);
  }
  else if (!strcmp(cmd, "WDT_TEST")) {
    if (!wdtOK || alarmOn) {
      serialLine("[DITOLAK] Watchdog belum aktif atau alarm ambang sedang aktif.");
      return;
    }
    wdtConfirmPending = true;
    wdtConfirmAt = now;
    serialLine("[PERINGATAN] Pengujian ini sengaja menghentikan loop dan mencoba reset.");
    serialLine("             Hanya lakukan pada bench yang aman; fan/buzzer/LED akan OFF.");
    serialLine("             Ketik WDT_CONFIRM dalam 15 detik untuk lanjut, CANCEL untuk batal.");
  }
  else if (!strcmp(cmd, "CANCEL")) {
    wdtConfirmPending = false;
    serialLine("[OK] Konfirmasi uji watchdog dibatalkan.");
  }
  else if (!strcmp(cmd, "WDT_CONFIRM")) {
    if (!wdtConfirmPending || (uint32_t)(now - wdtConfirmAt) >= WDT_CONFIRM_MS ||
        !wdtOK || alarmOn) {
      wdtConfirmPending = false;
      serialLine("[DITOLAK] Konfirmasi tidak berlaku. Ketik WDT_TEST kembali saat aman.");
      return;
    }
    wdtConfirmPending = false;
    fanTest = alarmTest = false;
    setFan(false, now);
    setAlarmPhase(false);
    saveState(true);
    serialEvent("UJI WDT", "Output OFF. Feed dihentikan; reset diharapkan sekitar 5 detik.");
    // Give the bounded TX queue some time to send the confirmation before
    // intentionally stopping the normal loop. No wait here during normal operation.
    uint32_t sendAt = millis();
    while (txCount && (uint32_t)(millis() - sendAt) < 300) {
      serviceSerialTx();
      delay(1);
    }
    while (true) delay(20); // deliberate test only; do NOT feed WDT
  }
  else serialLine("[PERINTAH TIDAK DIKENAL] Ketik 0 atau MENU untuk bantuan.");
}
void serviceSerial() {
  // Bounded work, no blocking readStringUntil. Accept CR, LF, or CRLF.
  for (uint8_t budget = 0; budget < 64 && Serial.available(); ++budget) {
    int b = Serial.read();
    if (b < 0) break;
    char ch = (char)b;
    if (ch == '\r' || ch == '\n') {
      if (!rxOverflow && rxLen) {
        rxLine[rxLen] = '\0';
        processCommand(rxLine);
      } else if (rxOverflow) serialLine("[DITOLAK] Perintah terlalu panjang. Maksimum 63 karakter.");
      rxLen = 0;
      rxOverflow = false;
    } else if (!rxOverflow) {
      if (rxLen < sizeof(rxLine) - 1) rxLine[rxLen++] = ch;
      else rxOverflow = true;
    }
  }
  if (wdtConfirmPending && (uint32_t)(millis() - wdtConfirmAt) >= WDT_CONFIRM_MS) {
    wdtConfirmPending = false;
    serialLine("[WDT] Waktu konfirmasi habis. Uji reset dibatalkan.");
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
    serialEvent("WATCHDOG", "Gagal konfigurasi: %s.", esp_err_to_name(err));
    return;
  }
  err = esp_task_wdt_status(nullptr);
  if (err == ESP_ERR_NOT_FOUND) err = esp_task_wdt_add(nullptr);
  wdtOK = err == ESP_OK;
  serialEvent("WATCHDOG", "%s; timeout %lu ms.",
              wdtOK ? "Aktif" : esp_err_to_name(err), (unsigned long)WDT_TIMEOUT_MS);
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
  serialLine("%s", "");
  serialLine("============================================================");
  serialLine("          AEROVEX AVX-01 | INTELLIGENT AIR CONTROL");
  serialLine("          Firmware 2.1 - UART Console Bahasa Indonesia");
  serialLine("============================================================");
  serialLine("  Reset terakhir : %s (kode %d)", resetReasonText(), (int)esp_reset_reason());
  serialLine("  Mode awal      : AUTO | Perintah fan OFF");
  loadState();

  analogReadResolution(12);
  analogSetPinAttenuation(PIN_MQ, ADC_11db);
  dht.begin();
  pwmOK = ledcAttach(PIN_BUZZER, PWM_HZ, PWM_BITS);
  if (pwmOK) ledcWrite(PIN_BUZZER, 0);
  else serialEvent("PWM", "Gagal inisialisasi; buzzer tidak tersedia, LED tetap tersedia.");

  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setClock(100000);
  Wire.setTimeOut(50); // ms per I2C transaction
  lcdOK = lcd.begin(16, 2) == 0;
  if (lcdOK) {
    lcd.backlight();
    lcdLine(0, "AEROVEX AVX-01");
    lcdLine(1, "ESP32 STARTING");
  } else serialEvent("LCD", "Gagal inisialisasi; kontrol tetap berjalan tanpa LCD.");

  // Ignore a button already held at boot until it has been released.
  buttonRaw = buttonStable = digitalRead(PIN_BUTTON);
  attachInterrupt(digitalPinToInterrupt(PIN_BUTTON), &onButtonChange, CHANGE);

  bootAt = millis();
  lastRuntimeAt = lastSampleAt = lastDisplayAt = lastNvsAttempt = bootAt;
  initSampleTimer();
  initWatchdog();
  showHelp();
  serialLine("[INFO] MQ135 warm-up demo 180 detik; pengondisian awal mengikuti datasheet.");
  serialLine("[INFO] Dashboard tiap 5 detik, sampel tiap 2,5 detik. Ketik 0 untuk menu.");
  serviceSerialTx();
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
      serialEvent("TIMER", "Event terlambat/hilang; penjadwalan cadangan millis digunakan.");
      timerFallbackLogged = true;
    }
    lastHandledTimerCount = ticks;
    lastSampleAt = now;
    const bool wasSampled = sampled;
    const bool wasDhtOK = dhtOK, wasMqReady = mqReady, wasMqValid = mqValid;
    readSensors(now);
    evaluateSensors();
    if (!wasSampled || wasDhtOK != dhtOK)
      serialEvent("DHT22", "%s", dhtOK ? "Data sensor valid." : "Pembacaan gagal; data diabaikan.");
    if (mqReady && !wasMqReady)
      serialEvent("MQ135", "Pemanasan startup selesai; %s.", mqValid ? "ADC mulai digunakan" : "ADC tidak valid");
    else if (mqReady && wasMqValid != mqValid)
      serialEvent("MQ135", "%s", mqValid ? "ADC kembali valid." : "ADC tidak valid; data diabaikan.");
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
  serviceSerialTx(); // bounded output after control, alarm, LCD and NVS
  if (wdtOK) esp_task_wdt_reset(); // only after the normal loop completes
  delay(1); // yield CPU; no blocking alarm/button delays
}
