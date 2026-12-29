#include "wifi_link.h"

#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>

namespace {

constexpr uint32_t RETRY_MS = 20000;

String ssid;
String line;
uint32_t lastTry = 0;
bool connected = false;

String readStored(const char *key) {
  Preferences store;
  // The first start of a device has no "wifi" area. That is not an error.
  if (!store.begin("wifi", true)) return String();
  const String value = store.getString(key, "");
  store.end();
  return value;
}

bool writeStored(const String &name, const String &password) {
  Preferences store;
  if (!store.begin("wifi", false)) return false;
  // putString returns 0 for an empty text also, so read the values back.
  store.putString("ssid", name);
  store.putString("password", password);
  store.end();
  return readStored("ssid") == name && readStored("password") == password;
}

void connect() {
  ssid = readStored("ssid");
  lastTry = millis();
  if (ssid.isEmpty()) {
    Serial.println("wifi: not configured, run: cam-dev.sh wifi");
    return;
  }
  Serial.println("wifi: connecting");
  WiFi.disconnect();
  WiFi.begin(ssid.c_str(), readStored("password").c_str());
}

// The command is: wifi <tab> name <tab> password
void runLine(const String &text) {
  if (!text.startsWith("wifi\t")) {
    Serial.println("error: unknown command");
    return;
  }
  const int separator = text.indexOf('\t', 5);
  if (separator < 0) {
    Serial.println("wifi: FAIL, no password field");
    return;
  }
  const String name = text.substring(5, separator);
  const String password = text.substring(separator + 1);
  if (name.isEmpty() || name.length() > 32 || password.length() > 64) {
    Serial.println("wifi: FAIL, the name or the password has a wrong length");
    return;
  }
  if (!writeStored(name, password)) {
    Serial.println("wifi: FAIL, cannot write the memory");
    return;
  }
  Serial.println("wifi: saved");
  connected = false;
  connect();
}

}  // namespace

void wifiStart() {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);  // the power save mode delays the stream
  connect();
}

void wifiUpdate() {
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\n') {
      runLine(line);
      line = "";
    } else if (c != '\r' && line.length() < 128) {
      line += c;
    }
  }
  const bool now = WiFi.status() == WL_CONNECTED;
  if (now && !connected) {
    Serial.printf("wifi: connected, address %s, signal %d dBm\n",
                  WiFi.localIP().toString().c_str(), WiFi.RSSI());
  } else if (!now && connected) {
    Serial.println("wifi: disconnected");
    lastTry = millis();
  }
  connected = now;
  if (!connected && millis() - lastTry >= RETRY_MS) {
    if (!ssid.isEmpty()) {
      Serial.printf("wifi: no connection, status %d\n", WiFi.status());
    }
    connect();
  }
}
