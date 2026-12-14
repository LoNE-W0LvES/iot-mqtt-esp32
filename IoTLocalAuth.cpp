#include "IoTLocalAuth.h"
#include "IoTStorage.h"
#include <mbedtls/md.h>
#include <sys/time.h>
#include <freertos/FreeRTOS.h>

static const char ALPHABET[] = "abcdefghijkmnpqrstuvwxyz23456789";  // 32 chars: no l, o, 0, 1
static const char HEX_DIGITS[] = "0123456789abcdef";
static portMUX_TYPE s_authMux = portMUX_INITIALIZER_UNLOCKED;

static bool hmacSha256(const String& key, const char* msg, uint8_t out[32]) {
  const mbedtls_md_info_t* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  if (!info || !key.length()) return false;
  return mbedtls_md_hmac(info, (const unsigned char*)key.c_str(), key.length(),
                         (const unsigned char*)msg, strlen(msg), out) == 0;
}

bool IoTLocalAuth::deriveToken(const String& deviceKey, char* out, uint32_t rev) {
  char msg[32] = "iothub-local-v1";
  if (rev) snprintf(msg, sizeof(msg), "iothub-local-v1:%lu", (unsigned long)rev);
  uint8_t h[32];
  if (!hmacSha256(deviceKey, msg, h)) return false;
  for (size_t i = 0; i < TOKEN_LEN / 2; i++) {
    out[2 * i] = HEX_DIGITS[h[i] >> 4];
    out[2 * i + 1] = HEX_DIGITS[h[i] & 0x0F];
  }
  out[TOKEN_LEN] = '\0';
  return true;
}

bool IoTLocalAuth::deriveApPassword(const String& deviceKey, char* out) {
  uint8_t h[32];
  if (!hmacSha256(deviceKey, "iothub-ap-v1", h)) return false;
  for (size_t i = 0; i < AP_PASSWORD_LEN; i++) out[i] = ALPHABET[h[i] & 31];
  out[AP_PASSWORD_LEN] = '\0';
  return true;
}

// Random fallback (no device key yet). Made once, kept.
static void randomToken(char* out) {
  uint8_t r[IoTLocalAuth::TOKEN_LEN / 2];
  IoTStorage::fillRandom(r, sizeof(r));
  for (size_t i = 0; i < sizeof(r); i++) {
    out[2 * i] = HEX_DIGITS[r[i] >> 4];
    out[2 * i + 1] = HEX_DIGITS[r[i] & 0x0F];
  }
  out[IoTLocalAuth::TOKEN_LEN] = '\0';
}

static void randomApPassword(char* out) {
  uint8_t r[IoTLocalAuth::AP_PASSWORD_LEN];
  IoTStorage::fillRandom(r, sizeof(r));
  for (size_t i = 0; i < sizeof(r); i++) out[i] = ALPHABET[r[i] & 31];
  out[IoTLocalAuth::AP_PASSWORD_LEN] = '\0';
}

void IoTLocalAuth::set(const char* token, const char* apPass, bool fromKey, bool claimed) {
  portENTER_CRITICAL(&s_authMux);
  memcpy(_token, token, TOKEN_LEN + 1);
  memcpy(_apPass, apPass, AP_PASSWORD_LEN + 1);
  _fromKey = fromKey;
  _claimed = claimed;
  _loaded = true;
  portEXIT_CRITICAL(&s_authMux);
}

void IoTLocalAuth::load(IoTStorage& storage) {
  char token[TOKEN_LEN + 1];
  char apPass[AP_PASSWORD_LEN + 1];

  _strict = storage.loadBool("loc_strict", false);
  _lastTime = storage.lastTime();
  _pairRevoked = (uint32_t)storage.loadUInt64("loc_pair", 0);
  parseRevoked(storage.loadString("loc_revoked"));

  // Claimed offline: only the new owner's key opens the local API
  String claimId, claimKey, claimEmail;
  bool claimed = storage.loadClaim(claimId, claimKey, claimEmail);

  String key = storage.loadDeviceKey();
  // Factory reset, not confirmed by the server yet: no earlier token may work
  String interim = storage.loadString("loc_tmp");
  if (key.length() && deriveApPassword(key, apPass) &&
      (claimed ? deriveToken(claimKey, token) : interim.length() ? deriveToken(interim, token) : deriveToken(key, token, storage.localRev()))) {
    set(token, apPass, true, claimed);
    return;
  }

  // No key: use (or make once) the saved random values
  String t = storage.loadString("loc_token");
  String a = storage.loadString("loc_appass");
  if (t.length() != TOKEN_LEN || a.length() != AP_PASSWORD_LEN) {
    randomToken(token);
    randomApPassword(apPass);
    storage.saveString("loc_token", token);
    storage.saveString("loc_appass", apPass);
  } else {
    memcpy(token, t.c_str(), TOKEN_LEN + 1);
    memcpy(apPass, a.c_str(), AP_PASSWORD_LEN + 1);
  }
  if (claimed) deriveToken(claimKey, token);
  set(token, apPass, false, claimed);
}

String IoTLocalAuth::token() const {
  char copy[TOKEN_LEN + 1];
  portENTER_CRITICAL(&s_authMux);
  memcpy(copy, _token, sizeof(copy));
  portEXIT_CRITICAL(&s_authMux);
  return String(copy);
}

String IoTLocalAuth::apPassword() const {
  char copy[AP_PASSWORD_LEN + 1];
  portENTER_CRITICAL(&s_authMux);
  memcpy(copy, _apPass, sizeof(copy));
  portEXIT_CRITICAL(&s_authMux);
  return String(copy);
}

// Constant time: always compares all TOKEN_LEN bytes
bool IoTLocalAuth::sameToken(const char* candidate, size_t len, const char* token) const {
  uint8_t diff = (len == TOKEN_LEN) ? 0 : 1;
  for (size_t i = 0; i < TOKEN_LEN; i++) {
    uint8_t c = (i < len) ? (uint8_t)candidate[i] : 0;
    diff |= (uint8_t)(c ^ (uint8_t)token[i]);
  }
  return diff == 0;
}

bool IoTLocalAuth::credentialMac(const char* token, const char* text, char* out) {
  uint8_t h[32];
  if (!hmacSha256(String(token), text, h)) return false;
  for (size_t i = 0; i < TOKEN_LEN / 2; i++) {
    out[2 * i] = HEX_DIGITS[h[i] >> 4];
    out[2 * i + 1] = HEX_DIGITS[h[i] & 0x0F];
  }
  out[TOKEN_LEN] = '\0';
  return true;
}

bool IoTLocalAuth::validUser(const char* user) {
  size_t n = user ? strlen(user) : 0;
  if (!n || n > MAX_USER) return false;
  for (size_t i = 0; i < n; i++) {
    if (!isalnum((unsigned char)user[i]) && user[i] != '-' && user[i] != '_') return false;
  }
  return true;
}

/** Best known time (Unix s): the clock, but never before the last trusted time. 0 = none */
uint32_t IoTLocalAuth::now() const {
  struct timeval tv;
  gettimeofday(&tv, nullptr);
  uint32_t t = tv.tv_sec > 1600000000L ? (uint32_t)tv.tv_sec : 0;
  return t > _lastTime ? t : _lastTime;
}

IoTLocalAuth::Result IoTLocalAuth::check(const char* candidate, size_t len) const {
  char token[TOKEN_LEN + 1];
  bool loaded, plain;
  portENTER_CRITICAL(&s_authMux);
  memcpy(token, _token, sizeof(token));
  loaded = _loaded;
  plain = !_strict || _claimed;  // a claimer's key is on their phone only
  portEXIT_CRITICAL(&s_authMux);
  if (!loaded || !candidate) return DENIED;

  if (len < 4 || strncmp(candidate, "lc1.", 4) != 0) {
    return sameToken(candidate, len, token) && plain ? OK : DENIED;
  }

  // lc1.<user>.<until>.<mac>
  char text[4 + MAX_USER + 1 + 10 + 1 + TOKEN_LEN + 1];
  if (len >= sizeof(text)) return DENIED;
  memcpy(text, candidate, len);
  text[len] = '\0';
  char* user = text + 4;
  char* until = strchr(user, '.');
  char* mac = until ? strchr(until + 1, '.') : nullptr;
  if (!mac) return DENIED;
  *mac++ = '\0';
  char expected[TOKEN_LEN + 1];
  if (!credentialMac(token, text, expected) || !sameToken(mac, strlen(mac), expected)) return DENIED;
  *until++ = '\0';
  if (!validUser(user)) return DENIED;
  char* end = nullptr;
  unsigned long ends = strtoul(until, &end, 10);
  if (!isdigit((unsigned char)*until) || *end) return DENIED;

  if (now() >= ends) return EXPIRED;
  bool revoked = false;
  portENTER_CRITICAL(&s_authMux);
  if (strcmp(user, "pair") == 0) revoked = ends <= _pairRevoked;
  for (uint8_t i = 0; i < _revokedCount && !revoked; i++) {
    revoked = ends <= _revoked[i].until && strcmp(user, _revoked[i].user) == 0;
  }
  portEXIT_CRITICAL(&s_authMux);
  return revoked ? REVOKED : OK;
}

String IoTLocalAuth::pairingToken(uint32_t* until) const {
  if (!_strict || _claimed) return token();
  uint32_t ends = now() + PAIRING_SECONDS;
  if (ends <= _pairRevoked) ends = _pairRevoked + 1;
  char text[4 + 5 + 10 + 1];
  char mac[TOKEN_LEN + 1];
  snprintf(text, sizeof(text), "lc1.pair.%lu", (unsigned long)ends);
  if (!credentialMac(token().c_str(), text, mac)) return String();
  if (until) *until = ends;
  return String(text) + "." + mac;
}

void IoTLocalAuth::parseRevoked(const String& list) {
  static Revoked next[MAX_REVOKED];  // one task at a time (begin, then the network task)
  uint8_t n = 0;
  int from = 0;
  while (from < (int)list.length()) {
    int comma = list.indexOf(',', from);
    if (comma < 0) comma = list.length();
    int colon = list.indexOf(':', from);
    if (colon > from && colon < comma && colon - from <= (int)MAX_USER) {
      Revoked r;
      strlcpy(r.user, list.substring(from, colon).c_str(), sizeof(r.user));
      r.until = strtoul(list.substring(colon + 1, comma).c_str(), nullptr, 10);
      if (n < MAX_REVOKED) {
        next[n++] = r;
      } else {
        // Full: drop the one that ends first (it expires soonest anyway)
        uint8_t low = 0;
        for (uint8_t i = 1; i < n; i++) if (next[i].until < next[low].until) low = i;
        if (r.until > next[low].until) next[low] = r;
      }
    }
    from = comma + 1;
  }
  portENTER_CRITICAL(&s_authMux);
  memcpy(_revoked, next, sizeof(Revoked) * n);
  _revokedCount = n;
  portEXIT_CRITICAL(&s_authMux);
}

bool IoTLocalAuth::setRevoked(IoTStorage& storage, const String& list) {
  if (storage.loadString("loc_revoked") == list) return false;
  // Whoever is new on the list may also have paired at the device itself: end
  // those credentials too. The others pair again or ask the server.
  uint32_t newest = _pairRevoked;
  int from = 0;
  while (from < (int)list.length()) {
    int comma = list.indexOf(',', from);
    if (comma < 0) comma = list.length();
    int colon = list.indexOf(':', from);
    uint32_t until = strtoul(list.substring(colon + 1, comma).c_str(), nullptr, 10);
    if (until > newest) newest = until;
    from = comma + 1;
  }
  if (newest != _pairRevoked) {
    storage.saveUInt64("loc_pair", newest);
    _pairRevoked = newest;
  }
  storage.saveString("loc_revoked", list);
  parseRevoked(list);
  return true;
}

void IoTLocalAuth::setStrict(IoTStorage& storage, bool strict) {
  if (_strict == strict) return;
  storage.saveBool("loc_strict", strict);
  _strict = strict;
}

void IoTLocalAuth::noteTime(IoTStorage& storage, uint32_t now) {
  // May also go back: a wrong time from a phone must not lock people out for good
  _lastTime = now;
  storage.saveLastTime(now);
}
