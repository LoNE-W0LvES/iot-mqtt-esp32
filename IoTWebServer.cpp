/**
 * IoTWebServer implementation
 */

#include "IoTWebServer.h"

#if IOT_HAS_WEBSERVER

#include <ESPAsyncWebServer.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <sys/time.h>
#include "IoTStorage.h"

#ifndef IOT_WS_MAX_BODY
#define IOT_WS_MAX_BODY 4096   // largest POST body (bytes); set with -DIOT_WS_MAX_BODY=...
#endif

static const char SETUP_PAGE[] PROGMEM = R"HTML(<!doctype html>
<html><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Device setup</title>
<style>body{font-family:system-ui,sans-serif;max-width:420px;margin:24px auto;padding:0 16px;color:#222}
h1{font-size:20px}label{display:block;margin:12px 0 4px;font-size:14px}
input,select{width:100%;padding:8px;font-size:16px;box-sizing:border-box}
button{margin-top:16px;padding:10px 16px;font-size:16px}#msg{margin-top:12px}</style></head>
<body><h1>Device setup</h1>
<label>WiFi network</label><select id="ssidList" onchange="ssid.value=this.value"><option>Scanning…</option></select>
<input id="ssid" placeholder="Network name">
<label>WiFi password</label><input id="password" type="password">
<p style="font-size:13px;color:#666">Leave the password empty to keep the saved one.</p>
<button onclick="save()">Save and restart</button><div id="msg"></div>
<script>
let T='';const H=x=>Object.assign({'X-Local-Token':T},x||{});
async function pair(){try{const r=await fetch('/pair');if(r.ok){T=(await r.json()).token;return true}}catch(e){}
msg.textContent='Pairing is closed. Use the setup gesture on the device (or the website), then reload this page.';return false}
async function scan(){try{const r=await fetch('/scanWifi',{headers:H()});if(r.status==202){setTimeout(scan,1500);return}
const d=await r.json();ssidList.innerHTML='<option value="">Choose…</option>'+(d.networks||[]).map(n=>'<option>'+n.ssid+'</option>').join('')}catch(e){}}
async function load(){try{const w=await (await fetch('/wifi',{headers:H()})).json();if(w.ssid)ssid.value=w.ssid}catch(e){}}
async function post(p,b){const r=await fetch(p,{method:'POST',headers:H({'Content-Type':'application/json'}),body:JSON.stringify(b)});return r.json()}
async function save(){const b={ssid:ssid.value.trim(),password:password.value};
if(!b.ssid){msg.textContent='Choose or type a WiFi network';return}
msg.textContent='Saving…';try{let d=await post('/wifi',b);
if(!d.success&&d.message=='Not available')d=await post('/save',b);
msg.textContent=d.success?'Saved, restarting…':(d.message||d.error||'Failed')}catch(e){msg.textContent='Saved, restarting…'}}
(async()=>{if(await pair()){scan();load()}})();
</script></body></html>)HTML";

IoTWebServer::IoTWebServer(uint16_t port)
  : _server(nullptr), _port(port), _running(false), _storage(nullptr),
    _statusEnabled(false), _apFlag(nullptr), _provFlag(nullptr),
    _wifiScan(true), _provisioningSave(true), _provisioningAp(false), _pairUntil(0) {
  memset(_fails, 0, sizeof(_fails));
}

IoTLocalAuth& IoTWebServer::localAuth() {
  if (!_auth.loaded() && _storage) _auth.load(*_storage);
  return _auth;
}

void IoTWebServer::reloadLocalAuth() {
  if (_storage) _auth.load(*_storage);
}

void IoTWebServer::openPairingWindow(uint32_t ms) {
  uint32_t until = millis() + ms;
  _pairUntil = until ? until : 1;
}

bool IoTWebServer::pairingOpen() const {
  uint32_t until = _pairUntil;
  if (until && (int32_t)(until - millis()) > 0) return true;
  // First-time setup: our own setup AP, and no WiFi saved yet
  return _provisioningAp && (WiFi.getMode() & WIFI_AP) && _storage && !_storage->hasWiFiCredentials();
}

IoTWebServer::~IoTWebServer() {
  stop();
  delete _server;
}

void IoTWebServer::enableBuiltInStatus(bool* apModeFlag, bool* provisioningFlag) {
  _statusEnabled = true;
  _apFlag = apModeFlag;
  _provFlag = provisioningFlag;
}

bool IoTWebServer::beginAPMode(const char* ssid, const char* password, bool provisioning) {
  if (!password || strlen(password) < 8) {
    Serial.println("[WebServer] AP password missing or shorter than 8 characters: AP not started");
    return false;
  }
  localAuth();  // token ready before the first request
  WiFi.mode(WIFI_AP_STA);  // keep the station side so WiFi can still connect
  _provisioningAp = provisioning;
  if (!WiFi.softAP(ssid, password)) {
    Serial.println("[WebServer] Could not start the access point");
    return false;
  }
  Serial.printf("[WebServer] Access point '%s' at %s%s\n", ssid,
                WiFi.softAPIP().toString().c_str(), provisioning ? " (setup mode)" : "");
  return _running || start();
}

bool IoTWebServer::begin(const char* mdnsHostname) {
  if (mdnsHostname && mdnsHostname[0]) {
    if (MDNS.begin(mdnsHostname)) {
      MDNS.addService("http", "tcp", _port);
      Serial.printf("[WebServer] mDNS: http://%s.local/\n", mdnsHostname);
    } else {
      Serial.println("[WebServer] mDNS failed to start");
    }
  }
  return _running || start();
}

bool IoTWebServer::start() {
  // The device ID saved during setup wins over the compiled-in one
  if (_storage) {
    String id, hw, user, pass;
    if (_storage->loadDeviceCredentials(id, hw, user, pass) && id.length()) _deviceId = id;
  }
  localAuth();
  if (!_auth.loaded()) Serial.println("[WebServer] No storage set: protected routes will refuse every request");
  if (!_server) _server = new AsyncWebServer(_port);
  setupRoutes();
  _server->begin();
  _running = true;
  Serial.printf("[WebServer] Listening on port %u (device %s)\n", _port,
                _deviceId.length() ? _deviceId.c_str() : "not set");
  return true;
}

void IoTWebServer::stop() {
  if (_server && _running) {
    _server->end();
    _running = false;
  }
}

// ----- helpers -----

void IoTWebServer::runLater(std::function<void()> fn) {
  // Let the HTTP reply go out first; the callback may block or restart
  auto* job = new std::function<void()>(fn);
  BaseType_t ok = xTaskCreate(
      [](void* arg) {
        auto* f = static_cast<std::function<void()>*>(arg);
        vTaskDelay(pdMS_TO_TICKS(300));
        (*f)();
        delete f;
        vTaskDelete(nullptr);
      },
      "iot_web_job", 6144, job, 1, nullptr);
  if (ok != pdPASS) {
    (*job)();
    delete job;
  }
}

static void addCors(AsyncWebServerResponse* response) {
  response->addHeader("Access-Control-Allow-Origin", "*");
  response->addHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  response->addHeader("Access-Control-Allow-Headers", "Content-Type, Authorization, X-Local-Token");
}

// Token check for protected routes. Sends 401/429 and returns false when refused.
bool IoTWebServer::authorize(AsyncWebServerRequest* request) {
  uint32_t ip = (uint32_t)request->client()->remoteIP();
  uint32_t now = millis();

  AuthFail* slot = nullptr;
  for (int i = 0; i < kFailSlots; i++) {
    if (_fails[i].ip == ip && _fails[i].count) { slot = &_fails[i]; break; }
  }
  if (slot && slot->blockedUntil && (int32_t)(slot->blockedUntil - now) > 0) {
    IOT_JSON_DOC(doc);
    doc["error"] = "too many attempts";
    sendJson(request, 429, doc);
    return false;
  }

  const char* token = nullptr;
  size_t len = 0;
  String value;
  if (request->hasHeader("Authorization")) {
    value = request->header("Authorization");
    if (value.startsWith("Bearer ")) {
      token = value.c_str() + 7;
      len = value.length() - 7;
    }
  } else if (request->hasHeader("X-Local-Token")) {
    value = request->header("X-Local-Token");
    token = value.c_str();
    len = value.length();
  }

  IoTLocalAuth::Result result = token ? _auth.check(token, len) : IoTLocalAuth::DENIED;
  if (result == IoTLocalAuth::OK) {
    if (slot) memset(slot, 0, sizeof(*slot));
    return true;
  }
  if (result != IoTLocalAuth::DENIED) {
    // A genuine credential that ended: not a guess, so it doesn't count below
    IOT_JSON_DOC(doc);
    doc["error"] = result == IoTLocalAuth::EXPIRED ? "expired" : "revoked";
    sendJson(request, 401, doc);
    return false;
  }

  // Count wrong tokens (not missing ones): 5 in a minute blocks the client for 60 s
  if (token) {
    if (!slot) {
      slot = &_fails[0];
      for (int i = 0; i < kFailSlots; i++) {
        if (!_fails[i].count) { slot = &_fails[i]; break; }
        if ((int32_t)(_fails[i].firstAt - slot->firstAt) < 0) slot = &_fails[i];  // reuse the oldest
      }
      memset(slot, 0, sizeof(*slot));
      slot->ip = ip;
    }
    if (!slot->count || now - slot->firstAt > 60000UL) {
      slot->firstAt = now;
      slot->count = 0;
      slot->blockedUntil = 0;
    }
    slot->count++;
    if (slot->count >= 5) {
      slot->blockedUntil = now + 60000UL;
      if (!slot->blockedUntil) slot->blockedUntil = 1;
      Serial.println("[WebServer] Too many wrong local tokens from one client: blocked for 60 s");
    }
  }

  IOT_JSON_DOC(doc);
  doc["error"] = "unauthorized";
  sendJson(request, 401, doc);
  return false;
}

void IoTWebServer::sendJson(AsyncWebServerRequest* request, int code, JsonDocument& doc) {
  String out;
  serializeJson(doc, out);
  AsyncWebServerResponse* response = request->beginResponse(code, "application/json", out);
  addCors(response);
  request->send(response);
}

void IoTWebServer::sendOk(AsyncWebServerRequest* request, bool ok, const char* message) {
  IOT_JSON_DOC(doc);
  doc["success"] = ok;
  if (message) doc["message"] = message;
  sendJson(request, ok ? 200 : 400, doc);
}

void IoTWebServer::sendGet(AsyncWebServerRequest* request, const GetJsonCallback& cb, const char* what) {
  IOT_JSON_DOC(doc);
  if (!cb) {
    doc["error"] = String(what) + " not available";
    sendJson(request, 404, doc);
    return;
  }
  JsonObject obj = doc.to<JsonObject>();
  cb(obj);
  sendJson(request, 200, doc);
}

void IoTWebServer::addGet(const String& path, std::function<void(AsyncWebServerRequest*)> handler, bool open) {
  auto guarded = [this, handler, open](AsyncWebServerRequest* request) {
    if (!open && !authorize(request)) return;
    handler(request);
  };
  _server->on(path.c_str(), HTTP_GET, guarded);
  if (_deviceId.length()) _server->on(("/" + _deviceId + path).c_str(), HTTP_GET, guarded);
}

void IoTWebServer::addPost(const String& path,
                           std::function<void(AsyncWebServerRequest*, JsonObject)> handler) {
  auto onRequest = [this, handler](AsyncWebServerRequest* request) {
    if (!authorize(request)) return;  // every POST needs the token
    const char* body = static_cast<const char*>(request->_tempObject);
    IOT_JSON_DOC(doc);
    if (body && deserializeJson(doc, body)) {
      sendOk(request, false, "Body is not valid JSON");
      return;
    }
    if (!doc.is<JsonObject>()) doc.to<JsonObject>();
    handler(request, doc.as<JsonObject>());
  };
  auto onBody = [](AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total) {
    if (total > IOT_WS_MAX_BODY) return;
    if (index == 0) {
      request->_tempObject = malloc(total + 1);  // freed by AsyncWebServerRequest
      if (request->_tempObject) static_cast<char*>(request->_tempObject)[total] = '\0';
    }
    if (request->_tempObject) memcpy(static_cast<char*>(request->_tempObject) + index, data, len);
  };
  _server->on(path.c_str(), HTTP_POST, onRequest, nullptr, onBody);
  if (_deviceId.length()) {
    _server->on(("/" + _deviceId + path).c_str(), HTTP_POST, onRequest, nullptr, onBody);
  }
}

// "Make this device mine" without internet. The server has the last word once
// the device is online. The key and email are never logged or given out again.
int IoTWebServer::handleClaim(JsonObject body, JsonObject out) {
  if (!_storage) { out["error"] = "not available"; return 404; }
  if (!pairingOpen()) { out["error"] = "pairing closed"; return 403; }

  const char* key = body["key"] | "";
  String email = body["email"] | "";
  email.trim();
  email.toLowerCase();
  bool keyOk = strncmp(key, "ck_", 3) == 0 && strlen(key) == 35;
  for (const char* c = key + 3; keyOk && *c; c++) keyOk = isalnum((unsigned char)*c) || *c == '-' || *c == '_';
  if (!keyOk) { out["error"] = "key must be ck_ and 32 letters, digits, - or _"; return 400; }
  int at = email.indexOf('@');
  bool mailOk = at > 0 && at == email.lastIndexOf('@') && at < (int)email.length() - 1 && email.length() <= 254;
  for (size_t i = 0; mailOk && i < email.length(); i++) mailOk = (unsigned char)email[i] > ' ' && email[i] != 127;
  if (!mailOk) { out["error"] = "email is not valid"; return 400; }

  String id, oldKey, oldEmail;
  if (_storage->loadClaim(id, oldKey, oldEmail)) {
    // The same phone may repeat its request or correct the email
    if (oldKey != key) { out["error"] = "already claimed"; return 409; }
    if (oldEmail == email) { out["claimId"] = id; return 200; }
  } else if (_storage->loadBool("owned", false)) {
    out["error"] = "this device has an owner";
    return 409;
  }

  id = IoTStorage::newResetId();
  if (!_storage->saveClaim(id, key, email)) { out["error"] = "could not save"; return 500; }
  _auth.load(*_storage);  // from now on only the new owner's token works
  _claimed = true;
  Serial.println("[WebServer] Device claimed over the local network");
  out["claimId"] = id;
  return 200;
}

// ----- routes -----

void IoTWebServer::setupRoutes() {
  _server->on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
    request->send(200, "text/html", SETUP_PAGE);
  });

  // CORS preflight for the phone app
  _server->onNotFound([](AsyncWebServerRequest* request) {
    if (request->method() == HTTP_OPTIONS) {
      AsyncWebServerResponse* response = request->beginResponse(204);
      addCors(response);
      request->send(response);
    } else {
      request->send(404, "application/json", "{\"error\":\"Not found\"}");
    }
  });

  // Open: identity and state only, no data values
  addGet("/status", [this](AsyncWebServerRequest* request) {
    IOT_JSON_DOC(doc);
    doc["deviceId"] = _deviceId;
    doc["name"] = _deviceName;
    doc["firmware"] = _firmware;
    doc["lib"] = IOT_MQTT_VERSION;  // IoTMQTT version
    doc["api"] = 3;                 // local API: 3 = sections (/s); missing = before 3.0.0
    doc["hasKey"] = _storage ? _storage->hasDeviceKey() : false;
    bool ap = (_statusEnabled && _apFlag) ? *_apFlag : (WiFi.getMode() & WIFI_AP) != 0;
    doc["apMode"] = ap;
    String id, key, email;
    doc["claimed"] = _storage && (_storage->loadBool("owned", false) || _storage->loadClaim(id, key, email));
    doc["online"] = _isOnline ? _isOnline() : WiFi.isConnected();
    sendJson(request, 200, doc);
  }, true);

  // Open: hands out the token only while pairing is allowed
  addGet("/pair", [this](AsyncWebServerRequest* request) {
    IOT_JSON_DOC(doc);
    if (!pairingOpen() || !_auth.loaded()) {
      doc["error"] = "pairing closed";
      sendJson(request, 403, doc);
      return;
    }
    uint32_t until = 0;
    doc["token"] = _auth.pairingToken(&until);
    if (until) doc["until"] = until;
    sendJson(request, 200, doc);
  }, true);

  addGet("/scanWifi", [this](AsyncWebServerRequest* request) {
    IOT_JSON_DOC(doc);
    if (!_wifiScan) {
      doc["error"] = "WiFi scan disabled";
      sendJson(request, 404, doc);
      return;
    }
    // Async scan: never block the web server task
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_FAILED) {
      WiFi.scanNetworks(true);
      doc["scanning"] = true;
      sendJson(request, 202, doc);
      return;
    }
    if (n == WIFI_SCAN_RUNNING) {
      doc["scanning"] = true;
      sendJson(request, 202, doc);
      return;
    }
    JsonArray list = doc["networks"].to<JsonArray>();
    for (int i = 0; i < n; i++) {
      JsonObject net = list.add<JsonObject>();
      net["ssid"] = WiFi.SSID(i);
      net["rssi"] = WiFi.RSSI(i);
      net["secure"] = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
    }
    WiFi.scanDelete();
    sendJson(request, 200, doc);
  });

  addPost("/claim", [this](AsyncWebServerRequest* request, JsonObject body) {
    IOT_JSON_DOC(doc);
    JsonObject out = doc.to<JsonObject>();
    int code = handleClaim(body, out);
    out["success"] = code == 200;
    sendJson(request, code, doc);
  });

  // ----- WiFi / device credentials -----

  addGet("/wifi", [this](AsyncWebServerRequest* request) { sendGet(request, _getWiFi, "WiFi info"); });
  addPost("/wifi", [this](AsyncWebServerRequest* request, JsonObject body) {
    if (!_setWiFi) { sendOk(request, false, "Not available"); return; }
    String json;
    serializeJson(body, json);
    sendOk(request, true, "Saved, restarting");
    SetJsonCallback cb = _setWiFi;
    runLater([cb, json]() {
      IOT_JSON_DOC(doc);
      deserializeJson(doc, json);
      cb(doc.as<JsonObject>());
    });
  });
  addPost("/wifi/reset", [this](AsyncWebServerRequest* request, JsonObject) {
    if (!_resetWiFi) { sendOk(request, false, "Not available"); return; }
    sendOk(request, true, "WiFi cleared, restarting");
    runLater(_resetWiFi);
  });

  addGet("/device", [this](AsyncWebServerRequest* request) { sendGet(request, _getDevice, "Device info"); });
  addPost("/device", [this](AsyncWebServerRequest* request, JsonObject body) {
    if (!_setDevice) { sendOk(request, false, "Not available"); return; }
    String json;
    serializeJson(body, json);
    sendOk(request, true, "Saved, restarting");
    SetJsonCallback cb = _setDevice;
    runLater([cb, json]() {
      IOT_JSON_DOC(doc);
      deserializeJson(doc, json);
      cb(doc.as<JsonObject>());
    });
  });
  addPost("/device/reset", [this](AsyncWebServerRequest* request, JsonObject) {
    if (!_resetDevice) { sendOk(request, false, "Not available"); return; }
    sendOk(request, true, "Device credentials cleared, restarting");
    runLater(_resetDevice);
  });

  // Everything at once from the setup page / app, then restart
  addPost("/save", [this](AsyncWebServerRequest* request, JsonObject body) {
    if (!_provisioningSave || !_storage) { sendOk(request, false, "Not available"); return; }

    String ssid, wifiPass, id, hw, user, pass;
    _storage->loadWiFiCredentials(ssid, wifiPass);
    _storage->loadDeviceCredentials(id, hw, user, pass);

    auto pick = [&body](const char* a, const char* b, String& keep) {
      const char* v = body[a] | (b ? (body[b] | "") : "");
      if (v && v[0]) keep = v;
    };
    pick("ssid", nullptr, ssid);
    pick("password", "wifiPassword", wifiPass);
    pick("deviceId", nullptr, id);
    pick("hardwareId", nullptr, hw);
    pick("username", "dashboardUsername", user);
    pick("dashboardPassword", "devicePassword", pass);

    if (!ssid.length()) { sendOk(request, false, "WiFi network name is required"); return; }
    _storage->saveWiFiCredentials(ssid, wifiPass);
    if (id.length() || user.length()) _storage->saveDeviceCredentials(id, hw, user, pass);

    sendOk(request, true, "Saved, restarting");
    runLater([]() { ESP.restart(); });
  });

  // ----- clock -----

  addGet("/timestamp", [](AsyncWebServerRequest* request) {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    bool synced = tv.tv_sec > 1600000000L;
    IOT_JSON_DOC(doc);
    doc["timestamp"] = synced ? (uint64_t)tv.tv_sec * 1000ULL + tv.tv_usec / 1000 : 0ULL;
    doc["synced"] = synced;
    doc["uptimeMs"] = millis();
    String out;
    serializeJson(doc, out);
    AsyncWebServerResponse* response = request->beginResponse(200, "application/json", out);
    addCors(response);
    request->send(response);
  });
  addPost("/timestamp", [this](AsyncWebServerRequest* request, JsonObject body) {
    uint64_t ts = body["timestamp"] | 0ULL;
    if (!ts) { sendOk(request, false, "Missing timestamp"); return; }
    if (ts < 10000000000ULL) ts *= 1000ULL;  // seconds -> ms
    if (_setTimestamp) _setTimestamp(ts);
    sendOk(request, true);
  });

  for (const CustomRoute& r : _custom) registerCustom(r);
}

void IoTWebServer::addRoute(bool post, const String& path, RouteCallback cb) {
  if (!cb || !path.startsWith("/")) return;
  CustomRoute r{post, path, cb, nullptr};
  _custom.push_back(r);
  if (_running && _server) registerCustom(r);  // already started: add it now
}

void IoTWebServer::addPathRoute(bool post, const String& path, PathRouteCallback cb) {
  if (!cb || !path.startsWith("/")) return;
  CustomRoute r{post, path, nullptr, cb};
  _custom.push_back(r);
  if (_running && _server) registerCustom(r);
}

// "/s/settings" or "/<deviceId>/s/settings" with path "/s" -> "settings"
String IoTWebServer::subPath(AsyncWebServerRequest* request, const String& path) const {
  String url = request->url();
  if (_deviceId.length() && url.startsWith("/" + _deviceId + "/")) url = url.substring(_deviceId.length() + 1);
  if (!url.startsWith(path)) return String();
  url = url.substring(path.length());
  while (url.startsWith("/")) url = url.substring(1);
  while (url.endsWith("/")) url = url.substring(0, url.length() - 1);
  return url;
}

void IoTWebServer::registerCustom(const CustomRoute& route) {
  if (route.pathCb) {
    PathRouteCallback cb = route.pathCb;
    String path = route.path;
    if (route.post) {
      addPost(path, [this, cb, path](AsyncWebServerRequest* request, JsonObject body) {
        IOT_JSON_DOC(out);
        JsonObject o = out.to<JsonObject>();
        int code = cb(subPath(request, path), body, o);
        sendJson(request, code, out);
      });
    } else {
      addGet(path, [this, cb, path](AsyncWebServerRequest* request) {
        IOT_JSON_DOC(in);
        IOT_JSON_DOC(out);
        JsonObject i = in.to<JsonObject>();
        JsonObject o = out.to<JsonObject>();
        int code = cb(subPath(request, path), i, o);
        sendJson(request, code, out);
      });
    }
    return;
  }
  RouteCallback cb = route.cb;
  if (route.post) {
    addPost(route.path, [this, cb](AsyncWebServerRequest* request, JsonObject body) {
      IOT_JSON_DOC(out);
      JsonObject o = out.to<JsonObject>();
      int code = cb(body, o);
      sendJson(request, code, out);
    });
  } else {
    addGet(route.path, [this, cb](AsyncWebServerRequest* request) {
      IOT_JSON_DOC(in);
      IOT_JSON_DOC(out);
      JsonObject i = in.to<JsonObject>();
      JsonObject o = out.to<JsonObject>();
      int code = cb(i, o);
      sendJson(request, code, out);
    });
  }
}

#endif  // IOT_HAS_WEBSERVER
