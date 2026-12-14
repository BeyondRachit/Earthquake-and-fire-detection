<div align="center">

# 🌍 Earthquake & Fire Detection

### 🚨 ESP32-based disaster monitoring with real-time alerts

An IoT college project that detects fire indicators and abnormal vibration, displays local warnings, and can send remote alerts through GSM and Blynk.

[![ESP32](https://img.shields.io/badge/ESP32-Microcontroller-E7352C?style=for-the-badge&logo=espressif&logoColor=white)](https://www.espressif.com/en/products/socs/esp32)
[![Arduino](https://img.shields.io/badge/Arduino-IDE-00979D?style=for-the-badge&logo=arduino&logoColor=white)](https://www.arduino.cc/)
[![Blynk](https://img.shields.io/badge/Blynk-IoT%20Dashboard-23C48E?style=for-the-badge&logo=blynk&logoColor=white)](https://blynk.cloud/)
[![C++](https://img.shields.io/badge/C++-Firmware-00599C?style=for-the-badge&logo=cplusplus&logoColor=white)](https://isocpp.org/)

[![GitHub stars](https://img.shields.io/github/stars/BeyondRachit/Earthquake-and-fire-detection?style=flat-square&color=yellow)](https://github.com/BeyondRachit/Earthquake-and-fire-detection/stargazers)
[![GitHub forks](https://img.shields.io/github/forks/BeyondRachit/Earthquake-and-fire-detection?style=flat-square&color=blue)](https://github.com/BeyondRachit/Earthquake-and-fire-detection/network)
[![GitHub last commit](https://img.shields.io/github/last-commit/BeyondRachit/Earthquake-and-fire-detection?style=flat-square)](https://github.com/BeyondRachit/Earthquake-and-fire-detection/commits/main)

</div>

---

## 🧭 Project Overview

| 🔥 Fire monitoring | 📳 Vibration detection | 📡 Remote alerts | 📟 Local status |
| --- | --- | --- | --- |
| MQ-2, flame and temperature sensors | MPU6050 with calibration and motion filtering | SIM800L SMS/call and optional Blynk dashboard | 16×2 LCD, LEDs and buzzer |

## 🧰 Tech Stack & Components

**Platform:** [![ESP32](https://img.shields.io/badge/ESP32-000000?style=flat-square&logo=espressif&logoColor=white)](https://www.espressif.com/en/products/socs/esp32)
[![Arduino](https://img.shields.io/badge/Arduino-00979D?style=flat-square&logo=arduino&logoColor=white)](https://www.arduino.cc/)
[![C++](https://img.shields.io/badge/C++-00599C?style=flat-square&logo=cplusplus&logoColor=white)](https://isocpp.org/)

**IoT & communication:** [![Blynk](https://img.shields.io/badge/Blynk-23C48E?style=flat-square&logo=blynk&logoColor=white)](https://blynk.cloud/)
![Wi-Fi](https://img.shields.io/badge/Wi--Fi-0082FC?style=flat-square&logo=wifi&logoColor=white)
![GSM](https://img.shields.io/badge/SIM800L-GSM%2FGPRS-6A1B9A?style=flat-square)

**Sensors:** MQ-2 · MQ-3 · Flame sensor · DS18B20 · MPU6050

---

## 🛠️ Project Structure

| 📁 Sketch | 🎯 Purpose |
| --- | --- |
| [DisasterDetection](DisasterDetection/DisasterDetection.ino) | Integrated firmware for the project demo |
| [VibrationDetector.h](DisasterDetection/VibrationDetector.h) | MPU6050 calibration, motion filtering and alarm re-arming |
| [BlynkMonitoring.h](DisasterDetection/BlynkMonitoring.h) | Wi-Fi and Blynk telemetry task |
| [secrets.example.h](DisasterDetection/secrets.example.h) | Placeholder configuration for the optional Blynk connection |
| [earthquake](examples/earthquake/earthquake.ino) | Standalone sensor and local alarm prototype |
| [sim800l](examples/sim800l/sim800l.ino) | Standalone GSM diagnostic that attempts an SMS and call on startup when the SIM registers |

---

## 📡 Pin Assignments

| 🔧 Component | 🔌 ESP32 Connections |
| --- | --- |
| 🌡️ MQ-2 analog output | GPIO 34 |
| 🔥 Flame module analog output | GPIO 35 |
| 🍷 MQ-3 analog output (local alarm) | GPIO 32 |
| 🌡️ DS18B20 data | GPIO 4 |
| 📊 LCD and MPU6050 I²C | SDA GPIO 21, SCL GPIO 22 |
| 🟢🟡🔴 Green, yellow, and red LEDs | GPIO 25, 26, and 27 respectively |
| 🔊 Buzzer | GPIO 18 |
| 📡 SIM800L UART | ESP32 RX GPIO 16 to modem TX, ESP32 TX GPIO 17 to modem RX |

*The firmware uses I²C addresses 0x27 for the LCD and 0x68 for the MPU6050. Verify the supply and signal levels for your specific breakout boards and connect their grounds to a common reference.*

---

## ⚡ Build and Run

1. 📦 Install the ESP32 board package in Arduino IDE and select your ESP32 board and serial port.
2. 📚 Install OneWire, DallasTemperature, and a LiquidCrystal_I2C library that provides `lcd.init()` and `lcd.backlight()`.
3. 🛠️ Open `DisasterDetection/DisasterDetection.ino` for the integrated project. Open each example from its own folder when testing a subsystem.
4. 📤 Upload to the board and open Serial Monitor at 115200 baud. Confirm the sensor readings and GSM registration before the demo.

*For a local GSM test, replace the `+COUNTRYCODEPHONENUMBER` placeholder with an authorized recipient in international format. Keep your real number and any serial logs containing it out of commits.*

---

## 🚨 Alert Behavior

| 📡 Input | 🎚️ Threshold in the Integrated Sketch | 📋 Result |
| --- | --- | --- |
| 🌡️ MQ-2, 🔥 flame, 🌡️ DS18B20 | MQ-2 ADC > 2500, inverted flame ADC > 2595, or valid temperature > 40 °C | Two or more trigger a local fire alarm and queue an SMS and call. A flame signal can also trigger its own local alarm. |
| 📊 MPU6050 | About 100 samples/second. Motion on any axis must exceed a noise-based threshold (minimum 0.028 g) for three consecutive samples. | One 2.5-second alarm per episode. Rearms once the alarm has finished and the board has been quiet for at least 1.5 seconds. Quiet time can overlap the alarm. |

- 🧪 MQ-3 ADC readings above 2000 turn on the local red LED and buzzer and display an alcohol warning on the LCD. The alarm clears when the reading falls back to 2000 or below. This warning is local only.
- 🔥 An inverted flame ADC reading above 2595 independently activates the local red LED and buzzer and displays **FLAME ALERT**. The Blynk and GSM fire alerts still require two active fire inputs.
- ⛽ When the MQ-2 signal reaches displayed 100% on two consecutive samples, the red LED and buzzer activate and the LCD shows **GAS ALERT**. This local alarm operates independently of the two-input fire alarm and clears when the MQ-2 signal drops below 100%.

✅ With no active warning or alarm, the green LED lights. The GSM task handles remote notifications independently of the sensor loop. Each alert type can enqueue a new notification after its condition has stayed clear for five seconds.

---

## 🎓 College Demo

Start with the green status and show the live Serial Monitor readings. Demonstrate the yellow warning with a single heat or gas indicator and the combined fire alarm with two indicators using a controlled classroom setup. Keep the mounted MPU6050 still for about two seconds after startup. Once Serial Monitor reports **Calibrated**, give its mount a light sideways nudge. Wait for the alarm to finish and Serial Monitor to show **ARMED** before another test. Continuous movement postpones re-arming. The Serial Monitor prints the peak motion, calibrated trigger, and rearm status. Check SMS receipt and the incoming call on the test handset.

The vibration feature measures movement at the sensor. This classroom prototype demonstrates sensor-based detection and notification.

---

## 📊 Blynk Live Dashboard

The web dashboard can show temperature, MQ-2 signal and raw ADC, flame signal, active fire inputs, and alert and sensor-health indicators.

1. 📦 Install the **Blynk** library. In [Blynk Console](https://blynk.cloud/), create an ESP32 Wi-Fi template and a device from it. Add the virtual-pin datastreams listed below and bind them to dashboard widgets. Copy the [example configuration](DisasterDetection/secrets.example.h) to `DisasterDetection/secrets.h` and enter the template ID, template name, device token, and Wi-Fi details there. Git ignores this file. Without it, the firmware builds in standalone mode.
2. 🎯 Select your ESP32 board and port and upload `DisasterDetection/DisasterDetection.ino`. Open Serial Monitor at 115200 and look for `[BLYNK] Connected`. Check that the Blynk device shows Online and the readings change. Values are published about every two seconds. If the temperature sensor is invalid, V0 retains the last valid temperature and V9 shows 0.
3. 📢 Add template events with codes `fire_alert` and `vibration_alert`. Configure mobile push in Blynk if needed. Open the device timeline to verify the `fire_alert` and `vibration_alert` events. The firmware allows at least one minute between events of the same type. Blynk notification settings and phone permissions also apply. Events that occur entirely offline may be missed in Blynk. Local detection and SIM800L alerts operate independently of the Wi-Fi connection.

| 📍 Pin | 📊 Datastream | 📝 Type |
| --- | --- | --- |
| V0 | Temperature (°C) | Double |
| V1 | MQ-2 signal | Integer 0–100% |
| V2 | Flame signal (inverted) | Integer 0–100% |
| V3 | Vibration alert | Integer 0–1 |
| V4 | System status | String |
| V6 | Fire indicators active | Integer 0–100% (0, 33, 67, 100) |
| V7 | Fire alert | Integer 0–1 |
| V9 | Temperature sensor valid | Integer 0–1 |
| V10 | MPU6050 responding | Integer 0–1 |
| V11 | MQ-2 raw ADC | Integer 0–4095 |

*The two MQ-2 cards show the same sample as a percentage of the ADC range and as its original 0–4095 count. MQ-2 and flame percentages show relative sensor signal, not gas concentration or fire probability. The flame signal increases as its raw ADC reading falls. A fire alarm requires at least two of the three indicators (MQ-2, flame, and heat), shown as 67% or 100% on the Fire Inputs gauge. On that gauge 0%, 33%, 67%, and 100% correspond to zero, one, two, and three active inputs.*

---

## 🌐 Connect

[![GitHub](https://img.shields.io/badge/GitHub-Rachit%20Kushwaha-181717?style=for-the-badge&logo=github&logoColor=white)](https://github.com/RACHIT-KUSHWAHA)
[![Instagram](https://img.shields.io/badge/Instagram-%40beyondrachit-E4405F?style=for-the-badge&logo=instagram&logoColor=white)](https://instagram.com/beyondrachit)
[![Telegram](https://img.shields.io/badge/Telegram-%40beyondrachit-26A5E4?style=for-the-badge&logo=telegram&logoColor=white)](https://t.me/beyondrachit)

---

<div align="center">

### Built with ❤️, sensors, and a little bit of code

</div>
