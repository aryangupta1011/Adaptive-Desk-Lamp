# Building the adaptive desk lamp

[Project overview](../README.md) · [Schematic](../Schematic/schematic.pdf) · [Original lamp wire colors](lamp-wiring.txt)

## Tracing the LED driver

Aditya led the teardown. We used continuity measurements to reconstruct the circuit in KiCad. The red dashed box in the diagram marks the original lamp circuit. We never identified its controller IC, but an oscilloscope let us measure its two PWM signals before removing it.

| Original controller measurement | Observed value |
| --- | --- |
| Switching frequency | About 16 kHz |
| Peak voltage | 3.89 V |
| Duty cycle | About 6.3–62.6% |

We connected the ESP32 to the existing driver inputs and tested dimming before integrating the sensors.

<p align="center">
  <a href="media/dimming-demo.mp4"><img src="media/dimming-preview.gif" width="26%" alt="ESP32 cycling the lamp brightness during a bench test"></a>
  <a href="media/teardown.jpg"><img src="media/teardown.jpg" width="55%" alt="Disassembled lamp and original control electronics"></a>
</p>

[Full dimming clip](media/dimming-demo.mp4) · [Teardown photos](media/teardown.jpg)

[![Lamp circuitry and ESP32 connections](media/circuit.jpg)](../Schematic/schematic.pdf)

## Calibrating the light sensor

Both TCS34725 color sensors failed after integration with the protoboard. The cause remained undetermined. We replaced them with a photoresistor, which measured about 80–90 mV in darkness and 1,880 mV in a normally lit room.

## Detecting an empty desk

The ToF sensor sometimes misclassified an empty desk because its readings depended on what was behind the chair. With the lamp mounted, we measured 499–633 mm with someone seated and 1,404–1,427 mm with the chair moved out of the sensor’s view. When there was no wall behind the chair, the sensor sometimes returned invalid readings or falsely reported a nearby object. We set the firmware to confirm presence after 0.5 seconds of readings within 900 mm and absence after 5 seconds of sustained evidence. An occasional false reading could still wake the ESP32, but the lamp stayed off until the sensor confirmed that someone had returned.

## Waking without a serial monitor

The lamp sometimes stayed dark when someone returned. The wake log confirmed that the ToF interrupt woke the ESP32, but the lamp and Wi-Fi remained unavailable until the USB serial monitor was reopened. We suspected that frequent USB debug output was stalling the main loop. We removed USB transmit waits from normal operation and skipped telemetry when the transmit buffer lacked space. The lamp and Wi-Fi then resumed after wake.

## Related designs and future work

- **BenQ ScreenBar Halo.** The original monitor light automatically adjusts toward 500 lux and had a reported list price of $179. Our retrofit keeps hardware costs down by reusing the lamp housing, LED driver, and battery. We spent about $25 on parts, excluding the ESP32 and other lab-supplied components. [BenQ product page](https://www.benq.com/en-us/lighting/monitor-light/screenbar-halo.html) · [Price reference](https://the-gadgeteer.com/2022/02/04/benq-screenbar-halo-led-monitor-light-review/)
- **ESP32 Smart Room Light.** This project uses a photoresistor and a web interface to switch a light on or off. Our proportional controller varies PWM duty cycle to bring the measured light level toward a user-selected target. [Project repository](https://github.com/ms-harshini/ESP32-Smart-Room-Light)
- **SmartDeskLamp.** This STM32 design combines ambient-light feedback, presence detection, PWM dimming, and an on-device OLED. Our ESP32 hosts a dashboard that displays occupancy status and lets a phone or computer on the lamp's Wi-Fi network change the target light level, LED channel, and occupancy setting. [Project repository](https://github.com/HClOLyw/smartdesklamp)

With more time, we would measure active and sleep current, characterize battery life, and refine occupancy detection for different desk layouts. We would also like to blend the warm and cool channels with a slider. A custom PCB could reduce the size of the electronics mounted on the lamp.
