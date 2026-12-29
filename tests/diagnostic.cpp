// Diagnostic firmware for the ESP32-S3-CAM.
//
// It reports the chip, tests the PSRAM, identifies the camera sensor and
// captures frames. It does not use WiFi and it stores nothing.

#include <Arduino.h>
#include <esp_camera.h>

#include "board_pins.h"

static void reportChip() {
  Serial.printf("chip      : %s, %d core(s) @ %lu MHz\n", ESP.getChipModel(),
                ESP.getChipCores(),
                static_cast<unsigned long>(getCpuFrequencyMhz()));
  Serial.printf("flash     : %lu bytes\n",
                static_cast<unsigned long>(ESP.getFlashChipSize()));
  // getEfuseMac() is little-endian: the low byte is octet 1 of the address.
  const uint64_t mac = ESP.getEfuseMac();
  Serial.printf("mac       : %02x:%02x:%02x:%02x:%02x:%02x\n",
                static_cast<uint8_t>(mac), static_cast<uint8_t>(mac >> 8),
                static_cast<uint8_t>(mac >> 16), static_cast<uint8_t>(mac >> 24),
                static_cast<uint8_t>(mac >> 32), static_cast<uint8_t>(mac >> 40));
}

// Writes a different value to each word of a 4 MB block and reads it back.
static bool testPsram() {
  if (!psramFound()) {
    Serial.println("psram     : FAIL, not found");
    return false;
  }
  constexpr size_t WORDS = 1024 * 1024;
  auto *block = static_cast<volatile uint32_t *>(ps_malloc(WORDS * 4));
  if (block == nullptr) {
    Serial.println("psram     : FAIL, cannot allocate 4 MB");
    return false;
  }
  for (size_t i = 0; i < WORDS; i++) block[i] = i * 2654435761u;
  size_t errors = 0;
  for (size_t i = 0; i < WORDS; i++) {
    if (block[i] != static_cast<uint32_t>(i * 2654435761u)) errors++;
  }
  free(const_cast<uint32_t *>(block));
  Serial.printf("psram     : %s, %lu bytes, %u error(s) in 4 MB\n",
                errors == 0 ? "ok" : "FAIL",
                static_cast<unsigned long>(ESP.getPsramSize()),
                static_cast<unsigned>(errors));
  return errors == 0;
}

static esp_err_t startCamera(pixformat_t format, bool havePsram) {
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
  c.xclk_freq_hz = 20000000;
  c.ledc_timer = LEDC_TIMER_0;
  c.ledc_channel = LEDC_CHANNEL_0;
  c.pixel_format = format;
  c.frame_size = FRAMESIZE_QVGA;
  c.jpeg_quality = 12;
  c.fb_count = 1;
  c.fb_location = havePsram ? CAMERA_FB_IN_PSRAM : CAMERA_FB_IN_DRAM;
  c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  return esp_camera_init(&c);
}

static bool reportCamera(bool havePsram) {
  esp_err_t err = startCamera(PIXFORMAT_JPEG, havePsram);
  if (err == ESP_ERR_NOT_SUPPORTED) {
    // Some sensors, for example the GC2145, have no JPEG encoder. The same
    // error can also mean an unknown sensor, and then the retry fails too.
    Serial.println("camera    : no JPEG support reported, retry with RGB565");
    err = startCamera(PIXFORMAT_RGB565, havePsram);
  }
  if (err != ESP_OK) {
    Serial.printf("camera    : FAIL, esp_camera_init 0x%x (%s)\n", err,
                  esp_err_to_name(err));
    return false;
  }
  sensor_t *sensor = esp_camera_sensor_get();
  if (sensor == nullptr) {
    Serial.println("camera    : FAIL, no sensor handle");
    return false;
  }
  const camera_sensor_info_t *info = esp_camera_sensor_get_info(&sensor->id);
  if (info == nullptr) {
    Serial.printf("camera    : unknown sensor, PID 0x%04x\n", sensor->id.PID);
    return true;
  }
  Serial.printf("camera    : ok, %s, PID 0x%04x, maximum %ux%u, JPEG %s\n",
                info->name, sensor->id.PID, resolution[info->max_size].width,
                resolution[info->max_size].height,
                info->support_jpeg ? "yes" : "no");
  return true;
}

static bool testFrame() {
  camera_fb_t *frame = esp_camera_fb_get();
  if (frame == nullptr) {
    Serial.println("frame     : FAIL, no frame");
    return false;
  }
  Serial.printf("frame     : ok, %ux%u, %u bytes\n",
                static_cast<unsigned>(frame->width),
                static_cast<unsigned>(frame->height),
                static_cast<unsigned>(frame->len));
  esp_camera_fb_return(frame);
  return true;
}

void setup() { Serial.begin(115200); }

// Repeats the tests, so that a reader that connects late gets a full run.
void loop() {
  static bool cameraReady = false;
  Serial.println("\nBEGIN diagnostic");
  reportChip();
  const bool psramOk = testPsram();
  if (!cameraReady) cameraReady = reportCamera(psramOk);
  const bool frameOk = cameraReady && testFrame();
  Serial.println(psramOk && frameOk ? "RESULT: PASS" : "RESULT: FAIL");
  delay(5000);
}
