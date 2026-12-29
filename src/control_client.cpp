#include <Arduino.h>
#include <Adafruit_VL53L0X.h>
#include <Preferences.h>
#include <esp_arduino_version.h>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <WebServer.h>
#include <WiFi.h>
#include <Wire.h>
#include "bench_config.h"
#include "control_config.h"
#include "photoresistor.h"
#include "local_dashboard_page.h"

#if __has_include("wifi_secrets.h")
#include "wifi_secrets.h"
#else
static constexpr char AP_SSID[] = "";
static constexpr char AP_PASSWORD[] = "";
#endif

namespace {
constexpr uint8_t kTofAddress = 0x29;
struct LampPwmOutput {
  uint8_t pin;
  uint8_t channel;
};

constexpr LampPwmOutput kWarmPwm{WARM_PWM_GPIO, 0};
constexpr LampPwmOutput kCoolPwm{COOL_PWM_GPIO, 1};
Adafruit_VL53L0X tof;

static_assert(CONTROL_LIGHT_ZERO_MV < CONTROL_LIGHT_100_MV,
              "Photoresistor calibration endpoints must increase");
static_assert(PHOTORESISTOR_ADC_GPIO >= 1 && PHOTORESISTOR_ADC_GPIO <= 10,
              "Use an ADC1 pin for light sensing while Wi-Fi is active");
static_assert(PHOTORESISTOR_ADC_GPIO != TOF_SDA_GPIO &&
                  PHOTORESISTOR_ADC_GPIO != TOF_SCL_GPIO &&
                  PHOTORESISTOR_POWER_GPIO != TOF_SDA_GPIO &&
                  PHOTORESISTOR_POWER_GPIO != TOF_SCL_GPIO &&
                  PHOTORESISTOR_POWER_GPIO != 19 && PHOTORESISTOR_POWER_GPIO != 20 &&
                  PHOTORESISTOR_RETURN_GPIO != TOF_SDA_GPIO &&
                  PHOTORESISTOR_RETURN_GPIO != TOF_SCL_GPIO &&
                  PHOTORESISTOR_RETURN_GPIO != 19 && PHOTORESISTOR_RETURN_GPIO != 20,
              "Photoresistor pin conflicts with another signal");
static_assert(WARM_PWM_GPIO != COOL_PWM_GPIO, "Lamp PWM pins must differ");
static_assert(WARM_PWM_GPIO != PHOTORESISTOR_ADC_GPIO &&
                  WARM_PWM_GPIO != PHOTORESISTOR_POWER_GPIO &&
                  WARM_PWM_GPIO != PHOTORESISTOR_RETURN_GPIO &&
                  WARM_PWM_GPIO != TOF_SDA_GPIO &&
                  WARM_PWM_GPIO != TOF_SCL_GPIO &&
                  WARM_PWM_GPIO != TOF_WAKE_GPIO && WARM_PWM_GPIO != 19 &&
                  WARM_PWM_GPIO != 20,
              "Warm PWM pin conflicts with another signal");
static_assert(COOL_PWM_GPIO != PHOTORESISTOR_ADC_GPIO &&
                  COOL_PWM_GPIO != PHOTORESISTOR_POWER_GPIO &&
                  COOL_PWM_GPIO != PHOTORESISTOR_RETURN_GPIO &&
                  COOL_PWM_GPIO != TOF_SDA_GPIO &&
                  COOL_PWM_GPIO != TOF_SCL_GPIO &&
                  COOL_PWM_GPIO != TOF_WAKE_GPIO && COOL_PWM_GPIO != 19 &&
                  COOL_PWM_GPIO != 20,
              "Cool PWM pin conflicts with another signal");
static_assert(TOF_WAKE_GPIO >= 0 && TOF_WAKE_GPIO <= 21,
              "ESP32-S3 EXT0 wake requires an RTC GPIO (0..21)");
static_assert(TOF_WAKE_GPIO != PHOTORESISTOR_ADC_GPIO &&
                  TOF_WAKE_GPIO != PHOTORESISTOR_POWER_GPIO &&
                  TOF_WAKE_GPIO != PHOTORESISTOR_RETURN_GPIO &&
                  TOF_WAKE_GPIO != TOF_SDA_GPIO && TOF_WAKE_GPIO != TOF_SCL_GPIO,
              "ToF wake pin conflicts with an active signal");
static_assert(TOF_WAKE_THRESHOLD_MM > 0 &&
                  TOF_WAKE_THRESHOLD_MM < TOF_ABSENT_MIN_MM,
              "Wake threshold must be below the absence threshold");
constexpr uint32_t kTofSleepMarker = 0x41805310UL;
RTC_DATA_ATTR uint32_t tofSleepMarker = 0;
bool wokeFromTofSleep = false;
bool recoverTofAfterSleep = false;
uint32_t nextSleepAttempt = 0;
bool tofWakeIrqSeen = false;
uint32_t lastTofWakeIrq = 0;
uint8_t target = 50;
bool warm = true;
bool settingsReady = false;
Preferences preferences;
bool nvsReady = false;
bool tofEnabled = false;
bool pwmReady = false;
bool tofBusStarted = false;
bool tofReady = false;
bool tofHasDistance = false;
uint16_t tofMm = 0;
char tofStatus[20] = "NOT_READY";
enum class Occupancy { UNKNOWN, PRESENT, ABSENT };
enum class Evidence { NONE, PRESENT, ABSENT };
Occupancy occupancy = Occupancy::UNKNOWN;
bool presentCandidate = false;
uint32_t presentSince = 0;
bool absentCandidate = false;
uint32_t absentSince = 0;
uint32_t lastAbsentEvidence = 0;
uint32_t lastTofMeasurement = 0;
uint32_t lastTofEvidence = 0;
uint32_t nextTofPoll = 0;
uint32_t nextTofRetry = 0;
uint8_t warmDuty = 0;
uint8_t coolDuty = 0;
uint8_t desiredDuty = 0;
float filteredMeasured = 0;
bool filterReady = false;
void setLamp(uint8_t duty, bool isWarm);
bool saveSettings() {
  if (!nvsReady) return false;
  // A single validated record avoids a partly updated setting after power loss.
  const uint32_t record = 0xA1000000UL | uint32_t(target) |
                          (uint32_t(!warm) << 8) | (uint32_t(tofEnabled) << 9);
  return preferences.putUInt("settings", record) == sizeof(record);
}

void restoreSettings() {
  nvsReady = preferences.begin("lamp", false);
  if (!nvsReady) return;
  const uint32_t record = preferences.getUInt("settings", 0);
  // accept saved settings only when record marker and brightness are valid
  if ((record & 0xFFFFFC00UL) != 0xA1000000UL || (record & 0xFF) > 100)
    return;
  target = uint8_t(record & 0xFF);
  warm = !(record & (1UL << 8));
  tofEnabled = record & (1UL << 9);
  settingsReady = true;
}
WebServer localServer(80);
uint32_t localRevision = 0;
constexpr uint32_t kDashboardRetryMs = 2000;
const bool kDashboardConfigured = AP_SSID[0] && strlen(AP_PASSWORD) >= 8;
bool localDashboardStarted = false;
uint32_t nextDashboardAttempt = 0;
uint32_t nextSample = 0;
uint32_t nextPwmStep = 0;

void resetOccupancy() {
  occupancy = Occupancy::UNKNOWN;
  presentCandidate = false;
  absentCandidate = false;
}

void observeOccupancy(Evidence evidence, uint32_t now) {
  // clear present streak when tof evidence is missing or disabled
  if (evidence == Evidence::NONE || !tofEnabled) {
    presentCandidate = false;
    return;
  }
  lastTofEvidence = now;
  if (evidence == Evidence::PRESENT) {
    // confirm presence before clearing absence streak
    if (!presentCandidate) {
      presentCandidate = true;
      presentSince = now;
    }
    if (uint32_t(now - presentSince) >= TOF_PRESENT_CONFIRM_MS) {
      occupancy = Occupancy::PRESENT;
      absentCandidate = false;
    }
    // An isolated short reading in an otherwise empty beam does not erase
    // several seconds of absence evidence.
    return;
  }
  presentCandidate = false;
  // restart absence streak when absent readings are too far apart
  if (!absentCandidate || uint32_t(now - lastAbsentEvidence) > TOF_STALE_MS) {
    absentCandidate = true;
    absentSince = now;
  }
  lastAbsentEvidence = now;
  if (uint32_t(now - absentSince) >= TOF_ABSENT_CONFIRM_MS)
    occupancy = Occupancy::ABSENT;
}

bool identifyTof() {
  Wire1.beginTransmission(kTofAddress);
  Wire1.write(0xC0);  // Read-only VL53L0X model ID.
  if (Wire1.endTransmission(false) != 0 ||
      Wire1.requestFrom(kTofAddress, uint8_t(1)) != 1)
    return false;
  return Wire1.read() == 0xEE;
}

bool writeTofRegister(uint8_t reg, uint8_t value) {
  Wire1.beginTransmission(kTofAddress);
  Wire1.write(reg);
  Wire1.write(value);
  return Wire1.endTransmission() == 0;
}

// ST's ResetDevice sequence uses register 0xBF. Only run this after an EXT1
// wake from a sensor we identified as VL53L0X before sleep; continuous ranging
// survives ESP32 deep sleep and can otherwise leave the driver in a warm state.
bool resetTofAfterWake() {
  if (!writeTofRegister(0xBF, 0x00)) return false;
  delay(3);
  if (!writeTofRegister(0xBF, 0x01)) return false;
  delay(5);
  for (uint8_t attempt = 0; attempt < 10; ++attempt) {
    if (identifyTof()) return true;
    delay(10);
  }
  return false;
}

bool startTofPolling() {
  tofWakeIrqSeen = false;
  if (tof.setGpioConfig(VL53L0X_DEVICEMODE_CONTINUOUS_TIMED_RANGING,
                        VL53L0X_GPIOFUNCTIONALITY_NEW_MEASURE_READY,
                        VL53L0X_INTERRUPTPOLARITY_LOW) != VL53L0X_ERROR_NONE) {
    return false;
  }
  return tof.startRangeContinuous(TOF_CONTINUOUS_PERIOD_MS);
}

bool initTof() {
  if (!tofBusStarted) {
    strcpy(tofStatus, "BUS_START_FAILED");
    return false;
  }
  if (!identifyTof()) {
    strcpy(tofStatus, "ID_UNCONFIRMED");
    return false;
  }
  if (!tof.begin(kTofAddress, false, &Wire1,
                 Adafruit_VL53L0X::VL53L0X_SENSE_LONG_RANGE) ||
      !tof.setMeasurementTimingBudgetMicroSeconds(TOF_L0_LONG_BUDGET_US) ||
      !startTofPolling()) {
    strcpy(tofStatus, "INIT_FAILED");
    return false;
  }
  strcpy(tofStatus, "NOT_READY");
  lastTofMeasurement = millis();
  lastTofEvidence = lastTofMeasurement;
  return true;
}

void tickTof(uint32_t now) {
  if (int32_t(now - nextTofPoll) < 0) return;
  nextTofPoll = now + TOF_POLL_MS;
  // retry tof initialization on interval while occupancy stays unknown
  if (!tofReady) {
    tofHasDistance = false;
    if (int32_t(now - nextTofRetry) >= 0) {
      nextTofRetry = now + TOF_RETRY_MS;
      tofReady = initTof();
    }
    resetOccupancy();
    return;
  }
  if (!tof.isRangeComplete()) {
    if (tof.Status != VL53L0X_ERROR_NONE) {
      strcpy(tofStatus, "BUS_ERROR");
      tofReady = false;
      nextTofRetry = now + TOF_RETRY_MS;
      tofHasDistance = false;
      resetOccupancy();
    } else if (uint32_t(now - lastTofMeasurement) > TOF_STALE_MS) {
      // discard old distance when tof stops completing ranges
      strcpy(tofStatus, "STALE");
      tofHasDistance = false;
      resetOccupancy();
    }
    return;
  }
  if (tof.Status != VL53L0X_ERROR_NONE) {
    strcpy(tofStatus, "BUS_ERROR");
    tofReady = false;
    nextTofRetry = now + TOF_RETRY_MS;
    tofHasDistance = false;
    resetOccupancy();
    return;
  }
  // readRangeResult clears the data-ready interrupt, so sample GPIO1 first.
  const bool wakeIrqLow = digitalRead(TOF_WAKE_GPIO) == LOW;
  const uint16_t mm = tof.readRangeResult();
  const uint8_t rangeStatus = tof.readRangeStatus();
  if (tof.Status != VL53L0X_ERROR_NONE) {
    strcpy(tofStatus, "BUS_ERROR");
    tofReady = false;
    nextTofRetry = now + TOF_RETRY_MS;
    tofHasDistance = false;
    resetOccupancy();
    return;
  }
  if (wakeIrqLow) {
    tofWakeIrqSeen = true;
    lastTofWakeIrq = now;
  }
  lastTofMeasurement = now;
  Evidence evidence = Evidence::NONE;
  // classify valid distance outside gap between presence and absence limits
  tofHasDistance = rangeStatus == 0 && mm != 0xFFFF;
  if (tofHasDistance) {
    tofMm = mm;
    strcpy(tofStatus, "OK");
    if (mm <= TOF_PRESENT_MAX_MM)
      evidence = Evidence::PRESENT;
    else if (mm >= TOF_ABSENT_MIN_MM)
      evidence = Evidence::ABSENT;
  } else {
    snprintf(tofStatus, sizeof(tofStatus), "RANGE_%u", rangeStatus);
    // An empty beam can alternate between signal fail (2: too little return)
    // and phase fail (4: no reliable target). Require the normal sustained
    // absence interval before gating the lamp; keep other failures unknown.
    if (rangeStatus == 2 || rangeStatus == 4) evidence = Evidence::ABSENT;
  }
  observeOccupancy(evidence, now);
  // clear occupancy when tof stops providing usable evidence
  if (tofEnabled && uint32_t(now - lastTofEvidence) > TOF_STALE_MS)
    resetOccupancy();
}

const char* occupancyName() {
  if (!tofEnabled) return "BYPASSED";
  if (occupancy == Occupancy::PRESENT) return "PRESENT";
  if (occupancy == Occupancy::ABSENT) return "ABSENT";
  return "UNKNOWN";
}

bool confirmedAbsence() {
  return tofEnabled && tofReady && occupancy == Occupancy::ABSENT &&
         uint32_t(millis() - lastTofEvidence) <= TOF_STALE_MS;
}

bool occupancyGateActive() {
  // A spurious near interrupt can wake the board with an empty beam. Keep the
  // lamp dark until the polling sensor confirms someone is actually present.
  if (tofEnabled && wokeFromTofSleep && occupancy != Occupancy::PRESENT)
    return true;
  return confirmedAbsence();
}

String localSettingsJson() {
  String body;
  body.reserve(260);
  body = "{\"brightness\":" + String(target) + ",\"color\":\"" +
         (warm ? "warm" : "cool") +
         "\",\"tof_enabled\":" + (tofEnabled ? "true" : "false") +
         ",\"settings_ready\":" + (settingsReady ? "true" : "false") +
         ",\"revision\":" + String(localRevision) +
         ",\"tof_mm\":" + (tofHasDistance ? String(tofMm) : String("null")) +
         ",\"tof_status\":\"" + tofStatus + "\",\"occupancy\":\"" +
         occupancyName() +
         "\",\"occupancy_gate\":" + (occupancyGateActive() ? "true" : "false") +
         ",\"wake_reason\":\"" + (wokeFromTofSleep ? "tof" : "power_or_reset") +
         "\"}";
  return body;
}

void sendLocalJson(int code, const String& body) {
  localServer.sendHeader("Cache-Control", "no-store, max-age=0");
  localServer.send(code, "application/json", body);
}

bool parseLocalSettings(const String& body, uint8_t& brightness, bool& isWarm,
                        bool& useTof) {
  if (body.length() < 8 || body.length() > 12) return false;
  const int first = body.indexOf(',');
  const int second = body.indexOf(',', first + 1);
  if (first < 1 || first > 3 || second < 0 ||
      body.indexOf(',', second + 1) >= 0)
    return false;
  unsigned value = 0;
  for (int i = 0; i < first; ++i) {
    if (body[i] < '0' || body[i] > '9') return false;
    value = 10 * value + unsigned(body[i] - '0');
  }
  if (value > 100) return false;
  const String color = body.substring(first + 1, second);
  const String toggle = body.substring(second + 1);
  if ((color != "warm" && color != "cool") || (toggle != "0" && toggle != "1"))
    return false;
  brightness = uint8_t(value);
  isWarm = color == "warm";
  useTof = toggle == "1";
  return true;
}

void saveLocalSettings() {
  uint8_t newTarget = 0;
  bool newWarm = false, newTof = false;
  if (!parseLocalSettings(localServer.arg("plain"), newTarget, newWarm,
                          newTof)) {
    sendLocalJson(400, "{\"error\":\"Use 0..100,warm|cool,0|1\"}");
    return;
  }
  const bool changed = !settingsReady || target != newTarget ||
                       warm != newWarm || tofEnabled != newTof;
  if (changed) {
    // restore prior lamp settings if nvs save fails
    const uint8_t oldTarget = target;
    const bool oldWarm = warm, oldTof = tofEnabled, oldReady = settingsReady;
    target = newTarget;
    warm = newWarm;
    tofEnabled = newTof;
    settingsReady = true;
    if (!saveSettings()) {
      target = oldTarget;
      warm = oldWarm;
      tofEnabled = oldTof;
      settingsReady = oldReady;
      sendLocalJson(503, "{\"error\":\"Could not save settings to NVS\"}");
      return;
    }
    if (oldTof != tofEnabled) resetOccupancy();
    // turn lamp off before color switch or zero target takes effect
    if (oldWarm != warm || target == 0) {
      desiredDuty = 0;
      setLamp(0, warm);
    }
    ++localRevision;
  }
  sendLocalJson(200, localSettingsJson());
}

bool startLocalDashboard() {
  if (!WiFi.mode(WIFI_AP)) return false;
  if (!WiFi.softAP(AP_SSID, AP_PASSWORD)) return false;
  const IPAddress dashboardIp(192, 168, 4, 1);
  if (WiFi.softAPIP() != dashboardIp &&
      !WiFi.softAPConfig(dashboardIp, dashboardIp, IPAddress(255, 255, 255, 0)))
    return false;
  localServer.on("/", HTTP_GET, []() {
    localServer.sendHeader("Cache-Control", "no-store, max-age=0");
    localServer.send_P(200, "text/html; charset=utf-8", LOCAL_DASHBOARD_HTML);
  });
  localServer.on("/api/settings", HTTP_GET,
                 []() { sendLocalJson(200, localSettingsJson()); });
  localServer.on("/api/settings", HTTP_POST, saveLocalSettings);
  localServer.onNotFound(
      []() { sendLocalJson(404, "{\"error\":\"Not found\"}"); });
  localServer.begin();
  return true;
}

void serviceLocalDashboard(uint32_t now) {
  if (localDashboardStarted) {
    localServer.handleClient();
    return;
  }
  if (!kDashboardConfigured || int32_t(now - nextDashboardAttempt) < 0) return;

  // retry dashboard startup after access point failure
  localDashboardStarted = startLocalDashboard();
  if (!localDashboardStarted) {
    WiFi.mode(WIFI_OFF);
    nextDashboardAttempt = millis() + kDashboardRetryMs;
  }
}

bool attachLampPwm(LampPwmOutput output) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  if (!ledcAttachChannel(output.pin, LAMP_PWM_HZ, LAMP_PWM_BITS, output.channel))
    return false;
  // Arduino 3.x reports zero frequency when the channel starts at zero duty.
  if (ledcWrite(output.pin, 0)) return true;

  ledcDetach(output.pin);
  pinMode(output.pin, OUTPUT);
  digitalWrite(output.pin, LOW);
  return false;
#else
  if (ledcSetup(output.channel, LAMP_PWM_HZ, LAMP_PWM_BITS) == 0) return false;
  ledcWrite(output.channel, 0);
  ledcAttachPin(output.pin, output.channel);
  return true;
#endif
}

void writeLampPwm(LampPwmOutput output, uint8_t duty) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcWrite(output.pin, duty);
#else
  ledcWrite(output.channel, duty);
#endif
}

bool initLampPwm() {
  pinMode(WARM_PWM_GPIO, OUTPUT);
  pinMode(COOL_PWM_GPIO, OUTPUT);
  digitalWrite(WARM_PWM_GPIO, LOW);
  digitalWrite(COOL_PWM_GPIO, LOW);

  const bool warmReady = attachLampPwm(kWarmPwm);
  const bool coolReady = attachLampPwm(kCoolPwm);
  return warmReady && coolReady;
}

uint8_t dutyFromCommand(float commandPct) {
  if (commandPct <= 0.0f) return 0;
  // map controller percent into configured pwm duty range
  const float clamped = constrain(commandPct, 0.0f, 100.0f);
  return uint8_t(
      LAMP_MIN_DUTY +
      int(clamped * (LAMP_MAX_DUTY - LAMP_MIN_DUTY) / 100.0f + 0.5f));
}

void setLamp(uint8_t duty, bool isWarm) {
  if (!pwmReady) return;
  // Turn the inactive channel off first, including on a color change.
  if (isWarm) {
    writeLampPwm(kCoolPwm, 0);
    writeLampPwm(kWarmPwm, duty);
    warmDuty = duty;
    coolDuty = 0;
  } else {
    writeLampPwm(kWarmPwm, 0);
    writeLampPwm(kCoolPwm, duty);
    warmDuty = 0;
    coolDuty = duty;
  }
}

void restorePollingTof() {
  tof.stopRangeContinuous();
  if (tof.Status != VL53L0X_ERROR_NONE || !startTofPolling() ||
      tof.clearInterruptMask(false) != VL53L0X_ERROR_NONE) {
    tofReady = false;
    nextTofRetry = millis() + TOF_RETRY_MS;
  } else {
    lastTofMeasurement = millis();
  }
  resetOccupancy();
}

bool holdPwmPinsLow() {
  setLamp(0, warm);
#if ESP_ARDUINO_VERSION_MAJOR >= 3
  ledcDetach(WARM_PWM_GPIO);
  ledcDetach(COOL_PWM_GPIO);
#else
  ledcDetachPin(WARM_PWM_GPIO);
  ledcDetachPin(COOL_PWM_GPIO);
#endif
  const gpio_num_t warmPin = static_cast<gpio_num_t>(WARM_PWM_GPIO);
  const gpio_num_t coolPin = static_cast<gpio_num_t>(COOL_PWM_GPIO);
  // hold lamp pwm pins low while esp32 sleeps
  if (rtc_gpio_init(warmPin) != ESP_OK || rtc_gpio_init(coolPin) != ESP_OK ||
      rtc_gpio_set_direction(warmPin, RTC_GPIO_MODE_OUTPUT_ONLY) != ESP_OK ||
      rtc_gpio_set_direction(coolPin, RTC_GPIO_MODE_OUTPUT_ONLY) != ESP_OK ||
      rtc_gpio_set_level(warmPin, 0) != ESP_OK ||
      rtc_gpio_set_level(coolPin, 0) != ESP_OK ||
      rtc_gpio_hold_en(warmPin) != ESP_OK ||
      rtc_gpio_hold_en(coolPin) != ESP_OK)
    return false;
  return true;
}

void releaseOutputPinHolds() {
  const gpio_num_t warmPin = static_cast<gpio_num_t>(WARM_PWM_GPIO);
  const gpio_num_t coolPin = static_cast<gpio_num_t>(COOL_PWM_GPIO);
  rtc_gpio_hold_dis(warmPin);
  rtc_gpio_hold_dis(coolPin);
  rtc_gpio_deinit(warmPin);
  rtc_gpio_deinit(coolPin);
}

void abortSleepAndResume(uint32_t now) {
  releaseOutputPinHolds();
  pwmReady = initLampPwm();
  restorePollingTof();
  nextSleepAttempt = now + TOF_RETRY_MS;
}

void maybeEnterTofSleep(uint32_t now) {
  if (!settingsReady || !confirmedAbsence() ||
      int32_t(now - nextSleepAttempt) < 0)
    return;
  nextSleepAttempt = now + TOF_RETRY_MS;
  // require recent tof interrupt before using gpio1 as wake source
  if (!tofWakeIrqSeen || uint32_t(now - lastTofWakeIrq) > TOF_STALE_MS)
    return;
  const FixPoint1616_t low = FixPoint1616_t(TOF_WAKE_THRESHOLD_MM + 1) << 16;
  const FixPoint1616_t high = FixPoint1616_t(TOF_ABSENT_MIN_MM) << 16;
  // ST loads special tuning for thresholds above 254 mm when ranging starts,
  // so configure the interrupt between StopMeasurement and StartMeasurement.
  tof.stopRangeContinuous();
  if (tof.Status != VL53L0X_ERROR_NONE ||
      tof.setInterruptThresholds(low, high) != VL53L0X_ERROR_NONE ||
      tof.setGpioConfig(VL53L0X_DEVICEMODE_CONTINUOUS_TIMED_RANGING,
                        VL53L0X_GPIOFUNCTIONALITY_THRESHOLD_CROSSED_LOW,
                        VL53L0X_INTERRUPTPOLARITY_LOW) != VL53L0X_ERROR_NONE ||
      !tof.startRangeContinuous(TOF_CONTINUOUS_PERIOD_MS) ||
      tof.clearInterruptMask(false) != VL53L0X_ERROR_NONE) {
    restorePollingTof();
    return;
  }
  // Let the sensor complete another range; a person returning now should pull
  // GPIO1 low and prevent sleep rather than cause an immediate sleep/wake loop.
  delay(TOF_WAKE_PIN_SETTLE_MS);
  if (digitalRead(TOF_WAKE_GPIO) != HIGH) {
    restorePollingTof();
    return;
  }
  if (!holdPwmPinsLow()) {
    abortSleepAndResume(millis());
    return;
  }
  const gpio_num_t wakePin = static_cast<gpio_num_t>(TOF_WAKE_GPIO);
  // wake esp32 when tof gpio1 falls low
  if (rtc_gpio_init(wakePin) != ESP_OK ||
      rtc_gpio_set_direction(wakePin, RTC_GPIO_MODE_INPUT_ONLY) != ESP_OK ||
      rtc_gpio_pullup_en(wakePin) != ESP_OK ||
      rtc_gpio_pulldown_dis(wakePin) != ESP_OK ||
      esp_sleep_enable_ext0_wakeup(wakePin, 0) != ESP_OK) {
    rtc_gpio_deinit(wakePin);
    abortSleepAndResume(millis());
    return;
  }
  if (rtc_gpio_get_level(wakePin) != HIGH) {
    esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_EXT0);
    rtc_gpio_deinit(wakePin);
    abortSleepAndResume(millis());
    return;
  }
  digitalWrite(PHOTORESISTOR_POWER_GPIO, LOW);
  delay(10);  // Discharge the divider before the output pins lose power.
  WiFi.mode(WIFI_OFF);
  tofSleepMarker = kTofSleepMarker;
  esp_deep_sleep_start();
}

void updateLampPwm() {
  if (!pwmReady) return;
  const uint8_t currentDuty = warm ? warmDuty : coolDuty;
  if (currentDuty == desiredDuty && (warm ? coolDuty == 0 : warmDuty == 0))
    return;
  // move active pwm channel one count toward requested duty
  const uint8_t nextDuty = currentDuty < desiredDuty   ? currentDuty + 1
                           : currentDuty > desiredDuty ? currentDuty - 1
                                                       : currentDuty;
  setLamp(nextDuty, warm);
}

void sample() {
  const uint32_t lightMv = analogReadMilliVolts(PHOTORESISTOR_ADC_GPIO);
  float measured = 0, error = 0, command = 0;
  if (settingsReady) {
    // scale photoresistor voltage and smooth measured light
    const float instantMeasured =
        constrain(100.0f * (float(lightMv) - CONTROL_LIGHT_ZERO_MV) /
                      (CONTROL_LIGHT_100_MV - CONTROL_LIGHT_ZERO_MV),
                  0.0f, 100.0f);
    if (!filterReady) {
      filteredMeasured = instantMeasured;
      filterReady = true;
    } else {
      filteredMeasured +=
          CONTROL_FILTER_ALPHA * (instantMeasured - filteredMeasured);
    }
    measured = filteredMeasured;
    error = float(target) - measured;
    command = target == 0 ? 0.0f : constrain(CONTROL_KP * error, 0.0f, 100.0f);
  } else {
    filterReady = false;
  }
  // Gate PWM duty on valid settings and occupancy.
  const bool active = pwmReady && settingsReady;
  const bool occupancyGate = occupancyGateActive();
  desiredDuty = active && !occupancyGate ? dutyFromCommand(command) : 0;
  // request zero lamp duty when control is unavailable or target is zero
  if (!active || target == 0) {
    desiredDuty = 0;
    setLamp(0, warm);
  }
}
}  // namespace

void setup() {
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT && ARDUINO_USB_MODE
  // A closed USB monitor must not delay dashboard handling or PWM updates.
  Serial.setTxTimeoutMs(0);
#endif
  initPhotoresistor();
  delay(1500);
  // release held output pins after tof wake or interrupted sleep
  const esp_sleep_wakeup_cause_t wakeCause = esp_sleep_get_wakeup_cause();
  wokeFromTofSleep = wakeCause == ESP_SLEEP_WAKEUP_EXT0;
  recoverTofAfterSleep = wokeFromTofSleep || tofSleepMarker == kTofSleepMarker;
  if (recoverTofAfterSleep) {
    releaseOutputPinHolds();
    rtc_gpio_deinit(static_cast<gpio_num_t>(TOF_WAKE_GPIO));
  }
  tofSleepMarker = 0;
  pinMode(TOF_WAKE_GPIO, INPUT_PULLUP);
  restoreSettings();
  pwmReady = initLampPwm();
  if (!kDashboardConfigured) {
    Serial.println(
        "# AP_CONFIG_MISSING: set AP_SSID and an 8+ character AP_PASSWORD in "
        "ignored wifi_secrets.h");
  }
  serviceLocalDashboard(millis());
  if (wokeFromTofSleep) {
    // Allow time for a phone to reconnect while the ToF confirms presence.
    nextSleepAttempt = millis() + TOF_WAKE_RECONNECT_MS;
  }
  tofBusStarted = Wire1.begin(TOF_SDA_GPIO, TOF_SCL_GPIO, I2C_CLOCK_HZ);
  if (recoverTofAfterSleep && tofBusStarted) resetTofAfterWake();
  nextTofRetry = millis();
  nextTofPoll = millis();
  tickTof(millis());
  nextSample = millis();
  nextPwmStep = millis();
}

void loop() {
  const uint32_t now = millis();
  serviceLocalDashboard(now);
  tickTof(millis());
  // run light controller and pwm ramp on separate schedules
  if (int32_t(millis() - nextSample) >= 0) {
    nextSample = millis() + CONTROL_SAMPLE_MS;
    sample();
  }
  if (int32_t(millis() - nextPwmStep) >= 0) {
    nextPwmStep = millis() + CONTROL_PWM_STEP_MS;
    updateLampPwm();
  }
  maybeEnterTofSleep(millis());
  delay(2);
}
