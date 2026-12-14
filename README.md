# IoTMQTT Library for ESP32/ESP32-S3

Device library for IoT Hub: device key login, MQTT over TLS, the project's own
sections and fields (defined on the website), a local REST API for the phone
app, firmware updates and forecasts. Works for any kind of device, not only
water tanks.

## Features

- **Project-defined data**: the website generates `iot_schema.h`; your code uses `iot.<section>.<field>`
- **Newest change wins** per field, between the device, the website and the phone app
- **Offline first**: settings are kept in flash; readings taken offline are sent later with their own times
- **Local API** (token-protected) for the phone app on the LAN or the device's own access point
- **Device key login**, MQTT over TLS, automatic reconnects
- **Firmware updates** (IoTOTA) and **use forecasts** from the server's ML scripts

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


## What's new in 3.3.0: factory reset gives the device up

- After a fresh flash or `clearAll()` (factory reset), the status message carries
  `"reset":"<id>"`. The website then removes the owner and everyone else, so the next person
  can claim the device.
- The website confirms with `"resetSeen":"<id>"` in `sys/set`, and `IoTHandler` clears the flag.
- It works without changes to your sketch if you use `IoTStorage`, `beginFromStorage()` and
  `IoTHandler`. Firmware updates and a replaced device key don't count as a reset.
- **New local token when someone loses access.** The website sends `"localRev":<n>` in `sys/set`.
  The device saves the number, switches to
  `HMAC-SHA256(deviceKey, "iothub-local-v1:<n>")` (first 16 bytes as hex) and reports `localRev`
  in its status, so the website gives the people who still have access the matching token. A
  removed person's phone then gets `401` on the same Wi-Fi. The device key and the hotspot
  password stay the same. A device that is offline switches when it next connects.
- It also needs no changes if you pass your `IoTWebServer` to `iot.begin()`. Otherwise reload your
  `IoTLocalAuth` in `iot.onLocalTokenChange`.
- **A factory reset clears everything.** `clearAll()` also erases the settings `IoTHandler`
  saved. Settings from the server that are older than the reset are refused, and the device
  reports its defaults as the newest values, so the old owner's settings don't come back.
- **Claim without internet.** `POST /claim {"email","key"}` on the local API, while pairing is
  open. The phone's key replaces the device key for the local token, and the device sends the
  email in `devices/<id>/claim` when it is online, until the website answers with `claimSeen`.
  Don't name a section `claim`. Details: `DeviceCode/docs/local-access.md`.
- `clearAll()` keeps the token number (old tokens must not work again after a reset) and now also
  `mqtt_port`.

## What's new in 3.2.0: compact MQTT format (wire v2)

Section messages are much smaller. The meaning is the same, and the website accepts both formats.

- The status message says `"proto": 2`; section messages no longer carry `_schema`.
- `devices/<id>/<section>`: `{"v":2,"t":<ms, 0 = no clock>,"d":{"<index>": value | [value, ageMs]}}`.
  The index is the field's position in its section in `iot_schema.h`. Booleans are 1/0, a choice
  is its option index, a schedule is `[en,t,days,dur,val]`, a schedule list is
  `[[name,en,t,days,dur,val],...]`. Backlog samples add `"l":1`.
- `/set` from the server can be v2 (same shape) or v1; both are read.
- Deadband: `iot.resolution("tank", "level", 0.1)` (default 0.01). A "device" number is
  rounded to it, and is sent only when the rounded value changes.
- `IOT_CHOICE` fields are now `IoTChoice`: one byte (the option index). They still compare and
  convert as text (`mode == "both"`, `mode.c_str()`, `mode = "level"`), and `index()` gives
  the number. Saved choices are dropped once when the schema hash changes; the server's
  retained `/set` brings them back.
- The local API (`/s`) is unchanged (v1 JSON).

A whole 6-field reading section: about 370 bytes in v1, 75 bytes in v2.

## What's new in 3.1.0: schedule lists

A new field type, `IOT_SCHEDULE_LIST(n)`: a list of up to `n` named schedules
(n = 1-32) that the website and the app add and remove freely, instead of a
fixed number of `IOT_SCHEDULE` fields. Existing fields and firmware are
unchanged.

```cpp
  F(schedules, IOT_SCHEDULE_LIST(16), IOT_SCHEDULE_LIST_EMPTY, IOT_BOTH, IOT_NOLIM, 16)
```

```cpp
uint64_t local = iot.localSeconds();
for (const IoTNamedSchedule& s : iot.schedule.schedules) {
  if (s.due(local)) Serial.printf("%s starts\n", s.name);
}
```

On the wire the value is an array, replaced as a whole on every change, with
one `lastModified` for the list:
`{"schedules": {"value": [{"name": "Morning fill", "en": true, "t": 390, "days": 62, "dur": 30, "val": 1}], "lastModified": 1733390000000}}`.
`name` is up to 24 bytes of UTF-8.

## What's new in 3.0.0: project-defined sections (breaking)

The fixed telemetry / control / config channels are gone. Each project on the
website defines its own **sections** (e.g. `tank`, `settings`, `schedule`),
each with typed **fields**. The website generates `iot_schema.h` for the
project; `IoTHandler` turns it into plain C++ members.

Removed: `setTelemetry`, `updateTelemetry*`, `setControl`, `getControl*`,
`updateControl*`, `onControlUpdate`, `setConfig`, `getConfig*`,
`updateConfig*`, `onConfigUpdate`, `onControlDocument`, `onConfigDocument`,
`enablePersistence`, `persistControl`, `clearPersistence`, the old
`CONFIG_FIELDS` / `CONTROL_FIELDS` / `TELEMETRY_FIELDS` X-macros, and the
local routes `/telemetry`, `/control`, `/config`. Firmware built with 2.x
does not work with 3.x projects, and the other way round.

Added: `IoTHandler` sections, `IoTSchedule`, the time zone from the server
(`sys/set`), an offline backlog, `IoTMQTT::setSchemaHash()`,
`IoTWebServer::addPathRoute()`, and `"lib"` / `"api": 3` in `GET /status`.
`onChannel()` now accepts one sub-level (`"settings/set"`), and
`IOT_MAX_CHANNELS` defaults to 12.

### iot_schema.h

```cpp
#define IOT_SCHEMA_HASH "1a2b3c4d"
#define IOT_SECTIONS(S) S(tank) S(settings) S(schedule)
#define IOT_FIELDS_tank(F) \
  F(level, IOT_NUMBER, 0, IOT_DEVICE, 0, 100) \
  F(pump_on, IOT_BOOL, false, IOT_DEVICE, IOT_NOLIM, IOT_NOLIM)
#define IOT_FIELDS_settings(F) \
  F(lower, IOT_NUMBER, 20, IOT_BOTH, 0, 99) \
  F(shape, IOT_CHOICE("Cylindrical", "Rectangular"), "Cylindrical", IOT_BOTH, IOT_NOLIM, IOT_NOLIM)
#define IOT_FIELDS_schedule(F) \
  F(mode, IOT_CHOICE("level", "schedule", "both"), "level", IOT_BOTH, IOT_NOLIM, IOT_NOLIM) \
  F(run_1, IOT_SCHEDULE, IOT_SCHEDULE_OFF, IOT_BOTH, IOT_NOLIM, IOT_NOLIM)
```

`F(key, type, default, access, min, max)`. Keys: `^[a-z][a-z0-9_]{0,23}$`.

| Type | C type | Wire value |
|---|---|---|
| `IOT_NUMBER` | `float` | number (null = unknown / NaN) |
| `IOT_BOOL` | `bool` | true / false |
| `IOT_TEXT` | `String` | string, max 64 bytes (min/max = length) |
| `IOT_CHOICE("a","b")` | `IoTChoice` (3.2.0; `String` before) | one of the options (v2: its index) |
| `IOT_TIME` | `uint16_t` | minutes since local midnight, 0-1439 |
| `IOT_DURATION` | `uint32_t` | seconds |
| `IOT_SCHEDULE` | `IoTSchedule` | `{en, t, days, dur, val}` |
| `IOT_SCHEDULE_LIST(n)` | `IoTScheduleList<n>` | `[{name, en, t, days, dur, val}, ...]`, at most n (3.1.0) |

`IoTSchedule`: `en` on/off, `t` start (minutes since local midnight), `days`
bitmask (bit 0 = Sunday), `dur` minutes (0 = until the device stops it),
`val` the value to apply (on/off = 1/0). Helpers: `due(localSec, graceMin)`,
`running(localSec)`, `secondsSinceStart(localSec)`, `lastStart(localSec)`.
The default is `IOT_SCHEDULE_OFF` or `IOT_SCHEDULE(en, t, days, dur, val)`.

`IoTScheduleList<n>` (3.1.0): `size()`, `[i]`, range-for over
`IoTNamedSchedule` (an `IoTSchedule` plus `name`), `add(name, schedule)`,
`remove(i)`, `clear()`. The default is `IOT_SCHEDULE_LIST_EMPTY`.

Access:
- `IOT_DEVICE`: only the device writes it (readings). Sent on change, at most
  every `configure(ms)` per section (default 5 s), and the whole section on
  every connect. Read-only on the website and in the app.
- `IOT_BOTH`: device, website and app. The newest `lastModified` per field
  wins. Kept in flash. Local changes are sent right away.

### Using it

```cpp
#include <IoTMQTT.h>
#include <IoTStorage.h>
#include <IoTSyncManager.h>
#include <IoTWebServer.h>
#include <IoTHandler.h>   // includes iot_schema.h (include/ or next to the sketch)

IoTMQTT mqtt("", "");
IoTStorage storage;
IoTSyncManager timeSync(storage);
IoTWebServer web;
IoTHandler iot;

void setup() {
  storage.begin();
  mqtt.beginFromStorage();                    // device key from the USB setup
  iot.begin(mqtt, storage, web, timeSync);    // restores "both" fields from flash
  iot.enableBacklog(64 * 1024, 60000);        // optional: readings while offline
  iot.onChange = [](const char* section) {    // the website or app changed something
    if (strcmp(section, "settings") == 0) { /* use iot.settings.lower ... */ }
  };
}

void loop() {
  mqtt.run();
  iot.tank.level = readLevel();               // "device" field: sent on change
  if (iot.schedule.mode == "both") { /* ... */ }
  if (iot.schedule.run_1.due(iot.localSeconds())) { /* start it, once */ }
  iot.loop();
}
```

`begin()`, `loop()`, the fields and `onChange` belong to one task, the one
that runs `mqtt.run()`. Local web requests are checked in the web server's
task and applied in `iot.loop()`.

Also: `iot.publish("tank")` sends a section now; `iot.lastModified(section,
field)`; `iot.localSeconds()` / `iot.utcOffsetMin()` / `iot.clockValid()`;
`iot.clearSaved()` erases the saved fields and time zone.

### MQTT topics (devices/&lt;id&gt;/...)

| Topic | Direction | Retained | Payload |
|---|---|---|---|
| `<section>` | device → server | no | `{field: {value, lastModified}, _lastModified, _schema}`; `"_clock": false` when the device has no valid time (the server stamps it on arrival); `"_late": true` for backlog samples |
| `<section>/set` | server → device | yes | the section's "both" fields, `{field: {value, lastModified}}` |
| `sys/set` | server → device | yes | `{"utcOffsetMin": 360, resetSeen?, localRev?, claimSeen?, owned?}` |
| `status` | device → server | yes | `{"status":"online", firmwareVersion, schema, features?, reset?, localRev?, claim?}` |
| `claim` | device → server | no | `{"id","email",reset?}` after an offline claim, on every connect until `claimSeen` |
| `ota`, `forecast` | server → device | | unchanged |

### Local API

All routes below need the local token, and also answer under `/<deviceId>/`.

| Route | Answer |
|---|---|
| `GET /s` | `{"_schema", "<section>": {field: {value, lastModified?, readOnly?}}, ..., "sys": {...}}` |
| `GET /s/<section>` | `{field: {value, lastModified?, readOnly?}}` |
| `POST /s/<section>` | body `{field: value}` or `{field: {value, lastModified}}`, "both" fields only. All or nothing: `400 {"success":false, "field", "error"}`, else `200 {"success":true}` |
| `GET /s/sys` | `{utcOffsetMin, utcOffsetKnown, epochMs, clockValid}` |
| `POST /s/sys` | `{"utcOffsetMin": -720..840}` |

## Earlier versions

The notes below describe 2.x. Their telemetry / control / config APIs were
removed in 3.0.0 (see above); the rest (TLS, device keys, local token, OTA,
forecasts, setup page) still applies.

### What's new in 2.9.0: project channels, features, project routes

For project-specific data that isn't telemetry/control/config (e.g. a
schedule list the device runs itself):

```cpp
// MQTT: subscribe to devices/<id>/schedules (retained arrives on connect)
mqtt.onChannel("schedules", [](const String& json) { /* parse */ });
mqtt.publish("schedules", doc, true);   // send it back

// Tell the server what this firmware can do: "features":["schedules"]
// in the retained "online" status message
mqtt.addFeature("schedules");

// Local REST API: your own endpoint, behind the local token
web.addRoute(false, "/schedules", [](JsonObject in, JsonObject out) {
  out["count"] = 3;
  return 200;
});
web.addRoute(true, "/schedules", [](JsonObject body, JsonObject out) {
  out["success"] = true;
  return 200;
});
```

Call `onChannel` / `addFeature` before the first connect. Up to
`IOT_MAX_CHANNELS` (4) channels. A route path also answers paths below it, so
use distinct names (`/schedules-item`, not `/schedules/item`).

### What's new in 2.8.1: WiFi-only setup page

The built-in setup page (`/`) now asks only for the WiFi network and password.
The old device ID, hardware ID and dashboard email/password fields are gone:
the device key is set over USB from the website. The page posts
`{ssid, password}` to `POST /wifi` (your `onSetWiFi` handler) and falls back to
`POST /save` when no handler is registered. `/save` itself is unchanged.

### What's new in 2.8.0: local API login and per-device AP password

- **IoTLocalAuth** works out two per-device secrets from the device key. The
  IoT Hub server computes the same values, so nothing new is sent:
  - `localToken`: lowercase hex of the first 16 bytes of
    HMAC-SHA256(deviceKey, "iothub-local-v1") (32 characters)
  - `apPassword`: 12 characters, `ALPHABET[h[i] & 31]` with
    h = HMAC-SHA256(deviceKey, "iothub-ap-v1") and
    ALPHABET = `abcdefghijkmnpqrstuvwxyz23456789`
  - Test vector: key `dk_abcdefghijklmnopqrstuvwxyz012345` gives token
    `5266d9ec9a4fcedcadf3512eab6cb16e` and AP password `7svzgxk33ftr`.
  - Without a key, a random token and AP password are made once and kept in
    flash until a key arrives.
- **IoTWebServer needs the token** on every route except `GET /` (setup
  page), `GET /status` and `GET /pair`:
  - Send `Authorization: Bearer <token>` or `X-Local-Token: <token>`.
  - A missing or wrong token gets 401 `{"error":"unauthorized"}`.
  - 5 wrong tokens in a minute from one client gets 429 for 60 s.
  - Tokens are compared in constant time. CORS preflight (OPTIONS) stays open.
- **`GET /status`** is open but reduced to `deviceId, name, firmware, hasKey,
  apMode, online`. Set these with `setDeviceName()`, `setFirmwareVersion()` and
  `setOnlineCheck()`.
- **`GET /pair`** returns `{"token": ...}` only while pairing is allowed, otherwise 403:
  - for a while after `openPairingWindow(ms)` (call it on a physical button
    gesture), or
  - while the device runs its own setup AP with no WiFi saved.
  - The built-in setup page uses it.
- **`beginAPMode()`** refuses passwords shorter than 8 characters. Use
  `web.localAuth().apPassword()`.
- Call `web.reloadLocalAuth()` after the device key changes (for example from
  `IoTProvision::onProvisioned`).

```cpp
web.setStorage(&storage);
web.beginAPMode("watertank-1a2b3c", web.localAuth().apPassword().c_str(), true);
// on the setup button: web.openPairingWindow(120000);
```

### What's new in 2.7.0: everything over TLS

- **https://** server URLs go over TLS: login, firmware checks and downloads
  (IoTOTA). The server certificate is checked against the root certificates
  in `IoTCerts.h` (Let's Encrypt ISRG Root X1 + X2).
- **MQTT over TLS** on port 8883 (`IoTMQTT::MQTT_TLS_PORT`). Using that port
  turns TLS on; the broker must be given by **host name** (the name on the
  certificate), not an IP address.
- `beginFromStorage()`: an `https://` server from USB setup means MQTT on 8883
  unless flash has `mqtt_port`. `IoTProvision` accepts `"mqtt_port"` in `SET`.
- `setCACert(pem)`: trust other root certificates (your own server or CA).
- `httpBegin(http, url)`: start your own HTTP requests on the right client
  (TLS for https). `mqttUsesTls()` tells which MQTT transport is in use.
- MQTT login is unchanged (username = deviceId, password = login token). The
  IoT Hub server gives the broker that token at every device login, and each
  device may only use its own `devices/<deviceId>/...` topics.

```cpp
IoTMQTT mqtt("https://iot-hub.mooo.com", "iot-hub.mooo.com", 8883);  // all encrypted
```

Plain `http://` and port 1883 still work for a broker on your own network.

### What's new in 2.6.0

USB setup from the website (`IoTProvision`). The website sends the device key,
server and WiFi over USB serial; the device saves them to flash and restarts,
so nothing is hardcoded. The full line format is in `IoTProvision.h`.

```cpp
#include <IoTProvision.h>
IoTProvision provision(Serial);

void setup() {
  Serial.begin(115200);
  provision.begin(mqtt.getFirmwareVersion());  // prints IOTPROV:HELLO {"hw_id":...}
}
void loop() {
  provision.loop();                            // handles IOTPROV:INFO / IOTPROV:SET
}
```

### What's new in 2.5.0

Per-device key login. The website's starter firmware saves a device key and
the server address in flash, so project firmware needs no hardcoded email,
password or server:

```cpp
IoTMQTT mqtt(SERVER_URL, MQTT_BROKER);   // fallback if flash has no server

void setup() {
  if (!mqtt.beginFromStorage()) {        // dev_key, hw_id, dev_id, srv_url, mqtt_host
    mqtt.begin(DEVICE_ID, HARDWARE_ID, USER_EMAIL, USER_PASSWORD);  // old login
  }
}
```

- `beginFromStorage()` logs in with `POST /api/device-auth/key` and takes the
  device ID from the server's reply. `beginWithKey(key, hardwareId)` does the
  same without flash. `chipHardwareId()` gives the ID the starter uses
  (`esp-%04X%08X` of the eFuse MAC).
- Flash keys (namespace `iot_device`): `dev_key`, `dev_id`, `hw_id`, `srv_url`,
  `mqtt_host`. IoTStorage reads them (`hasDeviceKey()`, `loadDeviceKey()`,
  `loadServerUrl()`, `loadMqttHost()`) and never writes or erases `dev_key`.
  When a key exists, `clearAll()` keeps these five, `mqtt_port` and `local_rev`, and
  `save/clearDeviceCredentials()` leave `dev_id`/`hw_id` alone (a different
  `hw_id` makes the server refuse the key with HTTP 409).
- `setServer(server, broker, port)` changes the server after construction.

### What's new in 2.4.0

**The full device framework is part of the library again** (rebuilt after the
original was lost), so the water-tank firmware builds against this one copy:

| Class | What it does |
|---|---|
| `IoTHandler` | Fields from X-macros in your `config.h` (`CONFIG_FIELDS`, `CONTROL_FIELDS`, `TELEMETRY_FIELDS`) as plain structs: `iot.config().lowerThreshold`, `iot.control().pumpSwitch = true`. Per-field timestamps from server / device / local app (newest wins), flash persistence written only on change, telemetry on an interval, offline changes sent on reconnect. Header-only, needs ArduinoJson 7. |
| `IoTStorage` | NVS: WiFi + device credentials, named values |
| `IoTSyncManager` | Clock: NTP, or a time set by the local app; server online/offline |
| `WiFiManager` | Non-blocking WiFi + MQTT connection state and events |
| `IoTWebServer` | Local REST API + setup page + access point (needs ESPAsyncWebServer) |
| `IoTOTA` | Installs firmware released on the website (see below) |

**Firmware updates from the website.** Compile on Project → Firmware → Source & build,
release a version, and devices install it:

```cpp
#include <IoTOTA.h>
IoTOTA ota(mqtt);
setup(): ota.begin();   // version = FIRMWARE_VERSION, set by the website build
         ota.onBeforeUpdate([](const String& v) { return !pumpOn; });  // optional veto
loop():  ota.loop();     // checks after connecting, every 6 h, and when the server pings
```

The running version is reported in the retained status message (`firmwareVersion`),
so the dashboard shows what each device runs.

### What's new in 2.3.0

**Values survive power cuts (flash persistence).** Config values (e.g. your hard
`lowerThreshold` / `upperThreshold`) and chosen control fields (e.g. `pumpSwitch`,
the last pump state) are kept in flash, so after load shedding the device comes back
with its thresholds and pump state even with no internet.

```cpp
iot.begin(DEVICE_ID, HARDWARE_ID, USERNAME, PASSWORD);
iot.onConfigUpdate(onConfig);      // register handlers first:
iot.onControlUpdate(onControl);    // restored values are delivered to them
iot.persistControl("pumpSwitch");  // also keep this control field in flash
iot.enablePersistence();           // restore now, save on every change
iot.connectWiFi(WIFI_SSID, WIFI_PASSWORD);
```

- Flash is written only when a value actually changes (re-sending the same value
  writes nothing), so wear is not an issue.
- Restored values keep their timestamps: a stale retained message from the server
  cannot overwrite them, but a newer change made on the dashboard still does.
- Forecasts stay in RAM only.
- `getConfig(field, defaultValue)` and `hasConfig(field)` are new.
- `clearPersistence()` erases what was saved.
- ESP32 only for now (Preferences/NVS). On other boards `enablePersistence()` returns false.

### What's new in 2.2.0

**Forecasts from the server's ML scripts.** The device subscribes to
`devices/<deviceId>/forecast`. An inference script on the server sends predicted
use for each slot of the next 24 hours (e.g. 144 slots of 10 minutes) every hour.

- Kept in RAM only (about 1.2 KB, no flash writes); each new forecast replaces the old one.
- Retained on the broker, so after a reboot the latest forecast arrives again on connect.
- While offline the device keeps using the last forecast until it runs out, then
  `hasForecast()` returns false and your normal logic takes over.

```cpp
iot.onForecastUpdate([]() { Serial.println("new forecast"); });

if (iot.hasForecast()) {
  float nextHour = iot.forecastUseNext(60);          // predicted use in the next hour
}

// Water tanks: raise the lower threshold before a predicted rush
float activeLower = iot.forecastLowerThreshold(lowerThreshold, middleThreshold);
if (!pumpOn && level <= activeLower) {
  pumpOn = true;   // the upper threshold still stops it
}
```

`forecastLowerThreshold(lower, max, horizonMinutes = 180, margin = 2)` returns your
hard `lower` threshold, raised before a predicted rush: the lowest level from which the
tank can start filling one slot from now and still stay above `lower + margin` for the
next `horizonMinutes`, using the forecast's pump refill rate. It never goes above `max`
(your middle threshold). With no forecast, or no rush coming, it returns `lower`
unchanged. `shouldStartPumpEarly(level, lower, middle)` is the same check as a yes/no.
See `examples/ForecastPump`.

The MQTT buffer default grew to 4096 bytes for forecasts (`IOT_MQTT_BUFFER_SIZE`).

### What's new in 2.1.0

- **Fixed:** library did not compile (constructor was misnamed `WaterTankMQTT`).
- **Fixed:** `setConfig("x", 200.0)` and `setTelemetry("x", 1)` were ambiguous. `double` and `int` overloads added.
- **Fixed:** server control/config messages over 256 bytes were silently dropped. MQTT buffer is now 2048 bytes (`IOT_MQTT_BUFFER_SIZE`).
- **Fixed:** device reacted to its own control messages (echo), which could loop forever when a callback re-published.
- **Fixed:** publishing from inside a callback corrupted the message being read (ArduinoJson v6).
- **Fixed:** timestamps were `millis()` (time since boot). They are now real Unix milliseconds from NTP, and omitted until NTP syncs.
- **Fixed:** an expired or rejected token is now refreshed automatically by logging in again.
- **Fixed:** crash when more than `MAX_FIELDS` fields were used.
- **New:** `getTimestamp()`, `isTimeSynced()`, `reauthenticate()`.
- Control updates are only delivered when newer than the local value (by `lastModified`). Config updates are only delivered when the value changed.

Send `pumpStatus` and `Status` as numbers (`0`/`1`), not booleans. The backend expects numbers.


## Dependencies

**Arduino IDE:** use the Library Manager
- **PubSubClient** by Nick O'Leary (v2.8+)
- **ArduinoJson** by Benoit Blanchon (v7.x; IoTHandler needs 7)
- **ESPAsyncWebServer** + **AsyncTCP** (ESP32Async) for the local API

**PlatformIO:** add to `platformio.ini`
```ini
lib_deps =
    knolleary/PubSubClient@^2.8
    bblanchon/ArduinoJson@^7.4.2
    ESP32Async/ESPAsyncWebServer@^3.6.0
    ESP32Async/AsyncTCP@^3.3.2
build_flags =
    -DIOT_MQTT_BUFFER_SIZE=8192   ; room for a full section
    -DIOT_WS_MAX_BODY=8192
```

## Limits

- 8 sections per project; 32 fields per section, 96 per project.
- 24 schedule fields per project; a schedule list holds up to 32 schedules
  (names up to 24 bytes).
- Text: 64 bytes. Choices: up to 16 options of 24 bytes each.
- One MQTT channel per section that has "both" fields, plus `sys/set`. These
  must fit in `IOT_MAX_CHANNELS` (12).

## Examples

- **Sections**: a minimal device with its own `iot_schema.h` (readings, a
  setting, a schedule).

## Troubleshooting

### "iot_schema.h not found"
Download it from the project page on the website and put it in `include/`
(PlatformIO) or next to the `.ino` (Arduino IDE).

### The website says the firmware is outdated
The project's fields changed after this firmware was built (`IOT_SCHEMA_HASH`
differs). Download the new `iot_schema.h` and rebuild.

### A value from the website doesn't arrive
- Enable `mqtt.setDebug(true)` and look for `[IoT] <section>.<field> refused: ...`
  (out of range, not one of the choices, ...).
- Only "both" fields are taken from the server and the app.

### WiFi not connecting
- Check SSID and password; ESP32 needs a 2.4 GHz network.

## License

MIT License - Feel free to use in your projects!

