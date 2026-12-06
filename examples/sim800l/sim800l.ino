#include <Arduino.h>

#define GSM_RX 16
#define GSM_TX 17

HardwareSerial sim800(2);

// Yahan apna mobile number likho
String phoneNumber = "+COUNTRYCODEPHONENUMBER";

String sendAT(String cmd, int timeout = 2000) {
  sim800.println(cmd);

  String response = "";
  unsigned long start = millis();

  while (millis() - start < timeout) {
    while (sim800.available()) {
      response += (char)sim800.read();
    }
    delay(10);
  }

  Serial.println(response);
  return response;
}

void setup() {

  Serial.begin(115200);
  sim800.begin(9600, SERIAL_8N1, GSM_RX, GSM_TX);

  delay(5000);

  Serial.println("SIM800L STARTING...");

  sendAT("AT");
  sendAT("ATE0");
  sendAT("AT+CMEE=2");

  // Check SIM
  if (sendAT("AT+CPIN?").indexOf("READY") == -1) {
    Serial.println("SIM NOT DETECTED!");
    return;
  }

  // Wait for network
  bool connected = false;

  for (int i = 0; i < 30; i++) {

    String response = sendAT("AT+CREG?");

    if (response.indexOf(",1") >= 0 ||
        response.indexOf(",5") >= 0) {
      connected = true;
      break;
    }

    delay(1000);
  }

  if (!connected) {
    Serial.println("NETWORK NOT CONNECTED!");
    return;
  }

  Serial.println("NETWORK CONNECTED!");

  sendAT("AT+CSQ");

  // ---------------- SMS ----------------

  Serial.println("SENDING SMS...");

  sendAT("AT+CMGF=1");

  String prompt = sendAT(
    "AT+CMGS=\"" + phoneNumber + "\"", 5000
  );

  if (prompt.indexOf('>') >= 0) {

    sim800.print("Disaster Detection System: TEST ALERT!");
    sim800.write(26);

    String response = "";
    unsigned long start = millis();

    while (millis() - start < 30000) {
      while (sim800.available()) {
        response += (char)sim800.read();
      }

      if (response.indexOf("+CMGS:") >= 0 &&
          response.indexOf("OK") >= 0) {
        break;
      }

      if (response.indexOf("ERROR") >= 0) {
        break;
      }

      delay(10);
    }

    Serial.println(response);

    if (response.indexOf("+CMGS:") >= 0 &&
        response.indexOf("OK") >= 0) {
      Serial.println("SMS SENT!");
    } else {
      Serial.println("SMS FAILED!");
    }

  } else {
    Serial.println("SMS PROMPT FAILED!");
    sim800.write(27);
  }

  delay(3000);

  // ---------------- CALL ----------------

  Serial.println("CALLING...");

  sendAT("ATD" + phoneNumber + ";");

  delay(20000);

  sendAT("ATH");

  Serial.println("CALL ENDED!");
  Serial.println("TEST COMPLETE!");
}

void loop() {

  while (sim800.available()) {
    Serial.write(sim800.read());
  }

  while (Serial.available()) {
    sim800.write(Serial.read());
  }
}