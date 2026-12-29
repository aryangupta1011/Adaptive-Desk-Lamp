#pragma once

// Photoresistor readings from the PCB test. A bright room already at 1880 mV
// needs no added light. Clamp stronger light, such as a flashlight, to 100%.
#define CONTROL_LIGHT_ZERO_MV 85
#define CONTROL_LIGHT_100_MV 1880

// The dashboard target is a relative light level. The P output is
// Kp * (target - measured), clamped to 0..100 before driver duty conversion.
#define CONTROL_KP 1.5f
#define CONTROL_SAMPLE_MS 75
#define CONTROL_FILTER_ALPHA \
  0.50f  // New light reading's share of filtered value.
#define CONTROL_PWM_STEP_MS \
  5  // One PWM count per step, independent of light reads.

// Mounted demo geometry: seated was 530..561 mm with the chair in the beam.
// Empty-beam readings may be a valid far wall or alternating RANGE_2/RANGE_4
// when the wall is no longer behind the user. Recheck after moving the lamp.
#define TOF_PRESENT_MAX_MM 900
#define TOF_ABSENT_MIN_MM 1200
#define TOF_PRESENT_CONFIRM_MS 500
#define TOF_ABSENT_CONFIRM_MS 5000
#define TOF_STALE_MS 1000
#define TOF_POLL_MS 20
#define TOF_CONTINUOUS_PERIOD_MS 120
#define TOF_RETRY_MS 5000

// The VL53L0X GPIO1 interrupt wakes the ESP32 when a valid range falls
// below this fixed presence threshold.
#define TOF_WAKE_THRESHOLD_MM TOF_PRESENT_MAX_MM
#define TOF_WAKE_PIN_SETTLE_MS (TOF_CONTINUOUS_PERIOD_MS * 2)
#define TOF_WAKE_RECONNECT_MS 15000

// Lamp PWM settings; pin assignments live in bench_config.h.
#define LAMP_PWM_HZ 16000
#define LAMP_PWM_BITS 8
#define LAMP_MIN_DUTY 0
#define LAMP_MAX_DUTY 96
