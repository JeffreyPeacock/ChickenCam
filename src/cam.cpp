#include "cam.h"

#include <Arduino.h>
#include <driver/gpio.h>
#include <esp_camera.h>

#include "board_pins.h"

namespace {

// 800x600 is not in this list, because it gives slow, oversized frames.
constexpr framesize_t SIZES[] = {FRAMESIZE_QVGA, FRAMESIZE_VGA,  FRAMESIZE_XGA,
                                 FRAMESIZE_HD,   FRAMESIZE_UXGA, FRAMESIZE_QXGA};

// The camera clock disturbs the WiFi radio of this board, and the stream
// becomes slow or stops. 20 MHz is the worst value. 16 MHz with the weakest
// output of the pin gives a steady stream. README.md has the measurements.
constexpr int CLOCK_MHZ = 16;
constexpr gpio_drive_cap_t CLOCK_DRIVE = GPIO_DRIVE_CAP_0;

// The sensor makes its internal clock from CLOCK_MHZ. The driver selects a low
// value at 16 MHz, which gives 17.8 frames per second. These values give 26.5
// at 1024x768. 30 also works, and more than 30 gives damaged images.
bool setSensorClock(sensor_t *sensor) {
  constexpr int MULTIPLIER = 18;
  constexpr int INPUT_DIVIDER = 1;  // code 1 divides by 1.5
  constexpr int PIXEL_DIVIDER = 10;
  return sensor->set_pll(sensor, 0, MULTIPLIER, 1, 0, INPUT_DIVIDER, 0, 1,
                         PIXEL_DIVIDER) == 0;
}

// Two tasks use the control connection to the sensor. One access has more than
// one step, so it needs a lock.
SemaphoreHandle_t sensorLock = nullptr;

class SensorGuard {
 public:
  SensorGuard() { xSemaphoreTake(sensorLock, portMAX_DELAY); }
  ~SensorGuard() { xSemaphoreGive(sensorLock); }
  SensorGuard(const SensorGuard &) = delete;
  SensorGuard &operator=(const SensorGuard &) = delete;
};

struct Setting {
  const char *name;
  int minimum;
  int maximum;
  int start;
  int (*set)(sensor_t *, int);
  int (*get)(const sensor_t *);
};

constexpr const char *START_SIZE = "1024x768";

// In the dark, the sensor increases its gain, and in night mode it also makes
// the exposure longer than one frame, so the frame rate decreases. The driver
// limits the gain to 15.5 and the exposure to 2352 rows. Night mode permits the
// maximum of the sensor: a gain of 63.9 and 4095 rows.
int setNight(sensor_t *sensor, int on) {
  const int gain = on ? 0x3FF : 0xF8;
  const int rows = on ? 0xFFF : 0x930;
  const struct {
    int address;
    int value;
  } REGISTERS[] = {{0x3A18, gain >> 8}, {0x3A19, gain & 0xFF},
                   {0x3A02, rows >> 8}, {0x3A03, rows & 0xFF},   // 60 Hz lamps
                   {0x3A14, rows >> 8}, {0x3A15, rows & 0xFF}};  // 50 Hz lamps
  for (const auto &item : REGISTERS) {
    if (sensor->set_reg(sensor, item.address, 0xFF, item.value) < 0) return -1;
  }
  return sensor->set_aec2(sensor, on);
}

// The color LED of the board gives white light. It keeps its color after a
// restart, so the start value must be written too.
constexpr int LAMP_PIN = 48;
int lampPercent = 0;

int setLamp(sensor_t *, int percent) {
  const uint8_t level = percent * 255 / 100;
  neopixelWrite(LAMP_PIN, level, level, level);
  lampPercent = percent;
  return 0;
}

const Setting SETTINGS[] = {
    // A lower number is a better image and a larger frame.
    {"quality", 8, 63, 12,
     [](sensor_t *s, int v) { return s->set_quality(s, v); },
     [](const sensor_t *s) -> int { return s->status.quality; }},
    {"brightness", -2, 2, 0,
     [](sensor_t *s, int v) { return s->set_brightness(s, v); },
     [](const sensor_t *s) -> int { return s->status.brightness; }},
    {"mirror", 0, 1, 0,
     [](sensor_t *s, int v) { return s->set_hmirror(s, v); },
     [](const sensor_t *s) -> int { return s->status.hmirror; }},
    {"flip", 0, 1, 0,
     [](sensor_t *s, int v) { return s->set_vflip(s, v); },
     [](const sensor_t *s) -> int { return s->status.vflip; }},
    {"night", 0, 1, 0, setNight,
     [](const sensor_t *s) -> int { return s->status.aec2; }},
    {"lamp", 0, 100, 0, setLamp,
     [](const sensor_t *) -> int { return lampPercent; }},
};

void sizeName(framesize_t size, char *out, size_t length) {
  snprintf(out, length, "%ux%u", resolution[size].width, resolution[size].height);
}

const char *setSize(sensor_t *sensor, const char *value, bool apply) {
  for (const framesize_t size : SIZES) {
    char name[16];
    sizeName(size, name, sizeof(name));
    if (strcmp(name, value) != 0) continue;
    if (!apply) return nullptr;
    if (sensor->set_framesize(sensor, size) != 0) return "sensor error";
    // The line above also sets the clock of the driver. The largest size was
    // not tested with a faster clock.
    if (size != FRAMESIZE_QXGA && !setSensorClock(sensor)) return "sensor error";
    return nullptr;
  }
  return "size is one of 320x240, 640x480, 1024x768, 1280x720, 1600x1200, "
         "2048x1536";
}

// Returns nullptr, or the reason of the failure.
const char *setClock() {
  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor == nullptr) return "no sensor";
  if (sensor->set_xclk(sensor, LEDC_TIMER_0, CLOCK_MHZ) != 0) {
    return "cannot change the clock";
  }
  if (gpio_set_drive_capability(static_cast<gpio_num_t>(CAM_PIN_XCLK),
                                CLOCK_DRIVE) != ESP_OK) {
    return "cannot change the output of the clock pin";
  }
  return nullptr;
}

}  // namespace

bool camStart() {
  sensorLock = xSemaphoreCreateMutex();
  if (sensorLock == nullptr) return false;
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
  // The capture task, its queue and the stream hold one frame each.
  c.fb_count = 4;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  // If the capture task is late, the driver discards the oldest frame.
  c.grab_mode = CAMERA_GRAB_LATEST;
  const esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) {
    Serial.printf("camera: FAIL, 0x%x (%s)\n", err, esp_err_to_name(err));
    return false;
  }
  // In 1 of 25 starts, the camera did not accept its settings. Try again,
  // because nobody is at the coop to restart the board.
  const char *reason = nullptr;
  for (int attempt = 1; attempt <= 5; ++attempt) {
    reason = setClock();
    if (reason == nullptr) reason = camSetDefaults();
    if (reason == nullptr) return true;
    Serial.printf("camera: attempt %d, %s\n", attempt, reason);
    delay(200);
  }
  Serial.println("camera: FAIL, the settings are not accepted");
  return false;
}

const char *camSetDefaults() {
  const char *reason = camSet("size", START_SIZE, true);
  for (const Setting &setting : SETTINGS) {
    if (reason != nullptr) return reason;
    char value[8];
    snprintf(value, sizeof(value), "%d", setting.start);
    reason = camSet(setting.name, value, true);
  }
  return reason;
}

const char *camSet(const char *name, const char *value, bool apply) {
  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor == nullptr) return "the camera did not start";
  const SensorGuard guard;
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

bool camReadLight(uint32_t &exposureRows, uint32_t &frameRows, float &gain) {
  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor == nullptr) return false;
  const SensorGuard guard;
  // OV3660 datasheet, sections 4.5 and 7: both values are in units of 1/16.
  const int exposure = sensor->get_reg(sensor, 0x3500, 0xFFFFF);
  const int rows = sensor->get_reg(sensor, 0x380E, 0xFFFF);
  const int amplification = sensor->get_reg(sensor, 0x350A, 0x3FF);
  if (exposure < 0 || rows < 0 || amplification < 0) return false;
  exposureRows = exposure / 16;
  frameRows = rows;
  gain = amplification / 16.0f;
  return true;
}
