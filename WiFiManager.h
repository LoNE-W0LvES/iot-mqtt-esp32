/**
 * WiFiManager: non-blocking WiFi + MQTT connection manager
 *
 * Call update() in loop(). Reconnects WiFi on its own, starts NTP through an
 * IoTSyncManager when WiFi comes up, hands the device credentials to IoTMQTT
 * (whose run() does the actual MQTT connect) and reports connection changes.
 */

#ifndef IOT_WIFI_MANAGER_H
#define IOT_WIFI_MANAGER_H

#include <Arduino.h>
#include <WiFi.h>
#include <functional>
#include "IoTMQTT.h"

class IoTSyncManager;

enum WiFiManagerState {
  WIFI_STATE_IDLE,
  WIFI_STATE_CONNECTING,
  WIFI_STATE_CONNECTED,
  WIFI_STATE_DISCONNECTED,
  WIFI_STATE_FAILED
};

enum MQTTManagerState {
  MQTT_STATE_IDLE,
  MQTT_STATE_AUTHENTICATING,
  MQTT_STATE_CONNECTING,
  MQTT_STATE_CONNECTED,
  MQTT_STATE_DISCONNECTED,
  MQTT_STATE_FAILED
};

#ifndef WIFI_CONNECT_TIMEOUT
#define WIFI_CONNECT_TIMEOUT 15000     // ms
#endif
#ifndef WIFI_RECONNECT_INTERVAL
#define WIFI_RECONNECT_INTERVAL 5000   // ms
#endif

class WiFiManager {
public:
  typedef std::function<void()> EventCallback;

  explicit WiFiManager(IoTMQTT& mqtt);

  /** Start connecting (non-blocking) */
  void begin(const char* ssid, const char* password);

  /** Credentials for the server login and MQTT */
  void setDeviceCredentials(const char* deviceId, const char* hardwareId,
                            const char* username, const char* password);

  /** Start NTP through this sync manager whenever WiFi connects */
  void setSyncManager(IoTSyncManager* syncManager) { _sync = syncManager; }

  /** Call every loop() */
  void update();

  bool isWiFiConnected() const { return _wifiState == WIFI_STATE_CONNECTED; }
  bool isMQTTConnected() const { return _mqttState == MQTT_STATE_CONNECTED; }
  WiFiManagerState getWiFiState() const { return _wifiState; }
  MQTTManagerState getMQTTState() const { return _mqttState; }

  String getIPAddress() const;
  int getRSSI() const;
  String getWiFiStatus() const;
  String getMQTTStatus() const;

  void reconnectWiFi();

  void onWiFiConnected(EventCallback cb) { _onWiFiConnected = cb; }
  void onWiFiDisconnected(EventCallback cb) { _onWiFiDisconnected = cb; }
  void onMQTTConnected(EventCallback cb) { _onMQTTConnected = cb; }
  void onMQTTDisconnected(EventCallback cb) { _onMQTTDisconnected = cb; }

private:
  IoTMQTT& _mqtt;
  IoTSyncManager* _sync;

  char _ssid[64];
  char _password[64];
  bool _hasCredentials;

  WiFiManagerState _wifiState;
  MQTTManagerState _mqttState;
  unsigned long _wifiConnectStart;
  unsigned long _lastWiFiAttempt;

  EventCallback _onWiFiConnected;
  EventCallback _onWiFiDisconnected;
  EventCallback _onMQTTConnected;
  EventCallback _onMQTTDisconnected;

  void updateWiFi();
  void updateMQTT();
  void startWiFiConnection();
};

#endif  // IOT_WIFI_MANAGER_H
