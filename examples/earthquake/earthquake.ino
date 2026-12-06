#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <math.h>

// ---------------- LCD ----------------
LiquidCrystal_I2C lcd(0x27, 16, 2);

// ---------------- ESP32 PINS ----------------
#define MQ2_PIN       34
#define FLAME_PIN     35
#define MQ3_PIN       32
#define DS18B20_PIN   4

#define GREEN_LED     25
#define YELLOW_LED    26
#define RED_LED       27
#define BUZZER        18

// ---------------- MPU6050 ----------------
#define MPU_ADDR 0x68

// ---------------- TEMPERATURE ----------------
OneWire oneWire(DS18B20_PIN);
DallasTemperature tempSensor(&oneWire);

// ---------------- THRESHOLDS ----------------
// In values ko actual sensor readings se calibrate karna hai.
const int MQ2_THRESHOLD = 2500;
const int FLAME_THRESHOLD = 1500;
const int MQ3_THRESHOLD = 2000;

const float TEMP_THRESHOLD = 40.0;
const float VIBRATION_THRESHOLD = 0.10;

// ---------------- VARIABLES ----------------
int gasValue = 0;
int flameValue = 0;
int alcoholValue = 0;

float temperature = -127.0;

float ax_g = 0;
float ay_g = 0;
float az_g = 0;

bool mpuAvailable = false;
bool smokeDetected = false;
bool flameDetected = false;
bool alcoholDetected = false;
bool highTemperature = false;
bool vibrationDetected = false;

int fireConditions = 0;
int vibrationCount = 0;

unsigned long lastRead = 0;
const unsigned long READ_INTERVAL = 500;

// ---------------- LED CONTROL ----------------
void setLEDs(bool green, bool yellow, bool red) {
  digitalWrite(GREEN_LED, green);
  digitalWrite(YELLOW_LED, yellow);
  digitalWrite(RED_LED, red);
}

// ---------------- LCD CONTROL ----------------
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

// ---------------- MPU6050 READING ----------------
bool readMPU6050() {

  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);

  if (Wire.endTransmission(false) != 0) {
    return false;
  }

  if (Wire.requestFrom(MPU_ADDR, 6, true) != 6) {
    return false;
  }

  int16_t ax = (int16_t)((Wire.read() << 8) | Wire.read());
  int16_t ay = (int16_t)((Wire.read() << 8) | Wire.read());
  int16_t az = (int16_t)((Wire.read() << 8) | Wire.read());

  ax_g = ax / 16384.0;
  ay_g = ay / 16384.0;
  az_g = az / 16384.0;

  return true;
}

// ---------------- SETUP ----------------
void setup() {

  Serial.begin(115200);
  delay(1000);

  Wire.begin(21, 22);
  Wire.setClock(100000);

  pinMode(GREEN_LED, OUTPUT);
  pinMode(YELLOW_LED, OUTPUT);
  pinMode(RED_LED, OUTPUT);
  pinMode(BUZZER, OUTPUT);

  analogReadResolution(12);

  setLEDs(false, false, false);
  noTone(BUZZER);

  // LCD
  lcd.init();
  lcd.backlight();

  showLCD("DISASTER SYSTEM", "Starting...");

  // Temperature sensor
  tempSensor.begin();

  // MPU6050 wake up
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x6B);
  Wire.write(0x00);

  byte error = Wire.endTransmission();
  mpuAvailable = (error == 0);

  Serial.println();
  Serial.println("EARTHQUAKE FIRE ALCOHOL SYSTEM");
  Serial.println("------------------------------");

  Serial.print("MPU6050: ");
  Serial.println(mpuAvailable ? "READY" : "NOT DETECTED");

  Serial.println("MQ2: READY");
  Serial.println("FLAME: READY");
  Serial.println("MQ3: READY");
  Serial.println("DS18B20: READY");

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

// ---------------- MAIN LOOP ----------------
void loop() {

  if (millis() - lastRead < READ_INTERVAL) {
    return;
  }

  lastRead = millis();

  // Read analog sensors
  gasValue = analogRead(MQ2_PIN);
  flameValue = analogRead(FLAME_PIN);
  alcoholValue = analogRead(MQ3_PIN);

  // Temperature
  tempSensor.requestTemperatures();
  temperature = tempSensor.getTempCByIndex(0);

  bool temperatureValid =
    temperature != DEVICE_DISCONNECTED_C &&
    temperature >= -50.0 &&
    temperature <= 125.0;

  // MPU6050
  mpuAvailable = readMPU6050();

  // ---------------- SENSOR DETECTION ----------------

  smokeDetected = (gasValue > MQ2_THRESHOLD);

  flameDetected = (flameValue < FLAME_THRESHOLD);

  // Initial MQ3 assumption: higher AO means higher sensor response.
  // Actual threshold and polarity must be calibrated.
  alcoholDetected = (alcoholValue > MQ3_THRESHOLD);

  highTemperature =
    temperatureValid && (temperature > TEMP_THRESHOLD);

  // Fire conditions
  fireConditions = 0;

  if (smokeDetected) fireConditions++;
  if (flameDetected) fireConditions++;
  if (highTemperature) fireConditions++;

  // ---------------- VIBRATION DETECTION ----------------

  vibrationDetected = false;

  if (mpuAvailable) {

    float magnitude = sqrt(
      ax_g * ax_g +
      ay_g * ay_g +
      az_g * az_g
    );

    if (fabs(magnitude - 1.0) > VIBRATION_THRESHOLD) {
      vibrationCount++;
    } else {
      vibrationCount = 0;
    }

    // Two consecutive readings required
    vibrationDetected = (vibrationCount >= 2);

  } else {
    vibrationCount = 0;
  }

  // ---------------- SERIAL MONITOR ----------------

  Serial.println("------------------------------");

  Serial.print("MQ2: ");
  Serial.println(gasValue);

  Serial.print("Flame AO: ");
  Serial.println(flameValue);

  Serial.print("MQ3 Alcohol AO: ");
  Serial.println(alcoholValue);

  Serial.print("Alcohol: ");
  Serial.println(alcoholDetected ? "DETECTED" : "NORMAL");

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
  Serial.println(vibrationDetected ? "DETECTED" : "NORMAL");

  // ---------------- ALERT SYSTEM ----------------

  // Priority 1: Alcohol
  if (alcoholDetected) {

    setLEDs(false, false, true);
    tone(BUZZER, 2000);

    showLCD("ALCOHOL ALERT!", "Alcohol Detected");

    Serial.println("ALCOHOL ALERT");
  }

  // Priority 2: Fire
  else if (fireConditions >= 2) {

    setLEDs(false, false, true);
    tone(BUZZER, 2000);

    showLCD("FIRE ALERT!", "Check Area");

    Serial.println("FIRE ALERT");
  }

  // Priority 3: Vibration
  else if (vibrationDetected) {

    setLEDs(false, false, true);
    tone(BUZZER, 2500);

    showLCD("MOVEMENT ALERT", "Check Sensor");

    Serial.println("MOVEMENT ALERT");
  }

  // Priority 4: Single fire warning
  else if (fireConditions == 1) {

    setLEDs(false, true, false);
    noTone(BUZZER);

    showLCD("WARNING!", "Check Sensors");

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

      showLCD("SYSTEM NORMAL", "Temp Sensor Err");
    }

    Serial.println("SYSTEM NORMAL");
  }
}