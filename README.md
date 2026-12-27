# HttpOta

`HttpOta` checks a plain-text update endpoint and applies a firmware binary
from a second URL on ESP32 or ESP8266. The check endpoint must return the latest version as its
first line. It can also return a SHA-256 checksum on the second line:

```text
1.2.3
0123456789abcdef...
```

Alternatively, the check endpoint can return the checksum in an `X-SHA256`
header. If neither is supplied, the firmware response must include an
`X-SHA256` header.

The firmware is streamed to the OTA partition, SHA-256 checked before
finalization, and then validated by the platform Update library. The device
reboots automatically after a successful update unless `setAutoReboot(false)`
is used.

```cpp
HttpOta ota;

void setup() {
  HttpOtaConfig config("server", 3000);
  config.currentVersion = "1.0.0";
  config.checkIntervalMs = 60000;
  config.requestTimeoutMs = 15000;
  config.autoReboot = true;
  ota.begin(config);
}

void loop() {
  ota.loop();
}
```
