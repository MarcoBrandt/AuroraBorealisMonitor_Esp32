#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <time.h>

#include "AuroraFeed.h"
#include "NoaaTrustRoots.h"
#if __has_include("Settings.h")
#include "Settings.h"
#else
#include "Settings.example.h"
#endif

constexpr char FeedUrl[] = "https://services.swpc.noaa.gov/json/planetary_k_index_1m.json";
constexpr uint32_t RetryMs = 60'000;
constexpr uint32_t ReconnectMs = 20'000;
constexpr uint32_t HttpTimeoutMs = 6'000;
constexpr uint32_t MaxTransferMs = 20'000;
constexpr int64_t MinClock = 1'735'689'600;  // 2025-01-01 UTC
static_assert(PollMinutes >= 1 && PollMinutes <= 1440, "Invalid poll interval");
static_assert(AlertKp >= 0 && AlertKp <= 9, "Invalid alert level");

aurora::Reading lastReading;
uint32_t lastAttempt, nextPollDelay, lastConnect;
bool wasConnected = false;
bool firstPoll = true;

class FeedSink : public Stream {
 public:
  explicit FeedSink(int64_t now) : feed_(now), started_(millis()) {}
  size_t write(uint8_t c) override { return write(&c, 1); }
  size_t write(const uint8_t* bytes, size_t len) override {
    if (millis() - started_ >= MaxTransferMs) return 0;
    for (size_t i = 0; i < len; ++i) {
      if (!feed_.push(bytes[i])) return i;
    }
    return len;
  }
  int available() override { return 0; }
  int read() override { return -1; }
  int peek() override { return -1; }
  bool result(aurora::Reading& out) const { return feed_.result(out); }

 private:
  aurora::Feed feed_;
  uint32_t started_;
};

bool fetchReading(aurora::Reading& out) {
  WiFiClientSecure tls;
  tls.setCACert(NoaaTrustRoots);
  tls.setHandshakeTimeout(8);
  HTTPClient http;
  http.setConnectTimeout(HttpTimeoutMs);
  http.setTimeout(HttpTimeoutMs);
  http.setReuse(false);
  if (!http.begin(tls, FeedUrl)) return false;

  bool ok = false;
  const int code = http.GET();
  if (code == HTTP_CODE_OK && http.getSize() != 0 &&
      http.getSize() <= static_cast<int>(aurora::MaxFeedBytes)) {
    FeedSink sink(time(nullptr));
    const int written = http.writeToStream(&sink);
    ok = written > 0 && sink.result(out) && aurora::fresh(out, time(nullptr));
    if (!ok) Serial.printf("NOAA response was stale, invalid or incomplete (transfer %d).\n", written);
  } else {
    Serial.printf("NOAA HTTP error or unexpected size: %d / %d\n", code, http.getSize());
  }
  http.end();
  return ok;
}

void setup() {
  Serial.begin(115200);
  pinMode(LedPin, OUTPUT);
  digitalWrite(LedPin, !LedActiveHigh);
  if (std::strcmp(WifiSsid, "YOUR_WIFI_SSID") == 0 || !WifiSsid[0]) {
    Serial.println("Set Wi-Fi credentials in Esp32_Aurora/Settings.h and upload again.");
    return;
  }
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(WifiSsid, WifiPassword);
  lastConnect = millis();
  Serial.println("Connecting to Wi-Fi.");
}

void loop() {
  if (std::strcmp(WifiSsid, "YOUR_WIFI_SSID") == 0 || !WifiSsid[0]) {
    delay(250);
    return;
  }
  const uint32_t now = millis();
  const bool connected = WiFi.status() == WL_CONNECTED;
  if (connected != wasConnected) {
    wasConnected = connected;
    if (connected) {
      configTime(0, 0, "pool.ntp.org", "time.cloudflare.com");
      firstPoll = true;
      Serial.println("Wi-Fi connected; waiting for UTC if needed.");
    } else {
      lastConnect = now;
      Serial.println("Wi-Fi disconnected.");
    }
  }
  if (!connected && now - lastConnect >= ReconnectMs) {
    lastConnect = now;
    WiFi.reconnect();
  }
  if (connected && time(nullptr) >= MinClock && (firstPoll || now - lastAttempt >= nextPollDelay)) {
    firstPoll = false;
    aurora::Reading reading;
    if (fetchReading(reading)) {
      if (reading.utc >= lastReading.utc) lastReading = reading;
      nextPollDelay = PollMinutes * 60'000UL;
      Serial.printf("NOAA estimated planetary Kp: %.2f (alert threshold %.2f)\n", reading.kp, AlertKp);
    } else {
      nextPollDelay = RetryMs;
    }
    lastAttempt = millis();
  }
  // Pulse the existing LED for as long as a fresh reading exceeds the threshold.
  const bool on = aurora::fresh(lastReading, time(nullptr)) && lastReading.kp >= AlertKp &&
                  millis() % 2000 < 200;
  digitalWrite(LedPin, on == LedActiveHigh ? HIGH : LOW);
  delay(25);
}
