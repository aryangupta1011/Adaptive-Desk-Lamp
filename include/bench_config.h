#pragma once

// ESP32-S3-DevKitC-1 PCB pin map.
// The ToF breakout uses 3V3. Connect ToF and lamp driver to board ground.
#define TOF_SDA_GPIO 6
#define TOF_SCL_GPIO 5
#define TOF_WAKE_GPIO 7  // VL53L0X GPIO1 interrupt on the PCB.
#define TOF_XSHUT_GPIO -1
#define WARM_PWM_GPIO 13  // Lamp driver Warm PWM input.
#define COOL_PWM_GPIO 14  // Lamp driver Cool PWM input.
#define PHOTORESISTOR_ADC_GPIO 10  // Divider midpoint, ADC1.
#define PHOTORESISTOR_POWER_GPIO 9  // Drives the divider after boot.
#define PHOTORESISTOR_RETURN_GPIO 48  // Return for the 10 kΩ divider. -1 uses board GND.

#define I2C_CLOCK_HZ 100000

#define SAMPLE_INTERVAL_MS 250
#define TOF_L0_BUDGET_US 50000
#define TOF_L0_LONG_BUDGET_US 100000  // Diagnostic profile; compare separately.
#define TOF_L1_BUDGET_MS 50
