#include <Arduino.h>
#include <Wire.h>
#include "bench_config.h"

#if defined(TOF_L0)
#include <Adafruit_VL53L0X.h>
Adafruit_VL53L0X tof;
#elif defined(TOF_L1)
#include <Adafruit_VL53L1X.h>
Adafruit_VL53L1X tof(-1, -1);
#endif

#if defined(MODE_TOF) && !defined(TOF_L0) && !defined(TOF_L1)
#error Select a confirmed ToF driver.
#endif
#if SAMPLE_INTERVAL_MS < 150
#error Sample interval is too short for the configured sensor times.
#endif

constexpr uint8_t kAddress = 0x29;
TwoWire *const tofBus = &Wire1;
constexpr bool tofPinsSet = TOF_SDA_GPIO >= 0 && TOF_SCL_GPIO >= 0;
constexpr bool pinOverlap = tofPinsSet && TOF_SDA_GPIO == TOF_SCL_GPIO;
bool tofBusStarted = false, tofReady = false;
bool tofIdMismatch = false;
bool tofIdUnknown = false;
uint32_t nextSample = 0;

bool ping(TwoWire& bus, uint8_t address) {
  bus.beginTransmission(address);
  return bus.endTransmission() == 0;
}

struct TofSample {
  uint16_t mm = 0;
  String status = "DISABLED";
};

#if defined(TOF_L0) || defined(TOF_L1)
bool initTof() {
#if defined(TOF_L0)
#if defined(TOF_L0_LONG)
  return tof.begin(kAddress, false, tofBus,
                   Adafruit_VL53L0X::VL53L0X_SENSE_LONG_RANGE) &&
         tof.setMeasurementTimingBudgetMicroSeconds(TOF_L0_LONG_BUDGET_US);
#else
  return tof.begin(kAddress, false, tofBus) &&
         tof.setMeasurementTimingBudgetMicroSeconds(TOF_L0_BUDGET_US);
#endif
#else
  return tof.begin(kAddress, tofBus) && tof.setTimingBudget(TOF_L1_BUDGET_MS) &&
         tof.startRanging();
#endif
}

TofSample readTof() {
  TofSample t;
  // check tof bus before asking sensor for range data
  if (!ping(*tofBus, kAddress)) {
    t.status = "BUS_ERROR";
    return t;
  }
#if defined(TOF_L0)
  VL53L0X_RangingMeasurementData_t m = {};
  m.RangeStatus = 255;
  tof.rangingTest(&m, false);
  if (m.RangeStatus == 0) {
    t.mm = m.RangeMilliMeter;
    t.status = "OK";
  } else
    t.status = "RANGE_" + String(m.RangeStatus);
#else
  if (!tof.dataReady()) {
    t.status = "NOT_READY";
    return t;
  }
  int16_t mm = tof.distance();
  if (mm >= 0) {
    t.mm = mm;
    t.status = "OK";
  } else
    t.status = "RANGE_ERROR_" + String(tof.vl_status);
  if (!tof.clearInterrupt()) t.status = "CLEAR_ERROR_" + String(tof.vl_status);
#endif
  return t;
}
#endif

void scanTofBus() {
  Serial.printf("# scan Wire1 ToF GPIO%d SDA/GPIO%d SCL:", TOF_SDA_GPIO,
                TOF_SCL_GPIO);
  uint8_t count = 0;
  for (uint8_t address = 8; address < 120; ++address) {
    if (ping(*tofBus, address)) {
      Serial.printf(" 0x%02X", address);
      ++count;
    }
  }
  if (!count) Serial.print(" none");
  Serial.println();
}

enum class TofChip { UNKNOWN, VL53L0X, VL53L1X };

TofChip identifyTof(TwoWire& bus) {
  // Read-only probes from ST datasheet reference registers, on Wire1 only.
  if (!ping(bus, kAddress)) return TofChip::UNKNOWN;
  uint8_t l0 = 0, l1model = 0, l1module = 0;
  bus.beginTransmission(kAddress);
  bus.write(0xC0);
  bool l0ok = bus.endTransmission(false) == 0 &&
              bus.requestFrom(kAddress, uint8_t(1)) == 1;
  if (l0ok) l0 = bus.read();
  if (l0ok && l0 == 0xEE) return TofChip::VL53L0X;
  bus.beginTransmission(kAddress);
  bus.write(0x01);
  bus.write(0x0F);
  bool l1ok = bus.endTransmission(false) == 0 &&
              bus.requestFrom(kAddress, uint8_t(2)) == 2;
  if (l1ok) {
    l1model = bus.read();
    l1module = bus.read();
  }
  if (l1ok && l1model == 0xEA && l1module == 0xCC)
    return TofChip::VL53L1X;
  return TofChip::UNKNOWN;
}

#if defined(MODE_TOF)
void printTofSample() {
  TofSample t;
  if (!tofPinsSet)
    t.status = "PINS_UNSET";
  else if (pinOverlap)
    t.status = "PIN_OVERLAP";
  else if (!tofBusStarted)
    t.status = "BUS_START_FAILED";
  else if (tofIdUnknown)
    t.status = "ID_UNCONFIRMED";
  else if (tofIdMismatch)
    t.status = "ID_MISMATCH";
  else if (!tofReady)
    t.status = "INIT_FAILED";
  else
    t = readTof();
  if (t.status == "OK")
    Serial.printf("ToF: %u mm\n", t.mm);
  else
    Serial.printf("ToF: %s\n", t.status.c_str());
}
#endif

void setup() {
  Serial.begin(115200);
  delay(1500);
  if (!tofPinsSet)
    Serial.println("# PINS_UNSET: edit include/bench_config.h");
  else if (pinOverlap)
    Serial.println("# PIN_OVERLAP: ToF SDA and SCL must use distinct GPIOs");
  else {
    tofBusStarted = tofBus->begin(TOF_SDA_GPIO, TOF_SCL_GPIO, I2C_CLOCK_HZ);
    if (!tofBusStarted) Serial.println("# ToF BUS_START_FAILED");
  }
#if defined(MODE_SCAN)
  if (tofBusStarted) {
    scanTofBus();
    const TofChip chip = identifyTof(*tofBus);
    Serial.println(chip == TofChip::VL53L0X   ? "ToF: VL53L0X"
                   : chip == TofChip::VL53L1X ? "ToF: VL53L1X"
                                               : "ToF: unconfirmed");
  }
#endif
#if defined(MODE_TOF)
  if (tofBusStarted) {
    // match tof chip to selected driver before initialization
    const TofChip chip = identifyTof(*tofBus);
    tofIdUnknown = chip == TofChip::UNKNOWN;
#if defined(TOF_L0)
    tofIdMismatch = !tofIdUnknown && chip != TofChip::VL53L0X;
#else
    tofIdMismatch = !tofIdUnknown && chip != TofChip::VL53L1X;
#endif
    if (tofIdMismatch)
      Serial.println("# ToF ID_MISMATCH: selected driver does not match chip");
    else if (!tofIdUnknown) {
      tofReady = initTof();
      if (!tofReady) Serial.println("# ToF INIT_FAILED: check power and bus");
    }
  }
#endif
  nextSample = millis();
}

void loop() {
#if defined(MODE_SCAN)
  delay(1000);
#else
  // yield briefly until next sample deadline
  if (int32_t(millis() - nextSample) < 0) {
    delay(1);
    return;
  }
#if defined(MODE_TOF)
  printTofSample();
#endif
  // skip overdue slots after slow sensor reads
  nextSample += SAMPLE_INTERVAL_MS;
  if (int32_t(millis() - nextSample) >= 0)
    nextSample = millis() + SAMPLE_INTERVAL_MS;
#endif
}
