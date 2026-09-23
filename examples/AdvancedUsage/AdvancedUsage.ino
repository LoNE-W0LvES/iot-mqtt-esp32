/**
 * IoTMQTT - Advanced Usage Example
 *
 * This example shows advanced features:
 * - Updating single fields
 * - Reading and updating config
 * - Getting control values
 * - Local button control
 */

#include <IoTMQTT.h>

// ========== CONFIGURATION ==========

const char* WIFI_SSID = "YourWiFiSSID";
const char* WIFI_PASSWORD = "YourWiFiPassword";

const char* SERVER_URL = "http://103.136.236.16";
const char* MQTT_BROKER = "103.136.236.16";
const int MQTT_PORT = 1883;

const char* DEVICE_ID = "wt001-DEV-02-690e6a9d092433c0acfb9178";
const char* HARDWARE_ID = "ESP32-DEV-001";
const char* USERNAME = "nafimnr00@gmail.com";
const char* PASSWORD = "Password";

// ========== PINS ==========
const int PUMP_PIN = 25;
const int BUTTON_PIN = 26;
const int WATER_LEVEL_PIN = 34;
const int FLOW_SENSOR_PIN = 35;

// ========== LIBRARY INSTANCE ==========
IoTMQTT mqtt(SERVER_URL, MQTT_BROKER, MQTT_PORT);

// ========== STATE ==========
bool lastButtonState = HIGH;
float tankHeight = 200.0;
float tankWidth = 55.0;

void setup() {
  Serial.begin(115200);
  Serial.println("\n=== IoTMQTT Advanced Example ===\n");

  pinMode(PUMP_PIN, OUTPUT);
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  mqtt.setDebug(true);

  if (!mqtt.connectWiFi(WIFI_SSID, WIFI_PASSWORD)) {
    Serial.println("WiFi connection failed!");
    while (true) delay(1000);
  }

  mqtt.begin(DEVICE_ID, HARDWARE_ID, USERNAME, PASSWORD);

  mqtt.onControlUpdate(onControlUpdate);
  mqtt.onConfigUpdate(onConfigUpdate);

  // Set initial config values
  mqtt.setConfig("tankHeight", 200.0);
  mqtt.setConfig("tankWidth", 55.0);
  mqtt.setConfig("tankShape", "Cylindrical");
  mqtt.setConfig("upperThreshold", 180.0);
  mqtt.setConfig("lowerThreshold", 20.0);
  mqtt.setConfig("auto_update", true);

  Serial.println("Setup complete!\n");
}

void loop() {
  mqtt.run();

  // Handle local button press
  handleButtonPress();

  // Send telemetry
  static unsigned long lastTelemetry = 0;
  if (millis() - lastTelemetry >= 5000) {
    lastTelemetry = millis();
    sendTelemetry();
  }

  // Update config if tank dimensions changed
  static float lastTankHeight = 200.0;
  if (tankHeight != lastTankHeight) {
    lastTankHeight = tankHeight;

    // Send ONLY the changed field
    mqtt.updateConfigField("tankHeight", tankHeight);
    Serial.printf("Updated tankHeight to %.2f\n", tankHeight);
  }
}

void handleButtonPress() {
  bool buttonState = digitalRead(BUTTON_PIN);

  // Button pressed (LOW because of INPUT_PULLUP)
  if (buttonState == LOW && lastButtonState == HIGH) {
    delay(50);  // Debounce

    // Toggle pump locally
    bool currentPumpState = mqtt.getControlBool("pumpSwitch");
    bool newPumpState = !currentPumpState;

    // Update local pump
    digitalWrite(PUMP_PIN, newPumpState ? HIGH : LOW);

    // Update control field with timestamp
    mqtt.setControl("pumpSwitch", newPumpState);

    // Send ONLY the pumpSwitch field to server
    mqtt.updateControlField("pumpSwitch", newPumpState);

    Serial.printf("Pump %s (button press)\n", newPumpState ? "ON" : "OFF");
  }

  lastButtonState = buttonState;
}

void sendTelemetry() {
  float waterLevel = readWaterLevel();
  float inflow = readInflow();
  bool pumpStatus = digitalRead(PUMP_PIN);

  // Option 1: Update all fields, then send
  mqtt.setTelemetry("waterLevel", waterLevel);
  mqtt.setTelemetry("currInflow", inflow);
  mqtt.setTelemetry("pumpStatus", pumpStatus);
  mqtt.setTelemetry("Status", true);
  mqtt.updateTelemetry();  // Sends all fields

  // Option 2: Send single field immediately (faster for critical data)
  // mqtt.updateTelemetryField("waterLevel", waterLevel);

  Serial.printf("Telemetry: Level=%.2f, Inflow=%.2f, Pump=%s\n",
                waterLevel, inflow, pumpStatus ? "ON" : "OFF");
}

void onControlUpdate(const char* field, JsonVariant value) {
  Serial.printf("📨 Control Update: %s = ", field);

  if (strcmp(field, "pumpSwitch") == 0) {
    bool pumpState = value.as<bool>();
    digitalWrite(PUMP_PIN, pumpState ? HIGH : LOW);
    Serial.printf("%s\n", pumpState ? "ON" : "OFF");

  } else if (strcmp(field, "valvePosition") == 0) {
    int position = value.as<int>();
    Serial.printf("%d%%\n", position);
    // Control valve here

  } else {
    Serial.println(value.as<String>());
  }
}

void onConfigUpdate(const char* field, JsonVariant value) {
  Serial.printf("⚙️  Config Update: %s = ", field);

  if (strcmp(field, "tankHeight") == 0) {
    tankHeight = value.as<float>();
    Serial.printf("%.2f cm\n", tankHeight);

  } else if (strcmp(field, "tankWidth") == 0) {
    tankWidth = value.as<float>();
    Serial.printf("%.2f cm\n", tankWidth);

  } else if (strcmp(field, "tankShape") == 0) {
    const char* shape = value.as<const char*>();
    Serial.printf("%s\n", shape);

  } else if (strcmp(field, "upperThreshold") == 0) {
    float threshold = value.as<float>();
    Serial.printf("%.2f\n", threshold);

  } else if (strcmp(field, "lowerThreshold") == 0) {
    float threshold = value.as<float>();
    Serial.printf("%.2f\n", threshold);

  } else if (strcmp(field, "force_update") == 0) {
    bool forceUpdate = value.as<bool>();
    Serial.printf("%s\n", forceUpdate ? "true" : "false");

    if (forceUpdate) {
      Serial.println("🔄 Starting OTA firmware update...");
      // Implement OTA update here
    }

  } else if (strcmp(field, "auto_update") == 0) {
    bool autoUpdate = value.as<bool>();
    Serial.printf("%s\n", autoUpdate ? "enabled" : "disabled");

  } else {
    Serial.println(value.as<String>());
  }
}

float readWaterLevel() {
  int raw = analogRead(WATER_LEVEL_PIN);

  // Convert to cm using tank height from config
  float level = map(raw, 0, 4095, 0, (int)tankHeight);

  // Apply calibration if needed
  float upperThreshold = mqtt.getConfig("upperThreshold");
  if (level > upperThreshold) {
    Serial.println("⚠️  Water level above threshold!");
  }

  return level;
}

float readInflow() {
  // Read flow sensor
  int raw = analogRead(FLOW_SENSOR_PIN);
  float inflow = raw * 0.1;  // Convert to L/min

  // Check against max inflow from config
  float maxInflow = mqtt.getConfig("maxInflow");
  if (inflow > maxInflow) {
    Serial.println("⚠️  Inflow above maximum!");
  }

  return inflow;
}
