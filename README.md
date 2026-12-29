# Adaptive Desk Lamp

**Georgia Tech · ECE 4180 final project · Aditya Dutt and Aryan Gupta**

We retrofitted a rechargeable desk lamp with an ESP32-S3. As daylight fades, the lamp adds light. When you leave the desk, it switches off. We kept the original LEDs, driver, battery, and USB-C charging circuit.

[Watch the finished lamp in action](https://aryg.dev/projects/04) · [See the circuit](Schematic/schematic.pdf) · [Explore the firmware](src/control_client.cpp)

<p align="center">
  <a href="docs/media/assembled-lamp.jpg"><img src="docs/media/assembled-lamp.jpg" width="42%" alt="Finished desk lamp with the electronics mounted on the lamp"></a>
  <a href="docs/media/dashboard.png"><img src="docs/media/dashboard.png" width="42%" alt="Local dashboard showing a 70% target, warm LEDs, and occupancy sensing"></a>
</p>

The dashboard preview uses the [HTML served by the ESP32](include/local_dashboard_page.h) with sample settings and a simulated distance reading.

## How it works

A dark desk can mean the sun went down or the person working there went home. We used two sensors so the lamp could respond differently to each situation.

- **Light level.** Every 75 ms, the controller samples a photoresistor and filters the reading. It compares that value with the dashboard target and gradually adjusts the selected LED channel using 16 kHz PWM. The target is a relative light level calibrated at our desk, not a lux measurement.
- **Occupancy.** With sensing enabled, the VL53L0X distance sensor checks for someone at the desk. Five seconds of sustained absence lets the lamp turn off and enter deep sleep. A nearby object can wake the ESP32, but the LEDs stay off until the firmware confirms presence for half a second.
- **Local controls.** The ESP32 hosts its own Wi-Fi network. A phone or laptop can change the brightness target, select warm or cool LEDs, and toggle occupancy sensing. The settings survive sleep and power loss.

## Our contributions

**Aryan Gupta** built the breadboard prototype, integrated the sensors with the control firmware, and built the web dashboard. He also helped identify components during the teardown.

**Aditya Dutt** led the teardown and reverse engineering, wrote the lamp-control logic, 3D-printed the enclosure, and handled most of the final soldering.

## Run the firmware

The [PlatformIO configuration](platformio.ini) targets the ESP32-S3-DevKitC-1 using Arduino and the [Adafruit VL53L0X library](https://github.com/adafruit/Adafruit_VL53L0X). The default environment builds only [control_client.cpp](src/control_client.cpp).

1. Install PlatformIO and open the repository root.
2. Copy [the Wi-Fi template](include/wifi_secrets.example.h) to `include/wifi_secrets.h`. Set `AP_SSID` and a unique `AP_PASSWORD` of at least eight characters. Git ignores this local file. **The firmware can compile without credentials, but the dashboard will stay offline.**
3. Build and upload to the board.

   ```sh
   pio run
   pio run -t upload
   ```

4. Join the lamp’s Wi-Fi network and open [192.168.4.1](http://192.168.4.1/). If PlatformIO cannot find the board, specify the serial port with `--upload-port` during upload.

## Hardware reference

| Connection | ESP32-S3 GPIO |
| --- | --- |
| Photoresistor and 10 kΩ divider | 10 (ADC), 9 (power), 48 (return) |
| Warm and cool driver inputs | 13 (warm), 14 (cool) |
| VL53L0X distance sensor | 6 (SDA), 5 (SCL), 7 (wake interrupt) |

[Pin assignments](include/bench_config.h) · [Control and calibration settings](include/control_config.h) · [Board pinout](docs/media/esp32-s3-pinout.jpg) · [KiCad project](Schematic/Embedded_Lamp)

## What we learned

One of the trickiest bugs appeared after the lamp went to sleep. The distance sensor woke the ESP32, but the lamp and dashboard only came back when we reopened the serial monitor. Skipping debug output when the USB buffer was full let the lamp resume on its own.

The [build notes](docs/build-notes.md) cover the original driver measurements, a dimming demo, the failed color sensors, and how the wall behind the chair affected occupancy detection.

## AI Use Policy
Most of the content in this repo was human generated. The [wifi page html](include/local_dashboard_page.h) was AI-generated. The [testing.cpp](src/testing.cpp) was also AI-generated, but wasn't used in our final code, it was used to test the integration of each sensor as it was being integrated into the final circuit. Currently it only contains some photoresistor test code.
