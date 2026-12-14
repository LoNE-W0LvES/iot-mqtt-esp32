/**
 * IoTLocalAuth: per-device secrets for local access, derived from the device key
 *
 * The device and the server compute the same values from the device key, so
 * nothing extra is sent or stored on the server:
 *
 *   localToken = lowercase hex of the first 16 bytes of
 *                HMAC-SHA256(deviceKey, "iothub-local-v1")       (32 chars)
 *                With a token number n > 0 the text is "iothub-local-v1:<n>"
 *   apPassword = 12 chars, ALPHABET[h[i] & 31] for i = 0..11, where
 *                h = HMAC-SHA256(deviceKey, "iothub-ap-v1") and
 *                ALPHABET = "abcdefghijkmnpqrstuvwxyz23456789"
 *
 * The local REST API (IoTWebServer) needs the token in
 * "Authorization: Bearer <token>" or "X-Local-Token: <token>". The setup
 * access point uses the AP password (WPA2).
 *
 * Personal credentials: a phone doesn't get the token itself but
 *
 *   lc1.<user>.<until>.<mac>     mac = lowercase hex of the first 16 bytes of
 *                                HMAC-SHA256(localToken, "lc1.<user>.<until>")
 *
 * user: 1-32 letters, digits, - or _. until: Unix seconds. The server makes
 * them (about a week), and the device checks them without internet. It refuses
 * one after its time, and a person's credentials once the server lists them as
 * revoked ("revoked" in sys/set). With "localStrict" the plain token is refused.
 *
 * The server raises the token number when someone loses access to the device
 * ("localRev" in sys/set), so a token kept on their phone stops working. The
 * number is in flash (IoTStorage::localRev); the AP password has no number.
 *
 * After an offline claim (IoTStorage::saveClaim) the token comes from the key
 * the owner's phone made, without a number, until the server has handled it.
 *
 * Without a device key yet, a random token and AP password are made once and
 * kept in flash (keys "loc_token", "loc_appass") until a key arrives.
 * Call load() again after the key changes (IoTProvision::onProvisioned).
 *
 * Thread-safe: load() may run in one task while the web server checks tokens
 * in another.
 */

#ifndef IOT_LOCAL_AUTH_H
#define IOT_LOCAL_AUTH_H

#include <Arduino.h>

class IoTStorage;

class IoTLocalAuth {
public:
  static constexpr size_t TOKEN_LEN = 32;
  static constexpr size_t AP_PASSWORD_LEN = 12;

  /** Derive both values from a device key. out buffers: TOKEN_LEN + 1 / AP_PASSWORD_LEN + 1. */
  static bool deriveToken(const String& deviceKey, char* out, uint32_t rev = 0);
  static bool deriveApPassword(const String& deviceKey, char* out);

  /** (Re)load from the device key in storage, or the saved random fallback */
  void load(IoTStorage& storage);
  bool loaded() const { return _loaded; }
  /** Values come from the device key (false = random fallback) */
  bool fromKey() const { return _fromKey; }

  /** Copies (safe to keep). Empty before load(). */
  String token() const;
  String apPassword() const;

  enum Result : uint8_t { DENIED, OK, EXPIRED, REVOKED };
  /** Plain token (unless strict) or personal credential. EXPIRED and REVOKED
   *  only for genuine credentials. */
  Result check(const char* candidate, size_t len) const;

  /** For GET /pair: the plain token, or when strict a credential for a week */
  String pairingToken(uint32_t* until = nullptr) const;

  static constexpr size_t MAX_USER = 32;
  static constexpr size_t MAX_REVOKED = 32;
  static constexpr uint32_t PAIRING_SECONDS = 7UL * 86400UL;
  static bool validUser(const char* user);

  /** "user:until,..." replaces the list. True if it changed. */
  bool setRevoked(IoTStorage& storage, const String& list);
  /** Refuse the plain token: phones need personal credentials */
  void setStrict(IoTStorage& storage, bool strict);
  /** A trusted time (Unix s). Without a clock, credentials that ended before it are still refused. */
  void noteTime(IoTStorage& storage, uint32_t now);

private:
  char _token[TOKEN_LEN + 1] = {0};
  char _apPass[AP_PASSWORD_LEN + 1] = {0};
  bool _loaded = false;
  bool _fromKey = false;
  bool _strict = false;
  bool _claimed = false;    // the token is the claimer's own key
  uint32_t _lastTime = 0;
  uint32_t _pairRevoked = 0;  // same rule as _revoked, for credentials from /pair
  struct Revoked { char user[MAX_USER + 1]; uint32_t until; };
  Revoked _revoked[MAX_REVOKED];
  uint8_t _revokedCount = 0;

  bool sameToken(const char* candidate, size_t len, const char* token) const;
  static bool credentialMac(const char* token, const char* text, char* out);
  void parseRevoked(const String& list);
  uint32_t now() const;
  void set(const char* token, const char* apPass, bool fromKey, bool claimed);
};

#endif  // IOT_LOCAL_AUTH_H
