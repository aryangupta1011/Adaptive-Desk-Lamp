#pragma once

#include <Arduino.h>

#include "bench_config.h"

static_assert(PHOTORESISTOR_ADC_GPIO != PHOTORESISTOR_POWER_GPIO &&
                  PHOTORESISTOR_RETURN_GPIO != PHOTORESISTOR_ADC_GPIO &&
                  PHOTORESISTOR_RETURN_GPIO != PHOTORESISTOR_POWER_GPIO,
              "Photoresistor pins must be distinct");

inline void initPhotoresistor() {
  // pull divider return low when wired to gpio
  if (PHOTORESISTOR_RETURN_GPIO >= 0) {
    pinMode(PHOTORESISTOR_RETURN_GPIO, OUTPUT_OPEN_DRAIN);
    digitalWrite(PHOTORESISTOR_RETURN_GPIO, LOW);
  }
  pinMode(PHOTORESISTOR_POWER_GPIO, OUTPUT);
  digitalWrite(PHOTORESISTOR_POWER_GPIO, HIGH);
  analogSetPinAttenuation(PHOTORESISTOR_ADC_GPIO, ADC_11db);
}
