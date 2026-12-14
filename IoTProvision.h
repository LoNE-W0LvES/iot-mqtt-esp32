/**
 * IoTProvision: set up a device over USB serial from the website
 *
 * The website (Web Serial, Chrome/Edge) sends the device key, server and
 * WiFi in one line; the device saves them to flash (NVS namespace
 * "iot_device", the same keys IoTStorage and IoTMQTT::beginFromStorage() read)
 * and restarts. Nothing has to be hardcoded in the firmware.
 *
 * Protocol (115200 baud, one line each, ends with '\n'):
 *   device -> host  IOTPROV:HELLO {"hw_id":"esp-...","fw":"1.0.0.0","lib":"2.6.0",
 *                                  "project":"wt001","dev_id":"...","has_key":true,"has_wifi":true}
 *                   (printed by begin() and as the reply to IOTPROV:INFO)
 *   host -> device  IOTPROV:INFO
 *   host -> device  IOTPROV:SET {"dev_key":"dk_...","srv_url":"https://...","mqtt_host":"...","mqtt_port":8883,
 *                                "dev_id":"...","wifi_ssid":"...","wifi_pass":"...",
 *                                "hw_id":"esp-...","restart":true}
 *                   Every field is optional; only the ones sent are saved.
 *                   No mqtt_port with a new srv_url: https -> 8883 (TLS), http -> 1883.
 *                   hw_id is a check, not saved: the hw_id from HELLO that the
 *                   website assigned the key to. A different chip -> ERR.
 *                   A new dev_key is bound to this chip's hw_id (chipHardwareId()).
 *   device -> host  IOTPROV:OK {"saved":["dev_key",...],"hw_id":"esp-..."}
 *                   IOTPROV:ERR {"error":"..."}   (nothing saved)
 *
 * Lines that don't start with "IOTPROV:" are ignored, so normal serial logs
 * and other input keep working. The WiFi password is never printed.
 */

#ifndef IOT_PROVISION_H
#define IOT_PROVISION_H

#include <Arduino.h>
#include <functional>

#define IOT_PROVISION_VERSION "1"

#ifndef IOT_PROVISION_LINE_MAX
#define IOT_PROVISION_LINE_MAX 768
#endif

class IoTProvision {
public:
  /**
   * @param port          Serial port the website talks to (USB)
   * @param namespaceName NVS namespace (must match IoTStorage / beginFromStorage)
   */
  explicit IoTProvision(Stream& port = Serial, const char* namespaceName = "iot_device");

  /**
   * Print the HELLO line. Call in setup() after Serial.begin().
   * @param firmwareVersion Shown to the website (e.g. mqtt.getFirmwareVersion())
   * @param project         Project code (defaults to the IOT_PROJECT build flag)
   */
  void begin(const char* firmwareVersion = "", const char* project = nullptr);

  /** Read serial input and handle commands. Call often in loop(); never blocks. */
  void loop();

  /** Restart after a successful SET (default true; the host can also send "restart":false) */
  void setAutoRestart(bool enable) { _autoRestart = enable; }

  /** Called after values were saved (before any restart) */
  void onProvisioned(std::function<void()> callback) { _onProvisioned = callback; }

private:
  Stream& _port;
  char _ns[16];
  char _fw[24];
  char _project[32];
  char _line[IOT_PROVISION_LINE_MAX];
  size_t _len;
  bool _overflow;
  bool _autoRestart;
  std::function<void()> _onProvisioned;

  void handleLine(const char* line);
  void sendHello();
  void handleSet(const char* json);
  void sendError(const char* message);
};

#endif  // IOT_PROVISION_H
