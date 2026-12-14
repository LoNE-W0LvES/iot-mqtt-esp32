/**
 * Sections: a heater relay with a temperature reading, settings, two
 * timers and a list of extra timers, all defined by the project on the website (iot_schema.h next to
 * this sketch).
 *
 * Set up the device once over USB from the website ("Set up a device"): that
 * stores the device key, server and broker in flash. WiFi is set here.
 */

#include <IoTMQTT.h>
#include <IoTStorage.h>
#include <IoTSyncManager.h>
#include <IoTWebServer.h>
#include <IoTHandler.h>  // + iot_schema.h

const char* WIFI_SSID = "YourWiFi";
const char* WIFI_PASS = "YourPassword";
const int RELAY_PIN = 5;
const int SENSOR_PIN = 4;  // analog temperature sensor (example)

IoTMQTT mqtt("", "");
IoTStorage storage;
IoTSyncManager timeSync(storage);
IoTWebServer web;
IoTHandler iot;

uint64_t lastTimerStart = 0;  // local start time of the timer run already done

void setup() {
  Serial.begin(115200);
  pinMode(RELAY_PIN, OUTPUT);
  storage.begin();
  timeSync.begin();

  if (!mqtt.beginFromStorage()) Serial.println("No device key: set the device up from the website");
  iot.begin(mqtt, storage, web, timeSync);
  iot.enableBacklog(32 * 1024, 60000);  // keep a reading a minute while offline

  iot.onChange = [](const char* section) {
    Serial.printf("%s changed: target %.1f, mode %s\n", section, iot.settings.target,
                  iot.settings.mode.c_str());
  };

  mqtt.connectWiFi(WIFI_SSID, WIFI_PASS);
  web.begin("heater");
}

void loop() {
  mqtt.run();

  // Reading ("device" field): sent when it changes, at most every 5 s
  iot.readings.temperature = roundf(analogRead(SENSOR_PIN) * 0.1f) / 10.0f;

  // Decide the relay
  bool on = false;
  if (iot.settings.mode == "on") on = true;
  else if (iot.settings.mode == "auto") on = iot.readings.temperature < iot.settings.target;

  // Timers: on during their run window (needs the clock and time zone)
  uint64_t local = iot.localSeconds();
  for (const IoTSchedule* t : {&iot.timer.morning, &iot.timer.evening}) {
    if (t->running(local) && t->val > 0.5f) on = true;
    if (t->due(local) && t->lastStart(local) != lastTimerStart) {
      lastTimerStart = t->lastStart(local);
      Serial.println("Timer started");
    }
  }
  // A list the website and app add to and remove from (named schedules)
  for (const IoTNamedSchedule& t : iot.timer.extra) {
    if (t.running(local) && t.val > 0.5f) on = true;
  }

  digitalWrite(RELAY_PIN, on);
  iot.readings.relay_on = on;
  iot.loop();
}
