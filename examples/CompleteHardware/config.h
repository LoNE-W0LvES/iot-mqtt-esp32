/**
 * Hardware Configuration for Water Tank Monitoring System
 * ESP32-S3 with OLED, Ultrasonic, Relay, and Buttons
 */

#ifndef CONFIG_H
#define CONFIG_H

// ============================================================================
// WiFi Configuration
// ============================================================================

#define WIFI_SSID       "YourWiFiSSID"
#define WIFI_PASSWORD   "YourWiFiPassword"

// ============================================================================
// Server Configuration
// ============================================================================

#define SERVER_URL      "http://103.136.236.16"
#define MQTT_BROKER     "103.136.236.16"
#define MQTT_PORT       1883

// ============================================================================
// Device Credentials
// Get these from your dashboard: http://103.136.236.16/dashboard/devices
// ============================================================================

#define DEVICE_ID       "wt001-DEV-02-690e6a9d092433c0acfb9178"
#define HARDWARE_ID     "ESP32-S3-WATERTANK-001"

// ============================================================================
// User Credentials
// Your dashboard login credentials
// ============================================================================

#define USER_EMAIL      "nafimnr00@gmail.com"
#define USER_PASSWORD   "Password"

// ============================================================================
// HARDWARE PIN CONFIGURATION (ESP32-S3)
// ============================================================================

// OLED Display (SSD1306 I2C)
#define OLED_SDA_PIN 8
#define OLED_SCL_PIN 9
#define OLED_WIDTH 128
#define OLED_HEIGHT 64
#define OLED_RESET -1

// Ultrasonic Sensor (HC-SR04)
#define ULTRASONIC_TRIG_PIN 6
#define ULTRASONIC_ECHO_PIN 7

// Relay Control (Pump)
#define RELAY_PIN 5

// Button Inputs
#define BTN1_PIN 10  // Cycle display screens
#define BTN2_PIN 46  // Manual pump ON
#define BTN3_PIN 3   // Toggle Auto/Manual mode
#define BTN4_PIN 18  // Manual pump OFF
#define BTN5_PIN 17  // Reset WiFi (long press)
#define BTN6_PIN 12  // Hardware override switch

// ============================================================================
// DEVICE TIMING CONFIGURATION
// ============================================================================

#define SENSOR_READ_INTERVAL 1000       // 1 second - sensor reading
#define DISPLAY_UPDATE_INTERVAL 500     // 0.5 seconds - update display
#define TELEMETRY_INTERVAL 5000         // 5 seconds - send to server

// ============================================================================
// BUTTON CONFIGURATION
// ============================================================================

#define BUTTON_DEBOUNCE_MS 50
#define BUTTON_LONG_PRESS_MS 10000  // 10 seconds for WiFi reset

// ============================================================================
// DEFAULT VALUES
// ============================================================================

#define DEFAULT_TANK_HEIGHT 100.0f
#define DEFAULT_UPPER_THRESHOLD 85.0f
#define DEFAULT_LOWER_THRESHOLD 20.0f
#define DEFAULT_TANK_WIDTH 50.0f
#define DEFAULT_TANK_SHAPE "Cylindrical"
#define DEFAULT_MAX_INFLOW 100.0f

// ============================================================================
// SENSOR CONFIGURATION
// ============================================================================

// Ultrasonic sensor dead zone (cm)
// Most ultrasonic sensors can't reliably measure objects closer than 20-25cm
// Readings within this zone are unreliable and will be clamped
// Adjust based on your specific sensor model
#define SENSOR_DEAD_ZONE 20.0f  // cm

// Spike detection threshold (cm)
// Maximum realistic water level change per measurement interval (500ms)
// 20cm/0.5s = 40cm/s is extremely fast for a water tank
// Adjust lower for slower systems, higher for fast-filling industrial tanks
#define SENSOR_SPIKE_THRESHOLD 20.0f  // cm

// Sensor filter enable/disable
// When enabled, applies filtering/smoothing to sensor readings
// Can be toggled via device config from server or app
#define DEFAULT_SENSOR_FILTER true

// Moving average filter window size
#define FILTER_WINDOW_SIZE 5

// ============================================================================
// AUTO MODE CONFIGURATION
// ============================================================================

// Hysteresis to prevent pump cycling (cm)
// Pump turns ON when level < LOWER_THRESHOLD
// Pump turns OFF when level > LOWER_THRESHOLD + HYSTERESIS
#define AUTO_MODE_HYSTERESIS 5.0f

// ============================================================================
// DISPLAY CONFIGURATION
// ============================================================================

// Number of display screens
#define NUM_DISPLAY_SCREENS 4

// Screen timeout (ms) - return to main screen if no button press
#define SCREEN_TIMEOUT 30000  // 30 seconds

// ============================================================================
// FEATURE FLAGS
// ============================================================================

#define ENABLE_DEBUG true
#define ENABLE_OLED true
#define ENABLE_BUTTONS true
#define ENABLE_AUTO_MODE true
#define ENABLE_MQTT true

#endif // CONFIG_H
