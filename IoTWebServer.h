/**
 * IoTWebServer: local REST API for offline control and first-time setup
 *
 * Works with or without internet: the phone app (or a browser) talks to the
 * device directly on the LAN, or through the device's own access point.
 * Every route answers at /<route> and, once a device ID is known, also at
 * /<deviceId>/<route>.
 *
 * Auth (IoTLocalAuth): every route except GET /, /status and /pair needs the
 * device's local token in "Authorization: Bearer <token>" or
 * "X-Local-Token: <token>". Otherwise: 401 {"error":"unauthorized"}. After 5
 * wrong tokens in a minute from one client: 429 for 60 s. CORS preflight
 * (OPTIONS) needs no token.
 *
 *   GET  /                     setup page (open; gets the token from /pair)
 *   GET  /status               open: deviceId, name, firmware, lib, api (3), hasKey, claimed, apMode, online
 *   GET  /pair                 open: {"token"} while pairing is allowed, else 403
 *                              (openPairingWindow(), or setup AP with no WiFi saved)
 *   POST /claim                {"email","key":"ck_<32>"}: make the device yours without
 *                              internet. Only while pairing is allowed; see
 *                              DeviceCode/docs/local-access.md
 *   GET  /scanWifi             nearby networks (async scan; 202 while scanning)
 *   GET  /wifi    POST /wifi    POST /wifi/reset
 *   GET  /device  POST /device  POST /device/reset
 *   POST /save                 WiFi + device credentials in one go, then restart
 *   GET  /s  GET /s/<section>  POST /s/<section>   project sections (IoTHandler)
 *   GET  /timestamp POST /timestamp   (seconds or ms; sets the device clock)
 *   + the project's own routes (addRoute), also behind the token
 *
 * Requires ESPAsyncWebServer + AsyncTCP. Set-callbacks for WiFi/device and
 * the built-in /save run after the HTTP reply is sent, so a callback may
 * restart the device.
 */

#ifndef IOT_WEB_SERVER_H
#define IOT_WEB_SERVER_H

#include <Arduino.h>
#include <functional>
#include <vector>
#include "IoTMQTT.h"  // ArduinoJson + IOT_JSON_DOC
#include "IoTLocalAuth.h"

// Needs ESPAsyncWebServer (+ AsyncTCP) and ArduinoJson 7
#if __has_include(<ESPAsyncWebServer.h>) && ARDUINOJSON_VERSION_MAJOR >= 7
#define IOT_HAS_WEBSERVER 1

class AsyncWebServer;
class AsyncWebServerRequest;
class IoTStorage;

class IoTWebServer {
public:
  typedef std::function<void(JsonObject&)> GetJsonCallback;
  typedef std::function<void(JsonObject)> SetJsonCallback;
  typedef std::function<void()> ActionCallback;
  typedef std::function<void(uint64_t)> TimestampCallback;

  explicit IoTWebServer(uint16_t port = 80);
  ~IoTWebServer();

  void setStorage(IoTStorage* storage) { _storage = storage; }
  void setDeviceId(const String& deviceId) { _deviceId = deviceId; }
  const String& getDeviceId() const { return _deviceId; }
  /** Shown in the open GET /status */
  void setDeviceName(const String& name) { _deviceName = name; }
  void setFirmwareVersion(const String& version) { _firmware = version; }
  /** "online" in GET /status (e.g. connected to the server); default: WiFi connected */
  void setOnlineCheck(std::function<bool()> fn) { _isOnline = fn; }

  /** Local token + AP password. Loaded from setStorage()'s device key on first use. */
  IoTLocalAuth& localAuth();
  /** Call after the device key changed (e.g. IoTProvision::onProvisioned) */
  void reloadLocalAuth();

  /** Allow GET /pair for this long (after a physical button gesture) */
  void openPairingWindow(uint32_t ms = 120000);
  bool pairingOpen() const;

  /** True once after someone claimed the device through POST /claim (IoTHandler uses it) */
  bool takeClaim() {
    bool c = _claimed;
    _claimed = false;
    return c;
  }

  /**
   * Start the access point (AP + STA, WPA2) and the server.
   * @param password at least 8 characters; use localAuth().apPassword()
   * @param provisioning true when the device has no credentials yet
   */
  bool beginAPMode(const char* ssid, const char* password, bool provisioning = false);

  /** Start the server on the current network, with mDNS when a hostname is given */
  bool begin(const char* mdnsHostname = nullptr);

  void stop();
  bool isRunning() const { return _running; }

  void onSetTimestamp(TimestampCallback cb) { _setTimestamp = cb; }

  // Setup endpoints (the sketch registers these)
  void onGetWiFi(GetJsonCallback cb) { _getWiFi = cb; }
  void onSetWiFi(SetJsonCallback cb) { _setWiFi = cb; }
  void onResetWiFi(ActionCallback cb) { _resetWiFi = cb; }
  void onGetDevice(GetJsonCallback cb) { _getDevice = cb; }
  void onSetDevice(SetJsonCallback cb) { _setDevice = cb; }
  void onResetDevice(ActionCallback cb) { _resetDevice = cb; }

  /** GET /status reports these flags */
  void enableBuiltInStatus(bool* apModeFlag, bool* provisioningFlag);
  /** GET /scanWifi (on by default) */
  void enableWiFiScan(bool enable) { _wifiScan = enable; }
  /** POST /save stores credentials and restarts (on by default; needs setStorage) */
  void enableProvisioningSave(bool enable) { _provisioningSave = enable; }

  /**
   * Project endpoint, always behind the local token. The handler gets the
   * JSON body (POST; empty for GET), fills `out` and returns the HTTP status.
   * It runs in the web server's task: keep it short, no delay().
   * Can be called before or after begin(). A path also matches anything
   * below it ("/a" answers "/a/b"), so use distinct names ("/a-b").
   */
  typedef std::function<int(JsonObject in, JsonObject out)> RouteCallback;
  void addRoute(bool post, const String& path, RouteCallback cb);

  /**
   * Like addRoute, but the handler also answers everything below the path and
   * gets the rest of it: path "/s" answers "/s" (sub "") and "/s/settings"
   * (sub "settings"), also with the /<deviceId> prefix.
   */
  typedef std::function<int(const String& sub, JsonObject in, JsonObject out)> PathRouteCallback;
  void addPathRoute(bool post, const String& path, PathRouteCallback cb);

private:
  struct CustomRoute { bool post; String path; RouteCallback cb; PathRouteCallback pathCb; };
  String subPath(AsyncWebServerRequest* request, const String& path) const;
  std::vector<CustomRoute> _custom;
  void registerCustom(const CustomRoute& route);

  AsyncWebServer* _server;
  uint16_t _port;
  bool _running;
  String _deviceId;
  IoTStorage* _storage;

  bool _statusEnabled;
  bool* _apFlag;
  bool* _provFlag;
  bool _wifiScan;
  bool _provisioningSave;
  bool _provisioningAp;           // AP started with provisioning = true

  IoTLocalAuth _auth;
  String _deviceName, _firmware;
  std::function<bool()> _isOnline;
  volatile bool _claimed = false;
  int handleClaim(JsonObject body, JsonObject out);
  volatile uint32_t _pairUntil;   // millis() deadline, 0 = closed

  // Wrong-token tracking per client IP (web server task only)
  struct AuthFail { uint32_t ip; uint32_t firstAt; uint32_t blockedUntil; uint8_t count; };
  static constexpr int kFailSlots = 8;
  AuthFail _fails[kFailSlots];

  bool authorize(AsyncWebServerRequest* request);

  GetJsonCallback _getWiFi, _getDevice;
  SetJsonCallback _setWiFi, _setDevice;
  ActionCallback _resetWiFi, _resetDevice;
  TimestampCallback _setTimestamp;

  bool start();
  void setupRoutes();
  /** open = no token needed */
  void addGet(const String& path, std::function<void(AsyncWebServerRequest*)> handler, bool open = false);
  void addPost(const String& path, std::function<void(AsyncWebServerRequest*, JsonObject)> handler);
  void sendJson(AsyncWebServerRequest* request, int code, JsonDocument& doc);
  void sendGet(AsyncWebServerRequest* request, const GetJsonCallback& cb, const char* what);
  void sendOk(AsyncWebServerRequest* request, bool ok, const char* message = nullptr);
  static void runLater(std::function<void()> fn);
};

#else
#define IOT_HAS_WEBSERVER 0
#endif  // __has_include(<ESPAsyncWebServer.h>)

#endif  // IOT_WEB_SERVER_H
