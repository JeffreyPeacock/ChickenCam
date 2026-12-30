#include "cam.h"

#include <Arduino.h>
#include <esp_camera.h>

#include "board_pins.h"

namespace {

// 800x600 is not in this list, because it gives slow, oversized frames.
constexpr framesize_t SIZES[] = {FRAMESIZE_QVGA, FRAMESIZE_VGA,  FRAMESIZE_XGA,
                                 FRAMESIZE_HD,   FRAMESIZE_UXGA, FRAMESIZE_QXGA};

// A camera clock of 20 MHz disturbs the WiFi radio of this board, and the
// stream becomes slow or stops. 16 MHz does not.
constexpr int CLOCK_MHZ = 16;

struct Setting {
  const char *name;
  int minimum;
  int maximum;
  int (*set)(sensor_t *, int);
  int (*get)(const sensor_t *);
};

const Setting SETTINGS[] = {
    // A lower number is a better image and a larger frame.
    {"quality", 8, 63, [](sensor_t *s, int v) { return s->set_quality(s, v); },
     [](const sensor_t *s) -> int { return s->status.quality; }},
    {"brightness", -2, 2,
     [](sensor_t *s, int v) { return s->set_brightness(s, v); },
     [](const sensor_t *s) -> int { return s->status.brightness; }},
    {"mirror", 0, 1, [](sensor_t *s, int v) { return s->set_hmirror(s, v); },
     [](const sensor_t *s) -> int { return s->status.hmirror; }},
    {"flip", 0, 1, [](sensor_t *s, int v) { return s->set_vflip(s, v); },
     [](const sensor_t *s) -> int { return s->status.vflip; }},
    // In the dark, the sensor decreases the frame rate for a longer exposure.
    {"night", 0, 1, [](sensor_t *s, int v) { return s->set_aec2(s, v); },
     [](const sensor_t *s) -> int { return s->status.aec2; }},
};

void sizeName(framesize_t size, char *out, size_t length) {
  snprintf(out, length, "%ux%u", resolution[size].width, resolution[size].height);
}

const char *setSize(sensor_t *sensor, const char *value, bool apply) {
  for (const framesize_t size : SIZES) {
    char name[16];
    sizeName(size, name, sizeof(name));
    if (strcmp(name, value) != 0) continue;
    if (apply && sensor->set_framesize(sensor, size) != 0) return "sensor error";
    return nullptr;
  }
  return "size is one of 320x240, 640x480, 1024x768, 1280x720, 1600x1200, "
         "2048x1536";
}

}  // namespace

bool camStart() {
  camera_config_t c = {};
  c.pin_pwdn = CAM_PIN_PWDN;
  c.pin_reset = CAM_PIN_RESET;
  c.pin_xclk = CAM_PIN_XCLK;
  c.pin_sccb_sda = CAM_PIN_SIOD;
  c.pin_sccb_scl = CAM_PIN_SIOC;
  c.pin_d0 = CAM_PIN_D0;
  c.pin_d1 = CAM_PIN_D1;
  c.pin_d2 = CAM_PIN_D2;
  c.pin_d3 = CAM_PIN_D3;
  c.pin_d4 = CAM_PIN_D4;
  c.pin_d5 = CAM_PIN_D5;
  c.pin_d6 = CAM_PIN_D6;
  c.pin_d7 = CAM_PIN_D7;
  c.pin_vsync = CAM_PIN_VSYNC;
  c.pin_href = CAM_PIN_HREF;
  c.pin_pclk = CAM_PIN_PCLK;
  // Do not start with 16 MHz. The driver then selects a different transfer
  // mode, which gives no frames on this board. CLOCK_MHZ follows below.
  c.xclk_freq_hz = 20000000;
  c.ledc_timer = LEDC_TIMER_0;
  c.ledc_channel = LEDC_CHANNEL_0;
  c.pixel_format = PIXFORMAT_JPEG;
  // The driver reserves the buffers for this size. A later change can select
  // a smaller size only.
  c.frame_size = FRAMESIZE_QXGA;
  c.jpeg_quality = 12;
  c.fb_count = 3;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  // The driver discards the oldest frame when the viewer is slow.
  c.grab_mode = CAMERA_GRAB_LATEST;
  const esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) {
    Serial.printf("camera: FAIL, 0x%x (%s)\n", err, esp_err_to_name(err));
    return false;
  }
  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor == nullptr ||
      sensor->set_xclk(sensor, LEDC_TIMER_0, CLOCK_MHZ) != 0) {
    Serial.println("camera: FAIL, cannot change the clock");
    return false;
  }
  return camSet("size", "1024x768", true) == nullptr;
}

const char *camSet(const char *name, const char *value, bool apply) {
  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor == nullptr) return "the camera did not start";
  if (strcmp(name, "size") == 0) return setSize(sensor, value, apply);
  for (const Setting &setting : SETTINGS) {
    if (strcmp(setting.name, name) != 0) continue;
    char *end = nullptr;
    const long number = strtol(value, &end, 10);
    if (end == value || *end != '\0') return "the value is not a number";
    if (number < setting.minimum || number > setting.maximum) {
      return "the value is out of range";
    }
    if (apply && setting.set(sensor, number) != 0) return "sensor error";
    return nullptr;
  }
  return "unknown setting";
}

void camSettingsJson(char *out, size_t size) {
  const sensor_t *sensor = esp_camera_sensor_get();
  if (sensor == nullptr) {
    snprintf(out, size, "null");
    return;
  }
  char name[16];
  sizeName(sensor->status.framesize, name, sizeof(name));
  size_t used = snprintf(out, size, "{\"size\":\"%s\"", name);
  for (const Setting &setting : SETTINGS) {
    if (used >= size) return;
    used += snprintf(out + used, size - used, ",\"%s\":%d", setting.name,
                     setting.get(sensor));
  }
  if (used < size) snprintf(out + used, size - used, "}");
}
