#include "HttpOta.h"

#include <cstring>

#if defined(ARDUINO_ARCH_ESP8266)
#include <ESP8266HTTPClient.h>
#include <ESP8266WiFi.h>
#include <Updater.h>
#include <bearssl/bearssl.h>
#else
#include <HTTPClient.h>
#include <Update.h>
#include <mbedtls/sha256.h>
#include <WiFi.h>
#endif

namespace {
#if defined(ARDUINO_ARCH_ESP8266)
// Keep the OTA function below ESP8266's small task stack limit.
constexpr size_t kReadBufferSize = 1024;
#else
constexpr size_t kReadBufferSize = 4096;
#endif
constexpr size_t kSha256HexLength = 64;

#if defined(ARDUINO_ARCH_ESP8266)
constexpr uint32_t kRtcPendingUpdateOffset = 32;
constexpr uint32_t kRtcPendingUpdateMagic = 0x41544F48;

struct RtcPendingUpdate {
  uint32_t magic;
  uint32_t versionLength;
  uint32_t clientIdLength;
  char version[65];
  char clientId[65];
};

static_assert(sizeof(RtcPendingUpdate) % sizeof(uint32_t) == 0,
              "RTC pending update structure must be 4-byte aligned");
#endif

#if defined(ARDUINO_ARCH_ESP8266)
using Sha256Context = br_sha256_context;

void sha256Init(Sha256Context& context) {
  br_sha256_init(&context);
}

void sha256Update(Sha256Context& context, const uint8_t* data,
                  size_t length) {
  br_sha256_update(&context, data, length);
}

void sha256Finish(Sha256Context& context, uint8_t hash[32]) {
  br_sha256_out(&context, hash);
}
#else
using Sha256Context = mbedtls_sha256_context;

void sha256Init(Sha256Context& context) {
  mbedtls_sha256_init(&context);
  mbedtls_sha256_starts(&context, 0);
}

void sha256Update(Sha256Context& context, const uint8_t* data,
                  size_t length) {
  mbedtls_sha256_update(&context, data, length);
}

void sha256Finish(Sha256Context& context, uint8_t hash[32]) {
  mbedtls_sha256_finish(&context, hash);
  mbedtls_sha256_free(&context);
}
#endif

void abortUpdate() {
#if defined(ARDUINO_ARCH_ESP8266)
  Update.end(false);
#else
  Update.abort();
#endif
}

String sha256ToHex(const uint8_t hash[32]) {
  static const char kHex[] = "0123456789abcdef";
  String result;
  result.reserve(kSha256HexLength);
  for (size_t i = 0; i < 32; ++i) {
    result += kHex[hash[i] >> 4];
    result += kHex[hash[i] & 0x0f];
  }
  return result;
}

String jsonEscape(const String& value) {
  String escaped;
  escaped.reserve(value.length() + 8);
  for (size_t i = 0; i < value.length(); ++i) {
    const char c = value.charAt(i);
    if (c == '"' || c == '\\') {
      escaped += '\\';
      escaped += c;
    } else if (c == '\b') {
      escaped += "\\b";
    } else if (c == '\f') {
      escaped += "\\f";
    } else if (c == '\n') {
      escaped += "\\n";
    } else if (c == '\r') {
      escaped += "\\r";
    } else if (c == '\t') {
      escaped += "\\t";
    } else if (static_cast<uint8_t>(c) < 0x20) {
      static const char kHex[] = "0123456789abcdef";
      const uint8_t byte = static_cast<uint8_t>(c);
      escaped += "\\u00";
      escaped += kHex[byte >> 4];
      escaped += kHex[byte & 0x0f];
    } else {
      escaped += c;
    }
  }
  return escaped;
}
}  // namespace

HttpOtaConfig::HttpOtaConfig(const String& clientId, const String& host, uint16_t port)
    : clientId(clientId),
      checkIntervalMs(60000),
      requestTimeoutMs(15000),
      autoReboot(true) {
  if (host.isEmpty()) {
    return;
  }

  String baseUrl = "http://" + host;
  if (port != 80) {
    baseUrl += ":" + String(port);
  }
  checkUrl = baseUrl + "/update/version";
  firmwareUrl = baseUrl + "/update/firmware.bin";
  reportUrl = baseUrl + "/update/report";
}

HttpOta::HttpOta()
    : _config("", ""),
      _lastCheckMs(0),
      _configured(false),
      _lastResult(HttpOtaResult::NotConfigured) {}

bool HttpOta::begin(const HttpOtaConfig& config) {
  _config = config;
  _configured = !_config.checkUrl.isEmpty() &&
                !_config.firmwareUrl.isEmpty() &&
                !_config.currentVersion.isEmpty();
  _lastCheckMs = millis() - _config.checkIntervalMs;
  _lastError = "";
  _lastResult = _configured ? HttpOtaResult::NoUpdate
                             : HttpOtaResult::NotConfigured;
  return _configured;
}

bool HttpOta::begin(const String& checkUrl, const String& firmwareUrl,
                    const String& currentVersion,
                    uint32_t checkIntervalMs) {
  HttpOtaConfig config("", "localhost");
  config.checkUrl = checkUrl;
  config.firmwareUrl = firmwareUrl;
  config.currentVersion = currentVersion;
  config.checkIntervalMs = checkIntervalMs;
  return begin(config);
}

void HttpOta::setCheckUrl(const String& url) {
  _config.checkUrl = url;
  _configured = !_config.checkUrl.isEmpty() &&
                !_config.firmwareUrl.isEmpty() &&
                !_config.currentVersion.isEmpty();
}

void HttpOta::setFirmwareUrl(const String& url) {
  _config.firmwareUrl = url;
  _configured = !_config.checkUrl.isEmpty() &&
                !_config.firmwareUrl.isEmpty() &&
                !_config.currentVersion.isEmpty();
}

void HttpOta::setReportUrl(const String& url) {
  _config.reportUrl = url;
}

void HttpOta::setClientId(const String& id) {
  _config.clientId = id;
}

void HttpOta::setCurrentVersion(const String& version) {
  _config.currentVersion = version;
  _configured = !_config.checkUrl.isEmpty() &&
                !_config.firmwareUrl.isEmpty() &&
                !_config.currentVersion.isEmpty();
}

void HttpOta::setCheckInterval(uint32_t intervalMs) {
  _config.checkIntervalMs = intervalMs;
}

void HttpOta::setRequestTimeout(uint32_t timeoutMs) {
  _config.requestTimeoutMs = timeoutMs;
}

void HttpOta::setAutoReboot(bool enabled) {
  _config.autoReboot = enabled;
}

bool HttpOta::updateIsDue() const {
  if (!_configured) {
    return false;
  }
  return static_cast<uint32_t>(millis() - _lastCheckMs) >=
         _config.checkIntervalMs;
}

void HttpOta::loop() {
  if (!_configured) {
    return;
  }
  if (static_cast<uint32_t>(millis() - _lastCheckMs) >=
      _config.checkIntervalMs) {
    checkNow();
  }
}

HttpOtaResult HttpOta::checkNow() {
  _lastCheckMs = millis();
  if (!_configured) {
    setError(HttpOtaResult::NotConfigured, "OTA is not configured");
    return _lastResult;
  }
  if (WiFi.status() != WL_CONNECTED) {
    setError(HttpOtaResult::CheckFailed, "WiFi is not connected");
    return _lastResult;
  }

#if defined(ARDUINO_ARCH_ESP8266)
  reportPendingUpdate();
#endif

  String latestVersion;
  String expectedSha256;
  HttpOtaResult result = fetchLatestVersion(latestVersion, expectedSha256);
  if (result != HttpOtaResult::NoUpdate) {
    reportUpdate(_config.currentVersion, result);
    return result;
  }
  if (latestVersion == _config.currentVersion) {
    _lastError = "";
    reportUpdate(_config.currentVersion, HttpOtaResult::NoUpdate);
    return HttpOtaResult::NoUpdate;
  }

  result = downloadAndApply(expectedSha256);
  if (result == HttpOtaResult::UpdateApplied) {
    _config.currentVersion = latestVersion;
#if defined(ARDUINO_ARCH_ESP8266)
    if (!storePendingUpdate(latestVersion)) {
      _lastError = "Update applied but pending report could not be stored";
    } else {
      _lastError = "";
    }
#else
    if (!reportUpdate(latestVersion, result)) {
      _lastError = "Update applied but success report failed";
    } else {
      _lastError = "";
    }
#endif
    if (_config.autoReboot) {
      ESP.restart();
    }
  } else {
    reportUpdate(_config.currentVersion, result);
  }
  return result;
}

HttpOtaResult HttpOta::fetchLatestVersion(String& version,
                                          String& sha256) {
  HTTPClient http;
#if defined(ARDUINO_ARCH_ESP8266)
  WiFiClient wifiClient;
  http.begin(wifiClient, _config.checkUrl);
#else
  http.begin(_config.checkUrl);
#endif
  const char* responseHeaders[] = {"X-SHA256"};
  if (!_config.clientId.isEmpty()) {
    http.addHeader("X-Client-ID", _config.clientId);
  }
  http.collectHeaders(responseHeaders, 1);
  http.setTimeout(_config.requestTimeoutMs);

  const int status = http.GET();
  if (status != HTTP_CODE_OK) {
    http.end();
    setError(HttpOtaResult::CheckFailed,
             "Update check failed with HTTP " + String(status));
    return _lastResult;
  }

  String body = http.getString();
  sha256 = normalizeSha256(http.header("X-SHA256"));
  http.end();
  body.trim();

  const int newline = body.indexOf('\n');
  if (newline >= 0) {
    version = body.substring(0, newline);
    version.trim();
    if (sha256.isEmpty()) {
      sha256 = normalizeSha256(body.substring(newline + 1));
    }
  } else {
    version = body;
  }

  if (version.isEmpty()) {
    setError(HttpOtaResult::CheckFailed,
             "Update check returned an empty version");
    return _lastResult;
  }
  if (!sha256.isEmpty() && !isValidSha256(sha256)) {
    setError(HttpOtaResult::CheckFailed,
             "Update check returned an invalid SHA-256");
    return _lastResult;
  }

  _lastResult = HttpOtaResult::NoUpdate;
  _lastError = "";
  return _lastResult;
}

HttpOtaResult HttpOta::downloadAndApply(const String& sha256) {
  HTTPClient http;
#if defined(ARDUINO_ARCH_ESP8266)
  WiFiClient wifiClient;
  http.begin(wifiClient, _config.firmwareUrl);
#else
  http.begin(_config.firmwareUrl);
#endif
  const char* responseHeaders[] = {"X-SHA256"};
  if (!_config.clientId.isEmpty()) {
    http.addHeader("X-Client-ID", _config.clientId);
  }
  http.collectHeaders(responseHeaders, 1);
  http.setTimeout(_config.requestTimeoutMs);

  const int status = http.GET();
  if (status != HTTP_CODE_OK) {
    http.end();
    setError(HttpOtaResult::DownloadFailed,
             "Firmware download failed with HTTP " + String(status));
    return _lastResult;
  }

  const int contentLength = http.getSize();
  String expectedSha256 = sha256;
  if (expectedSha256.isEmpty()) {
    expectedSha256 =
        normalizeSha256(http.header("X-SHA256"));
  }
  if (!isValidSha256(expectedSha256)) {
    http.end();
    setError(HttpOtaResult::CheckFailed,
             "A valid X-SHA256 checksum is required");
    return _lastResult;
  }
  if (contentLength <= 0) {
    http.end();
    setError(HttpOtaResult::DownloadFailed,
             "Firmware response has no content length");
    return _lastResult;
  }

  if (!Update.begin(contentLength)) {
    http.end();
    setError(HttpOtaResult::InvalidFirmware,
             "Unable to start OTA partition update");
    return _lastResult;
  }

  Sha256Context hashContext;
  sha256Init(hashContext);

  uint8_t buffer[kReadBufferSize];
  size_t received = 0;
  bool readFailed = false;
  Stream* stream = http.getStreamPtr();
  while (received < static_cast<size_t>(contentLength)) {
    const size_t remaining =
        static_cast<size_t>(contentLength) - received;
    const size_t requested =
        remaining < kReadBufferSize ? remaining : kReadBufferSize;
    const size_t count = stream->readBytes(buffer, requested);
    if (count == 0) {
      readFailed = true;
      break;
    }
    if (Update.write(buffer, count) != count) {
      readFailed = true;
      break;
    }
    sha256Update(hashContext, buffer, count);
    received += count;
#if defined(ARDUINO_ARCH_ESP8266)
    yield();
#endif
  }

  uint8_t actualHash[32];
  sha256Finish(hashContext, actualHash);

  if (readFailed || received != static_cast<size_t>(contentLength)) {
    abortUpdate();
    http.end();
    setError(HttpOtaResult::DownloadFailed,
             "Firmware download was incomplete");
    return _lastResult;
  }
  if (!compareSha256(expectedSha256, actualHash)) {
    abortUpdate();
    http.end();
    setError(HttpOtaResult::HashMismatch,
             "Firmware SHA-256 mismatch: expected " + expectedSha256 +
                 ", got " + sha256ToHex(actualHash));
    return _lastResult;
  }
  if (!Update.end(true)) {
    abortUpdate();
    http.end();
    setError(HttpOtaResult::InvalidFirmware,
             "The platform rejected the firmware image");
    return _lastResult;
  }

  http.end();
  _lastResult = HttpOtaResult::UpdateApplied;
  _lastError = "";
  return _lastResult;
}

bool HttpOta::reportUpdate(const String& version,
                           HttpOtaResult result) {
  return reportUpdate(version, result, reportClientId());
}

bool HttpOta::reportUpdate(const String& version,
                           HttpOtaResult result,
                           const String& clientId) {
  if (_config.reportUrl.isEmpty()) {
    return true;
  }

  HTTPClient http;
#if defined(ARDUINO_ARCH_ESP8266)
  WiFiClient wifiClient;
  http.begin(wifiClient, _config.reportUrl);
#else
  http.begin(_config.reportUrl);
#endif
  http.setTimeout(_config.requestTimeoutMs);
  http.addHeader("Content-Type", "application/json");

  String resultName;
  if (result == HttpOtaResult::UpdateApplied) {
    resultName = "update-applied";
  } else if (result == HttpOtaResult::NoUpdate) {
    resultName = "no-update";
  } else {
    resultName = "error";
  }

  String body = "{\"result\":\"" + resultName + "\",\"clientId\":\"" +
                jsonEscape(clientId) + "\"";
  if (!version.isEmpty()) {
    body += ",\"version\":\"" + jsonEscape(version) + "\"";
  }
  body += "}";
  const int status = http.POST(body);
  http.end();
  return status == HTTP_CODE_OK || status == HTTP_CODE_CREATED;
}

String HttpOta::reportClientId() const {
  if (!_config.clientId.isEmpty()) {
    return _config.clientId;
  }
#if defined(ARDUINO_ARCH_ESP8266)
  return String(ESP.getChipId(), HEX);
#else
  return String(static_cast<uint32_t>(ESP.getEfuseMac()), HEX);
#endif
}

#if defined(ARDUINO_ARCH_ESP8266)
bool HttpOta::storePendingUpdate(const String& version) {
  if (_config.reportUrl.isEmpty()) {
    return true;
  }

  RtcPendingUpdate pending = {};
  pending.magic = kRtcPendingUpdateMagic;
  pending.versionLength = version.length();
  const String clientId = reportClientId();
  pending.clientIdLength = clientId.length();
  if (pending.versionLength > sizeof(pending.version) - 1 ||
      pending.clientIdLength > sizeof(pending.clientId) - 1) {
    return false;
  }

  memcpy(pending.version, version.c_str(), pending.versionLength);
  memcpy(pending.clientId, clientId.c_str(), pending.clientIdLength);
  return ESP.rtcUserMemoryWrite(
      kRtcPendingUpdateOffset,
      reinterpret_cast<uint32_t*>(&pending),
      sizeof(pending));
}

bool HttpOta::reportPendingUpdate() {
  RtcPendingUpdate pending = {};
  if (!ESP.rtcUserMemoryRead(
          kRtcPendingUpdateOffset,
          reinterpret_cast<uint32_t*>(&pending),
          sizeof(pending)) ||
      pending.magic != kRtcPendingUpdateMagic) {
    return false;
  }

  if (pending.versionLength > sizeof(pending.version) - 1 ||
      pending.clientIdLength > sizeof(pending.clientId) - 1) {
    RtcPendingUpdate cleared = {};
    ESP.rtcUserMemoryWrite(
        kRtcPendingUpdateOffset,
        reinterpret_cast<uint32_t*>(&cleared),
        sizeof(cleared));
    return false;
  }

  const String version(pending.version);
  const String clientId(pending.clientId);
  if (!reportUpdate(version, HttpOtaResult::UpdateApplied, clientId)) {
    return false;
  }

  RtcPendingUpdate cleared = {};
  ESP.rtcUserMemoryWrite(
      kRtcPendingUpdateOffset,
      reinterpret_cast<uint32_t*>(&cleared),
      sizeof(cleared));
  return true;
}
#endif

void HttpOta::setError(HttpOtaResult result, const String& message) {
  _lastResult = result;
  _lastError = message;
}

String HttpOta::normalizeSha256(const String& sha256) {
  String normalized = sha256;
  normalized.trim();
  normalized.toLowerCase();
  return normalized;
}

bool HttpOta::isValidSha256(const String& sha256) {
  if (sha256.length() != kSha256HexLength) {
    return false;
  }
  for (size_t i = 0; i < sha256.length(); ++i) {
    const char c = sha256.charAt(i);
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
      return false;
    }
  }
  return true;
}

bool HttpOta::compareSha256(const String& expected,
                            const uint8_t actual[32]) {
  return expected == sha256ToHex(actual);
}

HttpOtaResult HttpOta::getLastResult() const {
  return _lastResult;
}

const String& HttpOta::getLastError() const {
  return _lastError;
}

const String& HttpOta::getCurrentVersion() const {
  return _config.currentVersion;
}
