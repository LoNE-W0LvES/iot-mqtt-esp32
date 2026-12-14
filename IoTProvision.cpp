/**
 * IoTProvision implementation (see IoTProvision.h for the protocol)
 */

#include "IoTProvision.h"
#include "IoTMQTT.h"  // version, IOT_JSON_DOC, chipHardwareId()
#include "IoTStorage.h"  // newResetId()

#if defined(ESP32)
#include <Preferences.h>
#endif

#define PREFIX "IOTPROV:"

IoTProvision::IoTProvision(Stream& port, const char* namespaceName)
  : _port(port), _len(0), _overflow(false), _autoRestart(true), _onProvisioned(nullptr) {
  strncpy(_ns, namespaceName && namespaceName[0] ? namespaceName : "iot_device", sizeof(_ns) - 1);
  _ns[sizeof(_ns) - 1] = '\0';
  _fw[0] = _project[0] = '\0';
}

void IoTProvision::begin(const char* firmwareVersion, const char* project) {
  strncpy(_fw, firmwareVersion ? firmwareVersion : "", sizeof(_fw) - 1);
  _fw[sizeof(_fw) - 1] = '\0';
#ifdef IOT_PROJECT
  if (!project) project = IOT_PROJECT;
#endif
  strncpy(_project, project ? project : "", sizeof(_project) - 1);
  _project[sizeof(_project) - 1] = '\0';
  sendHello();
}

void IoTProvision::loop() {
  while (_port.available()) {
    char c = (char)_port.read();
    if (c == '\r') continue;
    if (c == '\n') {
      _line[_len] = '\0';
      if (!_overflow && _len > 0) handleLine(_line);
      _len = 0;
      _overflow = false;
      continue;
    }
    if (_len < sizeof(_line) - 1) _line[_len++] = c;
    else _overflow = true;  // drop over-long lines whole
  }
}

void IoTProvision::handleLine(const char* line) {
  if (strncmp(line, PREFIX, strlen(PREFIX)) != 0) return;  // not for us
  const char* cmd = line + strlen(PREFIX);

  if (strcmp(cmd, "INFO") == 0) {
    sendHello();
  } else if (strncmp(cmd, "SET ", 4) == 0) {
    handleSet(cmd + 4);
  } else {
    sendError("unknown command");
  }
}

void IoTProvision::sendHello() {
  IOT_JSON_DOC(doc);
#if defined(ESP32)
  Preferences p;
  String hw, devId;
  bool hasKey = false, hasWifi = false;
  if (p.begin(_ns, true)) {
    hw = p.getString("hw_id", "");
    devId = p.getString("dev_id", "");
    hasKey = p.getString("dev_key", "").length() > 0;
    hasWifi = p.getBool("wifi_configured", false);
    p.end();
  }
  doc["hw_id"] = hw.length() ? hw : IoTMQTT::chipHardwareId();
  doc["dev_id"] = devId;
  doc["has_key"] = hasKey;
  doc["has_wifi"] = hasWifi;
#endif
  doc["fw"] = _fw;
  doc["lib"] = IOT_MQTT_VERSION;
  doc["proto"] = IOT_PROVISION_VERSION;
  doc["project"] = _project;

  _port.print(PREFIX "HELLO ");
  serializeJson(doc, _port);
  _port.print('\n');
}

void IoTProvision::sendError(const char* message) {
  IOT_JSON_DOC(doc);
  doc["error"] = message;
  _port.print(PREFIX "ERR ");
  serializeJson(doc, _port);
  _port.print('\n');
}

void IoTProvision::handleSet(const char* json) {
#if defined(ESP32)
  IOT_JSON_DOC(in);
  if (deserializeJson(in, json)) {
    sendError("invalid JSON");
    return;
  }

  // Validate everything first, so a bad field saves nothing
  const char* key = in["dev_key"] | (const char*)nullptr;
  const char* srv = in["srv_url"] | (const char*)nullptr;
  const char* host = in["mqtt_host"] | (const char*)nullptr;
  const char* devId = in["dev_id"] | (const char*)nullptr;
  const char* ssid = in["wifi_ssid"] | (const char*)nullptr;
  const char* pass = in["wifi_pass"] | (const char*)nullptr;
  int mqttPort = in["mqtt_port"] | 0;
  bool hasPort = !in["mqtt_port"].isNull();

  // The host sends back the hw_id it read from HELLO and assigned the key to;
  // a different chip (board swapped mid-setup) is refused
  const char* expectHw = in["hw_id"] | (const char*)nullptr;
  if (expectHw && IoTMQTT::chipHardwareId() != expectHw) { sendError("hw_id does not match this device"); return; }

  if (key && (strncmp(key, "dk_", 3) != 0 || strlen(key) > 63)) { sendError("dev_key must start with dk_"); return; }
  if (srv && strncmp(srv, "http://", 7) != 0 && strncmp(srv, "https://", 8) != 0) { sendError("srv_url must start with http:// or https://"); return; }
  if (srv && strlen(srv) > 127) { sendError("srv_url too long"); return; }
  if (host && strlen(host) > 63) { sendError("mqtt_host too long"); return; }
  if (devId && strlen(devId) > 127) { sendError("dev_id too long"); return; }
  if (hasPort && (mqttPort < 1 || mqttPort > 65535)) { sendError("mqtt_port must be 1-65535"); return; }
  if (ssid && (strlen(ssid) == 0 || strlen(ssid) > 32)) { sendError("wifi_ssid must be 1-32 characters"); return; }
  if (pass && strlen(pass) > 0 && (strlen(pass) < 8 || strlen(pass) > 63)) { sendError("wifi_pass must be empty or 8-63 characters"); return; }
  if (pass && !ssid) { sendError("wifi_pass needs wifi_ssid"); return; }
  if (!key && !srv && !host && !devId && !ssid) { sendError("nothing to save"); return; }

  Preferences p;
  if (!p.begin(_ns, false)) { sendError("flash not available"); return; }

  IOT_JSON_DOC(out);
#if ARDUINOJSON_VERSION_MAJOR >= 7
  JsonArray saved = out["saved"].to<JsonArray>();
#else
  JsonArray saved = out.createNestedArray("saved");
#endif

  if (key) {
    // A new key starts a new binding: drop the old key's device id unless one
    // is sent, and bind to this chip's hardware ID
    String oldKey = p.getString("dev_key", "");
    if (oldKey != key && !devId) p.remove("dev_id");
    if (oldKey != key && p.isKey("local_rev")) p.remove("local_rev");  // counts per key
    // First key on this flash: a fresh device, reported like a factory reset.
    // Replacing a key (security) is not a reset.
    if (!oldKey.length()) p.putString("reset_id", IoTStorage::newResetId());
    p.putString("dev_key", key);
    p.putString("hw_id", IoTMQTT::chipHardwareId());
    saved.add("dev_key");
    saved.add("hw_id");
  }
  if (srv) {
    p.putString("srv_url", srv);
    saved.add("srv_url");
    if (!host) {
      // Broker = host part of the server URL
      String s(srv);
      int start = s.indexOf("://") + 3;
      int end = start;
      while (end < (int)s.length() && s[end] != ':' && s[end] != '/') end++;
      p.putString("mqtt_host", s.substring(start, end));
      saved.add("mqtt_host");
    }
  }
  if (host) { p.putString("mqtt_host", host); saved.add("mqtt_host"); }
  if (hasPort) {
    p.putInt("mqtt_port", mqttPort);
    saved.add("mqtt_port");
  } else if (srv) {
    p.remove("mqtt_port");  // new server: port follows it (https -> 8883 TLS, http -> 1883)
  }
  if (devId) { p.putString("dev_id", devId); saved.add("dev_id"); }
  if (ssid) {
    // Same keys as IoTStorage::saveWiFiCredentials()
    p.putString("wifi_ssid", ssid);
    p.putString("wifi_pass", pass ? pass : "");
    p.putBool("wifi_configured", true);
    saved.add("wifi_ssid");
    saved.add("wifi_pass");
  }
  out["hw_id"] = p.getString("hw_id", IoTMQTT::chipHardwareId());
  p.end();

  bool restart = in["restart"] | _autoRestart;
  out["restart"] = restart;

  _port.print(PREFIX "OK ");
  serializeJson(out, _port);
  _port.print('\n');
  _port.flush();

  if (_onProvisioned) _onProvisioned();
  if (restart) {
    delay(500);  // let the reply leave the USB buffer
    ESP.restart();
  }
#else
  (void)json;
  sendError("not supported on this board");
#endif
}
