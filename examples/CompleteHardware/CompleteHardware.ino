/**
 * Complete Hardware Integration Example
 * ESP32-S3 Water Tank Monitoring System
 *
 * Features:
 * - OLED Display (SSD1306)
 * - Ultrasonic Sensor (HC-SR04)
 * - Relay Control (Pump)
 * - 6 Buttons (Display, Control, Mode, Override)
 * - Auto/Manual Mode
 * - MQTT Integration
 * - Sensor Filtering
 * - WiFi Reset
 */

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <IoTMQTT.h>
#include "config.h"

// ============================================================================
// GLOBAL OBJECTS
// ============================================================================

// OLED Display
Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, OLED_RESET);

// MQTT
IoTMQTT mqtt(SERVER_URL, MQTT_BROKER, MQTT_PORT);

// ============================================================================
// GLOBAL VARIABLES
// ============================================================================

// Sensor readings
float currentWaterLevel = 0.0f;
float filteredWaterLevel = 0.0f;
float previousWaterLevel = 0.0f;
float waterLevelBuffer[FILTER_WINDOW_SIZE] = {0};
int bufferIndex = 0;

// Tank configuration (from server)
float tankHeight = DEFAULT_TANK_HEIGHT;
float upperThreshold = DEFAULT_UPPER_THRESHOLD;
float lowerThreshold = DEFAULT_LOWER_THRESHOLD;
float tankWidth = DEFAULT_TANK_WIDTH;
String tankShape = DEFAULT_TANK_SHAPE;
float maxInflow = DEFAULT_MAX_INFLOW;
float usedTotal = 0.0f;
bool sensorFilterEnabled = DEFAULT_SENSOR_FILTER;

// Pump control
bool pumpState = false;
bool autoMode = true;
bool hardwareOverride = false;

// Display
int currentScreen = 0;
unsigned long lastScreenChange = 0;

// Button states
struct ButtonState {
  int pin;
  bool lastState;
  bool currentState;
  unsigned long lastDebounceTime;
  unsigned long pressStartTime;
  bool longPressTriggered;
};

ButtonState buttons[6] = {
  {BTN1_PIN, HIGH, HIGH, 0, 0, false},  // Cycle screen
  {BTN2_PIN, HIGH, HIGH, 0, 0, false},  // Pump ON
  {BTN3_PIN, HIGH, HIGH, 0, 0, false},  // Auto/Manual
  {BTN4_PIN, HIGH, HIGH, 0, 0, false},  // Pump OFF
  {BTN5_PIN, HIGH, HIGH, 0, 0, false},  // WiFi reset
  {BTN6_PIN, HIGH, HIGH, 0, 0, false}   // Override
};

// Timing
unsigned long lastSensorRead = 0;
unsigned long lastDisplayUpdate = 0;
unsigned long lastTelemetryUpdate = 0;

// WiFi/MQTT status
bool wifiConnected = false;
bool mqttConnected = false;

// ============================================================================
// SETUP
// ============================================================================

void setup() {
  Serial.begin(115200);
  delay(1000);

  Serial.println("\n╔════════════════════════════════════════════════╗");
  Serial.println("║  Water Tank Monitoring - Complete Hardware   ║");
  Serial.println("╚════════════════════════════════════════════════╝\n");

  // Initialize hardware
  initializePins();
  initializeOLED();
  initializeButtons();

  // Show splash screen
  showSplashScreen();
  delay(2000);

  // Initialize MQTT
  mqtt.setDebug(ENABLE_DEBUG);
  mqtt.onControlUpdate(onControlUpdate);
  mqtt.onConfigUpdate(onConfigUpdate);

  // Connect WiFi
  showStatus("Connecting WiFi...");
  wifiConnected = mqtt.connectWiFi(WIFI_SSID, WIFI_PASSWORD);

  if (!wifiConnected) {
    showStatus("WiFi FAILED!");
    Serial.println("❌ WiFi connection failed!");
    delay(3000);
  } else {
    showStatus("WiFi Connected!");
    Serial.printf("✅ WiFi connected! IP: %s\n", WiFi.localIP().toString().c_str());
    delay(1000);

    // Initialize MQTT
    showStatus("Init MQTT...");
    mqtt.begin(DEVICE_ID, HARDWARE_ID, USER_EMAIL, USER_PASSWORD);

    // Set initial configuration
    initializeConfig();
  }

  Serial.println("✅ Setup complete!\n");
  currentScreen = 0;  // Go to main screen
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

  // Read ultrasonic sensor
  if (now - lastSensorRead >= SENSOR_READ_INTERVAL) {
    lastSensorRead = now;
    readWaterLevel();
  }

  // Update display
  if (now - lastDisplayUpdate >= DISPLAY_UPDATE_INTERVAL) {
    lastDisplayUpdate = now;
    updateDisplay();
  }

  // Send telemetry to server
  if (ENABLE_MQTT && mqttConnected && now - lastTelemetryUpdate >= TELEMETRY_INTERVAL) {
    lastTelemetryUpdate = now;
    sendTelemetry();
  }

  // Handle buttons
  if (ENABLE_BUTTONS) {
    handleButtons();
  }

  // Auto mode logic
  if (ENABLE_AUTO_MODE && autoMode && !hardwareOverride) {
    handleAutoMode();
  }

  // Screen timeout - return to main screen
  if (now - lastScreenChange > SCREEN_TIMEOUT && currentScreen != 0) {
    currentScreen = 0;
  }
}

// ============================================================================
// HARDWARE INITIALIZATION
// ============================================================================

void initializePins() {
  // Ultrasonic sensor
  pinMode(ULTRASONIC_TRIG_PIN, OUTPUT);
  pinMode(ULTRASONIC_ECHO_PIN, INPUT);
  digitalWrite(ULTRASONIC_TRIG_PIN, LOW);

  // Relay
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);

  Serial.println("✅ Pins configured");
}

void initializeOLED() {
  if (ENABLE_OLED) {
    Wire.begin(OLED_SDA_PIN, OLED_SCL_PIN);

    if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
      Serial.println("❌ OLED initialization failed!");
      return;
    }

    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.display();

    Serial.println("✅ OLED initialized");
  }
}

void initializeButtons() {
  for (int i = 0; i < 6; i++) {
    pinMode(buttons[i].pin, INPUT_PULLUP);
    buttons[i].lastState = digitalRead(buttons[i].pin);
    buttons[i].currentState = buttons[i].lastState;
  }

  Serial.println("✅ Buttons initialized");
}

void initializeConfig() {
  // Match exact server schema
  mqtt.setConfig("tankHeight", DEFAULT_TANK_HEIGHT);
  mqtt.setConfig("tankWidth", DEFAULT_TANK_WIDTH);
  mqtt.setConfig("tankShape", DEFAULT_TANK_SHAPE);
  mqtt.setConfig("upperThreshold", DEFAULT_UPPER_THRESHOLD);
  mqtt.setConfig("lowerThreshold", DEFAULT_LOWER_THRESHOLD);
  mqtt.setConfig("maxInflow", DEFAULT_MAX_INFLOW);
  mqtt.setConfig("UsedTotal", 0.0f);  // Track total water used
  mqtt.setConfig("auto_update", true);
  mqtt.setConfig("force_update", false);

  Serial.println("✅ Config initialized");
}

// ============================================================================
// SENSOR READING
// ============================================================================

float readUltrasonicDistance() {
  // Send pulse
  digitalWrite(ULTRASONIC_TRIG_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(ULTRASONIC_TRIG_PIN, HIGH);
  delayMicroseconds(10);
  digitalWrite(ULTRASONIC_TRIG_PIN, LOW);

  // Read echo
  long duration = pulseIn(ULTRASONIC_ECHO_PIN, HIGH, 30000);  // 30ms timeout

  if (duration == 0) {
    return -1;  // No echo received
  }

  // Calculate distance in cm (speed of sound: 343 m/s)
  float distance = duration * 0.034 / 2.0;

  return distance;
}

void readWaterLevel() {
  float distanceToWater = readUltrasonicDistance();

  if (distanceToWater < 0) {
    Serial.println("⚠️  Sensor read error");
    return;
  }

  // Convert distance to water level
  // Water level = Tank height - Distance from sensor
  float rawLevel = tankHeight - distanceToWater;

  // Clamp to dead zone
  if (distanceToWater < SENSOR_DEAD_ZONE) {
    rawLevel = tankHeight - SENSOR_DEAD_ZONE;
  }

  // Clamp to tank bounds
  if (rawLevel < 0) rawLevel = 0;
  if (rawLevel > tankHeight) rawLevel = tankHeight;

  // Spike detection
  if (abs(rawLevel - previousWaterLevel) > SENSOR_SPIKE_THRESHOLD) {
    Serial.printf("⚠️  Spike detected: %.1f → %.1f cm\n", previousWaterLevel, rawLevel);
    return;  // Ignore spike
  }

  currentWaterLevel = rawLevel;

  // Apply filtering if enabled
  if (sensorFilterEnabled) {
    filteredWaterLevel = applyMovingAverageFilter(currentWaterLevel);
  } else {
    filteredWaterLevel = currentWaterLevel;
  }

  previousWaterLevel = currentWaterLevel;

  // Debug output
  if (ENABLE_DEBUG) {
    Serial.printf("💧 Distance: %.1f cm, Raw: %.1f cm, Filtered: %.1f cm\n",
                  distanceToWater, currentWaterLevel, filteredWaterLevel);
  }
}

float applyMovingAverageFilter(float newValue) {
  // Add new value to buffer
  waterLevelBuffer[bufferIndex] = newValue;
  bufferIndex = (bufferIndex + 1) % FILTER_WINDOW_SIZE;

  // Calculate average
  float sum = 0;
  for (int i = 0; i < FILTER_WINDOW_SIZE; i++) {
    sum += waterLevelBuffer[i];
  }

  return sum / FILTER_WINDOW_SIZE;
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
  digitalWrite(RELAY_PIN, state ? HIGH : LOW);

  Serial.printf("⚡ Pump %s (source: %s)\n", state ? "ON" : "OFF", source);

  // Update server
  if (mqttConnected) {
    mqtt.updateControlField("pumpSwitch", state);
  }
}

void handleAutoMode() {
  static bool lastAutoState = false;
  bool shouldTurnOn = false;

  // Turn ON when below lower threshold
  if (filteredWaterLevel < lowerThreshold) {
    shouldTurnOn = true;
  }
  // Turn OFF when above lower threshold + hysteresis
  else if (filteredWaterLevel > lowerThreshold + AUTO_MODE_HYSTERESIS) {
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
// BUTTON HANDLING
// ============================================================================

void handleButtons() {
  unsigned long now = millis();

  for (int i = 0; i < 6; i++) {
    int reading = digitalRead(buttons[i].pin);

    // Debounce
    if (reading != buttons[i].lastState) {
      buttons[i].lastDebounceTime = now;
    }

    if ((now - buttons[i].lastDebounceTime) > BUTTON_DEBOUNCE_MS) {
      if (reading != buttons[i].currentState) {
        buttons[i].currentState = reading;

        // Button pressed (LOW because of INPUT_PULLUP)
        if (buttons[i].currentState == LOW) {
          buttons[i].pressStartTime = now;
          buttons[i].longPressTriggered = false;
          onButtonPress(i);
        }
      }
    }

    // Check for long press (BTN5 - WiFi reset)
    if (i == 4 && buttons[i].currentState == LOW && !buttons[i].longPressTriggered) {
      if (now - buttons[i].pressStartTime >= BUTTON_LONG_PRESS_MS) {
        buttons[i].longPressTriggered = true;
        onButtonLongPress(i);
      }
    }

    buttons[i].lastState = reading;
  }
}

void onButtonPress(int buttonIndex) {
  lastScreenChange = millis();

  switch (buttonIndex) {
    case 0:  // BTN1 - Cycle display
      currentScreen = (currentScreen + 1) % NUM_DISPLAY_SCREENS;
      Serial.printf("📺 Screen: %d\n", currentScreen);
      break;

    case 1:  // BTN2 - Pump ON
      if (!autoMode) {
        setPumpState(true, "MANUAL");
      }
      break;

    case 2:  // BTN3 - Toggle Auto/Manual
      autoMode = !autoMode;
      Serial.printf("🔄 Mode: %s\n", autoMode ? "AUTO" : "MANUAL");
      if (mqttConnected) {
        mqtt.updateControlField("autoMode", autoMode);
      }
      break;

    case 3:  // BTN4 - Pump OFF
      if (!autoMode) {
        setPumpState(false, "MANUAL");
      }
      break;

    case 4:  // BTN5 - Short press (placeholder)
      Serial.println("⏸️  Hold 10s to reset WiFi");
      break;

    case 5:  // BTN6 - Hardware override
      hardwareOverride = !hardwareOverride;
      Serial.printf("🔒 Override: %s\n", hardwareOverride ? "ON" : "OFF");
      if (hardwareOverride) {
        setPumpState(false, "OVERRIDE");
      }
      break;
  }
}

void onButtonLongPress(int buttonIndex) {
  if (buttonIndex == 4) {  // BTN5 - WiFi reset
    Serial.println("🔄 WiFi Reset triggered!");
    showStatus("Resetting WiFi...");
    WiFi.disconnect(true);
    delay(1000);
    ESP.restart();
  }
}

// ============================================================================
// DISPLAY FUNCTIONS
// ============================================================================

void updateDisplay() {
  if (!ENABLE_OLED) return;

  display.clearDisplay();

  switch (currentScreen) {
    case 0:
      displayMainScreen();
      break;
    case 1:
      displayStatusScreen();
      break;
    case 2:
      displayConfigScreen();
      break;
    case 3:
      displayNetworkScreen();
      break;
  }

  display.display();
}

void displayMainScreen() {
  // Title
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print("Water Tank Monitor");

  // Water level bar
  int barHeight = 40;
  int barY = 15;
  float percentage = (filteredWaterLevel / tankHeight) * 100.0f;

  display.drawRect(0, barY, 100, barHeight, SSD1306_WHITE);
  int fillHeight = (int)((filteredWaterLevel / tankHeight) * (barHeight - 2));
  if (fillHeight > 0) {
    display.fillRect(1, barY + barHeight - 1 - fillHeight, 98, fillHeight, SSD1306_WHITE);
  }

  // Level text
  display.setTextSize(1);
  display.setCursor(105, 20);
  display.printf("%.0f%%", percentage);

  display.setCursor(105, 35);
  display.printf("%.1f", filteredWaterLevel);

  display.setCursor(105, 45);
  display.print("cm");

  // Status line
  display.setTextSize(1);
  display.setCursor(0, 57);
  display.printf("%s %s %s",
                 autoMode ? "AUTO" : "MAN ",
                 pumpState ? "PUMP" : "----",
                 mqttConnected ? "MQTT" : "----");
}

void displayStatusScreen() {
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("=== STATUS ===");

  display.printf("Level: %.1f cm\n", filteredWaterLevel);
  display.printf("Pump: %s\n", pumpState ? "ON " : "OFF");
  display.printf("Mode: %s\n", autoMode ? "AUTO" : "MANUAL");
  display.printf("Override: %s\n", hardwareOverride ? "YES" : "NO");

  display.printf("\nThresh: %.0f-%.0f cm", lowerThreshold, upperThreshold);
}

void displayConfigScreen() {
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("=== CONFIG ===");

  display.printf("Tank H: %.0f cm\n", tankHeight);
  display.printf("Tank W: %.0f cm\n", tankWidth);
  display.printf("Shape:  %s\n", tankShape.c_str());
  display.printf("Upper:  %.0f cm\n", upperThreshold);
  display.printf("Lower:  %.0f cm\n", lowerThreshold);
  display.printf("Used:   %.1f L\n", usedTotal);
}

void displayNetworkScreen() {
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("=== NETWORK ===");

  display.printf("WiFi: %s\n", wifiConnected ? "OK" : "FAIL");

  if (wifiConnected) {
    IPAddress ip = WiFi.localIP();
    display.printf("IP: %d.%d.%d.%d\n", ip[0], ip[1], ip[2], ip[3]);
    display.printf("RSSI: %d dBm\n", WiFi.RSSI());
  }

  display.printf("\nMQTT: %s\n", mqttConnected ? "CONNECTED" : "DISCONNECTED");

  if (mqttConnected) {
    display.println("Server: OK");
  }
}

void showSplashScreen() {
  if (!ENABLE_OLED) return;

  display.clearDisplay();
  display.setTextSize(2);
  display.setCursor(10, 10);
  display.println("Water Tank");
  display.setTextSize(1);
  display.setCursor(20, 35);
  display.println("Monitoring System");
  display.setCursor(35, 55);
  display.println("v2.0 ESP32-S3");
  display.display();
}

void showStatus(const char* message) {
  if (!ENABLE_OLED) return;

  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 28);
  display.println(message);
  display.display();
}

// ============================================================================
// MQTT TELEMETRY
// ============================================================================

void sendTelemetry() {
  // Match exact server schema
  mqtt.setTelemetry("waterLevel", filteredWaterLevel);
  mqtt.setTelemetry("currInflow", 0.0f);  // Flow sensor not implemented yet
  mqtt.setTelemetry("pumpStatus", pumpState ? 1.0f : 0.0f);  // NUMBER (0/1), not boolean!
  mqtt.setTelemetry("Status", 1.0f);  // Device online = 1

  bool success = mqtt.updateTelemetry();

  if (ENABLE_DEBUG && success) {
    Serial.println("📤 Telemetry sent");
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
    }

  } else if (strcmp(field, "config_update") == 0) {
    // Server requesting device to refresh config
    bool shouldUpdate = value.as<bool>();
    Serial.println(shouldUpdate ? "YES" : "NO");

    if (shouldUpdate) {
      Serial.println("🔄 Refreshing config from server...");
      // Config will be automatically received via MQTT config topic
      // Just acknowledge the request
      mqtt.updateControlField("config_update", false);  // Clear flag
    }

  } else if (strcmp(field, "autoMode") == 0) {
    autoMode = value.as<bool>();
    Serial.println(autoMode ? "AUTO" : "MANUAL");

  } else {
    Serial.println(value.as<String>());
  }
}

void onConfigUpdate(const char* field, JsonVariant value) {
  Serial.printf("\n⚙️  Config Update: %s = ", field);

  if (strcmp(field, "tankHeight") == 0) {
    tankHeight = value.as<float>();
    Serial.printf("%.1f cm\n", tankHeight);

  } else if (strcmp(field, "tankWidth") == 0) {
    tankWidth = value.as<float>();
    Serial.printf("%.1f cm\n", tankWidth);

  } else if (strcmp(field, "tankShape") == 0) {
    tankShape = value.as<String>();
    Serial.printf("%s\n", tankShape.c_str());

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
    // Auto config update setting

  } else if (strcmp(field, "force_update") == 0) {
    bool force = value.as<bool>();
    Serial.println(force ? "YES" : "NO");

    if (force) {
      Serial.println("🔄 OTA firmware update triggered!");
      showStatus("OTA Update...");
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
}
