#include "control_server.h"

#include <Arduino.h>
#include <WiFi.h>
#include <esp_http_server.h>

#include <atomic>

#include "analysis.h"
#include "cam.h"
#include "capture.h"
#include "stream_server.h"

namespace {

httpd_handle_t server = nullptr;
std::atomic<bool> restart{false};

// A browser shows the last image when a stream stops, with no message. This
// page asks for the status and opens the stream again.
const char PAGE[] = R"(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>ChickenCam</title>
<meta name="viewport" content="width=device-width">
<style>body{margin:0;background:#111;color:#ddd;font:16px sans-serif;text-align:center}
img{max-width:100%;max-height:92vh}</style></head>
<body><img id="image" alt="camera image"><div id="text">connecting</div><script>
const image = document.getElementById("image");
const text = document.getElementById("text");
let refused = false;
function open() {
  refused = false;
  image.src = `http://${location.hostname}:81/stream?${Date.now()}`;
}
image.onerror = () => { refused = true; };
async function check() {
  try {
    const answer = await fetch("/status", {signal: AbortSignal.timeout(4000)});
    const {camera, stream, wifi_rssi} = await answer.json();
    if (refused && stream.active) {
      text.textContent = "a different viewer uses the camera";
    } else if (!stream.active) {
      text.textContent = "connecting";
      open();
    } else {
      text.textContent = `${camera.size}, ${stream.fps} frames/s, signal ${wifi_rssi} dBm`;
    }
  } catch (error) {
    text.textContent = "no connection to the camera";
  }
  setTimeout(check, 2000);
}
open();
setTimeout(check, 2000);
</script></body></html>
)";

esp_err_t onPage(httpd_req_t *request) {
  httpd_resp_set_type(request, "text/html");
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  return httpd_resp_sendstr(request, PAGE);
}

esp_err_t sendJson(httpd_req_t *request, const char *json) {
  httpd_resp_set_type(request, "application/json");
  httpd_resp_set_hdr(request, "Cache-Control", "no-store");
  return httpd_resp_sendstr(request, json);
}

// `reason` must be text of this program, not text from the client.
esp_err_t refuse(httpd_req_t *request, const char *reason) {
  char json[192];
  snprintf(json, sizeof(json), "{\"error\":\"%s\"}", reason);
  httpd_resp_set_status(request, "400 Bad Request");
  return sendJson(request, json);
}

esp_err_t onStatus(httpd_req_t *request) {
  char camera[160];
  camSettingsJson(camera, sizeof(camera));
  const StreamStatus stream = streamStatus();
  const CaptureStatus capture = captureStatus();
  const AnalysisStatus light = analysisStatus();
  char json[1024];
  snprintf(json, sizeof(json),
           "{\"uptime_s\":%lu,\"reset_reason\":%d,\"free_heap\":%lu,"
           "\"free_psram\":%lu,\"wifi_rssi\":%d,\"wifi_channel\":%d,"
           "\"chip_temperature_c\":%.0f,\"camera\":%s,"
           "\"capture\":{\"fps\":%.1f,\"frames\":%lu,\"discarded\":%lu,"
           "\"errors\":%lu},"
           "\"light\":{\"valid\":%s,\"exposure_rows\":%lu,\"frame_rows\":%lu,"
           "\"gain\":%.1f},"
           "\"stream\":{\"active\":%s,\"fps\":%.1f,\"frames\":%lu,"
           "\"kilobytes\":%lu},\"free_stack\":{\"capture\":%lu,"
           "\"analysis\":%lu,\"stream\":%lu,\"control\":%lu}}",
           static_cast<unsigned long>(esp_timer_get_time() / 1000000),
           static_cast<int>(esp_reset_reason()),
           static_cast<unsigned long>(ESP.getFreeHeap()),
           static_cast<unsigned long>(ESP.getFreePsram()), WiFi.RSSI(),
           static_cast<int>(WiFi.channel()), temperatureRead(), camera,
           capture.framesPerSecond, static_cast<unsigned long>(capture.frames),
           static_cast<unsigned long>(capture.discarded),
           static_cast<unsigned long>(capture.errors),
           light.valid ? "true" : "false",
           static_cast<unsigned long>(light.exposureRows),
           static_cast<unsigned long>(light.frameRows), light.gain,
           stream.active ? "true" : "false", stream.framesPerSecond,
           static_cast<unsigned long>(stream.frames),
           static_cast<unsigned long>(stream.kilobytes),
           static_cast<unsigned long>(capture.freeStack),
           static_cast<unsigned long>(light.freeStack),
           static_cast<unsigned long>(stream.freeStack),
           static_cast<unsigned long>(uxTaskGetStackHighWaterMark(nullptr)));
  return sendJson(request, json);
}

// Calls camSet for each name=value in the query. Changes `query`.
const char *setAll(char *query, bool apply) {
  char *rest = nullptr;
  for (char *item = strtok_r(query, "&", &rest); item != nullptr;
       item = strtok_r(nullptr, "&", &rest)) {
    char *equals = strchr(item, '=');
    if (equals == nullptr) return "use name=value";
    *equals = '\0';
    const char *reason = camSet(item, equals + 1, apply);
    if (reason != nullptr) return reason;
  }
  return nullptr;
}

esp_err_t onSet(httpd_req_t *request) {
  char query[160];
  if (httpd_req_get_url_query_str(request, query, sizeof(query)) != ESP_OK) {
    return refuse(request, "use /set?name=value");
  }
  // Test all settings first, so that an error changes nothing.
  char copy[sizeof(query)];
  strlcpy(copy, query, sizeof(copy));
  const char *reason = setAll(copy, false);
  if (reason == nullptr) reason = setAll(query, true);
  if (reason != nullptr) return refuse(request, reason);
  char camera[160];
  camSettingsJson(camera, sizeof(camera));
  return sendJson(request, camera);
}

esp_err_t onRestart(httpd_req_t *request) {
  const esp_err_t err = sendJson(request, "{\"restart\":true}");
  restart = true;
  return err;
}

bool addHandler(const char *path, httpd_method_t method,
                esp_err_t (*handler)(httpd_req_t *)) {
  httpd_uri_t uri = {};
  uri.uri = path;
  uri.method = method;
  uri.handler = handler;
  return httpd_register_uri_handler(server, &uri) == ESP_OK;
}

}  // namespace

bool controlServerStart() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = CONTROL_PORT;
  config.stack_size = 6144;  // /status builds its answer on the stack
  config.max_open_sockets = 4;
  config.lru_purge_enable = true;  // a new client replaces the oldest one
  if (httpd_start(&server, &config) != ESP_OK) return false;
  return addHandler("/", HTTP_GET, onPage) &&
         addHandler("/status", HTTP_GET, onStatus) &&
         addHandler("/set", HTTP_POST, onSet) &&
         addHandler("/restart", HTTP_POST, onRestart);
}

bool restartRequested() { return restart; }
