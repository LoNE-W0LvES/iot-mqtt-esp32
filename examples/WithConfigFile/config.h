/**
 * Configuration File for IoTMQTT - WithConfigFile Example
 *
 * Modular example showing how to organize code with separate files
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
#define HARDWARE_ID     "ESP32-DEV-001"  // Unique ID for this physical device

// ============================================================================
// User Credentials
// Your dashboard login credentials
// ============================================================================

#define USER_EMAIL      "nafimnr00@gmail.com"
#define USER_PASSWORD   "Password"

// ============================================================================
// Pin Configuration
// ============================================================================

// Outputs
#define PUMP_PIN        25      // Relay/Motor driver for pump
#define VALVE_PIN       26      // Servo/PWM for valve control
#define LED_PIN         2       // Status LED (built-in on most ESP32)

// Inputs (Sensors)
#define WATER_LEVEL_PIN 34      // Analog input for water level sensor
#define FLOW_SENSOR_PIN 35      // Flow sensor input

// Ultrasonic Sensor (JSN-SR04T or HC-SR04)
#define ULTRASONIC_TRIG_PIN 6   // Trigger pin
#define ULTRASONIC_ECHO_PIN 7   // Echo pin

// OLED Display (SSD1306 I2C)
#define OLED_SDA_PIN    8       // I2C Data
#define OLED_SCL_PIN    9       // I2C Clock
#define OLED_WIDTH      128
#define OLED_HEIGHT     64
#define OLED_RESET      -1      // Reset pin (-1 if sharing Arduino reset)

// Button Inputs (6 buttons for full control)
#define BTN1_PIN        10      // Cycle display screens
#define BTN2_PIN        46      // Manual pump ON
#define BTN3_PIN        3       // Toggle Auto/Manual mode
#define BTN4_PIN        18      // Manual pump OFF
#define BTN5_PIN        17      // WiFi reset (long press 10s)
#define BTN6_PIN        12      // Hardware override switch

// ============================================================================
// Sensor Configuration
// ============================================================================

// Water level sensor calibration
#define WATER_LEVEL_MIN 0       // Minimum raw ADC value (empty tank)
#define WATER_LEVEL_MAX 4095    // Maximum raw ADC value (full tank)

// Flow sensor settings
#define FLOW_SENSOR_PULSES_PER_LITER 450  // Pulses per liter (YF-S201: 450)

// Tank dimensions (initial values, can be updated from dashboard)
#define DEFAULT_TANK_HEIGHT     200.0   // cm
#define DEFAULT_TANK_WIDTH      55.0    // cm
#define DEFAULT_TANK_SHAPE      "Cylindrical"

// Thresholds (initial values)
#define DEFAULT_UPPER_THRESHOLD 180.0   // cm - trigger alert if water above this
#define DEFAULT_LOWER_THRESHOLD 20.0    // cm - trigger alert if water below this
#define DEFAULT_MAX_INFLOW      100.0   // L/min

// Ultrasonic sensor settings
#define SENSOR_DEAD_ZONE        20.0f   // Minimum sensor distance (cm)
#define SENSOR_SPIKE_THRESHOLD  20.0f   // Max change per reading (cm)
#define FILTER_WINDOW_SIZE      5       // Moving average window
#define DEFAULT_SENSOR_FILTER   true    // Enable sensor filtering

// Auto mode settings
#define AUTO_MODE_HYSTERESIS    5.0f    // Prevent pump cycling (cm)

// ============================================================================
// Timing Configuration
// ============================================================================

#define SENSOR_READ_INTERVAL    1000    // Read sensor every 1 second (ms)
#define DISPLAY_UPDATE_INTERVAL 500     // Update display every 0.5s (ms)
#define TELEMETRY_INTERVAL      5000    // Send telemetry every 5 seconds (ms)
#define RECONNECT_INTERVAL      5000    // Retry connection every 5 seconds (ms)
#define DEBOUNCE_DELAY          50      // Button debounce delay (ms)
#define BUTTON_LONG_PRESS_MS    10000   // Long press duration for WiFi reset (ms)

// ============================================================================
// Feature Flags
// ============================================================================

#define ENABLE_DEBUG        true    // Enable debug serial output
#define ENABLE_OLED         true    // Enable OLED display
#define ENABLE_BUTTONS      true    // Enable button controls
#define ENABLE_AUTO_MODE    true    // Enable automatic pump control
#define ENABLE_MQTT         true    // Enable MQTT communication
#define ENABLE_LED_STATUS   true    // Blink LED on status changes

// ============================================================================
// Advanced Settings (usually don't need to change)
// ============================================================================

#define SERIAL_BAUD_RATE    115200  // Serial monitor baud rate
#define MQTT_KEEPALIVE      60      // MQTT keepalive interval (seconds)
#define MQTT_BUFFER_SIZE    1024    // MQTT message buffer size (bytes)

#endif // CONFIG_H
