#pragma once

#include <Arduino.h>

/**
 * @brief Configuration values used by HttpOta.
 *
 * The host is required and is used to derive the check, firmware, and report
 * URLs. The current version is also required. The report URL is optional
 * when reporting is disabled.
 */
struct HttpOtaConfig {
  /** @brief URL that returns the latest version and optional SHA-256. */
  String checkUrl;
  /** @brief URL from which the firmware binary is downloaded. */
  String firmwareUrl;
  /** @brief Optional URL that receives successful update reports. */
  String reportUrl;
  /** @brief Optional identifier included in OTA requests. */
  String clientId;
  /** @brief Version currently installed on the device. */
  String currentVersion;
  /** @brief Delay between automatic checks, in milliseconds. */
  uint32_t checkIntervalMs;
  /** @brief HTTP request timeout, in milliseconds. */
  uint32_t requestTimeoutMs;
  /** @brief Whether to restart after a successful update. */
  bool autoReboot;

  /**
   * @brief Constructs a configuration from an OTA server host.
   *
   * The host is used to derive:
   * - http://host[:port]/update/version
   * - http://host[:port]/update/firmware.bin
   * - http://host[:port]/update/report
   *
   * The default check interval is 60 seconds, the request timeout is 15
   * seconds, automatic reboot is enabled, and the HTTP port is 80.
   *
   * @param clientId Client identifier.
   * @param host OTA server hostname or IP address without a URL scheme.
   * @param port HTTP server port. The default is port 80.
   */
  HttpOtaConfig(const String& clientId, const String& host, uint16_t port = 80);
};

/**
 * @brief Result of the most recent OTA operation.
 */
enum class HttpOtaResult {
  /** @brief No newer firmware is available. */
  NoUpdate,
  /** @brief Firmware was downloaded, verified, and applied. */
  UpdateApplied,
  /** @brief The update check request or response failed. */
  CheckFailed,
  /** @brief The firmware download was incomplete or failed. */
  DownloadFailed,
  /** @brief The downloaded firmware SHA-256 did not match. */
  HashMismatch,
  /** @brief The platform rejected the firmware image. */
  InvalidFirmware,
  /** @brief Required configuration or WiFi connectivity is missing. */
  NotConfigured
};

/**
 * @brief Performs periodic HTTP-based firmware updates on ESP32 or ESP8266.
 *
 * The class checks a text endpoint for a newer version, downloads the
 * firmware, verifies its SHA-256, applies it to the inactive OTA partition,
 * and optionally reports success and restarts.
 */
class HttpOta {
 public:
  /**
   * @brief Constructs an unconfigured OTA client.
   *
   * Call begin() before loop() or checkNow().
   */
  HttpOta();

  /**
   * @brief Configures the OTA client from a complete configuration.
   *
   * @param config Configuration containing URLs, version, interval, timeout,
   *               and reboot behavior.
   * @return true when the check URL, firmware URL, and current version are
   *         all non-empty; false otherwise.
   *
   * @note A successful begin() schedules the first automatic check
   *       immediately.
   */
  bool begin(const HttpOtaConfig& config);

  /**
   * @brief Configures the OTA client with the required URL and version values.
   *
   * The request timeout defaults to 15 seconds and automatic reboot is
   * enabled.
   *
   * @param checkUrl URL that returns the latest version and optional SHA-256.
   * @param firmwareUrl URL from which the firmware binary is downloaded.
   * @param currentVersion Version currently installed on the device.
   * @param checkIntervalMs Delay between automatic checks, in milliseconds.
   * @return true when all required string parameters are non-empty; false
   *         otherwise.
   */
  bool begin(const String& checkUrl, const String& firmwareUrl,
             const String& currentVersion, uint32_t checkIntervalMs);

  /**
   * @brief Sets the URL used to check for firmware updates.
   *
   * @param url Update-check URL.
   */
  void setCheckUrl(const String& url);

  /**
   * @brief Sets the URL from which firmware is downloaded.
   *
   * @param url Firmware binary URL.
   */
  void setFirmwareUrl(const String& url);

  /**
   * @brief Sets the optional URL used to report successful updates.
   *
   * @param url Update-report URL; pass an empty String to disable reporting.
   */
  void setReportUrl(const String& url);

  /**
   * @brief Sets the optional client identifier sent in OTA requests.
   *
   * @param id Client identifier. When empty, the platform chip ID is used.
   */
  void setClientId(const String& id);

  /**
   * @brief Sets the firmware version currently installed on the device.
   *
   * @param version Installed firmware version.
   */
  void setCurrentVersion(const String& version);

  /**
   * @brief Sets the delay between automatic update checks.
   *
   * @param intervalMs Check interval in milliseconds. A value of zero causes
   *                   a check on every loop() call.
   */
  void setCheckInterval(uint32_t intervalMs);

  /**
   * @brief Sets the timeout for update-check, firmware, and report requests.
   *
   * @param timeoutMs Request timeout in milliseconds.
   */
  void setRequestTimeout(uint32_t timeoutMs);

  /**
   * @brief Enables or disables automatic reboot after a successful update.
   *
   * @param enabled true to restart automatically; false to leave the device
   *                running after the OTA partition is updated.
   */
  void setAutoReboot(bool enabled);

  /**
   * @brief Checks whether an automatic update check is due.
   */
  bool updateIsDue() const;

  /**
   * @brief Runs scheduled update checks.
   *
   * This method performs a check when the configured interval has elapsed.
   * It is safe to call repeatedly from the Arduino loop().
   */
  void loop();

  /**
   * @brief Immediately checks for and, when available, applies an update.
   *
   * The method requires WiFi connectivity and a valid configuration. A newer
   * firmware is downloaded, SHA-256 verified, and applied to the inactive OTA
   * partition. If configured, success is reported and the device reboots.
   *
   * @return The result of the operation:
   *         - HttpOtaResult::NoUpdate when the version is current.
   *         - HttpOtaResult::UpdateApplied on success.
   *         - HttpOtaResult::CheckFailed when checking fails.
   *         - HttpOtaResult::DownloadFailed when downloading fails.
   *         - HttpOtaResult::HashMismatch when SHA-256 verification fails.
   * - HttpOtaResult::InvalidFirmware when the platform rejects the image.
   *         - HttpOtaResult::NotConfigured when configuration is incomplete.
   *
   * @note Use getLastError() for a human-readable failure description.
   */
  HttpOtaResult checkNow();

  /**
   * @brief Gets the result of the most recent OTA operation.
   *
   * @return Most recent HttpOtaResult value.
   */
  HttpOtaResult getLastResult() const;

  /**
   * @brief Gets a human-readable description of the most recent error.
   *
   * @return Reference to the last error string. The string is empty when the
   *         most recent operation succeeded or reported no update.
   */
  const String& getLastError() const;

  /**
   * @brief Gets the firmware version known to the OTA client.
   *
   * @return Reference to the configured current version. After a successful
   *         update, this is the newly applied version.
   */
  const String& getCurrentVersion() const;

 private:
  HttpOtaConfig _config;
  uint32_t _lastCheckMs;
  bool _configured;
  HttpOtaResult _lastResult;
  String _lastError;

  /**
   * @brief Requests and parses the latest version endpoint.
   *
   * @param[out] version Receives the latest firmware version.
   * @param[out] sha256 Receives the normalized SHA-256, if provided.
   * @return Check result. HttpOtaResult::NoUpdate indicates a valid response;
   *         other values indicate a check failure.
   */
  HttpOtaResult fetchLatestVersion(String& version, String& sha256);

  /**
   * @brief Downloads, verifies, and applies a firmware binary.
   *
   * @param sha256 Expected firmware SHA-256 in lowercase hexadecimal form.
   * @return UpdateApplied on success, or a download, hash, or firmware error.
   */
  HttpOtaResult downloadAndApply(const String& sha256);

  /**
   * @brief Reports a completed OTA check to the configured server.
   *
   * @param version Firmware version associated with the contact result.
   * @param result OTA check result to report.
   * @return true when reporting is disabled or the server accepted the report;
   *         false when the report request failed.
   */
  bool reportUpdate(const String& version, HttpOtaResult result);

#if defined(ARDUINO_ARCH_ESP8266)
  /**
   * @brief Stores a successful update report in RTC memory for the next boot.
   */
  bool storePendingUpdate(const String& version);

  /**
   * @brief Sends a pending successful update report after reboot.
   */
  bool reportPendingUpdate();
#endif

  /**
   * @brief Reports an OTA result using an explicit client identifier.
   */
  bool reportUpdate(const String& version, HttpOtaResult result,
                    const String& clientId);

  /**
   * @brief Gets the client identifier used in OTA reports.
   */
  String reportClientId() const;

  /**
   * @brief Records an OTA result and its human-readable error.
   *
   * @param result Result to store.
   * @param message Error description to store.
   */
  void setError(HttpOtaResult result, const String& message);

  /**
   * @brief Normalizes a SHA-256 string for comparison.
   *
   * @param sha256 SHA-256 string to normalize.
   * @return Trimmed lowercase copy of sha256.
   */
  static String normalizeSha256(const String& sha256);

  /**
   * @brief Checks whether a string is a valid SHA-256 hexadecimal value.
   *
   * @param sha256 String to validate.
   * @return true when sha256 contains exactly 64 lowercase hexadecimal
   *         characters; false otherwise.
   */
  static bool isValidSha256(const String& sha256);

  /**
   * @brief Compares an expected SHA-256 string with a computed hash.
   *
   * @param expected Expected SHA-256 in lowercase hexadecimal form.
   * @param actual Computed 32-byte SHA-256 digest.
   * @return true when the values match; false otherwise.
   */
  static bool compareSha256(const String& expected,
                            const uint8_t actual[32]);
};
