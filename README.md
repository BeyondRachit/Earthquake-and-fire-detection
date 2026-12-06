# Earthquake and Fire Detection

An ESP32 college project that monitors fire indicators, abnormal vibration, and alcohol vapour. A 16×2 LCD, three LEDs, and a buzzer provide local status. A SIM800L can send an SMS and attempt a phone call while the ESP32 continues monitoring.

## Sketches

| Sketch | Purpose |
| --- | --- |
| [DisasterDetection](Disaster/DisasterDetection.ino) | Integrated firmware for the project demo |
| [earthquake](examples/earthquake/earthquake.ino) | Standalone sensor and local alarm prototype |
| [sim800l](examples/sim800l/sim800l.ino) | Standalone GSM diagnostic that attempts an SMS and call on startup when the SIM registers |

## Pin assignments

| Component | ESP32 connections |
| --- | --- |
| MQ-2 analog output | GPIO 34 |
| Flame module analog output | GPIO 35 |
| MQ-3 analog output | GPIO 32 |
| DS18B20 data | GPIO 4 |
| LCD and MPU6050 I²C | SDA GPIO 21, SCL GPIO 22 |
| Green, yellow, and red LEDs | GPIO 25, 26, and 27 respectively |
| Buzzer | GPIO 18 |
| SIM800L UART | ESP32 RX GPIO 16 to modem TX, ESP32 TX GPIO 17 to modem RX |

The firmware uses I²C addresses 0x27 for the LCD and 0x68 for the MPU6050. The table lists signal pins from the code. Verify the supply and signal levels for your specific breakout boards and connect their grounds to a common reference.

## Build and run

1. Install the ESP32 board package in Arduino IDE and select your ESP32 board and serial port.
2. Install OneWire, DallasTemperature, and a LiquidCrystal_I2C library that provides lcd.init() and lcd.backlight().
3. For the integrated project, copy the Disaster folder locally and name the copy DisasterDetection so the Arduino sketch and folder names match. Open DisasterDetection/DisasterDetection.ino from that copy. Open each example from its own folder when testing a subsystem.
4. Upload to the board and open Serial Monitor at 115200 baud. Confirm the sensor readings and GSM registration before the demo.

For a local GSM test, replace the +COUNTRYCODEPHONENUMBER placeholder with an authorized recipient in international format. Keep your real number and any serial logs containing it out of commits.

## Alert behavior

| Input | Threshold in the integrated sketch | Result |
| --- | --- | --- |
| MQ-2, flame, DS18B20 | MQ-2 ADC > 2500, flame ADC < 1500, or valid temperature > 40 °C | One indicator lights yellow. Two or more trigger a local alarm and queue an SMS and call. |
| MPU6050 | Acceleration magnitude differs from 1 g by more than 0.10 g on two consecutive samples, approximately 500 ms apart | Triggers a local movement alarm and queues an SMS and call. |
| MQ-3 | ADC > 2000 | Triggers a local alcohol-vapour alarm and queues an SMS and call. |

With no active warning or alarm, the green LED lights. The GSM task handles remote notifications independently of the sensor loop. Each alert type can enqueue a new notification after its condition has stayed clear for five seconds.

## College demo

Start with the green status and show the live Serial Monitor readings. Demonstrate the yellow warning with one fire indicator and the red alarm with two indicators using a controlled classroom setup. Demonstrate local vibration detection with sustained movement of the sensor mount. Check SMS receipt and the incoming call on the test handset.

The vibration feature measures movement at the sensor. This classroom prototype demonstrates sensor-based detection and notification.
