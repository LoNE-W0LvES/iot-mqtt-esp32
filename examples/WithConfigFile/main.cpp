/**
 * IoTMQTT - WithConfigFile Example
 *
 * Modular PlatformIO example showing professional code organization
 * with separate files for different components
 *
 * Features:
 * - Clean code organization with separate .h/.cpp files
 * - OLED display with multiple screens
 * - Ultrasonic sensor with filtering
 * - 6 button interface
 * - Auto/Manual pump control modes
 * - MQTT integration with IoTMQTT library
 * - Hardware override safety feature
 *
 * Hardware Required:
 * - ESP32 or ESP32-S3
 * - SSD1306 OLED Display (128x64, I2C)
 * - JSN-SR04T or HC-SR04 Ultrasonic Sensor
 * - Relay module for pump control
 * - 6 push buttons
 *
 * File Structure:
 * - main.cpp           (this file - main logic)
 * - config.h           (all configuration settings)
 * - button_handler.*   (button management)
 * - sensor_manager.*   (sensor reading and filtering)
 * - display_manager.*  (OLED display management)
 * - calculate_level.*  (water level calculations)
 */

#include <Arduino.h>
#include <Wire.h>
#include <IoTMQTT.h>
#include "config.h"
#include "button_handler.h"
#include "sensor_manager.h"
#include "display_manager.h"
#include "calculate_level.h"

// ============================================================================
// GLOBAL OBJECTS
// ============================================================================

// MQTT
IoTMQTT mqtt(SERVER_URL, MQTT_BROKER, MQTT_PORT);

// Hardware managers
ButtonHandler buttons;
SensorManager sensors;
DisplayManager display;
LevelCalculator levelCalc;

// ============================================================================
// GLOBAL VARIABLES
// ============================================================================

// Pump control
bool pumpState = false;
bool autoMode = true;
bool hardwareOverride = false;

// Tank configuration (loaded from server via MQTT)
float tankHeight = DEFAULT_TANK_HEIGHT;
float tankWidth = DEFAULT_TANK_WIDTH;
String tankShape = DEFAULT_TANK_SHAPE;
float upperThreshold = DEFAULT_UPPER_THRESHOLD;
float lowerThreshold = DEFAULT_LOWER_THRESHOLD;
float maxInflow = DEFAULT_MAX_INFLOW;
float usedTotal = 0.0f;

// System status
bool wifiConnected = false;
bool mqttConnected = false;
String ipAddress = "";

// Timing
unsigned long lastSensorRead = 0;
unsigned long lastDisplayUpdate = 0;
unsigned long lastTelemetryUpdate = 0;

// ============================================================================
// FUNCTION DECLARATIONS
// ============================================================================

void initializeHardware();
void initializeConfig();
void handleButtons();
void updateSensors();
void updateDisplay();
void sendTelemetry();
void handleAutoMode();
void setPumpState(bool state, const char* source);

// MQTT Callbacks
void onControlUpdate(const char* field, JsonVariant value);
void onConfigUpdate(const char* field, JsonVariant value);

// ============================================================================
// SETUP
// ============================================================================

void setup() {
  Serial.begin(SERIAL_BAUD_RATE);
  delay(1000);

  Serial.println("\n╔════════════════════════════════════════════════╗");
  Serial.println("║   IoTMQTT - Modular Example (PlatformIO)     ║");
  Serial.println("╚════════════════════════════════════════════════╝\n");

  // Initialize hardware components
  initializeHardware();

  // Initialize MQTT
  mqtt.setDebug(ENABLE_DEBUG);
  mqtt.onControlUpdate(onControlUpdate);
  mqtt.onConfigUpdate(onConfigUpdate);

  // Connect WiFi
  if (ENABLE_OLED) {
    display.showMessage("WiFi", "Connecting...");
  }

  Serial.println("Connecting to WiFi...");
  wifiConnected = mqtt.connectWiFi(WIFI_SSID, WIFI_PASSWORD);

  if (!wifiConnected) {
    Serial.println("❌ WiFi connection failed!");
    if (ENABLE_OLED) {
      display.showMessage("WiFi", "FAILED!", 3000);
    }
    delay(3000);
  } else {
    ipAddress = WiFi.localIP().toString();
    Serial.printf("✅ WiFi connected! IP: %s\n", ipAddress.c_str());

    if (ENABLE_OLED) {
      display.setNetworkInfo(ipAddress, WIFI_SSID);
      display.showMessage("WiFi", "Connected!", 1000);
    }

    // Initialize MQTT
    Serial.println("Initializing MQTT...");
    if (ENABLE_OLED) {
      display.showMessage("MQTT", "Connecting...");
    }

    mqtt.begin(DEVICE_ID, HARDWARE_ID, USER_EMAIL, USER_PASSWORD);

    // Set initial configuration
    initializeConfig();
  }

  Serial.println("✅ Setup complete!\n");
  delay(500);
}

// ============================================================================
// MAIN LOOP
// ============================================================================

void loop() {
  unsigned long now = millis();

  // MQTT connection handling
  if (ENABLE_MQTT) {
    mqtt.run();
    mqttConnected = mqtt.isConnected();
  }

  // Handle button presses
  if (ENABLE_BUTTONS) {
    handleButtons();
  }

  // Read sensors
  if (now - lastSensorRead >= SENSOR_READ_INTERVAL) {
    lastSensorRead = now;
    updateSensors();
  }

  // Update display
  if (ENABLE_OLED && now - lastDisplayUpdate >= DISPLAY_UPDATE_INTERVAL) {
    lastDisplayUpdate = now;
    updateDisplay();
  }

  // Send telemetry to server
  if (ENABLE_MQTT && mqttConnected && now - lastTelemetryUpdate >= TELEMETRY_INTERVAL) {
    lastTelemetryUpdate = now;
    sendTelemetry();
  }

  // Auto mode logic
  if (ENABLE_AUTO_MODE && autoMode && !hardwareOverride) {
    handleAutoMode();
  }
}

// ============================================================================
// HARDWARE INITIALIZATION
// ============================================================================

void initializeHardware() {
  // Relay/Pump control
  pinMode(PUMP_PIN, OUTPUT);
  digitalWrite(PUMP_PIN, LOW);

  // LED
  if (ENABLE_LED_STATUS) {
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LOW);
  }

  Serial.println("✅ Pins configured");

  // Initialize button handler
  if (ENABLE_BUTTONS) {
    buttons.begin();
    Serial.println("✅ Buttons initialized");
  }

  // Initialize sensor manager
  sensors.begin();
  sensors.setTankConfig(tankHeight, tankWidth, tankShape);
  Serial.println("✅ Sensors initialized");

  // Initialize level calculator
  levelCalc.begin(tankHeight, tankWidth, tankShape);
  Serial.println("✅ Level calculator initialized");

  // Initialize display
  if (ENABLE_OLED) {
    if (display.begin()) {
      display.showSplash();
      delay(2000);
      Serial.println("✅ Display initialized");
    } else {
      Serial.println("❌ Display initialization failed!");
    }
  }
}

void initializeConfig() {
  // Match exact server schema
  mqtt.setConfig("tankHeight", DEFAULT_TANK_HEIGHT);
  mqtt.setConfig("tankWidth", DEFAULT_TANK_WIDTH);
  mqtt.setConfig("tankShape", DEFAULT_TANK_SHAPE);
  mqtt.setConfig("upperThreshold", DEFAULT_UPPER_THRESHOLD);
  mqtt.setConfig("lowerThreshold", DEFAULT_LOWER_THRESHOLD);
  mqtt.setConfig("maxInflow", DEFAULT_MAX_INFLOW);
  mqtt.setConfig("UsedTotal", 0.0f);
  mqtt.setConfig("auto_update", true);
  mqtt.setConfig("force_update", false);

  // Update display with settings
  if (ENABLE_OLED) {
    display.setTankSettings(tankHeight, tankWidth, tankShape,
                           upperThreshold, lowerThreshold);
  }

  Serial.println("✅ Config initialized");
}

// ============================================================================
// BUTTON HANDLING
// ============================================================================

void handleButtons() {
  buttons.update();
  ButtonEvent event = buttons.getEvent();

  if (event == BTN_NONE) return;

  switch (event) {
    case BTN1_PRESSED:
      // Cycle display screens
      if (ENABLE_OLED) {
        display.nextScreen();
        Serial.printf("📺 Screen: %d\n", (int)display.getCurrentScreen());
      }
      break;

    case BTN2_PRESSED:
      // Manual pump ON
      if (!autoMode && !hardwareOverride) {
        setPumpState(true, "MANUAL");
      } else {
        Serial.println("⚠️  Cannot control pump (Auto mode or Override active)");
      }
      break;

    case BTN3_PRESSED:
      // Toggle Auto/Manual mode
      autoMode = !autoMode;
      Serial.printf("🔄 Mode: %s\n", autoMode ? "AUTO" : "MANUAL");

      if (ENABLE_MQTT && mqttConnected) {
        mqtt.updateControlField("autoMode", autoMode);
      }

      if (ENABLE_OLED) {
        display.showMessage("Mode", autoMode ? "AUTO" : "MANUAL", 1000);
      }
      break;

    case BTN4_PRESSED:
      // Manual pump OFF
      if (!autoMode && !hardwareOverride) {
        setPumpState(false, "MANUAL");
      } else {
        Serial.println("⚠️  Cannot control pump (Auto mode or Override active)");
      }
      break;

    case BTN5_LONG_PRESS:
      // WiFi reset (long press)
      Serial.println("🔄 WiFi Reset triggered!");
      if (ENABLE_OLED) {
        display.showMessage("WiFi", "Resetting...", 2000);
      }
      delay(2000);
      WiFi.disconnect(true);
      delay(1000);
      ESP.restart();
      break;

    case BTN6_PRESSED:
      // Hardware override toggle
      hardwareOverride = !hardwareOverride;
      Serial.printf("🔒 Override: %s\n", hardwareOverride ? "ON" : "OFF");

      if (hardwareOverride) {
        // Immediately turn pump OFF when override activated
        setPumpState(false, "OVERRIDE");
      }

      if (ENABLE_OLED) {
        display.showMessage("Override", hardwareOverride ? "ON" : "OFF", 1000);
      }
      break;

    default:
      break;
  }
}

// ============================================================================
// SENSOR READING
// ============================================================================

void updateSensors() {
  // Update sensor manager (reads ultrasonic, calculates level)
  sensors.update();

  // Get readings
  float waterLevel = sensors.getWaterLevel();
  float waterLevelPercent = sensors.getWaterLevelPercent();
  float currentInflow = sensors.getCurrentInflow();

  // Update level calculator
  levelCalc.updateLevel(sensors.readDistance());

  if (ENABLE_DEBUG) {
    Serial.printf("💧 Water Level: %.1f cm (%.0f%%), Inflow: %.1f L/min\n",
                  waterLevel, waterLevelPercent, currentInflow);
  }
}

// ============================================================================
// DISPLAY UPDATE
// ============================================================================

void updateDisplay() {
  float waterLevel = sensors.getWaterLevel();
  float waterLevelPercent = sensors.getWaterLevelPercent();
  String pumpMode = autoMode ? "AUTO" : "MANUAL";
  int rssi = WiFi.RSSI();

  display.update(waterLevel, waterLevelPercent, pumpState,
                pumpMode, rssi, wifiConnected);
}

// ============================================================================
// TELEMETRY
// ============================================================================

void sendTelemetry() {
  // Get current readings
  float waterLevel = sensors.getWaterLevel();
  float currentInflow = sensors.getCurrentInflow();

  // Send to server (match exact schema)
  mqtt.setTelemetry("waterLevel", waterLevel);
  mqtt.setTelemetry("currInflow", currentInflow);
  mqtt.setTelemetry("pumpStatus", pumpState ? 1.0f : 0.0f);  // NUMBER (0/1), not boolean!
  mqtt.setTelemetry("Status", 1.0f);  // Device online = 1

  bool success = mqtt.updateTelemetry();

  if (ENABLE_DEBUG && success) {
    Serial.println("📤 Telemetry sent");
  }

  // Blink LED on telemetry send
  if (ENABLE_LED_STATUS && success) {
    digitalWrite(LED_PIN, HIGH);
    delay(50);
    digitalWrite(LED_PIN, LOW);
  }
}

// ============================================================================
// PUMP CONTROL
// ============================================================================

void setPumpState(bool state, const char* source) {
  if (hardwareOverride) {
    Serial.println("⚠️  Hardware override active - pump control blocked");
    return;
  }

  pumpState = state;
  digitalWrite(PUMP_PIN, state ? HIGH : LOW);

  Serial.printf("⚡ Pump %s (source: %s)\n", state ? "ON" : "OFF", source);

  // Update server
  if (ENABLE_MQTT && mqttConnected) {
    mqtt.updateControlField("pumpSwitch", state);
  }

  // Blink LED on pump state change
  if (ENABLE_LED_STATUS) {
    for (int i = 0; i < 3; i++) {
      digitalWrite(LED_PIN, HIGH);
      delay(100);
      digitalWrite(LED_PIN, LOW);
      delay(100);
    }
  }
}

void handleAutoMode() {
  static bool lastAutoState = false;
  bool shouldTurnOn = false;

  float waterLevel = sensors.getWaterLevel();

  // Turn ON when below lower threshold
  if (waterLevel < lowerThreshold) {
    shouldTurnOn = true;
  }
  // Turn OFF when above lower threshold + hysteresis
  else if (waterLevel > lowerThreshold + AUTO_MODE_HYSTERESIS) {
    shouldTurnOn = false;
  }
  // Keep current state in hysteresis zone
  else {
    shouldTurnOn = pumpState;
  }

  if (shouldTurnOn != lastAutoState) {
    setPumpState(shouldTurnOn, "AUTO");
    lastAutoState = shouldTurnOn;
  }
}

// ============================================================================
// MQTT CALLBACKS
// ============================================================================

void onControlUpdate(const char* field, JsonVariant value) {
  Serial.printf("\n📨 Control Update: %s = ", field);

  if (strcmp(field, "pumpSwitch") == 0) {
    bool state = value.as<bool>();
    Serial.println(state ? "ON" : "OFF");

    if (!autoMode && !hardwareOverride) {
      setPumpState(state, "SERVER");
    } else {
      Serial.println("⚠️  Ignoring server pump command (Auto mode or Override active)");
    }

  } else if (strcmp(field, "config_update") == 0) {
    // Server requesting device to refresh config
    bool shouldUpdate = value.as<bool>();
    Serial.println(shouldUpdate ? "YES" : "NO");

    if (shouldUpdate) {
      Serial.println("🔄 Refreshing config from server...");
      mqtt.updateControlField("config_update", false);  // Clear flag
    }

  } else if (strcmp(field, "autoMode") == 0) {
    autoMode = value.as<bool>();
    Serial.println(autoMode ? "AUTO" : "MANUAL");

    if (ENABLE_OLED) {
      display.showMessage("Mode", autoMode ? "AUTO" : "MANUAL", 1000);
    }

  } else {
    Serial.println(value.as<String>());
  }
}

void onConfigUpdate(const char* field, JsonVariant value) {
  Serial.printf("\n⚙️  Config Update: %s = ", field);

  if (strcmp(field, "tankHeight") == 0) {
    tankHeight = value.as<float>();
    Serial.printf("%.1f cm\n", tankHeight);
    sensors.setTankConfig(tankHeight, tankWidth, tankShape);
    levelCalc.setTankConfig(tankHeight, tankWidth, tankShape);

  } else if (strcmp(field, "tankWidth") == 0) {
    tankWidth = value.as<float>();
    Serial.printf("%.1f cm\n", tankWidth);
    sensors.setTankConfig(tankHeight, tankWidth, tankShape);
    levelCalc.setTankConfig(tankHeight, tankWidth, tankShape);

  } else if (strcmp(field, "tankShape") == 0) {
    tankShape = value.as<String>();
    Serial.printf("%s\n", tankShape.c_str());
    sensors.setTankConfig(tankHeight, tankWidth, tankShape);
    levelCalc.setTankConfig(tankHeight, tankWidth, tankShape);

  } else if (strcmp(field, "upperThreshold") == 0) {
    upperThreshold = value.as<float>();
    Serial.printf("%.1f cm\n", upperThreshold);

  } else if (strcmp(field, "lowerThreshold") == 0) {
    lowerThreshold = value.as<float>();
    Serial.printf("%.1f cm\n", lowerThreshold);

  } else if (strcmp(field, "maxInflow") == 0) {
    maxInflow = value.as<float>();
    Serial.printf("%.1f L/min\n", maxInflow);

  } else if (strcmp(field, "UsedTotal") == 0) {
    usedTotal = value.as<float>();
    Serial.printf("%.1f L\n", usedTotal);

  } else if (strcmp(field, "auto_update") == 0) {
    bool autoUpdate = value.as<bool>();
    Serial.println(autoUpdate ? "ENABLED" : "DISABLED");

  } else if (strcmp(field, "force_update") == 0) {
    bool force = value.as<bool>();
    Serial.println(force ? "YES" : "NO");

    if (force) {
      Serial.println("🔄 OTA firmware update triggered!");
      if (ENABLE_OLED) {
        display.showMessage("OTA", "Updating...");
      }
      delay(1000);
      // TODO: Implement OTA update
      // Update.begin();
      // Update.writeStream(...);
      // Update.end();
      // ESP.restart();
    }

  } else {
    Serial.println(value.as<String>());
  }

  // Update display with new settings
  if (ENABLE_OLED) {
    display.setTankSettings(tankHeight, tankWidth, tankShape,
                           upperThreshold, lowerThreshold);
  }
}
