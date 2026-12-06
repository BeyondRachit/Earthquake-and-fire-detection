#include <Arduino.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <math.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>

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
const int FLAME_THRESHOLD = 1500;
const int MQ3_THRESHOLD = 2000;

const float TEMP_THRESHOLD = 40.0;
const float VIBRATION_THRESHOLD = 0.10;

// ================= TIMING =================

const unsigned long READ_INTERVAL = 500;
const unsigned long TEMP_INTERVAL = 750;
const unsigned long CALL_DURATION = 20000;
const unsigned long ALERT_RESET_TIME = 5000;
const unsigned long GSM_RETRY_INTERVAL = 30000;

// ================= VARIABLES =================

int gasValue = 0;
int flameValue = 0;
int alcoholValue = 0;

float temperature = -127.0;

float ax_g = 0;
float ay_g = 0;
float az_g = 0;

bool temperatureValid = false;
bool mpuAvailable = false;

bool smokeDetected = false;
bool flameDetected = false;
bool alcoholDetected = false;
bool highTemperature = false;
bool vibrationDetected = false;

int fireConditions = 0;
int vibrationCount = 0;

unsigned long lastRead = 0;
unsigned long lastTempRequest = 0;

// ================= ALERT TYPES =================

enum AlertType {
  ALERT_FIRE = 0,
  ALERT_ALCOHOL = 1,
  ALERT_VIBRATION = 2
};

bool alertLatched[3] = {false, false, false};
bool clearingAlert[3] = {false, false, false};

unsigned long normalSince[3] = {0, 0, 0};

QueueHandle_t alertQueue = NULL;

// ================= LED CONTROL =================

void setLEDs(bool green, bool yellow, bool red) {

  digitalWrite(GREEN_LED, green);
  digitalWrite(YELLOW_LED, yellow);
  digitalWrite(RED_LED, red);
}

// ================= LCD CONTROL =================

void showLCD(const char* line1, const char* line2) {

  lcd.setCursor(0, 0);
  lcd.print("                ");
  lcd.setCursor(0, 0);
  lcd.print(line1);

  lcd.setCursor(0, 1);
  lcd.print("                ");
  lcd.setCursor(0, 1);
  lcd.print(line2);
}

// ================= MPU6050 READING =================

bool readMPU6050() {

  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);

  if (Wire.endTransmission(false) != 0) {
    return false;
  }

  if (Wire.requestFrom(MPU_ADDR, 6, true) != 6) {
    return false;
  }

  int16_t ax =
    (int16_t)((Wire.read() << 8) | Wire.read());

  int16_t ay =
    (int16_t)((Wire.read() << 8) | Wire.read());

  int16_t az =
    (int16_t)((Wire.read() << 8) | Wire.read());

  ax_g = ax / 16384.0;
  ay_g = ay / 16384.0;
  az_g = az / 16384.0;

  return true;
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

    case ALERT_ALCOHOL:
      return "WARNING! Alcohol vapour detected by MQ3 sensor. "
             "Please check the area.";

    case ALERT_VIBRATION:
      return "WARNING! Abnormal vibration detected. "
             "Please check the monitored area.";

    default:
      return "Emergency sensor alert detected.";
  }
}

// ================= GSM BACKGROUND TASK =================

void gsmTask(void* parameter) {

  bool pendingSMS[3] = {false, false, false};
  bool pendingCall[3] = {false, false, false};

  unsigned long lastAttempt[3] = {0, 0, 0};
  bool attempted[3] = {false, false, false};

  bool gsmReady = false;

  delay(5000);

  gsmReady = initializeGSM();

  unsigned long lastNetworkCheck = millis();

  while (true) {

    uint8_t event;

    // Receive pending alerts from sensor loop
    while (xQueueReceive(alertQueue, &event, 0)
           == pdTRUE) {

      if (event < 3) {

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

    // Priority: Fire, Alcohol, Vibration
    for (uint8_t type = 0; type < 3; type++) {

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

  // MPU6050 wake up
  Wire.beginTransmission(MPU_ADDR);

  Wire.write(0x6B);
  Wire.write(0x00);

  mpuAvailable = (Wire.endTransmission() == 0);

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
    mpuAvailable ? "READY" : "NOT DETECTED"
  );

  Serial.println("MQ2: INITIALIZED");
  Serial.println("FLAME: INITIALIZED");
  Serial.println("MQ3: INITIALIZED");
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

  showLCD("SYSTEM READY", "Monitoring...");

  delay(1500);
}

// ================= MAIN LOOP =================

void loop() {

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

  flameValue = analogRead(FLAME_PIN);

  alcoholValue = analogRead(MQ3_PIN);

  mpuAvailable = readMPU6050();

  // ================= SENSOR DETECTION =================

  smokeDetected = (gasValue > MQ2_THRESHOLD);

  flameDetected = (flameValue < FLAME_THRESHOLD);

  alcoholDetected = (alcoholValue > MQ3_THRESHOLD);

  highTemperature =
    temperatureValid &&
    temperature > TEMP_THRESHOLD;

  // ================= FIRE DETECTION =================

  fireConditions = 0;

  if (smokeDetected) fireConditions++;

  if (flameDetected) fireConditions++;

  if (highTemperature) fireConditions++;

  bool fireDetected = (fireConditions >= 2);

  // ================= VIBRATION DETECTION =================

  vibrationDetected = false;

  if (mpuAvailable) {

    float magnitude = sqrt(
      ax_g * ax_g +
      ay_g * ay_g +
      az_g * az_g
    );

    if (fabs(magnitude - 1.0) >
        VIBRATION_THRESHOLD) {

      if (vibrationCount < 2) {
        vibrationCount++;
      }

    } else {

      vibrationCount = 0;
    }

    vibrationDetected = (vibrationCount >= 2);

  } else {

    vibrationCount = 0;
  }

  // ================= SERIAL MONITOR =================

  Serial.println("------------------------------");

  Serial.print("MQ2: ");
  Serial.println(gasValue);

  Serial.print("Flame AO: ");
  Serial.println(flameValue);

  Serial.print("Flame: ");
  Serial.println(
    flameDetected ? "DETECTED" : "NORMAL"
  );

  Serial.print("MQ3 Alcohol AO: ");
  Serial.println(alcoholValue);

  Serial.print("Alcohol: ");
  Serial.println(
    alcoholDetected ? "DETECTED" : "NORMAL"
  );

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

  Serial.print("Vibration: ");
  Serial.println(
    vibrationDetected ? "DETECTED" : "NORMAL"
  );

  // ================= GSM ALERT TRIGGERS =================

  processAlert(ALERT_FIRE, fireDetected);

  processAlert(ALERT_ALCOHOL, alcoholDetected);

  processAlert(ALERT_VIBRATION, vibrationDetected);

  // ================= LOCAL ALERT SYSTEM =================

  // Priority 1: Alcohol

  if (alcoholDetected) {

    setLEDs(false, false, true);

    tone(BUZZER, 2000);

    showLCD(
      "ALCOHOL ALERT!",
      "Alcohol Detected"
    );

    Serial.println("ALCOHOL ALERT");
  }

  // Priority 2: Fire

  else if (fireDetected) {

    setLEDs(false, false, true);

    tone(BUZZER, 2000);

    showLCD(
      "FIRE ALERT!",
      "Check Area"
    );

    Serial.println("FIRE ALERT");
  }

  // Priority 3: Vibration

  else if (vibrationDetected) {

    setLEDs(false, false, true);

    tone(BUZZER, 2500);

    showLCD(
      "MOVEMENT ALERT",
      "Check Sensor"
    );

    Serial.println("MOVEMENT ALERT");
  }

  // Priority 4: Single fire warning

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

    if (temperatureValid) {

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