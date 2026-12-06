#pragma once

#include <BlynkSimpleEsp32_SSL.h>
#include <WiFi.h>

struct BlynkReading {
  int gasRaw;
  int gasPercent;
  int flamePercent;
  float temperatureC;
  bool temperatureValid;
  bool mpuAvailable;
  int fireConditions;
  bool fireDetected;
  bool vibrationDetected;
};

static QueueHandle_t blynkReadings = nullptr;

static void queueBlynkReading(const BlynkReading& reading) {
  if (blynkReadings != nullptr) {
    xQueueOverwrite(blynkReadings, &reading);
  }
}

static const char* blynkSystemStatus(const BlynkReading& reading) {
  if (reading.fireDetected) {
    return "FIRE ALERT";
  }
  if (reading.vibrationDetected) {
    return "VIBRATION ALERT";
  }
  if (reading.fireConditions == 1) {
    return "FIRE WARNING";
  }
  if (!reading.temperatureValid || !reading.mpuAvailable) {
    return "SENSOR FAULT";
  }
  return "NORMAL";
}

static void publishBlynkReading(const BlynkReading& reading) {
  Blynk.beginGroup();
  if (reading.temperatureValid) {
    Blynk.virtualWrite(V0, reading.temperatureC);
  }
  Blynk.virtualWrite(V1, reading.gasPercent);
  Blynk.virtualWrite(V11, reading.gasRaw);
  Blynk.virtualWrite(V2, reading.flamePercent);
  Blynk.virtualWrite(V3, static_cast<int>(reading.vibrationDetected));
  Blynk.virtualWrite(V4, blynkSystemStatus(reading));
  Blynk.virtualWrite(V6, (reading.fireConditions * 100 + 1) / 3);
  Blynk.virtualWrite(V7, static_cast<int>(reading.fireDetected));
  Blynk.virtualWrite(V9, static_cast<int>(reading.temperatureValid));
  Blynk.virtualWrite(V10, static_cast<int>(reading.mpuAvailable));
  Blynk.endGroup();
}

static void blynkTask(void*) {
  constexpr unsigned long reconnectInterval = 10000;
  constexpr unsigned long connectTimeout = 10000;
  constexpr unsigned long publishInterval = 2000;
  constexpr unsigned long eventInterval = 60000;
  const char* const eventCodes[] = {"fire_alert", "vibration_alert"};
  constexpr size_t eventCount = sizeof(eventCodes) / sizeof(eventCodes[0]);
  bool wasActive[eventCount] = {};
  bool eventSent[eventCount] = {};
  unsigned long lastEvent[eventCount] = {};
  BlynkReading reading = {};
  bool hasReading = false;
  bool wifiWasConnected = false;

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  Serial.println("[BLYNK] Connecting to Wi-Fi");
  WiFi.begin(BLYNK_WIFI_SSID, BLYNK_WIFI_PASSWORD);
  Blynk.config(BLYNK_AUTH_TOKEN);
  unsigned long lastAttempt = millis() - reconnectInterval;
  unsigned long lastPublish = millis() - publishInterval;

  for (;;) {
    if (xQueueReceive(blynkReadings, &reading, 0) == pdTRUE) {
      hasReading = true;
    }

    const bool wifiConnected = WiFi.status() == WL_CONNECTED;
    if (wifiConnected != wifiWasConnected) {
      Serial.println(wifiConnected ? "[BLYNK] Wi-Fi connected" : "[BLYNK] Wi-Fi disconnected");
      wifiWasConnected = wifiConnected;
    }

    if (!wifiConnected) {
      if (Blynk.connected()) {
        Blynk.disconnect();
      }
    } else {
      if (!Blynk.connected() && millis() - lastAttempt >= reconnectInterval) {
        Serial.println("[BLYNK] Connecting to Blynk Cloud");
        const bool connected = Blynk.connect(connectTimeout);
        lastAttempt = millis();
        if (connected) {
          lastPublish = millis() - publishInterval;
          Serial.println("[BLYNK] Connected");
        } else {
          Serial.println("[BLYNK] Cloud connection failed; retrying");
        }
      }

      if (Blynk.connected()) {
        Blynk.run();
      }

      if (Blynk.connected() && hasReading) {
        const unsigned long now = millis();
        if (now - lastPublish >= publishInterval) {
          publishBlynkReading(reading);
          lastPublish = now;
        }

        const bool active[] = {
          reading.fireDetected, reading.vibrationDetected
        };
        for (size_t i = 0; i < eventCount; ++i) {
          if (active[i] && !wasActive[i] &&
              (!eventSent[i] || now - lastEvent[i] >= eventInterval)) {
            Blynk.logEvent(eventCodes[i]);
            eventSent[i] = true;
            lastEvent[i] = now;
          }
          wasActive[i] = active[i];
        }
      }
    }
    delay(25);
  }
}

static void startBlynkMonitoring() {
  blynkReadings = xQueueCreate(1, sizeof(BlynkReading));
  if (blynkReadings == nullptr) {
    Serial.println("[BLYNK] Could not create sensor queue");
    return;
  }

  if (xTaskCreate(blynkTask, "BLYNK_TASK", 8192, nullptr, 1, nullptr) != pdPASS) {
    vQueueDelete(blynkReadings);
    blynkReadings = nullptr;
    Serial.println("[BLYNK] Could not start monitoring task");
  }
}
