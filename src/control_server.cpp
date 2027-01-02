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
// page asks for the status and opens the stream again. Its menu sends the same
// commands as /set, /defaults and /restart.
const char PAGE[] = R"HTML(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>ChickenCam</title>
<meta name="viewport" content="width=device-width">
<style>body{margin:0;background:#111;color:#ddd;font:16px sans-serif;text-align:center}
img{max-width:100%;max-height:80vh}
#menu{display:flex;flex-wrap:wrap;gap:8px 20px;justify-content:center;align-items:center;padding:8px}
label{display:flex;gap:6px;align-items:center}
select,button{font:inherit;padding:4px 10px}
.row{display:flex;flex-wrap:wrap;gap:8px 20px;justify-content:center;width:100%}
#actions{padding:8px 8px 24px}
#actions button{margin:0 10px}
#error{color:#f88}
#details{display:flex;flex-wrap:wrap;gap:8px 32px;justify-content:center;align-items:flex-start;padding:8px}
table{border-collapse:collapse;text-align:left;font-size:14px}
caption{font-weight:bold;padding:4px}
td{border-top:1px solid #444;padding:3px 10px}
td+td{text-align:right}</style></head>
<body><img id="image" alt="camera image"><div id="text">connecting</div>
<div id="menu">
<div class="row">
<label>Compression <input type="range" name="quality" min="8" max="63"><output></output></label>
<label>Brightness <input type="range" name="brightness" min="-2" max="2"><output></output></label>
<label>Lamp <input type="range" name="lamp" min="0" max="100" step="5"><output></output>%</label>
</div>
<div class="row">
<label>Size <select name="size"><option>320x240<option>640x480<option>1024x768
<option>1280x720<option>1600x1200<option>2048x1536</select></label>
<label><input type="checkbox" name="mirror">Mirror</label>
<label><input type="checkbox" name="flip">Flip</label>
<label><input type="checkbox" name="night">Night mode</label>
</div>
</div><div id="error"></div><div id="details"></div>
<div id="actions"><button id="defaults">Default values</button><button id="restart">Restart</button></div><script>
const get = (id) => document.getElementById(id);
const image = get("image");
const text = get("text");
const inputs = document.querySelectorAll("#menu [name]");
let refused = false;
function open() {
  refused = false;
  image.src = `http://${location.hostname}:81/stream?${Date.now()}`;
}
image.onerror = () => { refused = true; };
function number(input) {
  const output = input.parentElement.querySelector("output");
  if (output) output.textContent = input.value;
}
// Shows the settings of the camera. A different client can change them too.
function show(camera) {
  for (const input of inputs) {
    if (input.type === "checkbox") input.checked = camera[input.name] === 1;
    else input.value = camera[input.name];
    number(input);
  }
}
let sending = 0;
async function send(path) {
  sending++;
  try {
    const answer = await fetch(path, {method: "POST", signal: AbortSignal.timeout(8000)});
    const json = await answer.json();
    get("error").textContent = json.error || "";
    return json;
  } catch (error) {
    get("error").textContent = "the camera did not answer, try again";
    return {};
  } finally {
    sending--;
  }
}
const RESET_REASONS = {1: "power on", 3: "restart command", 4: "program error",
                       5: "watchdog", 6: "watchdog", 7: "watchdog", 9: "low voltage"};
function duration(seconds) {
  const two = (n) => String(Math.floor(n)).padStart(2, "0");
  return `${Math.floor(seconds / 3600)}:${two(seconds / 60 % 60)}:${two(seconds % 60)}`;
}
function table(title, rows) {
  const element = document.createElement("table");
  element.createCaption().textContent = title;
  for (const [name, value] of rows) {
    const row = element.insertRow();
    row.insertCell().textContent = name;
    row.insertCell().textContent = value;
  }
  return element;
}
function showStatus(s) {
  const kb = (bytes) => `${Math.round(bytes / 1024)} KB`;
  get("details").replaceChildren(
    table("Device", [
      ["Time since start", duration(s.uptime_s)],
      ["Cause of last start", RESET_REASONS[s.reset_reason] || `code ${s.reset_reason}`],
      ["Chip temperature", `${s.chip_temperature_c} °C`],
      ["WiFi signal", `${s.wifi_rssi} dBm`],
      ["WiFi channel", s.wifi_channel],
      ["Free memory", kb(s.free_heap)],
      ["Free image memory", kb(s.free_psram)]]),
    table("Camera", [
      ["Frames per second", s.capture.fps],
      ["Frames", s.capture.frames],
      ["Discarded, viewer too slow", s.capture.discarded],
      ["Errors", s.capture.errors]]),
    table("Stream", [
      ["Viewer", s.stream.active ? "connected" : "none"],
      ["Frames per second", s.stream.fps],
      ["Frames sent", s.stream.frames],
      ["Data sent", `${(s.stream.kilobytes / 1024).toFixed(1)} MB`]]),
    table("Light", s.light.valid ? [
      ["Exposure", `${s.light.exposure_rows} rows`],
      ["One frame", `${s.light.frame_rows} rows`],
      ["Gain", s.light.gain]] : [["Measurement", "failed"]]),
    table("Free stack", Object.entries(s.free_stack).map(([name, n]) => [name, `${n} bytes`])));
}
for (const input of inputs) {
  input.oninput = () => { number(input); input.moving = true; };
  input.onchange = async () => {
    input.moving = false;
    const value = input.type === "checkbox" ? Number(input.checked) : input.value;
    const camera = await send(`/set?${input.name}=${value}`);
    if (camera.size) show(camera);
  };
}
get("defaults").onclick = async () => {
  const camera = await send("/defaults");
  if (camera.size) show(camera);
};
get("restart").onclick = () => {
  if (confirm("Restart the camera? All settings return to the start values.")) send("/restart");
};
async function check() {
  try {
    const answer = await fetch("/status", {signal: AbortSignal.timeout(4000)});
    const status = await answer.json();
    const {camera, stream, wifi_rssi} = status;
    showStatus(status);
    // Do not move a control that the user holds.
    if (camera && !sending && ![...inputs].some((input) => input.moving)) show(camera);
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
setTimeout(check, 500);
</script></body></html>
)HTML";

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

esp_err_t onDefaults(httpd_req_t *request) {
  const char *reason = camSetDefaults();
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
         addHandler("/defaults", HTTP_POST, onDefaults) &&
         addHandler("/restart", HTTP_POST, onRestart);
}

bool restartRequested() { return restart; }
