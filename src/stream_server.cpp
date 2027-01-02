#include "stream_server.h"

#include <Arduino.h>
#include <esp_camera.h>
#include <esp_http_server.h>
#include <lwip/sockets.h>

#include <atomic>

#include "capture.h"

// The HTTP server runs its handlers in one task. A handler that sends the
// stream would block that task, and a second client would get no answer. So
// the handler gives the socket to the sender task and returns. The server
// task then sees when the client disconnects, and it can refuse a second one.

namespace {

constexpr int NO_CLIENT = -1;
constexpr uint32_t MAX_WAIT_MS = 20000;  // without a frame from the camera

httpd_handle_t server = nullptr;
TaskHandle_t sender = nullptr;
SemaphoreHandle_t senderFinished = nullptr;
std::atomic<int> clientSocket{NO_CLIENT};
std::atomic<bool> stopSender{false};

std::atomic<float> framesPerSecond{0};
std::atomic<uint32_t> frames{0};
std::atomic<uint32_t> kilobytes{0};

const char RESPONSE[] =
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: multipart/x-mixed-replace; boundary=frame\r\n"
    "Cache-Control: no-store\r\n"
    "Connection: close\r\n\r\n";

// A client that reads nothing for 5 s stops the stream. If a part of the data
// was sent before that, one more wait of 5 s follows.
bool sendAll(int socket, const char *data, size_t length) {
  while (length > 0) {
    if (stopSender) return false;
    const int sent = httpd_socket_send(server, socket, data, length, 0);
    if (sent <= 0) return false;
    data += sent;
    length -= sent;
  }
  return true;
}

bool sendFrame(int socket, const camera_fb_t *frame) {
  char header[96];
  const int length = snprintf(header, sizeof(header),
                              "--frame\r\nContent-Type: image/jpeg\r\n"
                              "Content-Length: %u\r\n\r\n",
                              static_cast<unsigned>(frame->len));
  return sendAll(socket, header, length) &&
         sendAll(socket, reinterpret_cast<const char *>(frame->buf),
                 frame->len) &&
         sendAll(socket, "\r\n", 2);
}

void sendStream(int socket) {
  uint32_t windowStart = millis();
  uint32_t windowFrames = 0;
  uint32_t bytes = 0;
  uint32_t lastFrame = millis();
  captureStartDelivery();
  bool ok = sendAll(socket, RESPONSE, sizeof(RESPONSE) - 1);
  while (ok && !stopSender) {
    camera_fb_t *frame = captureTake(200);
    if (frame == nullptr) {
      if (millis() - lastFrame >= MAX_WAIT_MS) break;
      continue;
    }
    lastFrame = millis();
    ok = sendFrame(socket, frame);
    bytes += frame->len;
    esp_camera_fb_return(frame);
    if (!ok) break;
    frames++;
    windowFrames++;
    kilobytes += bytes / 1024;
    bytes %= 1024;
    const uint32_t elapsed = millis() - windowStart;
    if (elapsed >= 2000) {
      framesPerSecond = windowFrames * 1000.0f / elapsed;
      windowStart = millis();
      windowFrames = 0;
    }
  }
  captureStopDelivery();
  framesPerSecond = 0;
}

void senderTask(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    const int socket = clientSocket;
    sendStream(socket);
    // If the client did not disconnect, ask the server task to close the
    // connection. onClose then waits for senderFinished.
    if (!stopSender) httpd_sess_trigger_close(server, socket);
    xSemaphoreGive(senderFinished);
  }
}

// The server task calls this for each connection that ends.
void onClose(httpd_handle_t, int socket) {
  if (socket == clientSocket) {
    stopSender = true;
    xSemaphoreTake(senderFinished, portMAX_DELAY);
    clientSocket = NO_CLIENT;
    Serial.println("stream: the client disconnected");
  }
  close(socket);
}

esp_err_t onStream(httpd_req_t *request) {
  if (clientSocket != NO_CLIENT) {
    httpd_resp_set_status(request, "503 Service Unavailable");
    httpd_resp_set_type(request, "text/plain");
    httpd_resp_set_hdr(request, "Connection", "close");
    httpd_resp_sendstr(request, "the stream already has a client\n");
    return ESP_FAIL;  // the server closes the connection
  }
  const int socket = httpd_req_to_sockfd(request);
  const int on = 1;
  setsockopt(socket, IPPROTO_TCP, TCP_NODELAY, &on, sizeof(on));
  stopSender = false;
  clientSocket = socket;
  Serial.println("stream: a client connected");
  xTaskNotifyGive(sender);
  return ESP_OK;  // the connection stays open
}

}  // namespace

bool streamServerStart() {
  senderFinished = xSemaphoreCreateBinary();
  if (senderFinished == nullptr) return false;
  if (xTaskCreatePinnedToCore(senderTask, "stream", 4096, nullptr, 5, &sender,
                              tskNO_AFFINITY) != pdPASS) {
    return false;
  }
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = STREAM_PORT;
  config.ctrl_port += 1;  // the control server uses the default
  config.max_open_sockets = 3;
  config.send_wait_timeout = 5;
  config.close_fn = onClose;
  if (httpd_start(&server, &config) != ESP_OK) return false;
  // With "/", a browser needs only the address and the port.
  for (const char *path : {"/", "/stream"}) {
    httpd_uri_t uri = {};
    uri.uri = path;
    uri.method = HTTP_GET;
    uri.handler = onStream;
    if (httpd_register_uri_handler(server, &uri) != ESP_OK) return false;
  }
  return true;
}

StreamStatus streamStatus() {
  StreamStatus status = {};
  status.active = clientSocket != NO_CLIENT;
  status.framesPerSecond = framesPerSecond;
  status.frames = frames;
  status.kilobytes = kilobytes;
  if (sender != nullptr) {
    status.freeStack = uxTaskGetStackHighWaterMark(sender);
  }
  return status;
}
