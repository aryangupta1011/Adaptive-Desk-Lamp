#include <Arduino.h>

#include "photoresistor.h"

void setup() {
  Serial.begin(115200);

  initPhotoresistor();
  delay(10);
}

void loop() {
  Serial.print("light_mv=");
  Serial.println(analogReadMilliVolts(PHOTORESISTOR_ADC_GPIO));
  delay(SAMPLE_INTERVAL_MS);
}
