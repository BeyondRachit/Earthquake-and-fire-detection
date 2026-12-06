#if __has_include("secrets.h")
#include "secrets.h"
#endif

#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <string.h>
#include "VibrationDetector.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>

#ifdef BLYNK_AUTH_TOKEN
#include "BlynkMonitoring.h"
#endif

// ================= LCD =================

LiquidCrystal_I2C lcd(0x27, 16, 2);

// ================= ESP32 PINS =================

#define MQ2_PIN       34
#define FLAME_PIN     35
#define MQ3_PIN       32
#define DS18B20_PIN    4

#define GREEN_LED     25
#define YELLOW_LED    26
#define RED_LED       27
#define BUZZER        18

// ================= SIM800L =================

#define GSM_RX        16
#define GSM_TX        17

HardwareSerial sim800(2);

const String phoneNumber = "+COUNTRYCODEPHONENUMBER";

// ================= MPU6050 =================

#define MPU_ADDR 0x68

// ================= TEMPERATURE =================

OneWire oneWire(DS18B20_PIN);
DallasTemperature tempSensor(&oneWire);

// ================= THRESHOLDS =================

const int MQ2_THRESHOLD = 2500;
const int ADC_MAX = 4095;
const int FLAME_THRESHOLD = ADC_MAX - 1500;
const int MQ3_THRESHOLD = 2000;

const float TEMP_THRESHOLD = 40.0;

// ================= TIMING =================

const unsigned long READ_INTERVAL = 500;
const unsigned long MPU_READ_INTERVAL = 10;
const unsigned long MPU_RETRY_INTERVAL = 1000;
const unsigned long TEMP_INTERVAL = 750;
const unsigned long CALL_DURATION = 20000;
const unsigned long ALERT_RESET_TIME = 5000;
const unsigned long GSM_RETRY_INTERVAL = 30000;

// ================= VARIABLES =================

int gasValue = 0;
int flameValue = 0;

float temperature = -127.0;

float ax_g = 0;
float ay_g = 0;
float az_g = 0;

bool temperatureValid = false;
bool mpuAvailable = false;

bool smokeDetected = false;
bool flameDetected = false;
bool highTemperature = false;
bool vibrationDetected = false;

int fireConditions = 0;
int fullScaleGasSamples = 0;
VibrationDetector vibration;
uint8_t mpuReadFailures = 0;
unsigned long lastMpuRead = 0;

unsigned long lastRead = 0;
unsigned long lastTempRequest = 0;

// ================= ALERT TYPES =================

enum AlertType {
  ALERT_FIRE = 0,
  ALERT_VIBRATION = 1,
  ALERT_TYPE_COUNT
};

bool alertLatched[ALERT_TYPE_COUNT] = {};
bool clearingAlert[ALERT_TYPE_COUNT] = {};

unsigned long normalSince[ALERT_TYPE_COUNT] = {};

QueueHandle_t alertQueue = NULL;

// ================= LED CONTROL =================

void setLEDs(bool green, bool yellow, bool red) {

  digitalWrite(GREEN_LED, green);
  digitalWrite(YELLOW_LED, yellow);
  digitalWrite(RED_LED, red);
}

// ================= LCD CONTROL =================

void showLCD(const char* line1, const char* line2) {

  static char displayed[2][17] = {};
  const char* lines[] = {line1, line2};
  for (uint8_t row = 0; row < 2; ++row) {
    char text[17];
    snprintf(text, sizeof(text), "%-16.16s", lines[row]);
    if (strcmp(displayed[row], text) != 0) {
      lcd.setCursor(0, row);
      lcd.print(text);
      memcpy(displayed[row], text, sizeof(text));
    }
  }
}

bool writeMPURegister(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool initializeMPU6050() {
  // DLPF setting 4 gives a 21 Hz accelerometer bandwidth. With the
  // filter enabled, the 1 kHz base sample rate divided by 1 + 9 is 100 Hz.
  return writeMPURegister(0x6B, 0x01) &&
         writeMPURegister(0x1A, 0x04) &&
         writeMPURegister(0x19, 9) &&
         writeMPURegister(0x1C, 0x00);  // Explicitly select +/-2 g.
}

bool readMPU6050() {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0 ||
      Wire.requestFrom(MPU_ADDR, 6, true) != 6) {
    return false;
  }

  float* axes[] = {&ax_g, &ay_g, &az_g};
  for (float* axis : axes) {
    const uint16_t highByte = Wire.read();
    const uint16_t lowByte = Wire.read();
    const int16_t raw = static_cast<int16_t>((highByte << 8) | lowByte);
    *axis = raw / 16384.0f;
  }
  return true;
}

void updateVibration(unsigned long now) {
  if (!mpuAvailable) {
    if (now - lastMpuRead >= MPU_RETRY_INTERVAL) {
      lastMpuRead = now;
      mpuAvailable = initializeMPU6050();
    }
    return;
  }

  if (now - lastMpuRead < MPU_READ_INTERVAL) {
    return;
  }
  lastMpuRead = now;

  if (!readMPU6050()) {
    if (++mpuReadFailures >= 3) {
      mpuAvailable = false;
      vibration = VibrationDetector{};
      vibrationDetected = false;
      Serial.println("[MPU] Sensor unavailable");
    }
    return;
  }

  mpuReadFailures = 0;
  const bool wasCalibrated = vibration.calibrated();
  vibration.update({ax_g, ay_g, az_g}, now);
  vibrationDetected = vibration.alarmActive(now);
  if (!wasCalibrated && vibration.calibrated()) {
    Serial.printf("[MPU] Calibrated. Trigger %.3f g\n", vibration.threshold());
  }
}

// ================= AT COMMAND =================

String sendAT(String command,
              unsigned long timeout = 2000,
              bool waitForPrompt = false) {

  while (sim800.available()) {
    sim800.read();
  }

  Serial.print("[GSM] ");
  Serial.println(command);

  sim800.println(command);

  String response = "";
  unsigned long start = millis();

  while (millis() - start < timeout) {

    while (sim800.available()) {

      response += (char)sim800.read();

      if (waitForPrompt &&
          response.indexOf('>') >= 0) {

        Serial.println(response);
        return response;
      }

      if (response.endsWith("\r\nOK\r\n") ||
          response.endsWith("OK\r\n") ||
          response.indexOf("ERROR") >= 0 ||
          response.indexOf("NO CARRIER") >= 0 ||
          response.indexOf("BUSY") >= 0) {

        Serial.println(response);
        return response;
      }
    }

    delay(10);
  }

  Serial.println(response);

  return response;
}

// ================= GSM NETWORK CHECK =================

bool checkNetwork() {

  String response = sendAT("AT+CREG?");

  int position = response.indexOf("+CREG:");

  if (position < 0) {
    return false;
  }

  int comma = response.indexOf(',', position);

  if (comma < 0) {
    return false;
  }

  int status = response.substring(comma + 1).toInt();

  return status == 1 || status == 5;
}

// ================= GSM INITIALIZATION =================

bool initializeGSM() {

  Serial.println("[GSM] INITIALIZING...");

  if (sendAT("AT").indexOf("OK") < 0) {

    Serial.println("[GSM] NOT RESPONDING");
    return false;
  }

  sendAT("ATE0");
  sendAT("AT+CMEE=2");

  if (sendAT("AT+CPIN?").indexOf("+CPIN: READY") < 0) {

    Serial.println("[GSM] SIM NOT READY");
    return false;
  }

  if (!checkNetwork()) {

    Serial.println("[GSM] SEARCHING NETWORK");
    return false;
  }

  sendAT("AT+CSQ");

  Serial.println("[GSM] NETWORK CONNECTED");

  return true;
}

// ================= SEND SMS =================

bool sendSMS(const String& message) {

  Serial.println("[GSM] SENDING SMS...");

  if (sendAT("AT+CMGF=1").indexOf("OK") < 0) {
    return false;
  }

  String prompt = sendAT(
    "AT+CMGS=\"" + phoneNumber + "\"",
    5000,
    true
  );

  if (prompt.indexOf('>') < 0) {

    sim800.write(27);

    Serial.println("[GSM] SMS PROMPT FAILED");

    return false;
  }

  sim800.print(message);

  // CTRL+Z
  sim800.write(26);

  String response = "";
  unsigned long start = millis();

  while (millis() - start < 60000) {

    while (sim800.available()) {
      response += (char)sim800.read();
    }

    if (response.indexOf("+CMGS:") >= 0 &&
        response.indexOf("OK") >= 0) {

      Serial.println(response);
      Serial.println("[GSM] SMS SENT SUCCESSFULLY");

      return true;
    }

    if (response.indexOf("ERROR") >= 0) {
      break;
    }

    delay(10);
  }

  Serial.println(response);
  Serial.println("[GSM] SMS FAILED");

  sim800.write(27);

  return false;
}

// ================= PHONE CALL =================

bool makeCall() {

  Serial.println("[GSM] CALLING...");

  String response = sendAT(
    "ATD" + phoneNumber + ";",
    10000
  );

  if (response.indexOf("OK") < 0) {

    Serial.println("[GSM] CALL FAILED");

    sendAT("ATH");

    return false;
  }

  unsigned long start = millis();

  String callResponse = "";

  while (millis() - start < CALL_DURATION) {

    while (sim800.available()) {
      callResponse += (char)sim800.read();
    }

    if (callResponse.indexOf("NO CARRIER") >= 0 ||
        callResponse.indexOf("BUSY") >= 0 ||
        callResponse.indexOf("NO ANSWER") >= 0) {

      Serial.println(callResponse);
      break;
    }

    delay(100);
  }

  sendAT("ATH");

  Serial.println("[GSM] CALL ATTEMPT COMPLETE");

  return true;
}

// ================= ALERT MESSAGES =================

String getAlertMessage(uint8_t type) {

  switch (type) {

    case ALERT_FIRE:
      return "EMERGENCY ALERT! Fire conditions detected. "
             "Please check the area immediately.";

    case ALERT_VIBRATION:
      return "WARNING! Abnormal vibration detected. "
             "Please check the monitored area.";

    default:
      return "Emergency sensor alert detected.";
  }
}

// ================= GSM BACKGROUND TASK =================

void gsmTask(void* parameter) {

  bool pendingSMS[ALERT_TYPE_COUNT] = {};
  bool pendingCall[ALERT_TYPE_COUNT] = {};

  unsigned long lastAttempt[ALERT_TYPE_COUNT] = {};
  bool attempted[ALERT_TYPE_COUNT] = {};

  bool gsmReady = false;

  delay(5000);

  gsmReady = initializeGSM();

  unsigned long lastNetworkCheck = millis();

  while (true) {

    uint8_t event;

    // Receive pending alerts from sensor loop
    while (xQueueReceive(alertQueue, &event, 0)
           == pdTRUE) {

      if (event < ALERT_TYPE_COUNT) {

        pendingSMS[event] = true;
        pendingCall[event] = true;

        attempted[event] = false;
      }
    }

    // Retry GSM initialization
    if (!gsmReady) {

      if (millis() - lastNetworkCheck >= 5000) {

        gsmReady = initializeGSM();

        lastNetworkCheck = millis();
      }

      delay(200);
      continue;
    }

    // Periodically check network
    if (millis() - lastNetworkCheck >= 15000) {

      gsmReady = checkNetwork();
      lastNetworkCheck = millis();

      if (!gsmReady) {
        Serial.println("[GSM] NETWORK LOST");
        continue;
      }
    }

    // Priority: Fire, Vibration
    for (uint8_t type = 0; type < ALERT_TYPE_COUNT; type++) {

      if (!pendingSMS[type] && !pendingCall[type]) {
        continue;
      }

      if (attempted[type] &&
          millis() - lastAttempt[type] <
          GSM_RETRY_INTERVAL) {

        continue;
      }

      if (!checkNetwork()) {

        gsmReady = false;
        lastNetworkCheck = millis();

        break;
      }

      // Send SMS
      if (pendingSMS[type]) {

        if (sendSMS(getAlertMessage(type))) {
          pendingSMS[type] = false;
        }
      }

      delay(1000);

      // Make emergency call
      if (pendingCall[type]) {

        if (makeCall()) {
          pendingCall[type] = false;
        }
      }

      attempted[type] = true;
      lastAttempt[type] = millis();

      if (!pendingSMS[type] && !pendingCall[type]) {

        Serial.println("[GSM] ALERT COMPLETED");
      }
    }

    delay(100);
  }
}

// ================= ALERT MANAGEMENT =================

void processAlert(uint8_t type, bool detected) {

  if (detected) {

    clearingAlert[type] = false;

    if (!alertLatched[type] && alertQueue != NULL) {

      if (xQueueSend(alertQueue, &type, 0) == pdTRUE) {

        alertLatched[type] = true;

        Serial.print("[SYSTEM] NEW ALERT: ");
        Serial.println(type);
      }
    }

  } else {

    if (!alertLatched[type]) {
      return;
    }

    if (!clearingAlert[type]) {

      clearingAlert[type] = true;
      normalSince[type] = millis();
    }

    if (millis() - normalSince[type] >=
        ALERT_RESET_TIME) {

      alertLatched[type] = false;
      clearingAlert[type] = false;

      Serial.println("[SYSTEM] ALERT RESET");
    }
  }
}

// ================= SETUP =================

void setup() {

  Serial.begin(115200);

  delay(1000);

  // I2C
  Wire.begin(21, 22);
  Wire.setClock(100000);

  // LEDs and buzzer
  pinMode(GREEN_LED, OUTPUT);
  pinMode(YELLOW_LED, OUTPUT);
  pinMode(RED_LED, OUTPUT);
  pinMode(BUZZER, OUTPUT);

  // Analog inputs
  pinMode(MQ2_PIN, INPUT);
  pinMode(FLAME_PIN, INPUT);
  pinMode(MQ3_PIN, INPUT);

  analogReadResolution(12);

  setLEDs(false, false, false);
  noTone(BUZZER);

  // LCD
  lcd.init();
  lcd.backlight();

  showLCD("DISASTER SYSTEM", "Starting...");

  // Temperature sensor
  tempSensor.begin();

  tempSensor.setResolution(12);
  tempSensor.setWaitForConversion(false);

  tempSensor.requestTemperatures();
  lastTempRequest = millis();

  mpuAvailable = initializeMPU6050();

  // GSM UART
  sim800.begin(
    9600,
    SERIAL_8N1,
    GSM_RX,
    GSM_TX
  );

  Serial.println();
  Serial.println("DISASTER DETECTION SYSTEM");
  Serial.println("------------------------------");

  Serial.print("MPU6050: ");
  Serial.println(
    mpuAvailable ? "CALIBRATING - keep still" : "NOT DETECTED"
  );

  Serial.println("MQ2: INITIALIZED");
  Serial.println("FLAME: INITIALIZED");
  Serial.println("DS18B20: INITIALIZED");
  Serial.println("SIM800L: INITIALIZING");

  // GSM alert queue
  alertQueue = xQueueCreate(16, sizeof(uint8_t));

  if (alertQueue != NULL) {

    BaseType_t result = xTaskCreate(
      gsmTask,
      "GSM_TASK",
      8192,
      NULL,
      1,
      NULL
    );

    if (result != pdPASS) {

      vQueueDelete(alertQueue);
      alertQueue = NULL;

      Serial.println("GSM TASK CREATION FAILED");
    }

  } else {

    Serial.println("GSM QUEUE CREATION FAILED");
  }

  // LED test
  setLEDs(true, false, false);
  delay(400);

  setLEDs(false, true, false);
  delay(400);

  setLEDs(false, false, true);
  delay(400);

  setLEDs(false, false, false);

#ifdef BLYNK_AUTH_TOKEN
  startBlynkMonitoring();
#endif

  showLCD("SYSTEM READY", "Monitoring...");

  delay(1500);
}

// ================= MAIN LOOP =================

void loop() {
  updateVibration(millis());

  // Non-blocking temperature reading
  if (millis() - lastTempRequest >= TEMP_INTERVAL) {

    temperature = tempSensor.getTempCByIndex(0);

    temperatureValid =
      temperature != DEVICE_DISCONNECTED_C &&
      temperature >= -50.0 &&
      temperature <= 125.0;

    tempSensor.requestTemperatures();

    lastTempRequest = millis();
  }

  if (millis() - lastRead < READ_INTERVAL) {

    delay(1);
    return;
  }

  lastRead = millis();

  // ================= SENSOR READINGS =================

  gasValue = analogRead(MQ2_PIN);
  const int gasPercent = (gasValue * 100 + ADC_MAX / 2) / ADC_MAX;
  constexpr int gasAlarmSamples = 2;
  if (gasPercent < 100) {
    fullScaleGasSamples = 0;
  } else if (fullScaleGasSamples < gasAlarmSamples) {
    fullScaleGasSamples++;
  }
  const bool gasAlarm = fullScaleGasSamples >= gasAlarmSamples;

  flameValue = ADC_MAX - analogRead(FLAME_PIN);
  const int alcoholValue = analogRead(MQ3_PIN);
  const bool alcoholDetected = alcoholValue > MQ3_THRESHOLD;



  // ================= SENSOR DETECTION =================

  smokeDetected = (gasValue > MQ2_THRESHOLD);

  flameDetected = (flameValue > FLAME_THRESHOLD);


  highTemperature =
    temperatureValid &&
    temperature > TEMP_THRESHOLD;

  // ================= FIRE DETECTION =================

  fireConditions = 0;

  if (smokeDetected) fireConditions++;

  if (flameDetected) fireConditions++;

  if (highTemperature) fireConditions++;

  bool fireDetected = (fireConditions >= 2);

#ifdef BLYNK_AUTH_TOKEN
  queueBlynkReading({
    gasValue,
    gasPercent,
    (flameValue * 100 + ADC_MAX / 2) / ADC_MAX,
    temperature,
    temperatureValid,
    mpuAvailable,
    fireConditions,
    fireDetected,
    vibrationDetected
  });
#endif

  // ================= SERIAL MONITOR =================

  Serial.println("------------------------------");

  Serial.print("MQ2: ");
  Serial.println(gasValue);

  Serial.print("Flame signal (inverted ADC): ");
  Serial.println(flameValue);

  Serial.print("Flame: ");
  Serial.println(
    flameDetected ? "DETECTED" : "NORMAL"
  );

  Serial.print("MQ3 Alcohol AO: ");
  Serial.println(alcoholValue);

  Serial.print("Temperature: ");

  if (temperatureValid) {

    Serial.print(temperature, 2);
    Serial.println(" C");

  } else {

    Serial.println("Sensor Error");
  }

  Serial.print("MPU X/Y/Z: ");

  Serial.print(ax_g, 2);
  Serial.print(" / ");

  Serial.print(ay_g, 2);
  Serial.print(" / ");

  Serial.println(az_g, 2);

  Serial.print("Fire Conditions: ");
  Serial.println(fireConditions);

  if (mpuAvailable && vibration.calibrated()) {
    Serial.printf("MPU motion peak: %.3f g | trigger: %.3f g | %s\n",
                  vibration.takePeak(), vibration.threshold(),
                  vibration.armed() ? "ARMED" : "WAITING FOR QUIET");
  }

  Serial.print("Vibration: ");
  Serial.println(
    vibrationDetected ? "DETECTED" :
    !mpuAvailable ? "SENSOR ERROR" :
    !vibration.calibrated() ? "CALIBRATING" : "NORMAL"
  );

  // ================= GSM ALERT TRIGGERS =================

  processAlert(ALERT_FIRE, fireDetected);


  processAlert(ALERT_VIBRATION, vibrationDetected);

  // ================= LOCAL ALERT SYSTEM =================

  // Priority 1: Fire
  if (fireDetected) {

    setLEDs(false, false, true);

    tone(BUZZER, 2000);

    showLCD(
      "FIRE ALERT!",
      "Check Area"
    );

    Serial.println("FIRE ALERT");
  }

  // Priority 2: Flame detected locally
  else if (flameDetected) {
    setLEDs(false, false, true);
    tone(BUZZER, 2000);
    showLCD("FLAME ALERT!", "Check area");
    Serial.println("LOCAL FLAME ALERT");
  }

  // Priority 3: Sustained full-scale gas reading
  else if (gasAlarm) {
    setLEDs(false, false, true);
    tone(BUZZER, 2000);
    showLCD("GAS ALERT!", "MQ2 AT 100%");
    Serial.println("LOCAL GAS ALERT");
  }

  // Priority 4: Local alcohol warning
  else if (alcoholDetected) {
    setLEDs(false, false, true);
    tone(BUZZER, 2000);
    showLCD("ALCOHOL ALERT!", "Check area");
    Serial.println("LOCAL ALCOHOL ALERT");
  }

  // Priority 5: Vibration

  else if (vibrationDetected) {

    setLEDs(false, false, true);

    tone(BUZZER, 2500);

    showLCD(
      "MOVEMENT ALERT",
      "Check Sensor"
    );

    Serial.println("MOVEMENT ALERT");
  }

  // Priority 6: Single fire warning

  else if (fireConditions == 1) {

    setLEDs(false, true, false);

    noTone(BUZZER);

    showLCD(
      "WARNING!",
      "Check Sensors"
    );

    Serial.println("WARNING");
  }

  // Normal condition

  else {

    setLEDs(true, false, false);

    noTone(BUZZER);

    if (mpuAvailable && !vibration.calibrated()) {
      showLCD("MPU CALIBRATING", "Keep still");
    } else if (temperatureValid) {

      char line2[17];

      snprintf(
        line2,
        sizeof(line2),
        "Temp: %.1f C",
        temperature
      );

      showLCD("SYSTEM NORMAL", line2);

    } else {

      showLCD(
        "SYSTEM NORMAL",
        "Temp Sensor Err"
      );
    }

    Serial.println("SYSTEM NORMAL");
  }
}