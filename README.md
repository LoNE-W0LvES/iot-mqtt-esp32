# IoTMQTT Library for ESP32/ESP32-S3

Easy-to-use MQTT library for IoT water tank monitoring, similar to Blynk. Handles authentication, JSON serialization, and bi-directional communication with your server.

## Features

✅ **Simple API** - Similar to Blynk, easy to use
✅ **Auto Authentication** - JWT token handling built-in
✅ **Bi-directional** - Send telemetry, receive control/config
✅ **Flexible Updates** - Update single field or all fields
✅ **JSON Handling** - Automatic JSON serialization
✅ **Callbacks** - React to server updates
✅ **Auto Reconnect** - Handles WiFi/MQTT disconnections
✅ **ESP32-S3 Support** - Optimized for latest ESP32 chips
✅ **PlatformIO Compatible** - Works with both Arduino IDE and PlatformIO
✅ **ArduinoJson v6 & v7** - Compatible with both major versions

## Installation

### Option 1: PlatformIO (Recommended for ESP32-S3)

**See [PLATFORMIO_MIGRATION_GUIDE.md](PLATFORMIO_MIGRATION_GUIDE.md) for complete setup!**

Quick setup:
1. Copy `IoTMQTT` folder to `lib/` in your project
2. Add to `platformio.ini`:
```ini
lib_deps =
    knolleary/PubSubClient@^2.8
    bblanchon/ArduinoJson@^7.4.2
```
3. Build and upload!

### Option 2: Arduino IDE

1. Download this library as ZIP
2. Arduino IDE → Sketch → Include Library → Add .ZIP Library
3. Select the downloaded ZIP file

### Option 3: Manual Install

1. Navigate to your Arduino libraries folder:
   - Windows: `Documents\Arduino\libraries`
   - Mac: `~/Documents/Arduino/libraries`
   - Linux: `~/Arduino/libraries`

2. Copy the `IoTMQTT` folder into the libraries directory

3. Restart Arduino IDE

## Dependencies

Install these libraries:

**Arduino IDE:** Use Library Manager
- **PubSubClient** by Nick O'Leary (v2.8+)
- **ArduinoJson** by Benoit Blanchon (v6.x or v7.x)

**PlatformIO:** Add to `platformio.ini`
```ini
lib_deps =
    knolleary/PubSubClient@^2.8
    bblanchon/ArduinoJson@^7.4.2
```

## Quick Start

```cpp
#include <IoTMQTT.h>

// Server settings
IoTMQTT mqtt("http://103.136.236.16", "103.136.236.16", 1883);

void setup() {
  Serial.begin(115200);

  // Connect WiFi
  mqtt.connectWiFi("YourWiFi", "YourPassword");

  // Initialize with credentials
  mqtt.begin(
    "wt001-DEV-02-690e6a9d092433c0acfb9178",  // Device ID
    "ESP32-001",                              // Hardware ID
    "your@email.com",                         // User email
    "YourPassword"                            // User password
  );

  // Set callbacks
  mqtt.onControlUpdate(onControlUpdate);
  mqtt.onConfigUpdate(onConfigUpdate);
}

void loop() {
  mqtt.run();  // MUST call in every loop!

  // Send telemetry
  static unsigned long lastUpdate = 0;
  if (millis() - lastUpdate >= 5000) {
    lastUpdate = millis();

    mqtt.setTelemetry("waterLevel", 145.5);
    mqtt.setTelemetry("currInflow", 23.4);
    mqtt.setTelemetry("pumpStatus", true);
    mqtt.setTelemetry("Status", true);
    mqtt.updateTelemetry();  // Send all fields
  }
}

void onControlUpdate(const char* field, JsonVariant value) {
  if (strcmp(field, "pumpSwitch") == 0) {
    bool pumpState = value.as<bool>();
    digitalWrite(PUMP_PIN, pumpState ? HIGH : LOW);
  }
}

void onConfigUpdate(const char* field, JsonVariant value) {
  if (strcmp(field, "tankHeight") == 0) {
    float height = value.as<float>();
    // Update your tank height variable
  }
}
```

## API Reference

### Initialization

```cpp
IoTMQTT mqtt(serverUrl, mqttBroker, mqttPort);
```

**Parameters:**
- `serverUrl` - HTTP server URL (e.g., "http://103.136.236.16")
- `mqttBroker` - MQTT broker IP (e.g., "103.136.236.16")
- `mqttPort` - MQTT port (default: 1883)

### WiFi Connection

```cpp
bool connectWiFi(const char* ssid, const char* password);
```

Returns `true` if connected successfully.

### Begin

```cpp
void begin(const char* deviceId, const char* hardwareId,
           const char* username, const char* password);
```

**Parameters:**
- `deviceId` - Device ID from dashboard
- `hardwareId` - Unique hardware identifier
- `username` - Your dashboard login email
- `password` - Your dashboard login password

### Main Loop

```cpp
void run();
```

**IMPORTANT:** Call this in every `loop()` iteration!

### Telemetry Functions

#### Set telemetry value

```cpp
void setTelemetry(const char* field, float value);
void setTelemetry(const char* field, bool value);
```

#### Send all telemetry

```cpp
bool updateTelemetry();
```

#### Send single field

```cpp
bool updateTelemetryField(const char* field, float value);
bool updateTelemetryField(const char* field, bool value);
```

**Example:**
```cpp
// Option 1: Update multiple, send all
mqtt.setTelemetry("waterLevel", 145.5);
mqtt.setTelemetry("currInflow", 23.4);
mqtt.updateTelemetry();

// Option 2: Update and send single field immediately
mqtt.updateTelemetryField("waterLevel", 145.5);
```

### Control Functions

#### Set control value

```cpp
void setControl(const char* field, float value);
void setControl(const char* field, bool value);
```

#### Get control value

```cpp
float getControl(const char* field);
bool getControlBool(const char* field);
```

#### Send control updates

```cpp
bool updateControl();
bool updateControlField(const char* field, float value);
bool updateControlField(const char* field, bool value);
```

#### Set callback

```cpp
void onControlUpdate(ControlCallback callback);
```

**Example:**
```cpp
// Local button pressed - toggle pump
bool pumpState = !mqtt.getControlBool("pumpSwitch");
digitalWrite(PUMP_PIN, pumpState ? HIGH : LOW);
mqtt.updateControlField("pumpSwitch", pumpState);

// Callback when server sends control update
void onControlUpdate(const char* field, JsonVariant value) {
  if (strcmp(field, "pumpSwitch") == 0) {
    digitalWrite(PUMP_PIN, value.as<bool>() ? HIGH : LOW);
  }
}
```

### Config Functions

#### Set config value

```cpp
void setConfig(const char* field, float value);
void setConfig(const char* field, bool value);
void setConfig(const char* field, const char* value);
```

#### Get config value

```cpp
float getConfig(const char* field);
bool getConfigBool(const char* field);
const char* getConfigString(const char* field);
```

#### Send config updates

```cpp
bool updateConfig();
bool updateConfigField(const char* field, float value);
bool updateConfigField(const char* field, bool value);
bool updateConfigField(const char* field, const char* value);
```

#### Set callback

```cpp
void onConfigUpdate(ConfigCallback callback);
```

**Example:**
```cpp
// Initialize default config
mqtt.setConfig("tankHeight", 200.0);
mqtt.setConfig("tankWidth", 55.0);
mqtt.setConfig("tankShape", "Cylindrical");
mqtt.updateConfig();

// Get config value
float tankHeight = mqtt.getConfig("tankHeight");

// Callback when server updates config
void onConfigUpdate(const char* field, JsonVariant value) {
  if (strcmp(field, "force_update") == 0 && value.as<bool>()) {
    // Trigger OTA firmware update
    startOTAUpdate();
  }
}
```

### Utility Functions

```cpp
bool isConnected();              // Check MQTT connection status
const char* getToken();          // Get JWT token (for debugging)
void setDebug(bool enable);      // Enable/disable debug output
```

## Field Structure

### Telemetry Fields

| Field | Type | Description |
|-------|------|-------------|
| `waterLevel` | float | Water level in cm |
| `currInflow` | float | Current inflow rate (L/min) |
| `pumpStatus` | bool | Pump on/off status |
| `Status` | bool | Device online status |

### Control Fields

| Field | Type | Description |
|-------|------|-------------|
| `pumpSwitch` | bool | Pump control switch |
| `valvePosition` | int | Valve position (0-100%) |

### Config Fields

| Field | Type | Description |
|-------|------|-------------|
| `tankHeight` | float | Tank height (cm) |
| `tankWidth` | float | Tank width (cm) |
| `tankShape` | string | "Cylindrical" or "Rectangular" |
| `upperThreshold` | float | Upper water level threshold |
| `lowerThreshold` | float | Lower water level threshold |
| `maxInflow` | float | Maximum inflow rate |
| `UsedTotal` | float | Total water used |
| `force_update` | bool | Force firmware update flag |
| `auto_update` | bool | Auto config update enabled |

## Examples

The library includes three complete examples:

1. **BasicUsage** - Simple telemetry and control
2. **AdvancedUsage** - Single field updates, local control
3. **WithConfigFile** - Production-ready with config.h

See `examples/` folder for complete code.

## Troubleshooting

### WiFi not connecting
- Check SSID and password
- Ensure ESP32 is within WiFi range
- Try 2.4GHz network (ESP32 doesn't support 5GHz)

### MQTT connection failed
- Check server URL and MQTT broker IP
- Verify device credentials in dashboard
- Check if Mosquitto is running: `net start mosquitto`
- Try: `allow_anonymous true` in mosquitto.conf (for testing)

### No telemetry in dashboard
- Check `mqtt.run()` is called in `loop()`
- Verify device is online in dashboard
- Check Serial output for errors
- Enable debug: `mqtt.setDebug(true)`

### Control updates not received
- Ensure callbacks are set: `mqtt.onControlUpdate()`
- Check MQTT subscriptions in Serial output
- Verify device is connected to broker

## License

MIT License - Feel free to use in your projects!

## Support

For issues or questions:
- GitHub Issues: [your-repo-url]
- Email: your.email@example.com

## Credits

Built for ESP32 water tank monitoring systems.
