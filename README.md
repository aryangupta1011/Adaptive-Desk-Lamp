# Adaptive Desk Lamp with Closed-Loop Brightness Control

**ECE 4180 Final Project — Aditya Dutt and Aryan Gupta**

We upgraded a standard USB-C rechargeable desk lamp to be able to maintain a roughly steady lighting on the desk as daylight changes. We used an ESP32-S3 which adjusts the selected warm or cool LED channel (via PWM) using light feedback from a photoresistor. We also have a dashboard hosted directly on the ESP32's Wi-Fi access point that a user can access on their phone or computer to set the target light level, select the LED channel (either warm or cool), and enable or disable occupancy sensing via the Time-of-Flight sensor. The lamp and the ESP runs from its original battery and charging circuitry.

## Running the firmware

This is a public snapshot of our joint project. Aryan built the breadboard prototype and web dashboard. Aditya led the reverse engineering, printed the enclosure and handled most of the final soldering.

1. Open this directory in PlatformIO. The default environment targets the ESP32-S3-DevKitC-1.
2. Copy `include/wifi_secrets.example.h` to `include/wifi_secrets.h`. Choose a name and a unique password for the lamp’s own Wi-Fi network. The local file is ignored by Git.
3. Build with `pio run` and upload with `pio run -t upload`. Use `--upload-port` if PlatformIO cannot detect the board.
4. Connect to the lamp’s Wi-Fi network and open [the dashboard](http://192.168.4.1/).

## Hardware and firmware

| Peripheral | Purpose |
| --- | --- |
| Photoresistor and 10 kΩ divider | GPIO10 samples the light near the work area through ADC1. The firmware maps 85–1,880 mV to a relative 0–100% light level. |
| Warm and cool LED driver inputs | An 8-bit 16 kHz PWM signal on GPIO13 or GPIO14 controls either the warm or cool LEDs on the lamp. A P controller (full PID controller was determined to be overengineered and unnecessary) uses the difference between the target brightness and measured light reading to set the duty cycle. |
| VL53L0X time-of-flight sensor | I²C on GPIO6 (SDA) and GPIO5 (SCL) provides the distance readings for detecting occupancy. After a significant period of there being no detection of a person, the occupancy feature turns off the LEDs and enters deep sleep. The powered sensor then signals an active-low wake on GPIO7 when it detects a nearby target. |
| Wi-Fi and flash storage | The ESP32 hosts the dashboard at `http://192.168.4.1/` and restores the target brightness, channel (warm or cool) , and occupancy setting from non-volatile storage after power loss or deep sleep wake. |

In terms of libraries used, the code uses the [Adafruit VL53L0X library](https://github.com/adafruit/Adafruit_VL53L0X) for the ToF sensor. The [Arduino ESP32 core](https://github.com/espressif/arduino-esp32) library was used for I²C, ADC, LEDC PWM and the Wi-Fi web server.

## Circuit and lamp reverse engineering

We disassembled the lamp housing and inspected the internal PCBs to understand the existing power and LED control circuitry. Using a multimeter and continuity testing, we traced the connections between the components and reconstructed the circuit schematic in KiCad (in the red dashed box below). We then used an oscilloscope to understand the original controller’s PWM signals, measuring a switching frequency of approximately 16 kHz, a peak voltage of 3.89 V, and duty cycles ranging from approximately 6.3% to 62.6%. The original controller IC remained unidentified. We determined how it independently controlled the warm and cool LED channels. Then we desoldered the original controller and connected the ESP32’s PWM outputs to the existing driver circuitry, successfully achieving ESP control over the lamp’s brightness and color temperature while preserving the lamp's original LED hardware.

<table>
  <tr>
    <td align="center" valign="top">
      <a href="PXL_20261201_204718929.mp4"><img src="lamp-demo-preview.gif" width="320" alt="Animated lamp reverse-engineering demo"></a><br>
      <p>Demo of the ESP controlling the lamp, cycling its dimming</p>
    </td>
    <td align="center" valign="top">
      <a href="collage.jpg"><img src="collage.jpg" width="320" alt="Lamp reverse-engineering photo collage"></a><br>
      <p>Photos of the lamp during reverse engineering</p>
    </td>
  </tr>
</table>

<img src="CircuitDiagram.jpg" alt="CircuitDiagram" width="450" />

<img src="finalLamp.jpg" alt="finalLamp" width="450" />

## Development challenges
Reverse engineering and disassembling the lamp was difficult since it was a new experience and we were worried about breaking the lamp in a permanent way. In the end, the effort succeeded.

Both TCS34725 color sensors failed after integration with the protoboard. The cause remained undetermined. We replaced them with a photoresistor, which measured about 80–90 mV in darkness and 1,880 mV in a normally lit room. 

The ToF sensor sometimes misclassified an empty desk because its readings depended on what was behind the chair. With the lamp mounted, we measured 499–633 mm with someone seated and 1,404–1,427 mm with the chair moved out of the sensor’s view. When there was no wall behind the chair, the sensor sometimes returned invalid readings or falsely reported a nearby object. We set the firmware to confirm presence after 0.5 seconds of readings within 900 mm and absence after 5 seconds of sustained evidence. An occasional false reading could still wake the ESP32, but the lamp stayed off until the sensor confirmed that someone had returned.

There was another issue where the ToF sensor was unable to turn the lamp back on after some time with no occupancy. The wake log confirmed that the ToF interrupt woke the ESP32, but the lamp and Wi-Fi remained unavailable until the USB serial monitor was reopened. We suspected that frequent USB debug output was stalling the main loop. We removed USB transmit waits from normal operation and skipped telemetry when the transmit buffer lacked space. The lamp and Wi-Fi then resumed after wake.

## Related designs and future work

- **BenQ ScreenBar Halo.** The original monitor light automatically adjusts toward 500 lux and had a reported list price of $179. Our retrofit keeps hardware costs down by reusing the lamp housing, LED driver, and battery. We spent about $25 on parts, excluding the ESP32 and other lab-supplied components. [BenQ product page](https://www.benq.com/en-us/lighting/monitor-light/screenbar-halo.html) · [Price reference](https://the-gadgeteer.com/2022/02/04/benq-screenbar-halo-led-monitor-light-review/)
- **ESP32 Smart Room Light.** This project uses a photoresistor and a web interface to switch a light on or off. Our proportional controller varies PWM duty cycle to bring the measured light level toward a user-selected target. [Project repository](https://github.com/ms-harshini/ESP32-Smart-Room-Light)
- **SmartDeskLamp.** This STM32 design combines ambient-light feedback, presence detection, PWM dimming, and an on-device OLED. Our ESP32 hosts a dashboard that displays occupancy status and lets a phone or computer on the lamp's Wi-Fi network change the target light level, LED channel, and occupancy setting. [Project repository](https://github.com/HClOLyw/smartdesklamp)

With more time, we would measure active and sleep current, characterize battery life, and refine occupancy detection for different desk layouts. We would also let the user have a slider between warm and cool instead of a binary switch. A custom PCB could reduce the size of the electronics mounted on the lamp. 

## AI Use Policy
Most of the content in this repo was human generated. The [wifi page html](include/local_dashboard_page.h) was AI-generated. The [testing.cpp](src/testing.cpp) was also AI-generated, but wasn't used in our final code, it was used to test the integration of each sensor as it was being integrated into the final circuit. Currently it only contains some photoresistor test code.
