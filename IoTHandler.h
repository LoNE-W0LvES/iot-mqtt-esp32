/**
 * IoTHandler: the project's sections and fields, from the website's iot_schema.h
 *
 * The project on the website defines sections (e.g. rt_data, settings,
 * schedule), each with typed fields. The website generates iot_schema.h; put
 * it next to your sketch (or in include/) and use the fields as plain members:
 *
 *   #include <IoTHandler.h>          // pulls in iot_schema.h
 *   IoTHandler iot;
 *   iot.begin(mqtt, storage, webServer, sync);   // restores "both" fields from flash
 *   iot.onChange = [](const char* section) { ... };  // server or app changed it
 *
 *   loop():
 *     iot.rt_data.water_level = level;          // a "device" field: sent to the server
 *     if (iot.schedule.mode == "both") { ... }  // a "both" field
 *     iot.loop();
 *
 * Field types (C type):
 *   IOT_NUMBER float, IOT_BOOL bool, IOT_TEXT String, IOT_CHOICE(...) IoTChoice
 *   (option index; compares and converts as text),
 *   IOT_TIME uint16_t (minutes since midnight), IOT_DURATION uint32_t (seconds),
 *   IOT_SCHEDULE IoTSchedule {en, t, days, dur, val}
 *   IOT_SCHEDULE_LIST(n) IoTScheduleList<n>: up to n IoTNamedSchedule
 *               {name, en, t, days, dur, val}; in JSON an array, replaced whole
 * Access:
 *   IOT_DEVICE  only the device writes it; sent on change, at most every
 *               publishInterval per section (default 5 s)
 *   IOT_BOTH    device, website and app; newest lastModified per field wins;
 *               kept in flash, local changes sent right away
 *
 * MQTT (devices/<id>/...), wire v2 (status says "proto": 2):
 *   <section>       device -> server, not retained: changed fields, or the whole
 *                   section after every connect.
 *                   {"v":2,"t":<ms, 0 = no clock>,"d":{"<index>": value | [value, ageMs]},"l":1?}
 *                   index = position in the section in iot_schema.h; bool 1/0,
 *                   choice = option index, schedule [en,t,days,dur,val], list
 *                   [[name,en,t,days,dur,val],...]; "device" numbers rounded to
 *                   resolution() and sent only when the rounded value changes
 *   <section>/set   server -> device, retained: the section's "both" fields,
 *                   v2 as above or v1 {field: {value, lastModified}, _lastModified}
 *   sys/set         server -> device, retained: {"utcOffsetMin": 360,
 *                   "resetSeen"?: "<id>", "localRev"?: <local token number>,
 *                   "claimSeen"?: "<id>", "owned"?: <has an owner>,
 *                   "revoked"?: {"<user>": <until>}, "localStrict"?: true}
 * Local API (behind the local token, also under /<deviceId>/):
 *   GET /s                all sections + "_schema"
 *   GET /s/<section>      one section; POST /s/<section> changes "both" fields
 *                         ({field: value} or {field: {value, lastModified}})
 *   GET /s/sys  POST /s/sys {"utcOffsetMin"}   local time zone
 *
 * Thread safety: begin(), loop(), the fields and onChange belong to one task
 * (the one that runs mqtt.run()). Web requests are checked in the web server's
 * task and applied in loop().
 *
 * Header-only on purpose: it is compiled together with your iot_schema.h.
 * Requires ArduinoJson 7.
 */

#ifndef IOT_HANDLER_H
#define IOT_HANDLER_H

#include <Arduino.h>
#include <functional>
#include <type_traits>
#include <math.h>
#include <Preferences.h>
#include "IoTMQTT.h"
#include "IoTStorage.h"
#include "IoTSyncManager.h"
#include "IoTWebServer.h"
#if defined(ESP32)
#include <esp_heap_caps.h>
#endif

#if ARDUINOJSON_VERSION_MAJOR < 7
#error "IoTHandler needs ArduinoJson 7"
#endif

// ============================================================================
// Schema vocabulary (used by the generated iot_schema.h)
// ============================================================================

#define IOT_DEVICE 0
#define IOT_BOTH 1
#define IOT_NOLIM NAN

#ifndef IOT_TEXT_MAX
#define IOT_TEXT_MAX 64   // bytes, text and choice values
#endif

/** One weekly schedule: start at t (minutes since local midnight) on the days
 *  in the bitmask (bit 0 = Sunday), for dur minutes (0 = until the device
 *  stops it). val is the value to apply (on/off = 1/0). */
struct IoTSchedule {
  bool en = false;
  uint16_t t = 0;      // 0-1439
  uint8_t days = 0;    // 0-127
  uint16_t dur = 0;    // 0-1440 minutes
  float val = 0;

  IoTSchedule() {}
  IoTSchedule(bool en_, uint16_t t_, uint8_t days_, uint16_t dur_, float val_)
    : en(en_), t(t_), days(days_), dur(dur_), val(val_) {}

  bool operator==(const IoTSchedule& o) const {
    return en == o.en && t == o.t && days == o.days && dur == o.dur &&
           (val == o.val || (isnan(val) && isnan(o.val)));
  }
  bool operator!=(const IoTSchedule& o) const { return !(*this == o); }

  /**
   * Seconds since the most recent start (today's or yesterday's), or -1 when
   * it is off or has no start in the last 24 h.
   * @param localSec local time in seconds (IoTHandler::localSeconds())
   */
  long secondsSinceStart(uint64_t localSec) const {
    if (!en || !(days & 0x7F) || !localSec) return -1;
    uint32_t day = (uint32_t)(localSec / 86400ULL);
    long sod = (long)(localSec % 86400ULL);
    for (uint32_t back = 0; back < 2; back++) {
      uint32_t d = day - back;
      uint8_t dow = (uint8_t)((d + 4) % 7);  // 1970-01-01 was a Thursday; 0 = Sunday
      if (!(days & (1 << dow))) continue;
      long since = (long)back * 86400L + sod - (long)t * 60L;
      if (since >= 0 && since < 86400L) return since;
    }
    return -1;
  }
  /** Local start time (seconds) of the most recent start, 0 if none */
  uint64_t lastStart(uint64_t localSec) const {
    long s = secondsSinceStart(localSec);
    return s < 0 ? 0 : localSec - (uint64_t)s;
  }
  /** Started less than graceMin minutes ago (run it if not done yet) */
  bool due(uint64_t localSec, uint16_t graceMin = 15) const {
    long s = secondsSinceStart(localSec);
    return s >= 0 && s < (long)graceMin * 60L;
  }
  /** Inside its run window (dur > 0) */
  bool running(uint64_t localSec) const {
    long s = secondsSinceStart(localSec);
    return dur > 0 && s >= 0 && s < (long)dur * 60L;
  }
};

#define IOT_SCHEDULE_OFF IoTSchedule()
#define IOT_SCHEDULE(en, t, days, dur, val) IoTSchedule((en), (t), (days), (dur), (val))

#ifndef IOT_SCHEDULE_NAME_MAX
#define IOT_SCHEDULE_NAME_MAX 24   // bytes (UTF-8)
#endif
#define IOT_SCHEDULE_LIST_MAX 32   // items in one IOT_SCHEDULE_LIST field

/** A schedule with a name, as kept in an IOT_SCHEDULE_LIST field */
struct IoTNamedSchedule : IoTSchedule {
  char name[IOT_SCHEDULE_NAME_MAX + 1] = "";

  IoTNamedSchedule() {}
  IoTNamedSchedule(const char* n, const IoTSchedule& s) : IoTSchedule(s) { setName(n); }

  /** Longer names are cut at a whole UTF-8 character */
  void setName(const char* n) {
    strlcpy(name, n ? n : "", sizeof(name));
    size_t len = strlen(name);
    if (n && strlen(n) > len) {
      while (len && ((uint8_t)name[len] & 0xC0) == 0x80) len--;  // don't split a character
      name[len] = 0;
    }
  }
  bool operator==(const IoTNamedSchedule& o) const {
    return IoTSchedule::operator==(o) && strcmp(name, o.name) == 0;
  }
  bool operator!=(const IoTNamedSchedule& o) const { return !(*this == o); }
};

/**
 * A list of named schedules that the website and the app add to and remove
 * from (IOT_SCHEDULE_LIST(n) field, at most n items). The whole list is one
 * value: it is replaced as a whole, and has one lastModified.
 *
 *   for (const IoTNamedSchedule& s : iot.schedule.schedules) { ... s.name, s.due(local) ... }
 *   iot.schedule.schedules.size()   [i]   add(...)   remove(i)   clear()
 */
class IoTScheduleListBase {
public:
  uint8_t size() const { return _n; }
  uint8_t capacity() const { return _cap; }
  bool empty() const { return _n == 0; }
  IoTNamedSchedule& operator[](uint8_t i) { return _items[i < _n ? i : 0]; }
  const IoTNamedSchedule& operator[](uint8_t i) const { return _items[i < _n ? i : 0]; }
  IoTNamedSchedule* begin() { return _items; }
  IoTNamedSchedule* end() { return _items + _n; }
  const IoTNamedSchedule* begin() const { return _items; }
  const IoTNamedSchedule* end() const { return _items + _n; }

  /** false when the list is full */
  bool add(const IoTNamedSchedule& s) {
    if (_n >= _cap) return false;
    _items[_n++] = s;
    return true;
  }
  bool add(const char* name, const IoTSchedule& s) { return add(IoTNamedSchedule(name, s)); }
  bool remove(uint8_t i) {
    if (i >= _n) return false;
    for (uint8_t k = i; k + 1 < _n; k++) _items[k] = _items[k + 1];
    _n--;
    return true;
  }
  void clear() { _n = 0; }

  bool operator==(const IoTScheduleListBase& o) const {
    if (_n != o._n) return false;
    for (uint8_t i = 0; i < _n; i++) if (_items[i] != o._items[i]) return false;
    return true;
  }
  bool operator!=(const IoTScheduleListBase& o) const { return !(*this == o); }
  /** Copies the items (as many as fit) */
  IoTScheduleListBase& operator=(const IoTScheduleListBase& o) {
    if (this == &o) return *this;
    _n = o._n < _cap ? o._n : _cap;
    for (uint8_t i = 0; i < _n; i++) _items[i] = o._items[i];
    return *this;
  }

protected:
  IoTScheduleListBase(IoTNamedSchedule* items, uint8_t cap) : _items(items), _cap(cap) {}
  IoTScheduleListBase(const IoTScheduleListBase&) = delete;

private:
  IoTNamedSchedule* _items;
  uint8_t _cap;
  uint8_t _n = 0;
};

struct IoTScheduleListEmpty {};  // IOT_SCHEDULE_LIST_EMPTY

template <uint8_t N>
class IoTScheduleList : public IoTScheduleListBase {
  static_assert(N >= 1 && N <= IOT_SCHEDULE_LIST_MAX, "IOT_SCHEDULE_LIST: 1 to 32 items");

public:
  IoTScheduleList() : IoTScheduleListBase(_store, N) {}
  IoTScheduleList(IoTScheduleListEmpty) : IoTScheduleListBase(_store, N) {}
  IoTScheduleList(const IoTScheduleList& o) : IoTScheduleListBase(_store, N) { IoTScheduleListBase::operator=(o); }
  IoTScheduleList& operator=(const IoTScheduleList& o) {
    IoTScheduleListBase::operator=(o);
    return *this;
  }
  IoTScheduleList& operator=(const IoTScheduleListBase& o) {
    IoTScheduleListBase::operator=(o);
    return *this;
  }

private:
  IoTNamedSchedule _store[N];
};

#define IOT_SCHEDULE_LIST_EMPTY IoTScheduleListEmpty{}

/**
 * A choice field (IOT_CHOICE("a", "b", ...)): kept as the index of the option
 * (one byte, the same index as on the wire); reads and compares as its text.
 *
 *   if (iot.schedule.mode == "both") ...      Serial.print(iot.schedule.mode.c_str());
 *   iot.schedule.mode = "level";              // ignored if not one of the options
 *   iot.schedule.mode.index()                 // 0, 1, ...
 */
class IoTChoice {
public:
  IoTChoice() {}
  IoTChoice(const char* const* options, const char* text) : _opts(options) { set(text); }

  uint8_t index() const { return _i; }
  uint8_t count() const {
    uint8_t n = 0;
    while (_opts && _opts[n]) n++;
    return n;
  }
  /** Text of option i, nullptr if there is none */
  const char* option(uint8_t i) const { return i < count() ? _opts[i] : nullptr; }
  const char* c_str() const {
    const char* t = option(_i);
    return t ? t : "";
  }
  /** Index of this text, -1 if it isn't an option */
  int find(const char* text) const {
    for (uint8_t k = 0; text && _opts && _opts[k]; k++) if (strcmp(_opts[k], text) == 0) return k;
    return -1;
  }
  bool set(const char* text) {
    int k = find(text);
    if (k < 0) return false;
    _i = (uint8_t)k;
    return true;
  }
  bool set(const String& text) { return set(text.c_str()); }
  bool setIndex(uint8_t i) {
    if (i >= count()) return false;
    _i = i;
    return true;
  }
  IoTChoice& operator=(const char* text) { set(text); return *this; }
  IoTChoice& operator=(const String& text) { set(text.c_str()); return *this; }

  operator String() const { return String(c_str()); }
  bool operator==(const char* text) const { return text && strcmp(c_str(), text) == 0; }
  bool operator!=(const char* text) const { return !(*this == text); }
  bool operator==(const String& text) const { return text == c_str(); }
  bool operator!=(const String& text) const { return !(*this == text); }
  bool operator==(const IoTChoice& o) const { return _i == o._i; }
  bool operator!=(const IoTChoice& o) const { return _i != o._i; }

private:
  const char* const* _opts = nullptr;
  uint8_t _i = 0;
};

struct IoTChoiceInit {
  const char* const* options;
  IoTChoice operator()(const char* text) const { return IoTChoice(options, text); }
};

enum IoTKind : uint8_t {
  IOT_K_NUMBER, IOT_K_BOOL, IOT_K_TEXT, IOT_K_CHOICE, IOT_K_TIME, IOT_K_DURATION, IOT_K_SCHEDULE,
  IOT_K_SCHEDULE_LIST
};

// Type token -> C type / kind / choice list (pasted onto the token, so
// IOT_CHOICE("a","b") becomes IOT_CTYPE_IOT_CHOICE("a","b"))
#define IOT_CTYPE_IOT_NUMBER float
#define IOT_CTYPE_IOT_BOOL bool
#define IOT_CTYPE_IOT_TEXT String
#define IOT_CTYPE_IOT_CHOICE(...) IoTChoice
#define IOT_CTYPE_IOT_TIME uint16_t
#define IOT_CTYPE_IOT_DURATION uint32_t
#define IOT_CTYPE_IOT_SCHEDULE IoTSchedule
#define IOT_CTYPE_IOT_SCHEDULE_LIST(n) IoTScheduleList<n>

#define IOT_KIND_IOT_NUMBER IOT_K_NUMBER
#define IOT_KIND_IOT_BOOL IOT_K_BOOL
#define IOT_KIND_IOT_TEXT IOT_K_TEXT
#define IOT_KIND_IOT_CHOICE(...) IOT_K_CHOICE
#define IOT_KIND_IOT_TIME IOT_K_TIME
#define IOT_KIND_IOT_DURATION IOT_K_DURATION
#define IOT_KIND_IOT_SCHEDULE IOT_K_SCHEDULE
#define IOT_KIND_IOT_SCHEDULE_LIST(n) IOT_K_SCHEDULE_LIST

#define IOT_OPTS_IOT_NUMBER nullptr
#define IOT_OPTS_IOT_BOOL nullptr
#define IOT_OPTS_IOT_TEXT nullptr
#define IOT_OPTS_IOT_CHOICE(...) \
  ([]() -> const char* const* { static const char* const o[] = {__VA_ARGS__, nullptr}; return o; }())
#define IOT_OPTS_IOT_TIME nullptr
#define IOT_OPTS_IOT_DURATION nullptr
#define IOT_OPTS_IOT_SCHEDULE nullptr
#define IOT_OPTS_IOT_SCHEDULE_LIST(n) nullptr

// Default value: IOT_INIT_<type>(default). A choice needs its options to turn
// the default text into an index.
#define IOT_INIT_IOT_NUMBER
#define IOT_INIT_IOT_BOOL
#define IOT_INIT_IOT_TEXT
#define IOT_INIT_IOT_CHOICE(...) IoTChoiceInit{IOT_OPTS_IOT_CHOICE(__VA_ARGS__)}
#define IOT_INIT_IOT_TIME
#define IOT_INIT_IOT_DURATION
#define IOT_INIT_IOT_SCHEDULE
#define IOT_INIT_IOT_SCHEDULE_LIST(n)

// Field address as stored in FieldDef (a list is kept as its base class)
template <class T>
static inline void* iotFieldPtr(T* p) {
  if constexpr (std::is_base_of<IoTScheduleListBase, T>::value) return static_cast<IoTScheduleListBase*>(p);
  else return p;
}

// ============================================================================
// The project's schema
// ============================================================================

#if !defined(IOT_SECTIONS) && __has_include(<iot_schema.h>)
#include <iot_schema.h>
#endif
#ifndef IOT_SECTIONS
#error "IoTHandler: iot_schema.h not found. Download it from the project page on the website and put it in include/ (or next to the sketch)."
#endif
#ifndef IOT_SCHEMA_HASH
#define IOT_SCHEMA_HASH ""
#endif

// One struct per section: IoTSection_<key> { <type> <field> = <default>; ... }
#define IOT_F_DECL(key, type, def, acc, mn, mx) IOT_CTYPE_##type key = IOT_INIT_##type(def);
#define IOT_S_DECL(s) struct IoTSection_##s { IOT_FIELDS_##s(IOT_F_DECL) };
IOT_SECTIONS(IOT_S_DECL)
#undef IOT_S_DECL
#undef IOT_F_DECL

#define IOT_F_ONE(...) +1
#define IOT_S_COUNT_FIELDS(s) IOT_FIELDS_##s(IOT_F_ONE)
#define IOT_S_ONE(s) +1
static const int IOT_FIELD_COUNT = 0 IOT_SECTIONS(IOT_S_COUNT_FIELDS);
static const int IOT_SECTION_COUNT = 0 IOT_SECTIONS(IOT_S_ONE);
#undef IOT_S_ONE
#undef IOT_S_COUNT_FIELDS
#undef IOT_F_ONE

static_assert(IOT_SECTION_COUNT > 0, "iot_schema.h has no sections");
static_assert(IOT_FIELD_COUNT > 0, "iot_schema.h has no fields");

// ============================================================================
// IoTHandler
// ============================================================================

class IoTHandler {
public:
  // ----- the project's sections, by key -----
#define IOT_S_MEMBER(s) IoTSection_##s s;
  IOT_SECTIONS(IOT_S_MEMBER)
#undef IOT_S_MEMBER

  /** Called in loop() when the server or the local app changed a section's
   *  "both" fields (after the new values are in place) */
  std::function<void(const char* section)> onChange;
  /** Called in loop() when the server or app changed the UTC offset */
  std::function<void(int16_t utcOffsetMin)> onUtcOffsetChange;
  /** The local token changed: someone lost access, or claimed the device offline */
  std::function<void()> onLocalTokenChange;

  IoTHandler() {
#define IOT_F_REG(key, type, def, acc, mn, mx) \
    addField(#key, IOT_KIND_##type, (acc), (float)(mn), (float)(mx), IOT_OPTS_##type, iotFieldPtr(&_cur.key), iotFieldPtr(&_curSh.key));
#define IOT_S_REG(s)                       \
    {                                      \
      auto& _cur = s;                      \
      auto& _curSh = _sh_##s;              \
      beginSection(#s);                    \
      IOT_FIELDS_##s(IOT_F_REG)            \
      endSection();                        \
    }
    IOT_SECTIONS(IOT_S_REG)
#undef IOT_S_REG
#undef IOT_F_REG
  }

  // ----- setup -----

#if IOT_HAS_WEBSERVER
  void begin(IoTMQTT& mqtt, IoTStorage& storage, IoTWebServer& web, IoTSyncManager& sync) {
    begin(mqtt, storage, sync);
    _web = &web;
    web.addPathRoute(false, "/s", [this](const String& sub, JsonObject, JsonObject out) {
      return webGet(sub, out);
    });
    web.addPathRoute(true, "/s", [this](const String& sub, JsonObject in, JsonObject out) {
      return webPost(sub, in, out);
    });
  }
#endif

  void begin(IoTMQTT& mqtt, IoTStorage& storage, IoTSyncManager& sync) {
    _storage = &storage;
    _mqtt = &mqtt;
    _sync = &sync;
    if (!_webLock) _webLock = xSemaphoreCreateMutex();
    _resetAt = storage.resetTime();
    loadFromFlash();
    copyAllToShadow();

    _mqtt->setSchemaHash(IOT_SCHEMA_HASH);
    _mqtt->setWireProtocol(2);  // compact section messages (see docs/protocol/wire-v2.md)
    for (int s = 0; s < IOT_SECTION_COUNT; s++) {
      if (!_sec[s].hasBoth) continue;
      String ch = String(_sec[s].key) + "/set";
      int idx = s;
      if (!_mqtt->onChannel(ch.c_str(), [this, idx](const String& json) { mergeRemote(idx, json, false); })) {
        Serial.printf("[IoT] Too many channels for section %s (raise IOT_MAX_CHANNELS)\n", _sec[s].key);
      }
    }
    _mqtt->onChannel("sys/set", [this](const String& json) { mergeSys(json); });
    updateSnapshots();
  }

  /** "device" fields: send changes at most this often per section (ms) */
  void configure(unsigned long publishIntervalMs) { _publishInterval = publishIntervalMs; }

  /**
   * Keep "device" fields while offline and send them, with their own times,
   * after reconnecting (the server files them as history). One sample of every
   * section every sampleMs, in a ring of `bytes` (PSRAM when there is some;
   * oldest dropped). Needs a valid clock to record.
   */
  bool enableBacklog(size_t bytes, unsigned long sampleMs) {
    if (_bl) return true;
#if defined(ESP32)
    _bl = (uint8_t*)heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#endif
    if (!_bl) _bl = (uint8_t*)malloc(bytes);
    if (!_bl) return false;
    _blCap = bytes;
    _blSampleMs = sampleMs;
    return true;
  }
  size_t backlogBytes() const { return _blUsed; }

  // ----- loop -----

  void loop() {
    if (!_mqtt) return;
    unsigned long nowMs = millis();

    applyWebChanges();
    bool localBoth = detectLocalChanges();
    if (_resetAt && !_resetApplied) applyReset();

    bool connected = _mqtt->isConnected();
    if (connected && !_wasConnected) {
      for (int s = 0; s < IOT_SECTION_COUNT; s++) _secRt[s].sendAll = true;
    }
    _wasConnected = connected;

#if IOT_HAS_WEBSERVER
    if (_web && _web->takeClaim()) {
      if (onLocalTokenChange) onLocalTokenChange();
      if (connected) {
        _mqtt->publishClaim();
        _mqtt->publishStatus();
      }
    }
#endif
#if IOT_HAS_WEBSERVER
    // While connected the clock is trusted: remember it, so that credentials
    // also end when the device restarts without internet
    if (_web && _storage && connected && this->nowMs() && (!_lastTimeNote || nowMs - _lastTimeNote >= 6UL * 3600000UL)) {
      _lastTimeNote = nowMs ? nowMs : 1;
      _web->localAuth().noteTime(*_storage, (uint32_t)(this->nowMs() / 1000ULL));
    }
#endif
    if (connected) {
      publishDue(nowMs);
      sendBacklog(4);
    } else if (_bl && _blSampleMs && nowMs - _blLastSample >= _blSampleMs) {
      _blLastSample = nowMs;
      recordBacklog();
    }

    // Flash: at most once a second, only when a "both" field changed
    if ((_flashDirty || localBoth) && nowMs - _lastSave >= 1000) {
      _lastSave = nowMs;
      saveToFlash();
    }
    if (_sysDirty) {
      _sysDirty = false;
      saveSys();
    }
    if (_snapDirty || nowMs - _lastSnapshot >= 500) {
      _lastSnapshot = nowMs;
      _snapDirty = false;
      updateSnapshots();
    }
  }

  /** Send this section (all fields) with the next loop() */
  void publish(const char* section) {
    int s = sectionIndex(section);
    if (s >= 0) _secRt[s].sendAll = true;
  }

  /**
   * Resolution of a number field on the wire (default 0.01): the value sent
   * is rounded to it, and a "device" number counts as changed only when the
   * rounded value differs from the one last sent. Call after begin() or
   * before; false if there is no such number field.
   *   iot.resolution("tank", "level", 0.1);
   */
  bool resolution(const char* section, const char* field, float step) {
    int f = fieldIndex(section, field);
    if (f < 0 || _def[f].kind != IOT_K_NUMBER || !(step > 0)) return false;
    _def[f].res = step;
    return true;
  }

  // ----- information -----

  /** lastModified (Unix ms) of a field, 0 if unknown */
  uint64_t lastModified(const char* section, const char* field) const {
    int f = fieldIndex(section, field);
    return f < 0 ? 0 : _st[f].ts;
  }
  /** Local changes the server has not received yet */
  bool hasPendingChanges() const {
    for (int f = 0; f < _nFields; f++) if (_st[f].pending) return true;
    return false;
  }
  const char* schemaHash() const { return IOT_SCHEMA_HASH; }

  // ----- clock -----

  uint64_t nowMs() const {
    if (_sync) return _sync->getCurrentTimestamp();
    return _mqtt ? _mqtt->getTimestamp() : 0;
  }
  bool clockValid() const { return nowMs() != 0; }
  int16_t utcOffsetMin() const { return _utcOffset; }
  bool hasUtcOffset() const { return _utcKnown; }
  /** Local time in seconds since 1970 (UTC + offset), 0 without a clock */
  uint64_t localSeconds() const {
    uint64_t ms = nowMs();
    if (!ms) return 0;
    return (uint64_t)((int64_t)(ms / 1000ULL) + (int64_t)_utcOffset * 60LL);
  }
  /** Set the offset from the firmware (e.g. a default before the server sends one) */
  void setUtcOffsetMin(int16_t minutes) {
    if (minutes < -720 || minutes > 840) return;
    if (_utcKnown && minutes == _utcOffset) return;
    _utcOffset = minutes;
    _utcKnown = true;
    _sysDirty = true;
  }

  /** Erase the saved "both" fields and time zone (values in RAM are kept) */
  void clearSaved() {
    Preferences p;
    if (p.begin(kNs, false)) {
      p.clear();
      p.end();
    }
  }

private:
  struct FieldDef {
    const char* key;
    uint8_t section;
    uint8_t kind;
    uint8_t access;
    float mn, mx;
    const char* const* options;
    void* value;
    void* shadow;
    float res = 0.01f;  // numbers: resolution on the wire (resolution())
  };
  struct FieldState {
    uint64_t ts = 0;       // lastModified of the current value (0 = unknown)
    bool pending = false;  // local change the server has not received
    bool sentValid = false;
    float sent = NAN;      // "device" numbers: rounded value last sent
  };
  struct SectionDef {
    const char* key;
    uint8_t first = 0, count = 0;
    bool hasBoth = false, hasDevice = false;
  };
  struct SectionRt {
    bool sendAll = false;
    bool remoteChanged = false;
    unsigned long lastDeviceSend = 0;
    unsigned long retryAt = 0;  // after a failed publish
    String snapshot;
  };
  struct WebItem { int8_t section; String json; };  // section -1 = sys

  static constexpr const char* kNs = "iot_sec";

  // Shadow copies (last seen values) for change detection
#define IOT_S_SHADOW(s) IoTSection_##s _sh_##s;
  IOT_SECTIONS(IOT_S_SHADOW)
#undef IOT_S_SHADOW

  FieldDef _def[IOT_FIELD_COUNT];
  FieldState _st[IOT_FIELD_COUNT];
  SectionDef _sec[IOT_SECTION_COUNT];
  SectionRt _secRt[IOT_SECTION_COUNT];
  int _nFields = 0, _nSections = 0;

  IoTMQTT* _mqtt = nullptr;
  IoTSyncManager* _sync = nullptr;
  SemaphoreHandle_t _webLock = nullptr;
  WebItem _webQueue[8];
  uint8_t _webCount = 0;
  String _snapSys;

  unsigned long _publishInterval = 5000;
  unsigned long _lastSave = 0, _lastSnapshot = 0;
  bool _flashDirty = false, _snapDirty = false, _wasConnected = false;
  int16_t _utcOffset = 0;
  bool _utcKnown = false, _sysDirty = false;
  IoTStorage* _storage = nullptr;
  uint64_t _resetAt = 0;       // factory reset time (IoTStorage::resetTime)
  bool _resetApplied = false;
  unsigned long _lastTimeNote = 0;
#if IOT_HAS_WEBSERVER
  IoTWebServer* _web = nullptr;
#endif

  // Offline backlog: [u16 length][u8 section][json] records in a byte ring
  uint8_t* _bl = nullptr;
  size_t _blCap = 0, _blHead = 0, _blUsed = 0;
  unsigned long _blSampleMs = 0, _blLastSample = 0;

  // ----- registration (constructor) -----

  void beginSection(const char* key) {
    SectionDef& s = _sec[_nSections];
    s.key = key;
    s.first = (uint8_t)_nFields;
    s.count = 0;
  }
  void endSection() { _nSections++; }
  void addField(const char* key, uint8_t kind, uint8_t access, float mn, float mx,
                const char* const* options, void* value, void* shadow) {
    FieldDef& f = _def[_nFields++];
    f = FieldDef{key, (uint8_t)_nSections, kind, access, mn, mx, options, value, shadow};
    SectionDef& s = _sec[_nSections];
    s.count++;
    if (access == IOT_BOTH) s.hasBoth = true;
    else s.hasDevice = true;
  }

  int sectionIndex(const char* key) const {
    if (!key) return -1;
    for (int s = 0; s < _nSections; s++) if (strcmp(_sec[s].key, key) == 0) return s;
    return -1;
  }
  int fieldIndex(int s, const char* key) const {
    if (s < 0 || !key) return -1;
    for (int f = _sec[s].first; f < _sec[s].first + _sec[s].count; f++) {
      if (strcmp(_def[f].key, key) == 0) return f;
    }
    return -1;
  }
  int fieldIndex(const char* section, const char* key) const { return fieldIndex(sectionIndex(section), key); }

  // ----- values by kind -----

  static bool sameF(float a, float b) { return a == b || (isnan(a) && isnan(b)); }

  static bool same(const FieldDef& d, const void* a, const void* b) {
    switch (d.kind) {
      case IOT_K_NUMBER: return sameF(*(const float*)a, *(const float*)b);
      case IOT_K_BOOL: return *(const bool*)a == *(const bool*)b;
      case IOT_K_TEXT: return *(const String*)a == *(const String*)b;
      case IOT_K_CHOICE: return *(const IoTChoice*)a == *(const IoTChoice*)b;
      case IOT_K_TIME: return *(const uint16_t*)a == *(const uint16_t*)b;
      case IOT_K_DURATION: return *(const uint32_t*)a == *(const uint32_t*)b;
      case IOT_K_SCHEDULE: return *(const IoTSchedule*)a == *(const IoTSchedule*)b;
      case IOT_K_SCHEDULE_LIST: return *(const IoTScheduleListBase*)a == *(const IoTScheduleListBase*)b;
    }
    return true;
  }
  static void copy(const FieldDef& d, void* dst, const void* src) {
    switch (d.kind) {
      case IOT_K_NUMBER: *(float*)dst = *(const float*)src; break;
      case IOT_K_BOOL: *(bool*)dst = *(const bool*)src; break;
      case IOT_K_TEXT: *(String*)dst = *(const String*)src; break;
      case IOT_K_CHOICE: *(IoTChoice*)dst = *(const IoTChoice*)src; break;
      case IOT_K_TIME: *(uint16_t*)dst = *(const uint16_t*)src; break;
      case IOT_K_DURATION: *(uint32_t*)dst = *(const uint32_t*)src; break;
      case IOT_K_SCHEDULE: *(IoTSchedule*)dst = *(const IoTSchedule*)src; break;
      case IOT_K_SCHEDULE_LIST: *(IoTScheduleListBase*)dst = *(const IoTScheduleListBase*)src; break;
    }
  }
  void copyAllToShadow() {
    for (int f = 0; f < _nFields; f++) copy(_def[f], _def[f].shadow, _def[f].value);
  }

  static void writeSchedule(const IoTSchedule& s, JsonObject o) {
    o["en"] = s.en;
    o["t"] = s.t;
    o["days"] = s.days;
    o["dur"] = s.dur;
    if (isnan(s.val)) o["val"] = nullptr; else o["val"] = s.val;
  }

  // Pass obj["key"].to<JsonVariant>() as dst: a plain obj["key"] isn't created
  // when it doesn't exist yet, and the value is lost without an error
  static void writeJson(const FieldDef& d, const void* v, JsonVariant dst) {
    switch (d.kind) {
      case IOT_K_NUMBER: {
        float x = *(const float*)v;
        if (isnan(x) || isinf(x)) dst.set(nullptr); else dst.set(x);
        break;
      }
      case IOT_K_BOOL: dst.set(*(const bool*)v); break;
      case IOT_K_TEXT: dst.set(((const String*)v)->c_str()); break;
      case IOT_K_CHOICE: dst.set(((const IoTChoice*)v)->c_str()); break;
      case IOT_K_TIME: dst.set(*(const uint16_t*)v); break;
      case IOT_K_DURATION: dst.set(*(const uint32_t*)v); break;
      case IOT_K_SCHEDULE: writeSchedule(*(const IoTSchedule*)v, dst.to<JsonObject>()); break;
      case IOT_K_SCHEDULE_LIST: {
        JsonArray a = dst.to<JsonArray>();
        for (const IoTNamedSchedule& s : *(const IoTScheduleListBase*)v) {
          JsonObject o = a.add<JsonObject>();
          o["name"] = (const char*)s.name;  // a copy, not a literal
          writeSchedule(s, o);
        }
        break;
      }
    }
  }

  static bool numberOf(JsonVariantConst v, double& out) {
    if (v.is<bool>()) { out = v.as<bool>() ? 1.0 : 0.0; return true; }
    if (v.is<double>() || v.is<long long>()) { out = v.as<double>(); return true; }
    if (v.is<const char*>()) {
      const char* s = v.as<const char*>();
      char* end = nullptr;
      out = strtod(s, &end);
      return end && end != s && *end == '\0';
    }
    return false;
  }
  static bool inRange(const FieldDef& d, double x) {
    if (!isnan(d.mn) && x < d.mn) return false;
    if (!isnan(d.mx) && x > d.mx) return false;
    return true;
  }
  static bool wholeIn(JsonVariantConst v, double lo, double hi, double& out) {
    if (!numberOf(v, out) || isnan(out) || out != floor(out)) return false;
    return out >= lo && out <= hi;
  }

  /**
   * Parse and check one incoming value. Writes it to dst (a value of the
   * field's C type) only when valid. Returns nullptr or the reason it was refused.
   */
  static const char* parse(const FieldDef& d, JsonVariantConst v, void* dst) {
    if (v.isNull()) return "no value";
    double x;
    switch (d.kind) {
      case IOT_K_NUMBER:
        if (!numberOf(v, x) || isnan(x) || isinf(x)) return "not a number";
        if (!inRange(d, x)) return "out of range";
        if (dst) *(float*)dst = (float)x;
        return nullptr;
      case IOT_K_BOOL: {
        bool b;
        if (v.is<bool>()) b = v.as<bool>();
        else if (v.is<const char*>()) {
          String s = v.as<const char*>();
          s.toLowerCase();
          if (s == "true" || s == "on" || s == "1") b = true;
          else if (s == "false" || s == "off" || s == "0") b = false;
          else return "not true/false";
        } else if (numberOf(v, x)) b = x != 0.0;
        else return "not true/false";
        if (dst) *(bool*)dst = b;
        return nullptr;
      }
      case IOT_K_TEXT: {
        if (!v.is<const char*>()) return "not text";
        const char* s = v.as<const char*>();
        size_t n = strlen(s);
        if (n > IOT_TEXT_MAX) return "too long";
        if (!inRange(d, (double)n)) return "wrong length";
        if (dst) *(String*)dst = s;
        return nullptr;
      }
      case IOT_K_CHOICE: {
        if (!v.is<const char*>()) return "not text";
        const char* s = v.as<const char*>();
        bool ok = !d.options;
        for (const char* const* o = d.options; o && *o; o++) if (strcmp(*o, s) == 0) ok = true;
        if (!ok) return "not one of the choices";
        if (dst) ((IoTChoice*)dst)->set(s);
        return nullptr;
      }
      case IOT_K_TIME:
        if (!wholeIn(v, 0, 1439, x)) return "not a time (0-1439 minutes)";
        if (!inRange(d, x)) return "out of range";
        if (dst) *(uint16_t*)dst = (uint16_t)x;
        return nullptr;
      case IOT_K_DURATION:
        if (!wholeIn(v, 0, 4294967295.0, x)) return "not a duration (whole seconds)";
        if (!inRange(d, x)) return "out of range";
        if (dst) *(uint32_t*)dst = (uint32_t)x;
        return nullptr;
      case IOT_K_SCHEDULE:
        return parseSchedule(v, (IoTSchedule*)dst);
      case IOT_K_SCHEDULE_LIST: {
        if (!v.is<JsonArrayConst>()) return "not a list of schedules";
        JsonArrayConst a = v.as<JsonArrayConst>();
        size_t max = ((const IoTScheduleListBase*)d.value)->capacity();
        if (!isnan(d.mx) && d.mx >= 0 && d.mx < max) max = (size_t)d.mx;
        if (a.size() > max) return "too many schedules";
        for (JsonVariantConst it : a) {
          const char* e = parseNamedSchedule(it, nullptr);
          if (e) return e;
        }
        if (dst) {
          IoTScheduleListBase& L = *(IoTScheduleListBase*)dst;
          L.clear();
          for (JsonVariantConst it : a) {
            IoTNamedSchedule s;
            parseNamedSchedule(it, &s);
            L.add(s);
          }
        }
        return nullptr;
      }
    }
    return "unknown type";
  }

  static const char* parseSchedule(JsonVariantConst v, IoTSchedule* dst) {
    if (!v.is<JsonObjectConst>()) return "not a schedule";
    JsonObjectConst o = v.as<JsonObjectConst>();
    IoTSchedule s;
    double t, days, dur, val;
    if (!o["en"].is<bool>()) return "schedule: en must be true/false";
    s.en = o["en"].as<bool>();
    if (!wholeIn(o["t"], 0, 1439, t)) return "schedule: t must be 0-1439";
    if (!wholeIn(o["days"], 0, 127, days)) return "schedule: days must be 0-127";
    if (!wholeIn(o["dur"], 0, 1440, dur)) return "schedule: dur must be 0-1440";
    if (!numberOf(o["val"], val) || isnan(val) || isinf(val)) return "schedule: val must be a number";
    s.t = (uint16_t)t;
    s.days = (uint8_t)days;
    s.dur = (uint16_t)dur;
    s.val = (float)val;
    if (dst) *dst = s;
    return nullptr;
  }

  /** {name, en, t, days, dur, val}; name may be missing (empty) */
  static const char* parseNamedSchedule(JsonVariantConst v, IoTNamedSchedule* dst) {
    if (!v.is<JsonObjectConst>()) return "not a schedule";
    JsonVariantConst n = v["name"];
    const char* name = "";
    if (!n.isNull()) {
      if (!n.is<const char*>()) return "schedule: name must be text";
      name = n.as<const char*>();
      if (strlen(name) > IOT_SCHEDULE_NAME_MAX) return "schedule: name too long";
    }
    IoTSchedule s;
    const char* e = parseSchedule(v, &s);
    if (e) return e;
    if (dst) *dst = IoTNamedSchedule(name, s);
    return nullptr;
  }

  /** Parse into the field itself; true when the value changed */
  bool assign(const FieldDef& d, JsonVariantConst v, const char** err = nullptr) {
    const char* e = nullptr;
    bool changed = false;
    switch (d.kind) {
      case IOT_K_NUMBER: { float t; e = parse(d, v, &t); if (!e) { changed = !sameF(t, *(float*)d.value); *(float*)d.value = t; } break; }
      case IOT_K_BOOL: { bool t; e = parse(d, v, &t); if (!e) { changed = t != *(bool*)d.value; *(bool*)d.value = t; } break; }
      case IOT_K_TEXT: { String t; e = parse(d, v, &t); if (!e) { changed = t != *(String*)d.value; *(String*)d.value = t; } break; }
      case IOT_K_CHOICE: { IoTChoice t = *(IoTChoice*)d.value; e = parse(d, v, &t); if (!e) { changed = t != *(IoTChoice*)d.value; *(IoTChoice*)d.value = t; } break; }
      case IOT_K_TIME: { uint16_t t; e = parse(d, v, &t); if (!e) { changed = t != *(uint16_t*)d.value; *(uint16_t*)d.value = t; } break; }
      case IOT_K_DURATION: { uint32_t t; e = parse(d, v, &t); if (!e) { changed = t != *(uint32_t*)d.value; *(uint32_t*)d.value = t; } break; }
      case IOT_K_SCHEDULE: { IoTSchedule t; e = parse(d, v, &t); if (!e) { changed = t != *(IoTSchedule*)d.value; *(IoTSchedule*)d.value = t; } break; }
      case IOT_K_SCHEDULE_LIST: {
        // The shadow holds the last value seen: parse into it, compare, copy over
        IoTScheduleListBase& cur = *(IoTScheduleListBase*)d.value;
        IoTScheduleListBase& sh = *(IoTScheduleListBase*)d.shadow;
        e = parse(d, v, nullptr);
        if (!e) {
          parse(d, v, &sh);
          changed = sh != cur;
          cur = sh;
        }
        break;
      }
    }
    if (err) *err = e;
    if (!e) copy(d, d.shadow, d.value);
    return changed;
  }

  // ----- wire v2 (MQTT section messages) -----

  /** A number rounded to the field's resolution, with clean decimals */
  static double rounded(const FieldDef& d, float x) {
    if (isnan(x) || isinf(x) || !(d.res > 0)) return x;
    double res = d.res;
    double r = round((double)x / res) * res;
    int dec = 0;
    for (double sc = res; dec < 6 && fabs(sc - round(sc)) > 1e-5 * (sc > 1 ? sc : 1); sc *= 10) dec++;
    double p = pow(10.0, dec);
    return round(r * p) / p;
  }

  /** Value in v2 form: bool 1/0, choice index, schedule [en,t,days,dur,val],
   *  list [[name,en,t,days,dur,val],...], "device" numbers rounded */
  static void writeV2(const FieldDef& d, const void* v, JsonVariant dst) {
    switch (d.kind) {
      case IOT_K_NUMBER: {
        float x = *(const float*)v;
        if (isnan(x) || isinf(x)) dst.set(nullptr);
        else if (d.access == IOT_DEVICE) dst.set(rounded(d, x));
        else dst.set(x);  // a person's value: sent as set
        break;
      }
      case IOT_K_BOOL: dst.set(*(const bool*)v ? 1 : 0); break;
      case IOT_K_CHOICE: dst.set(((const IoTChoice*)v)->index()); break;
      case IOT_K_SCHEDULE: writeScheduleV2(*(const IoTSchedule*)v, dst.to<JsonArray>()); break;
      case IOT_K_SCHEDULE_LIST: {
        JsonArray a = dst.to<JsonArray>();
        for (const IoTNamedSchedule& s : *(const IoTScheduleListBase*)v) {
          JsonArray it = a.add<JsonArray>();
          it.add((const char*)s.name);
          writeScheduleV2(s, it);
        }
        break;
      }
      default: writeJson(d, v, dst); break;  // text, time, duration: as in v1
    }
  }
  static void writeScheduleV2(const IoTSchedule& s, JsonArray a) {
    a.add(s.en ? 1 : 0);
    a.add(s.t);
    a.add(s.days);
    a.add(s.dur);
    if (isnan(s.val)) a.add(nullptr); else a.add(s.val);
  }

  /** v2 [value, ageMs] form? (a schedule or list value is an array itself) */
  static bool isStampedV2(const FieldDef& d, JsonVariantConst v) {
    if (!v.is<JsonArrayConst>()) return false;
    JsonArrayConst a = v.as<JsonArrayConst>();
    if (a.size() != 2) return false;
    switch (d.kind) {
      // [value, ageMs]: exactly 2 elements, an array and a number
      case IOT_K_SCHEDULE:
      case IOT_K_SCHEDULE_LIST: {
        double age;
        return a[0].is<JsonArrayConst>() && numberOf(a[1], age);
      }
      default: return true;
    }
  }

  static bool scheduleV2ToV1(JsonVariantConst in, JsonObject o, bool named) {
    if (!in.is<JsonArrayConst>()) return false;
    JsonArrayConst a = in.as<JsonArrayConst>();
    size_t k = named ? 1 : 0;
    if (a.size() < k + 5) return false;
    if (named) o["name"] = a[0];
    double en;
    if (!numberOf(a[k], en)) return false;
    o["en"] = en != 0.0;
    o["t"] = a[k + 1];
    o["days"] = a[k + 2];
    o["dur"] = a[k + 3];
    o["val"] = a[k + 4];
    return true;
  }

  /** One v2 value to its v1 form (checked later by parse()); false if malformed */
  static bool valueV2ToV1(const FieldDef& d, JsonVariantConst in, JsonVariant out) {
    switch (d.kind) {
      case IOT_K_BOOL: {
        double x;
        if (in.is<bool>()) out.set(in.as<bool>());
        else if (numberOf(in, x)) out.set(x != 0.0);
        else return false;
        return true;
      }
      case IOT_K_CHOICE: {
        if (in.is<const char*>()) { out.set(in); return true; }
        double x;
        if (!numberOf(in, x) || x < 0 || x != floor(x)) return false;
        const char* text = nullptr;
        for (int k = 0; d.options && d.options[k]; k++) if (k == (int)x) text = d.options[k];
        if (!text) return false;
        out.set(text);
        return true;
      }
      case IOT_K_SCHEDULE: return scheduleV2ToV1(in, out.to<JsonObject>(), false);
      case IOT_K_SCHEDULE_LIST: {
        if (!in.is<JsonArrayConst>()) return false;
        JsonArray a = out.to<JsonArray>();
        for (JsonVariantConst it : in.as<JsonArrayConst>()) {
          if (!scheduleV2ToV1(it, a.add<JsonObject>(), true)) return false;
        }
        return true;
      }
      default: out.set(in); return true;
    }
  }

  /** {"v":2,"t":..,"d":{"<index>": value | [value, ageMs]}} of section s, as
   *  {"_lastModified": t, "<key>": {"value", "lastModified"}} */
  void v2ToV1(int s, JsonObjectConst in, JsonObject out) {
    uint64_t t = in["t"] | 0ULL;
    if (t) out["_lastModified"] = t;
    JsonObjectConst data = in["d"];
    for (JsonPairConst kv : data) {
      const char* k = kv.key().c_str();
      char* end = nullptr;
      long i = strtol(k, &end, 10);
      if (!*k || !end || *end || i < 0 || i >= _sec[s].count) continue;
      const FieldDef& d = _def[_sec[s].first + i];
      if (d.access != IOT_BOTH) continue;
      JsonVariantConst v = kv.value();
      uint64_t ts = t;
      if (isStampedV2(d, v)) {
        double age;
        if (!numberOf(v[1], age) || age < 0) continue;
        ts = (t && (uint64_t)age < t) ? t - (uint64_t)age : 0;
        v = v[0];
      }
      JsonObject o = out[d.key].to<JsonObject>();
      if (!valueV2ToV1(d, v, o["value"].to<JsonVariant>())) {
        out.remove(d.key);
        Serial.printf("[IoT] %s.%s refused: malformed v2 value\n", _sec[s].key, d.key);
        continue;
      }
      if (ts) o["lastModified"] = ts;
    }
  }

  // ----- merging -----

  /** {field: value | {value, lastModified}}: split into value and timestamp */
  static JsonVariantConst unwrap(JsonVariantConst in, uint64_t channelTs, uint64_t& ts) {
    ts = channelTs;
    if (in.is<JsonObjectConst>() && !in["value"].isUnbound()) {
      uint64_t t = in["lastModified"] | 0ULL;
      if (t) ts = t;
      return in["value"];
    }
    return in;
  }

  /**
   * Incoming "both" fields of one section. Server (MQTT /set): newer
   * lastModified wins; a clockless local change waits until it is sent.
   * Local app: a user action now, or a stamped change that is newer.
   */
  void mergeRemote(int s, const String& json, bool fromWeb) {
    if (!json.length()) return;  // retained message cleared
    JsonDocument doc;
    if (deserializeJson(doc, json) || !doc.is<JsonObject>()) return;
    JsonDocument v1;
    if (!fromWeb && (doc["v"] | 0) == 2) {
      // Wire v2 /set: turn it into the v1 form handled below
      v2ToV1(s, doc.as<JsonObjectConst>(), v1.to<JsonObject>());
    }
    JsonObjectConst root = v1.is<JsonObject>() ? v1.as<JsonObjectConst>() : doc.as<JsonObjectConst>();
    uint64_t channelTs = root["_lastModified"] | 0ULL;
    bool changed = false;
    for (int f = _sec[s].first; f < _sec[s].first + _sec[s].count; f++) {
      const FieldDef& d = _def[f];
      if (d.access != IOT_BOTH) continue;
      JsonVariantConst in = root[d.key];
      if (in.isUnbound() || in.isNull()) continue;
      uint64_t ts;
      JsonVariantConst v = unwrap(in, channelTs, ts);
      FieldState& st = _st[f];

      if (!fromWeb) {
        // From before a factory reset (with no clock yet, we can't tell)
        if (_resetAt && (_resetAt == IoTStorage::RESET_TIME_UNKNOWN || ts < _resetAt)) continue;
        if (st.pending && st.ts == 0) continue;  // our clockless change: send it first
        if (ts) {
          if (ts < st.ts) continue;              // stale
          if (ts == st.ts && st.ts) continue;    // our own value coming back
        } else if (st.pending) {
          continue;
        }
      } else if (ts && ts <= st.ts) {
        continue;
      }

      const char* err = nullptr;
      bool c = assign(d, v, &err);
      if (err) {
        Serial.printf("[IoT] %s.%s refused: %s\n", _sec[s].key, d.key, err);
        continue;
      }
      if (fromWeb) {
        st.ts = ts ? ts : nowMs();
        st.pending = true;  // the server needs it
      } else {
        st.ts = ts ? ts : nowMs();
        st.pending = false;
      }
      _flashDirty = true;
      changed |= c;
    }
    if (changed) {
      _snapDirty = true;
      _secRt[s].remoteChanged = true;
      if (onChange) onChange(_sec[s].key);
    }
  }

  void mergeSys(const String& json) {
    if (!json.length()) return;
    JsonDocument doc;
    if (deserializeJson(doc, json) || !doc.is<JsonObject>()) return;
    // The server removed the old users after a factory reset: stop reporting it
    const char* resetSeen = doc["resetSeen"] | "";
    bool confirmed = *resetSeen && IoTStorage::resetReported(resetSeen);
    mergeAccess(doc.as<JsonObjectConst>(), confirmed);
    JsonVariantConst v = doc["utcOffsetMin"];
    if (v.is<JsonObjectConst>()) v = v["value"];
    double x;
    if (!numberOf(v, x) || x != floor(x) || x < -720 || x > 840) return;
    int16_t m = (int16_t)x;
    if (_utcKnown && m == _utcOffset) return;
    _utcOffset = m;
    _utcKnown = true;
    _sysDirty = true;
    _snapDirty = true;
    Serial.printf("[IoT] Time zone: UTC%+d:%02d\n", m / 60, abs(m % 60));
    if (onUtcOffsetChange) onUtcOffsetChange(m);
  }

  /** Who may use the device changed: only from MQTT, never from the local API */
  void mergeAccess(JsonObjectConst sys, bool resetConfirmed) {
    if (!_storage) return;
    bool changed = mergeLocalRev(sys["localRev"]) || resetConfirmed;

    // Until a factory reset is confirmed, the rest may be about the old owner
    if (!IoTStorage::pendingReset().length()) {
      JsonVariantConst owned = sys["owned"], strict = sys["localStrict"];
      if (owned.is<bool>() && _storage->loadBool("owned", false) != owned.as<bool>()) {
        _storage->saveBool("owned", owned.as<bool>());
      }
#if IOT_HAS_WEBSERVER
      if (_web) {
        if (strict.is<bool>()) _web->localAuth().setStrict(*_storage, strict.as<bool>());
        if (sys["revoked"].is<JsonObjectConst>()) mergeRevoked(sys["revoked"]);
      }
#endif
    }

    // The server linked the offline claim to an account, or refused it. Either
    // way it now decides who gets the local token.
    const char* claimSeen = sys["claimSeen"] | "";
    String id, key, email;
    if (*claimSeen && _storage->loadClaim(id, key, email) && id == claimSeen) {
      _storage->clearClaim();
      changed = true;
    }

    if (!changed) return;
#if IOT_HAS_WEBSERVER
    if (_web) _web->reloadLocalAuth();
#endif
    Serial.println("[IoT] Local token changed: phones get the new one from the server");
    if (onLocalTokenChange) onLocalTokenChange();
    _mqtt->publishStatus();  // last, so the server never hands out a token we don't accept yet
  }

#if IOT_HAS_WEBSERVER
  /** {"<user>": <until>}: refuse this person's credentials that end at or before
   *  <until> (Unix s). Always the whole list; a new one later than that works. */
  void mergeRevoked(JsonObjectConst list) {
    String text;  // "user:until,user:until", as kept in flash
    for (JsonPairConst kv : list) {
      if (!IoTLocalAuth::validUser(kv.key().c_str()) || !kv.value().is<uint32_t>()) continue;
      if (text.length()) text += ',';
      text += kv.key().c_str();
      text += ':';
      text += String(kv.value().as<uint32_t>());
    }
    if (_web->localAuth().setRevoked(*_storage, text)) {
      Serial.println("[IoT] List of people without access updated");
    }
  }
#endif

  /**
   * After a factory reset the built-in defaults are the newest values: give
   * them the reset's time, so they replace the old owner's on the server too.
   * Without a clock at the reset, the first valid time counts.
   */
  void applyReset() {
    uint64_t now = nowMs();
    if (!now) return;
    if (_resetAt == IoTStorage::RESET_TIME_UNKNOWN || _resetAt > now) {
      _resetAt = now;
      _storage->saveResetTime(now);
    }
    _resetApplied = true;
    for (int f = 0; f < _nFields; f++) {
      if (_def[f].access != IOT_BOTH || _st[f].ts >= _resetAt) continue;
      _st[f].ts = _resetAt;
      _st[f].pending = true;
      _flashDirty = true;
    }
  }

  /**
   * Someone lost access to the device: switch to the local token with the
   * server's number, so a token kept on their phone stops working. Without a
   * device key the token is random. True if the number changed.
   */
  bool mergeLocalRev(JsonVariantConst v) {
    if (!v.is<uint32_t>() || !_mqtt->usesDeviceKey() || !_storage->hasDeviceKey()) return false;
    uint32_t rev = v.as<uint32_t>();
    if (!rev || rev > IoTStorage::LOCAL_REV_MAX || rev == _storage->localRev()) return false;
    if (!_storage->saveLocalRev(rev)) {
      Serial.println("[IoT] Could not save the new local token number");
      return false;  // keep the old token; the server sends the number again on connect
    }
    return true;
  }

  /** Assignments like iot.settings.x = 5 are local device changes */
  bool detectLocalChanges() {
    bool both = false;
    uint64_t t = 0;
    bool haveT = false;
    for (int f = 0; f < _nFields; f++) {
      const FieldDef& d = _def[f];
      FieldState& st = _st[f];
      if (d.kind == IOT_K_NUMBER && d.access == IOT_DEVICE) {
        // Deadband: the shadow holds the rounded value; a change counts only
        // when the rounded value differs from the one last sent
        float r = (float)rounded(d, *(const float*)d.value);
        if (sameF(r, *(const float*)d.shadow)) continue;
        *(float*)d.shadow = r;
        _snapDirty = true;
        st.pending = !(st.sentValid && sameF(r, st.sent));
        if (st.pending) {
          if (!haveT) { t = nowMs(); haveT = true; }
          st.ts = t;
        }
        continue;
      }
      if (same(d, d.value, d.shadow)) continue;
      copy(d, d.shadow, d.value);
      if (!haveT) { t = nowMs(); haveT = true; }
      st.ts = t;
      st.pending = true;
      _snapDirty = true;
      if (d.access == IOT_BOTH) both = true;
    }
    if (both) _flashDirty = true;
    return both;
  }

  // ----- MQTT out -----

  void publishDue(unsigned long nowMs_) {
    for (int s = 0; s < _nSections; s++) {
      SectionRt& rt = _secRt[s];
      const SectionDef& sec = _sec[s];
      bool all = rt.sendAll;
      bool bothPending = false, devicePending = false;
      for (int f = sec.first; f < sec.first + sec.count; f++) {
        if (!_st[f].pending) continue;
        if (_def[f].access == IOT_BOTH) bothPending = true;
        else devicePending = true;
      }
      bool deviceDue = devicePending && nowMs_ - rt.lastDeviceSend >= _publishInterval;
      if (!all && !bothPending && !deviceDue) continue;
      if (rt.retryAt && (long)(nowMs_ - rt.retryAt) < 0) continue;
      rt.retryAt = 0;

      // Wire v2: {"v":2,"t":<ms, 0 = no clock>,"d":{"<index>": value | [value, ageMs]}}
      uint64_t now = nowMs();
      uint64_t t = now;
      bool inc[IOT_FIELD_COUNT] = {};
      int n = 0;
      for (int f = sec.first; f < sec.first + sec.count; f++) {
        const FieldDef& d = _def[f];
        const FieldState& st = _st[f];
        bool include = all || (st.pending && (d.access == IOT_BOTH || deviceDue));
        if (d.access == IOT_BOTH) {
          // A "both" field never set anywhere (built-in default, no stamp) is
          // left out: it must not overwrite the value stored on the server
          if (!st.ts && !st.pending) include = false;
          // Without a clock a stamped value can't be expressed (t = 0): later
          if (!now && st.ts) include = false;
          if (include && st.ts > t) t = st.ts;
        }
        if (!include) continue;
        inc[f] = true;
        n++;
      }
      rt.sendAll = false;
      if (all || deviceDue) rt.lastDeviceSend = nowMs_;
      if (!n) continue;

      JsonDocument doc;
      JsonObject root = doc.to<JsonObject>();
      root["v"] = 2;
      root["t"] = t;
      JsonObject data = root["d"].to<JsonObject>();
      char idx[12];
      for (int f = sec.first; f < sec.first + sec.count; f++) {
        if (!inc[f]) continue;
        const FieldDef& d = _def[f];
        const FieldState& st = _st[f];
        snprintf(idx, sizeof(idx), "%d", f - sec.first);
        if (d.access == IOT_BOTH && st.ts && st.ts != t) {
          JsonArray a = data[idx].to<JsonArray>();
          writeV2(d, d.value, a.add<JsonVariant>());
          a.add(t - st.ts);
        } else {
          writeV2(d, d.value, data[idx].to<JsonVariant>());
        }
      }

      if (_mqtt->publish(sec.key, doc, false)) {
        for (int f = sec.first; f < sec.first + sec.count; f++) {
          if (!inc[f]) continue;
          const FieldDef& d = _def[f];
          FieldState& st = _st[f];
          if (d.kind == IOT_K_NUMBER && d.access == IOT_DEVICE) {
            st.sent = (float)rounded(d, *(const float*)d.value);
            st.sentValid = true;
          }
          if (st.pending) {
            st.pending = false;
            if (d.access == IOT_BOTH) _flashDirty = true;
          }
        }
      } else {
        rt.retryAt = nowMs_ + 2000;  // keep them pending, try again shortly
        if (!rt.retryAt) rt.retryAt = 1;
        if (all) rt.sendAll = true;
      }
    }
  }

  // ----- offline backlog -----

  void blPush(const uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; i++) _bl[(_blHead + _blUsed + i) % _blCap] = p[i];
    _blUsed += n;
  }
  void blPeek(size_t off, uint8_t* p, size_t n) const {
    for (size_t i = 0; i < n; i++) p[i] = _bl[(_blHead + off + i) % _blCap];
  }
  void blDropOldest() {
    if (_blUsed < 3) { _blUsed = 0; return; }
    uint8_t h[2];
    blPeek(0, h, 2);
    size_t rec = 3 + (size_t)(h[0] | (h[1] << 8));
    if (rec > _blUsed) rec = _blUsed;
    _blHead = (_blHead + rec) % _blCap;
    _blUsed -= rec;
  }

  void recordBacklog() {
    uint64_t t = nowMs();
    if (!t) return;
    for (int s = 0; s < _nSections; s++) {
      if (!_sec[s].hasDevice) continue;
      // Wire v2, "l":1 = sent late (history only)
      JsonDocument doc;
      JsonObject root = doc.to<JsonObject>();
      root["v"] = 2;
      root["t"] = t;
      root["l"] = 1;
      JsonObject data = root["d"].to<JsonObject>();
      char idx[12];
      for (int f = _sec[s].first; f < _sec[s].first + _sec[s].count; f++) {
        const FieldDef& d = _def[f];
        if (d.access != IOT_DEVICE) continue;
        snprintf(idx, sizeof(idx), "%d", f - _sec[s].first);
        writeV2(d, d.value, data[idx].to<JsonVariant>());
      }
      String json;
      serializeJson(doc, json);
      size_t rec = 3 + json.length();
      if (json.length() > 0xFFFF || rec > _blCap) continue;
      while (_blCap - _blUsed < rec) blDropOldest();
      uint8_t h[3] = {(uint8_t)(json.length() & 0xFF), (uint8_t)(json.length() >> 8), (uint8_t)s};
      blPush(h, 3);
      blPush((const uint8_t*)json.c_str(), json.length());
    }
  }

  void sendBacklog(int maxMessages) {
    if (!_bl) return;
    for (int i = 0; i < maxMessages && _blUsed >= 3; i++) {
      uint8_t h[3];
      blPeek(0, h, 3);
      size_t len = (size_t)(h[0] | (h[1] << 8));
      if (3 + len > _blUsed || h[2] >= _nSections) { _blUsed = 0; return; }
      String json;
      json.reserve(len);
      for (size_t k = 0; k < len; k++) json += (char)_bl[(_blHead + 3 + k) % _blCap];
      JsonDocument doc;
      if (!deserializeJson(doc, json) && !_mqtt->publish(_sec[h[2]].key, doc, false)) return;
      _blHead = (_blHead + 3 + len) % _blCap;
      _blUsed -= 3 + len;
      if (!_blUsed) Serial.println("[IoT] Offline values sent");
    }
  }

  // ----- local web API (web server task) -----

  void buildSection(int s, JsonObject out) {
    for (int f = _sec[s].first; f < _sec[s].first + _sec[s].count; f++) {
      const FieldDef& d = _def[f];
      JsonObject o = out[d.key].to<JsonObject>();
      writeJson(d, d.value, o["value"].to<JsonVariant>());
      if (_st[f].ts) o["lastModified"] = _st[f].ts;
      if (d.access == IOT_DEVICE) o["readOnly"] = true;
    }
  }

  void updateSnapshots() {
    String snaps[IOT_SECTION_COUNT];
    for (int s = 0; s < _nSections; s++) {
      JsonDocument doc;
      buildSection(s, doc.to<JsonObject>());
      serializeJson(doc, snaps[s]);
    }
    JsonDocument sys;
    sys["utcOffsetMin"] = _utcOffset;
    sys["utcOffsetKnown"] = _utcKnown;
    uint64_t t = nowMs();
    sys["epochMs"] = t;
    sys["clockValid"] = t != 0;
    String sysJson;
    serializeJson(sys, sysJson);
    if (_webLock && xSemaphoreTake(_webLock, pdMS_TO_TICKS(50)) == pdTRUE) {
      for (int s = 0; s < _nSections; s++) _secRt[s].snapshot = snaps[s];
      _snapSys = sysJson;
      xSemaphoreGive(_webLock);
    }
  }

  void copySnapshot(const String& snap, JsonObject out) {
    String c;
    if (xSemaphoreTake(_webLock, pdMS_TO_TICKS(200)) == pdTRUE) {
      c = snap;
      xSemaphoreGive(_webLock);
    }
    JsonDocument doc;
    if (!c.length() || deserializeJson(doc, c)) return;
    for (JsonPair kv : doc.as<JsonObject>()) out[kv.key()] = kv.value();
  }

  int webGet(const String& sub, JsonObject out) {
    if (!sub.length()) {
      out["_schema"] = IOT_SCHEMA_HASH;
      for (int s = 0; s < _nSections; s++) copySnapshot(_secRt[s].snapshot, out[_sec[s].key].to<JsonObject>());
      copySnapshot(_snapSys, out["sys"].to<JsonObject>());
      return 200;
    }
    if (sub == "sys") {
      copySnapshot(_snapSys, out);
      return 200;
    }
    int s = sectionIndex(sub.c_str());
    if (s < 0) {
      out["error"] = "no such section";
      return 404;
    }
    copySnapshot(_secRt[s].snapshot, out);
    return 200;
  }

  int webPost(const String& sub, JsonObject in, JsonObject out) {
    int s = -1;
    if (sub == "sys") {
      double x;
      JsonVariantConst v = in["utcOffsetMin"];
      if (!numberOf(v, x) || x != floor(x) || x < -720 || x > 840) {
        out["success"] = false;
        out["error"] = "utcOffsetMin must be whole minutes, -720 to 840";
        return 400;
      }
    } else {
      s = sectionIndex(sub.c_str());
      if (s < 0) {
        out["success"] = false;
        out["error"] = "no such section";
        return 404;
      }
      // Check everything first: a request is applied whole or not at all
      int n = 0;
      for (JsonPair kv : in) {
        const char* key = kv.key().c_str();
        if (key[0] == '_') continue;
        int f = fieldIndex(s, key);
        const char* err = nullptr;
        if (f < 0) err = "no such field";
        else if (_def[f].access != IOT_BOTH) err = "read-only (set by the device)";
        else {
          uint64_t ts;
          err = parse(_def[f], unwrap(kv.value(), 0, ts), nullptr);
        }
        if (err) {
          out["success"] = false;
          out["field"] = key;
          out["error"] = err;
          return 400;
        }
        n++;
      }
      if (!n) {
        out["success"] = false;
        out["error"] = "no fields";
        return 400;
      }
    }
    String json;
    serializeJson(in, json);
    bool queued = false;
    if (xSemaphoreTake(_webLock, pdMS_TO_TICKS(200)) == pdTRUE) {
      if (_webCount < sizeof(_webQueue) / sizeof(_webQueue[0])) {
        _webQueue[_webCount].section = (int8_t)s;
        _webQueue[_webCount].json = json;
        _webCount++;
        queued = true;
      }
      xSemaphoreGive(_webLock);
    }
    if (!queued) {
      out["success"] = false;
      out["error"] = "busy, try again";
      return 503;
    }
    out["success"] = true;
    return 200;
  }

  void applyWebChanges() {
    if (!_webLock || !_webCount) return;
    WebItem items[sizeof(_webQueue) / sizeof(_webQueue[0])];
    uint8_t n = 0;
    if (xSemaphoreTake(_webLock, 0) != pdTRUE) return;
    for (uint8_t i = 0; i < _webCount; i++) items[i] = _webQueue[i];
    n = _webCount;
    _webCount = 0;
    xSemaphoreGive(_webLock);
    for (uint8_t i = 0; i < n; i++) {
      if (items[i].section < 0) {
        JsonDocument doc;
        if (deserializeJson(doc, items[i].json)) continue;
        setUtcOffsetMin((int16_t)(doc["utcOffsetMin"] | 0));
        _snapDirty = true;
        if (onUtcOffsetChange) onUtcOffsetChange(_utcOffset);
      } else {
        mergeRemote(items[i].section, items[i].json, true);
      }
    }
  }

  // ----- flash -----
  //
  // Namespace "iot_sec": key "s<8 hex of the section key>" = JSON
  // {"<field>": {"v": value, "t": lastModified, "p": pending}} ("both" fields
  // only), key "utc" = UTC offset in minutes.

  static String flashKey(const char* section) {
    uint32_t h = 2166136261UL;
    for (const char* p = section; *p; p++) { h ^= (uint8_t)*p; h *= 16777619UL; }
    char k[12];
    snprintf(k, sizeof(k), "s%08lx", (unsigned long)h);
    return String(k);
  }

  void saveToFlash() {
    _flashDirty = false;
    Preferences p;
    if (!p.begin(kNs, false)) return;
    for (int s = 0; s < _nSections; s++) {
      if (!_sec[s].hasBoth) continue;
      JsonDocument doc;
      JsonObject root = doc.to<JsonObject>();
      for (int f = _sec[s].first; f < _sec[s].first + _sec[s].count; f++) {
        const FieldDef& d = _def[f];
        if (d.access != IOT_BOTH) continue;
        JsonObject o = root[d.key].to<JsonObject>();
        writeJson(d, d.value, o["v"].to<JsonVariant>());
        if (_st[f].ts) o["t"] = _st[f].ts;
        if (_st[f].pending) o["p"] = true;
      }
      String json;
      serializeJson(doc, json);
      String key = flashKey(_sec[s].key);
      // Written only when different (flash wear)
      size_t len = p.getBytesLength(key.c_str());
      if (len == json.length()) {
        char* buf = (char*)malloc(len + 1);
        if (buf) {
          p.getBytes(key.c_str(), buf, len);
          buf[len] = 0;
          bool same = json == buf;
          free(buf);
          if (same) continue;
        }
      }
      p.putBytes(key.c_str(), json.c_str(), json.length());
    }
    if (!p.isKey("h") || p.getString("h", "") != IOT_SCHEMA_HASH) p.putString("h", IOT_SCHEMA_HASH);
    p.end();
  }

  void saveSys() {
    Preferences p;
    if (!p.begin(kNs, false)) return;
    if (!p.isKey("utc") || p.getShort("utc", 0) != _utcOffset) p.putShort("utc", _utcOffset);
    p.end();
  }

  void loadFromFlash() {
    Preferences p;
    if (!p.begin(kNs, true)) return;  // nothing saved yet
    int restored = 0;
    // Choices saved under another schema are thrown away (the options may
    // have changed): the server's retained /set brings them back
    bool sameSchema = p.isKey("h") && p.getString("h", "") == IOT_SCHEMA_HASH;
    for (int s = 0; s < _nSections; s++) {
      if (!_sec[s].hasBoth) continue;
      String key = flashKey(_sec[s].key);
      size_t len = p.getBytesLength(key.c_str());
      if (!len) continue;
      char* buf = (char*)malloc(len + 1);
      if (!buf) continue;
      p.getBytes(key.c_str(), buf, len);
      buf[len] = 0;
      JsonDocument doc;
      DeserializationError e = deserializeJson(doc, buf);
      free(buf);
      if (e) continue;
      for (int f = _sec[s].first; f < _sec[s].first + _sec[s].count; f++) {
        const FieldDef& d = _def[f];
        if (d.access != IOT_BOTH) continue;
        JsonVariantConst o = doc[d.key];
        if (o.isNull()) continue;
        if (d.kind == IOT_K_CHOICE && !sameSchema) continue;
        if (parse(d, o["v"], nullptr)) continue;  // no longer valid for this schema: keep the default
        assign(d, o["v"]);
        _st[f].ts = o["t"] | 0ULL;
        _st[f].pending = o["p"] | false;
        restored++;
      }
    }
    if (p.isKey("utc")) {
      _utcOffset = p.getShort("utc", 0);
      _utcKnown = true;
    }
    p.end();
    if (!sameSchema) _flashDirty = true;  // record the new hash soon
    if (restored) Serial.printf("[IoT] %d setting(s) restored from flash\n", restored);
  }
};

#endif  // IOT_HANDLER_H
