// Test program: do the image port and the control port work at the same time?
//
// The board connects to its own servers through the loopback address, so the
// test needs no WiFi. It does not measure the WiFi data rate.

#include <Arduino.h>
#include <WiFi.h>
#include <lwip/sockets.h>

#include "cam.h"
#include "capture.h"
#include "control_server.h"
#include "stream_server.h"

static int failures = 0;

static void report(const char *name, bool passed) {
  Serial.printf("  [%s] %s\n", passed ? " ok " : "FAIL", name);
  if (!passed) failures++;
}

static int openSocket(uint16_t port, const char *request) {
  const int s = socket(AF_INET, SOCK_STREAM, 0);
  if (s < 0) return -1;
  timeval limit = {8, 0};
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof(limit));
  sockaddr_in address = {};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (connect(s, reinterpret_cast<sockaddr *>(&address), sizeof(address)) != 0 ||
      send(s, request, strlen(request), 0) != static_cast<int>(strlen(request))) {
    close(s);
    return -1;
  }
  return s;
}

// Returns the start of the answer: the status line and a short body.
static String ask(uint16_t port, const char *method, const char *path) {
  char request[200];
  snprintf(request, sizeof(request),
           "%s %s HTTP/1.1\r\nHost: test\r\nContent-Length: 0\r\n\r\n", method,
           path);
  const int s = openSocket(port, request);
  if (s < 0) return String("no connection");
  String answer;
  char buffer[256];
  for (;;) {
    const int got = recv(s, buffer, sizeof(buffer) - 1, 0);
    if (got <= 0) break;
    buffer[got] = '\0';
    answer += buffer;
    const int body = answer.indexOf("\r\n\r\n");
    const int field = answer.indexOf("Content-Length: ");
    if (body >= 0 && field >= 0 &&
        static_cast<int>(answer.length()) >=
            body + 4 + answer.substring(field + 16).toInt()) {
      break;
    }
  }
  close(s);
  return answer;
}

static bool readBytes(int s, uint8_t *out, size_t length) {
  while (length > 0) {
    const int got = recv(s, out, length, 0);
    if (got <= 0) return false;
    out += got;
    length -= got;
  }
  return true;
}

static bool readLine(int s, String &out) {
  out = "";
  char c = 0;
  while (readBytes(s, reinterpret_cast<uint8_t *>(&c), 1)) {
    if (c == '\n') return true;
    if (c != '\r') out += c;
    if (out.length() > 200) return false;
  }
  return false;
}

struct Frame {
  bool ok;
  int width;
  int height;
};

// Reads the image size from the JPEG header (the SOF0 marker).
static void readSize(const uint8_t *data, size_t length, Frame &frame) {
  size_t i = 2;
  while (i + 9 < length && data[i] == 0xFF) {
    if (data[i + 1] == 0xC0) {
      frame.height = data[i + 5] << 8 | data[i + 6];
      frame.width = data[i + 7] << 8 | data[i + 8];
      return;
    }
    i += 2 + (data[i + 2] << 8 | data[i + 3]);
  }
}

static Frame readFrame(int s, uint8_t *buffer, size_t size) {
  Frame frame = {};
  String text;
  size_t length = 0;
  for (;;) {
    if (!readLine(s, text)) return frame;
    if (text.startsWith("Content-Length: ")) length = text.substring(16).toInt();
    if (text.isEmpty() && length > 0) break;
  }
  if (length > size || !readBytes(s, buffer, length)) return frame;
  frame.ok = buffer[0] == 0xFF && buffer[1] == 0xD8 &&
             buffer[length - 2] == 0xFF && buffer[length - 1] == 0xD9;
  readSize(buffer, length, frame);
  return frame;
}

static bool waitForNoClient() {
  for (int i = 0; i < 110; i++) {
    if (!streamStatus().active) return true;
    delay(100);
  }
  return false;
}

static const char *STREAM_REQUEST = "GET /stream HTTP/1.1\r\nHost: test\r\n\r\n";

static void testServers(uint8_t *buffer, size_t size) {
  report("GET /status answers",
         ask(CONTROL_PORT, "GET", "/status").indexOf("\"active\":false") > 0);
  report("an incorrect value is refused",
         ask(CONTROL_PORT, "POST", "/set?quality=12&size=800x600")
             .startsWith("HTTP/1.1 400"));
  report("an unknown setting is refused",
         ask(CONTROL_PORT, "POST", "/set?color=1").startsWith("HTTP/1.1 400"));

  int s = openSocket(STREAM_PORT, STREAM_REQUEST);
  int good = 0;
  uint32_t start = millis();
  for (int i = 0; i < 100 && s >= 0; i++) good += readFrame(s, buffer, size).ok;
  const float rate = good * 1000.0f / (millis() - start);
  Serial.printf("stream: %d of 100 frames complete, %.1f frames/s\n", good, rate);
  report("the image port sends complete JPEG frames", good == 100);

  start = millis();
  const String busy = ask(CONTROL_PORT, "GET", "/status");
  Serial.printf("status during the stream: %lu ms\n",
                static_cast<unsigned long>(millis() - start));
  report("the control port answers during the stream",
         busy.indexOf("\"active\":true") > 0);
  report("a second stream client gets 503",
         ask(STREAM_PORT, "GET", "/stream").startsWith("HTTP/1.1 503"));
  report("the first stream client continues",
         s >= 0 && readFrame(s, buffer, size).ok);

  for (const char *name : {"640x480", "2048x1536", "1024x768"}) {
    char path[64];
    snprintf(path, sizeof(path), "/set?size=%s&quality=12", name);
    const bool set = ask(CONTROL_PORT, "POST", path).startsWith("HTTP/1.1 200");
    Frame frame = {};
    char seen[16] = "";
    for (int i = 0; i < 20 && s >= 0 && strcmp(seen, name) != 0; i++) {
      frame = readFrame(s, buffer, size);
      snprintf(seen, sizeof(seen), "%dx%d", frame.width, frame.height);
    }
    Serial.printf("set %s: the stream has %s\n", name, seen);
    report("the size changes during the stream",
           set && frame.ok && strcmp(seen, name) == 0);
  }

  if (s >= 0) close(s);
  report("the camera sees that the client disconnected", waitForNoClient());
  s = openSocket(STREAM_PORT, STREAM_REQUEST);
  report("a new client can connect", s >= 0 && readFrame(s, buffer, size).ok);

  // This client stays connected but reads nothing.
  start = millis();
  const bool released = waitForNoClient();
  Serial.printf("a client that reads nothing: released after %.1f s\n",
                (millis() - start) / 1000.0f);
  report("a client that stops is disconnected (below 11 s)", released);
  if (s >= 0) close(s);
  delay(1000);  // the network layer releases the memory of the connection

  const uint32_t heap = ESP.getFreeHeap();
  bool all = true;
  for (int i = 0; i < 20; i++) {
    s = openSocket(STREAM_PORT, STREAM_REQUEST);
    all = s >= 0 && readFrame(s, buffer, size).ok && all;
    if (s >= 0) close(s);
    all = waitForNoClient() && all;
  }
  delay(1000);
  const int32_t lost = heap - ESP.getFreeHeap();
  Serial.printf("20 connections: %ld bytes of memory lost\n",
                static_cast<long>(lost));
  report("20 connections one after another", all && lost < 2048);
  Serial.printf("camera errors: %lu\n",
                static_cast<unsigned long>(captureStatus().errors));
}

void setup() {
  Serial.begin(115200);
  WiFi.mode(WIFI_STA);  // starts the network layer, connects to nothing
  report("the camera starts", camStart());
  report("the capture task starts", captureStart());
  report("the control port starts", controlServerStart());
  report("the image port starts", streamServerStart());
}

void loop() {
  static const int startFailures = failures;
  failures = startFailures;
  constexpr size_t SIZE = 1024 * 1024;
  static uint8_t *buffer = static_cast<uint8_t *>(ps_malloc(SIZE));
  Serial.println("\nBEGIN servers");
  report("the start had no error", startFailures == 0 && buffer != nullptr);
  if (failures == 0) testServers(buffer, SIZE);
  Serial.println(failures == 0 ? "RESULT: PASS" : "RESULT: FAIL");
  delay(5000);
}
