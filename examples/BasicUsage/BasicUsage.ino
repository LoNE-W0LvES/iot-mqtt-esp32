/**
 * IoTMQTT - Basic Usage Example
 *
 * This example shows how to use the IoTMQTT library
 * to send telemetry and receive control commands
 */

#include <IoTMQTT.h>

// ========== CONFIGURATION ==========

// WiFi credentials
const char* WIFI_SSID = "YourWiFiSSID";
const char* WIFI_PASSWORD = "YourWiFiPassword";

// Server and MQTT broker
const char* SERVER_URL = "http://103.136.236.16";
const char* MQTT_BROKER = "103.136.236.16";
const int MQTT_PORT = 1883;

// Device credentials (from dashboard)
const char* DEVICE_ID = "wt001-DEV-02-690e6a9d092433c0acfb9178";
const char* HARDWARE_ID = "ESP32-DEV-001";

// User credentials (your dashboard login)
const char* USERNAME = "nafimnr00@gmail.com";
const char* PASSWORD = "Password";

// ========== PINS ==========
const int PUMP_PIN = 25;
const int WATER_LEVEL_PIN = 34;

// ========== LIBRARY INSTANCE ==========
IoTMQTT mqtt(SERVER_URL, MQTT_BROKER, MQTT_PORT);

// ========== TIMING ==========
unsigned long lastTelemetryUpdate = 0;
const unsigned long TELEMETRY_INTERVAL = 5000;  // 5 seconds

// ========== SETUP ==========

void setup() {
  Serial.begin(115200);
  Serial.println("\n=== IoTMQTT Basic Example ===\n");

  // Configure pins
  pinMode(PUMP_PIN, OUTPUT);
  pinMode(WATER_LEVEL_PIN, INPUT);

  // Enable debug output
  mqtt.setDebug(true);

  // Connect to WiFi
  Serial.println("Connecting to WiFi...");
  if (!mqtt.connectWiFi(WIFI_SSID, WIFI_PASSWORD)) {
    Serial.println("WiFi connection failed!");
    while (true) delay(1000);
  }

  // Initialize MQTT with device credentials
  mqtt.begin(DEVICE_ID, HARDWARE_ID, USERNAME, PASSWORD);

  // Set up callback for control updates from server
  mqtt.onControlUpdate(onControlUpdate);

  // Set up callback for config updates from server
  mqtt.onConfigUpdate(onConfigUpdate);

  Serial.println("Setup complete!\n");
}

// ========== LOOP ==========

void loop() {
  // IMPORTANT: Call this in every loop iteration
  mqtt.run();

  // Send telemetry every 5 seconds
  unsigned long now = millis();
  if (now - lastTelemetryUpdate >= TELEMETRY_INTERVAL) {
    lastTelemetryUpdate = now;

    // Read sensors
    float waterLevel = readWaterLevel();
    float currentInflow = readInflow();
    bool pumpStatus = digitalRead(PUMP_PIN);

    // Update telemetry values
    mqtt.setTelemetry("waterLevel", waterLevel);
    mqtt.setTelemetry("currInflow", currentInflow);
    mqtt.setTelemetry("pumpStatus", pumpStatus);
    mqtt.setTelemetry("Status", true);  // Device is online

    // Send all telemetry to server
    mqtt.updateTelemetry();

    Serial.println("Telemetry sent:");
    Serial.printf("  Water Level: %.2f\n", waterLevel);
    Serial.printf("  Inflow: %.2f\n", currentInflow);
    Serial.printf("  Pump: %s\n", pumpStatus ? "ON" : "OFF");
  }
}

// ========== CALLBACKS ==========

/**
 * Called when control update received from server
 */
void onControlUpdate(const char* field, JsonVariant value) {
  Serial.printf("Control Update: %s = ", field);

  if (strcmp(field, "pumpSwitch") == 0) {
    bool pumpState = value.as<bool>();
    Serial.println(pumpState ? "ON" : "OFF");

    // Update physical pump
    digitalWrite(PUMP_PIN, pumpState ? HIGH : LOW);

  } else if (strcmp(field, "valvePosition") == 0) {
    int position = value.as<int>();
    Serial.printf("%d%%\n", position);

    // Control valve (PWM or servo)
    // analogWrite(VALVE_PIN, map(position, 0, 100, 0, 255));

  } else {
    Serial.println(value.as<String>());
  }
}

/**
 * Called when config update received from server
 */
void onConfigUpdate(const char* field, JsonVariant value) {
  Serial.printf("Config Update: %s = ", field);

  if (strcmp(field, "tankHeight") == 0) {
    float height = value.as<float>();
    Serial.printf("%.2f\n", height);
    // Store in EEPROM or use for calculations

  } else if (strcmp(field, "tankWidth") == 0) {
    float width = value.as<float>();
    Serial.printf("%.2f\n", width);

  } else if (strcmp(field, "tankShape") == 0) {
    const char* shape = value.as<const char*>();
    Serial.printf("%s\n", shape);

  } else if (strcmp(field, "force_update") == 0) {
    bool forceUpdate = value.as<bool>();
    Serial.println(forceUpdate ? "true" : "false");

    if (forceUpdate) {
      // Trigger OTA update
      Serial.println("Starting firmware update...");
    }

  } else {
    Serial.println(value.as<String>());
  }
}

// ========== SENSOR FUNCTIONS ==========

float readWaterLevel() {
  // Read water level sensor (e.g., ultrasonic or pressure sensor)
  int rawValue = analogRead(WATER_LEVEL_PIN);

  // Convert to cm (adjust formula for your sensor)
  float waterLevel = map(rawValue, 0, 4095, 0, 200);

  return waterLevel;
}

float readInflow() {
  // Read flow sensor (e.g., YF-S201)
  // This is a placeholder - implement actual flow reading
  return random(0, 50);
}
