# WithConfigFile Example - Modular Code Organization

Professional example showing how to organize IoT code with separate files for different components.

## Overview

This example demonstrates **best practices** for organizing ESP32/ESP32-S3 IoT projects with:
- Clean separation of concerns
- Modular code structure
- Easy maintenance and testing
- Professional project organization

Perfect for **real-world production applications** where code needs to be maintainable and scalable.

## Features

### Hardware Integration
- 🌊 **Ultrasonic Sensor** - JSN-SR04T or HC-SR04 for water level measurement
- 📺 **OLED Display** - SSD1306 (128x64) with 3 screens
- 🔘 **6 Buttons** - Full manual control interface
- 🔌 **Relay Control** - Pump/actuator control
- 💡 **Status LED** - Visual feedback

### Software Features
- 🎛️ **Auto/Manual Modes** - Automatic pump control with hysteresis
- 📡 **MQTT Integration** - Full bi-directional communication
- 🔒 **Hardware Override** - Physical safety switch
- 🔄 **WiFi Reset** - Long press button to reset WiFi
- 📊 **Real-time Telemetry** - Live data to dashboard
- ⚙️ **Remote Configuration** - Update settings from dashboard

## File Structure

```
WithConfigFile/
├── main.cpp                # Main application logic
├── config.h                # All configuration settings
├── platformio.ini          # PlatformIO configuration
│
├── button_handler.h        # Button interface
├── button_handler.cpp      # Button implementation
│
├── sensor_manager.h        # Sensor interface
├── sensor_manager.cpp      # Sensor implementation
│
├── display_manager.h       # Display interface
├── display_manager.cpp     # Display implementation
│
├── calculate_level.h       # Level calculation interface
├── calculate_level.cpp     # Level calculation implementation
│
└── README.md              # This file
```

## Benefits of This Structure

### 1. **Separation of Concerns**
Each component has its own files:
- Easy to find and modify specific functionality
- Clear boundaries between different parts
- Easier testing of individual components

### 2. **Maintainability**
- Changes to button handling don't affect sensor code
- Display updates are isolated from MQTT logic
- Configuration is centralized in one file

### 3. **Reusability**
- Copy sensor_manager.* to other projects
- Share button_handler.* across different devices
- Reuse display_manager.* for similar displays

### 4. **Team Collaboration**
- Different team members can work on different files
- Reduced merge conflicts
- Clear code ownership

### 5. **Scalability**
- Easy to add new sensors (create new_sensor.h/cpp)
- Simple to add new display screens
- Straightforward to extend functionality

## Hardware Wiring

### OLED Display (SSD1306 I2C)
```
OLED VCC  →  ESP32 3.3V
OLED GND  →  ESP32 GND
OLED SDA  →  ESP32 GPIO8
OLED SCL  →  ESP32 GPIO9
```

### Ultrasonic Sensor (JSN-SR04T)
```
Sensor VCC   →  ESP32 5V
Sensor GND   →  ESP32 GND
Sensor TRIG  →  ESP32 GPIO6
Sensor ECHO  →  ESP32 GPIO7
```

**⚠️ IMPORTANT:** JSN-SR04T is recommended over HC-SR04 because:
- Waterproof design
- More stable readings
- No voltage divider needed (3.3V safe)

If using HC-SR04, add voltage divider (1kΩ + 2kΩ) on ECHO pin!

### Relay Module
```
Relay VCC  →  ESP32 5V
Relay GND  →  ESP32 GND
Relay IN   →  ESP32 GPIO25
Relay COM  →  Pump Power+
Relay NO   →  Pump Motor+
```

### Buttons (with internal pull-ups)
```
BTN1 (Display)    →  GPIO10  →  GND
BTN2 (Pump ON)    →  GPIO46  →  GND
BTN3 (Mode)       →  GPIO3   →  GND
BTN4 (Pump OFF)   →  GPIO18  →  GND
BTN5 (WiFi Reset) →  GPIO17  →  GND
BTN6 (Override)   →  GPIO12  →  GND
```

## Installation

### Step 1: Copy IoTMQTT Library

```bash
# Copy library to your project
cp -r arduino_library/IoTMQTT your_project/lib/
```

Or for PlatformIO, add to `lib_deps`:
```ini
lib_deps =
    ; ... other dependencies
```

### Step 2: Copy Example Files

```bash
# Copy all files from this example
cp -r arduino_library/IoTMQTT/examples/WithConfigFile/* your_project/
```

### Step 3: Configure Settings

Edit `config.h` with your settings:

```cpp
// WiFi
#define WIFI_SSID       "YourWiFiName"
#define WIFI_PASSWORD   "YourPassword"

// Server
#define SERVER_URL      "http://103.136.236.16"
#define MQTT_BROKER     "103.136.236.16"

// Device (from dashboard)
#define DEVICE_ID       "your-device-id"
#define HARDWARE_ID     "ESP32-UNIQUE-ID"

// User
#define USER_EMAIL      "your@email.com"
#define USER_PASSWORD   "YourPassword"
```

### Step 4: Adjust Pins (if needed)

If your hardware uses different pins, edit in `config.h`:

```cpp
// Example: Change OLED pins
#define OLED_SDA_PIN    21  // Your SDA pin
#define OLED_SCL_PIN    22  // Your SCL pin

// Example: Change button pins
#define BTN1_PIN        14  // Your button pin
```

### Step 5: Build and Upload

```bash
# Build
pio run

# Upload
pio run -t upload

# Monitor
pio device monitor

# All in one
pio run -t upload && pio device monitor
```

## Configuration Reference

### Tank Settings

```cpp
#define DEFAULT_TANK_HEIGHT     200.0   // cm
#define DEFAULT_TANK_WIDTH      55.0    // cm
#define DEFAULT_TANK_SHAPE      "Cylindrical"
```

### Sensor Settings

```cpp
#define SENSOR_DEAD_ZONE        20.0f   // Minimum distance (cm)
#define SENSOR_SPIKE_THRESHOLD  20.0f   // Max change per reading
#define FILTER_WINDOW_SIZE      5       // Moving average samples
```

### Timing

```cpp
#define SENSOR_READ_INTERVAL    1000    // Read sensor every 1s
#define DISPLAY_UPDATE_INTERVAL 500     // Update display every 0.5s
#define TELEMETRY_INTERVAL      5000    // Send to server every 5s
```

### Feature Flags

Enable/disable features:

```cpp
#define ENABLE_DEBUG        true    // Serial debug output
#define ENABLE_OLED         true    // OLED display
#define ENABLE_BUTTONS      true    // Button controls
#define ENABLE_AUTO_MODE    true    // Automatic pump control
#define ENABLE_MQTT         true    // MQTT communication
```

## Usage

### Startup Sequence

1. **Power on** → Serial output starts
2. **Hardware Init** → Pins, sensors, display configured
3. **WiFi Connect** → Shows status on OLED
4. **MQTT Connect** → Authenticates with server
5. **Main Loop** → Starts monitoring

### Button Controls

| Button | Short Press | Long Press (10s) |
|--------|-------------|------------------|
| BTN1   | Cycle display screens | - |
| BTN2   | Pump ON (manual mode) | - |
| BTN3   | Toggle Auto/Manual | - |
| BTN4   | Pump OFF (manual mode) | - |
| BTN5   | - | Reset WiFi credentials |
| BTN6   | Hardware Override toggle | - |

### Display Screens

**Screen 1: Status**
- Water level bar graph
- Water level percentage
- Pump status (ON/OFF)
- Mode (AUTO/MANUAL)
- WiFi signal strength

**Screen 2: Network**
- WiFi SSID
- IP address
- Signal strength (RSSI)
- Uptime
- MQTT connection status

**Screen 3: Settings**
- Tank height
- Tank width
- Tank shape
- Upper threshold
- Lower threshold

Press **BTN1** to cycle through screens.

### Auto Mode

System automatically controls pump based on water level:

1. **Pump turns ON** when level < lower threshold (20 cm)
2. **Pump turns OFF** when level > lower threshold + hysteresis (25 cm)
3. **Hysteresis zone** (20-25 cm) prevents pump cycling

### Manual Mode

Press **BTN3** to switch to Manual mode:
- Press **BTN2** to turn pump ON
- Press **BTN4** to turn pump OFF
- Also controllable from dashboard/app

### Hardware Override

Press **BTN6** to activate safety override:
- Immediately turns pump OFF
- Blocks ALL pump control (manual, auto, server)
- Safety feature for maintenance
- Press again to release

## Code Organization Patterns

### Adding a New Sensor

1. Create files:
   ```
   new_sensor.h
   new_sensor.cpp
   ```

2. Define interface in `.h`:
   ```cpp
   class NewSensor {
   public:
       void begin();
       float readValue();
   };
   ```

3. Implement in `.cpp`:
   ```cpp
   #include "new_sensor.h"

   void NewSensor::begin() {
       // Initialize sensor
   }

   float NewSensor::readValue() {
       // Read and return value
   }
   ```

4. Use in `main.cpp`:
   ```cpp
   #include "new_sensor.h"

   NewSensor mySensor;

   void setup() {
       mySensor.begin();
   }

   void loop() {
       float value = mySensor.readValue();
   }
   ```

### Adding a New Display Screen

1. Add enum in `display_manager.h`:
   ```cpp
   enum DisplayScreen {
       SCREEN_STATUS,
       SCREEN_NETWORK,
       SCREEN_SETTINGS,
       SCREEN_NEW,      // Your new screen
       SCREEN_COUNT
   };
   ```

2. Add draw function in `display_manager.cpp`:
   ```cpp
   void DisplayManager::drawNewScreen() {
       // Draw your screen content
   }
   ```

3. Call from update():
   ```cpp
   case SCREEN_NEW:
       drawNewScreen();
       break;
   ```

## Troubleshooting

### Compile Errors

**"JSN-SR04T library not found"**
```ini
# Add to platformio.ini lib_deps
lib_deps =
    JSN-SR04T
```

**"Undefined reference to ButtonHandler::begin()"**
- Make sure all .cpp files are in the same directory as main.cpp
- PlatformIO automatically compiles all .cpp files

**"Multiple definition errors"**
- Check for duplicate global variables
- Use `extern` in .h files, define once in .cpp

### Runtime Issues

**Display shows "WiFi FAILED"**
- Check SSID/password in config.h
- ESP32-S3 only supports 2.4GHz WiFi
- Verify WiFi network is available

**Sensor shows -1 or 0**
- Check wiring (TRIG/ECHO pins)
- Verify sensor has power (5V)
- Ensure clear path (>20cm to obstacle)
- Try different GPIO pins if issue persists

**Buttons not responding**
- Verify INPUT_PULLUP is used
- Check button wiring to GND
- Increase DEBOUNCE_DELAY in config.h
- Test with multimeter (should read 0V when pressed)

**MQTT not connecting**
- Check server URL and broker IP
- Verify device credentials
- Ensure Mosquitto is running
- Try `allow_anonymous true` for testing

## Dependencies

```ini
lib_deps =
    knolleary/PubSubClient@^2.8
    bblanchon/ArduinoJson@^7.4.2
    adafruit/Adafruit GFX Library@^1.11.9
    adafruit/Adafruit SSD1306@^2.5.10
    JSN-SR04T
```

## Performance Notes

- **Memory Usage:** ~40KB RAM (due to OLED buffer)
- **Update Rate:** 2 Hz (500ms display update)
- **Sensor Rate:** 1 Hz (1000ms sensor read)
- **Telemetry Rate:** 0.2 Hz (5000ms MQTT send)

## Advanced Customization

### Change Tank Shape Calculation

Edit `calculate_level.cpp`:

```cpp
float LevelCalculator::calculateVolume(float level) const {
    if (tankShape == "Cylindrical") {
        // Your custom cylindrical formula
    } else if (tankShape == "MyCustomShape") {
        // Add your own shape calculation
    }
}
```

### Add Custom Control Logic

Edit `main.cpp` → `handleAutoMode()`:

```cpp
void handleAutoMode() {
    // Add your custom auto control logic
    // Example: Time-based control, weather-based, etc.
}
```

### Customize Display

Edit `display_manager.cpp`:

```cpp
void DisplayManager::drawStatusScreen(...) {
    // Customize screen layout, fonts, graphics
}
```

## Serial Monitor Output

Expected output:

```
╔════════════════════════════════════════════════╗
║   IoTMQTT - Modular Example (PlatformIO)     ║
╚════════════════════════════════════════════════╝

✅ Pins configured
✅ Buttons initialized
✅ Sensors initialized
✅ Level calculator initialized
✅ Display initialized
Connecting to WiFi...
[IoTMQTT] Connecting to WiFi: YourWiFi
[IoTMQTT] WiFi connected! IP: 192.168.1.100
✅ WiFi connected! IP: 192.168.1.100
Initializing MQTT...
[IoTMQTT] Authenticating...
[IoTMQTT] Authentication successful!
[IoTMQTT] MQTT connected!
✅ Config initialized
✅ Setup complete!

💧 Water Level: 45.2 cm (45%), Inflow: 2.3 L/min
📤 Telemetry sent
⚡ Pump ON (source: AUTO)
```

## Next Steps

1. ✅ Copy library to your project
2. ✅ Copy example files
3. ✅ Edit config.h with your credentials
4. ✅ Adjust pins if needed
5. ✅ Build and upload
6. ✅ Test each button function
7. ✅ Verify MQTT communication
8. ✅ Test auto mode operation
9. ✅ Customize for your needs

## Learn More

- **IoTMQTT Library:** [Main README](../../README.md)
- **Simple Example:** [BasicUsage](../BasicUsage/)
- **Complete Hardware:** [CompleteHardware](../CompleteHardware/)
- **PlatformIO Guide:** [PLATFORMIO_MIGRATION_GUIDE.md](../../PLATFORMIO_MIGRATION_GUIDE.md)

---

**Happy Coding! 🚀**

This modular structure makes it easy to:
- Add new features
- Fix bugs
- Test components
- Maintain code
- Scale your project
