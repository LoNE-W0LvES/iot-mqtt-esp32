# Complete Hardware Example - Water Tank Monitoring System

Full-featured water tank monitoring system with OLED display, ultrasonic sensor, relay control, and button interface for ESP32-S3.

## Hardware Components

### Required Components

1. **ESP32-S3-DevKitM-1** (Main controller)
2. **SSD1306 OLED Display** (128x64, I2C)
3. **HC-SR04 Ultrasonic Sensor** (Distance measurement)
4. **Relay Module** (5V, controls pump)
5. **6x Push Buttons** (Control interface)
6. **Water Pump** (12V/24V with relay)

### Optional Components

- Buzzer (for alerts)
- Status LEDs
- External power supply (12V/24V for pump)

## Wiring Diagram

### OLED Display (SSD1306 I2C)
```
OLED VCC  →  ESP32-S3 3.3V
OLED GND  →  ESP32-S3 GND
OLED SDA  →  ESP32-S3 GPIO8
OLED SCL  →  ESP32-S3 GPIO9
```

### Ultrasonic Sensor (HC-SR04)
```
HC-SR04 VCC   →  ESP32-S3 5V
HC-SR04 GND   →  ESP32-S3 GND
HC-SR04 TRIG  →  ESP32-S3 GPIO6
HC-SR04 ECHO  →  ESP32-S3 GPIO7
```

**⚠️ IMPORTANT:** HC-SR04 ECHO pin outputs 5V! Use a voltage divider (1kΩ + 2kΩ resistors) to step down to 3.3V for ESP32-S3 safety.

### Relay Module
```
Relay VCC  →  ESP32-S3 5V
Relay GND  →  ESP32-S3 GND
Relay IN   →  ESP32-S3 GPIO5
Relay COM  →  Pump Power+
Relay NO   →  Pump Motor+
```

### Buttons (with pull-up resistors)
```
BTN1 (Cycle Display)  →  GPIO10  →  GND
BTN2 (Pump ON)        →  GPIO46  →  GND
BTN3 (Auto/Manual)    →  GPIO3   →  GND
BTN4 (Pump OFF)       →  GPIO18  →  GND
BTN5 (WiFi Reset)     →  GPIO17  →  GND
BTN6 (Override)       →  GPIO12  →  GND
```

**Note:** Buttons use `INPUT_PULLUP`, so they connect to GND when pressed.

## Features

### 🌊 Water Level Monitoring
- Real-time ultrasonic distance measurement
- Automatic conversion to water level
- Moving average filter (5-sample window)
- Spike detection and rejection
- Dead zone handling (sensor minimum distance)

### 🎛️ Pump Control
- **Auto Mode**: Automatic pump control based on thresholds
  - Pump ON when level < lower threshold
  - Pump OFF when level > lower threshold + hysteresis
- **Manual Mode**: Button/server control
- **Hardware Override**: Physical safety switch

### 📺 OLED Display (4 Screens)
1. **Main Screen**: Water level bar graph, percentage, pump status
2. **Status Screen**: Detailed system status
3. **Config Screen**: Tank configuration values
4. **Network Screen**: WiFi and MQTT connection info

### 🔘 Button Controls
| Button | Function | Description |
|--------|----------|-------------|
| BTN1 | Cycle Display | Switch between 4 screens |
| BTN2 | Pump ON | Turn pump ON (Manual mode) |
| BTN3 | Mode Toggle | Switch Auto/Manual mode |
| BTN4 | Pump OFF | Turn pump OFF (Manual mode) |
| BTN5 | WiFi Reset | Hold 10s to reset WiFi |
| BTN6 | Override | Hardware safety override |

### 📡 MQTT Integration
- **Telemetry** (every 5s):
  - `waterLevel` - Current water level (cm)
  - `pumpStatus` - Pump state (true/false)
  - `autoMode` - Auto/Manual mode
  - `override` - Hardware override state
  - `Status` - Device online status

- **Control** (from server/app):
  - `pumpSwitch` - Remote pump control
  - `autoMode` - Remote mode switch

- **Config** (from server/app):
  - `tankHeight` - Tank height in cm
  - `tankWidth` - Tank width in cm
  - `upperThreshold` - Upper level threshold
  - `lowerThreshold` - Lower level threshold
  - `sensorFilter` - Enable/disable filtering
  - `force_update` - Trigger OTA update

### 🛡️ Safety Features
- Hardware override switch (physical cutoff)
- Sensor spike detection
- Dead zone handling
- Auto-mode hysteresis (prevents pump cycling)
- Watchdog timer support

## Installation

### PlatformIO (Recommended)

1. **Create new project** or use existing
2. **Copy files**:
   ```
   your_project/
   ├── platformio.ini       ← Copy from example
   ├── include/
   │   └── config.h         ← Copy and edit
   ├── src/
   │   └── main.cpp         ← Rename CompleteHardware.ino
   └── lib/
       └── IoTMQTT/   ← Copy library
   ```

3. **Edit config.h**:
   - WiFi credentials
   - Server URL and MQTT broker
   - Device credentials
   - Adjust pin numbers if needed

4. **Build and upload**:
   ```bash
   pio run -t upload && pio device monitor
   ```

### Arduino IDE

1. **Install libraries** (Tools → Manage Libraries):
   - PubSubClient
   - ArduinoJson (v7.x)
   - Adafruit GFX Library
   - Adafruit SSD1306

2. **Copy IoTMQTT** to `Documents/Arduino/libraries/`

3. **Open example**: File → Examples → IoTMQTT → CompleteHardware

4. **Edit config.h** with your settings

5. **Upload** to ESP32-S3

## Configuration

### Tank Settings

Adjust in `config.h`:

```cpp
#define DEFAULT_TANK_HEIGHT 100.0f      // Your tank height (cm)
#define DEFAULT_TANK_WIDTH 50.0f        // Your tank width (cm)
#define DEFAULT_UPPER_THRESHOLD 85.0f   // High level (cm)
#define DEFAULT_LOWER_THRESHOLD 20.0f   // Low level (cm)
```

### Sensor Settings

```cpp
#define SENSOR_DEAD_ZONE 20.0f          // Min sensor distance (cm)
#define SENSOR_SPIKE_THRESHOLD 20.0f    // Max change per reading (cm)
#define FILTER_WINDOW_SIZE 5            // Moving average window
```

### Timing

```cpp
#define SENSOR_READ_INTERVAL 1000       // Read sensor every 1s
#define DISPLAY_UPDATE_INTERVAL 500     // Update display every 0.5s
#define TELEMETRY_INTERVAL 5000         // Send to server every 5s
```

## Usage

### Startup Sequence

1. **Power on** ESP32-S3
2. **Splash screen** appears on OLED
3. **WiFi connection** - displays status
4. **MQTT connection** - authenticates with server
5. **Main screen** - starts monitoring

### Auto Mode (Default)

System automatically controls pump:
- Pump turns ON when water level drops below lower threshold (20 cm)
- Pump turns OFF when water level rises above lower threshold + hysteresis (25 cm)
- Prevents pump cycling with 5 cm hysteresis zone

### Manual Mode

Press **BTN3** to switch to Manual mode:
- Press **BTN2** to turn pump ON
- Press **BTN4** to turn pump OFF
- Control also available from dashboard/app

### Display Navigation

Press **BTN1** to cycle through screens:
1. Main - Water level bar and percentage
2. Status - System status details
3. Config - Tank configuration
4. Network - WiFi and MQTT info

### Hardware Override

Press **BTN6** to activate override:
- Immediately turns pump OFF
- Blocks all pump control (manual, auto, server)
- Safety feature for maintenance
- Press again to release

### WiFi Reset

Hold **BTN5** for 10 seconds:
- Clears WiFi credentials
- Restarts device
- Device will enter setup mode

## Troubleshooting

### No OLED Display

**Symptoms:** Blank screen
**Solutions:**
- Check I2C wiring (SDA, SCL)
- Verify I2C address (default: 0x3C)
- Test with I2C scanner sketch
- Check power supply (3.3V)

### Sensor Not Reading

**Symptoms:** Shows -1 or 0 cm constantly
**Solutions:**
- Check TRIG and ECHO wiring
- Verify 5V power to sensor
- Ensure voltage divider on ECHO pin
- Check for obstacles in sensor path
- Sensor needs >20cm clear distance

### Pump Not Responding

**Symptoms:** Pump doesn't turn on/off
**Solutions:**
- Check relay wiring
- Verify relay module has power (5V)
- Test relay manually (connect IN to GND)
- Check pump power supply
- Verify GPIO5 output with LED

### MQTT Not Connecting

**Symptoms:** "MQTT DISCONNECTED" on screen
**Solutions:**
- Check WiFi connection first
- Verify server URL and broker IP
- Check device credentials in config.h
- Ensure Mosquitto is running
- Try `allow_anonymous true` for testing

### Buttons Not Working

**Symptoms:** No response to button press
**Solutions:**
- Check button wiring to GND
- Verify pull-up resistors (or use INPUT_PULLUP)
- Test with multimeter (should read 0V when pressed)
- Check debounce timing
- Try different GPIO pins

## Serial Monitor Output

Expected output:

```
╔════════════════════════════════════════════════╗
║  Water Tank Monitoring - Complete Hardware   ║
╚════════════════════════════════════════════════╝

✅ Pins configured
✅ OLED initialized
✅ Buttons initialized
[IoTMQTT] Connecting to WiFi: YourWiFi
[IoTMQTT] WiFi connected! IP: 192.168.1.100
[IoTMQTT] Authenticating...
[IoTMQTT] Authentication successful!
[IoTMQTT] MQTT connected!
✅ Config initialized
✅ Setup complete!

💧 Distance: 35.2 cm, Raw: 64.8 cm, Filtered: 64.5 cm
⚡ Pump OFF (source: AUTO)
📤 Telemetry sent

📨 Control Update: pumpSwitch = ON
⚡ Pump ON (source: SERVER)
```

## Advanced Features

### Sensor Filtering

Enable/disable from dashboard or config:
```cpp
mqtt.setConfig("sensorFilter", true);  // Enable
mqtt.setConfig("sensorFilter", false); // Disable (raw values)
```

### Auto Mode Hysteresis

Prevent pump cycling by adjusting in config.h:
```cpp
#define AUTO_MODE_HYSTERESIS 5.0f  // cm
```

### OTA Updates

Triggered from dashboard:
- Server sets `force_update` config to `true`
- Device receives update command
- Implement OTA code in `onConfigUpdate()`

## Pin Summary

| Component | GPIO | Notes |
|-----------|------|-------|
| OLED SDA | 8 | I2C data |
| OLED SCL | 9 | I2C clock |
| Ultrasonic TRIG | 6 | Output pulse |
| Ultrasonic ECHO | 7 | Input (5V → 3.3V divider!) |
| Relay | 5 | Active HIGH |
| BTN1 | 10 | Display cycle |
| BTN2 | 46 | Pump ON |
| BTN3 | 3 | Mode toggle |
| BTN4 | 18 | Pump OFF |
| BTN5 | 17 | WiFi reset (10s) |
| BTN6 | 12 | Override switch |

## Dependencies

```ini
lib_deps =
    knolleary/PubSubClient@^2.8
    bblanchon/ArduinoJson@^7.4.2
    adafruit/Adafruit GFX Library@^1.11.9
    adafruit/Adafruit SSD1306@^2.5.10
```

## Next Steps

1. ✅ Wire all components according to diagram
2. ✅ Edit `config.h` with your credentials
3. ✅ Upload code to ESP32-S3
4. ✅ Test each button function
5. ✅ Calibrate sensor for your tank
6. ✅ Adjust thresholds for your needs
7. ✅ Monitor via dashboard
8. ✅ Test auto mode operation

Enjoy your complete water tank monitoring system! 🚀💧
