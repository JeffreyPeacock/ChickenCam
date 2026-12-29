// Test program: how fast is the SD card, and what does recording cost?
//
// Put a FAT32 card in the slot. The program never formats the card. It writes
// one file, /sdcard/cctest.bin, and deletes it at the end.
//
// The tests run once after a reset, because each run wears the card. The
// report is then printed every 10 s for a reader that connects late.

#include <Arduino.h>
#include <SD_MMC.h>
#include <esp_camera.h>
#include <esp_heap_caps.h>
#include <fcntl.h>
#include <stdarg.h>
#include <unistd.h>

#include "board_pins.h"

constexpr int SD_PIN_CMD = 38;
constexpr int SD_PIN_CLK = 39;
constexpr int SD_PIN_D0 = 40;
constexpr const char *TEST_FILE = "/sdcard/cctest.bin";

constexpr size_t BLOCK = 32 * 1024;
constexpr size_t WORDS = BLOCK / 4;
constexpr uint32_t FAST_BLOCKS = 256;   // 8 MB
constexpr uint32_t DIRECT_BLOCKS = 32;  // 1 MB, this method can be slow

// Video at 1024x768, measured on this board: 27.8 frames/s of about 21 KB.
constexpr size_t FRAME_BYTES = 21 * 1024;
constexpr uint32_t FRAME_PERIOD_MS = 36;
constexpr float VIDEO_MB_S = 0.59f;

static String text;
static int failures = 0;

static void out(const char *format, ...) __attribute__((format(printf, 1, 2)));
static void out(const char *format, ...) {
  char line[200];
  va_list args;
  va_start(args, format);
  vsnprintf(line, sizeof(line), format, args);
  va_end(args);
  text += line;
}

static void report(const char *name, bool passed) {
  out("  [%s] %s\n", passed ? " ok " : "FAIL", name);
  if (!passed) failures++;
}

static uint32_t *internalBlock = nullptr;
static uint32_t *psramBlock = nullptr;

static void fill(uint32_t *block, uint32_t number) {
  for (size_t i = 0; i < WORDS; i++) {
    block[i] = (number * WORDS + i) * 2654435761u;
  }
}

static bool matches(const uint32_t *block, uint32_t number) {
  for (size_t i = 0; i < WORDS; i++) {
    if (block[i] != (number * WORDS + i) * 2654435761u) return false;
  }
  return true;
}

struct Timing {
  bool ok;
  float megabytesPerSecond;
  uint32_t longestUs;
};

// Writes the file from `source`. If `copy` is not null, each block is copied
// there first and written from there. The fill of the data is not timed.
static Timing writeFile(uint32_t *source, uint32_t *copy, uint32_t blocks) {
  Timing t = {};
  const int fd = open(TEST_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) return t;
  uint64_t totalUs = 0;
  bool ok = true;
  for (uint32_t b = 0; b < blocks && ok; b++) {
    fill(source, b);
    const uint32_t start = micros();
    const uint32_t *from = source;
    if (copy != nullptr) {
      memcpy(copy, source, BLOCK);
      from = copy;
    }
    ok = write(fd, from, BLOCK) == static_cast<ssize_t>(BLOCK);
    const uint32_t us = micros() - start;
    totalUs += us;
    t.longestUs = max(t.longestUs, us);
  }
  const uint32_t start = micros();
  ok = fsync(fd) == 0 && ok;
  totalUs += micros() - start;
  t.ok = close(fd) == 0 && ok;
  t.megabytesPerSecond = static_cast<float>(blocks) * BLOCK / totalUs;
  return t;
}

static Timing readFile(uint32_t blocks) {
  Timing t = {};
  const int fd = open(TEST_FILE, O_RDONLY);
  if (fd < 0) return t;
  uint64_t totalUs = 0;
  bool ok = true;
  for (uint32_t b = 0; b < blocks && ok; b++) {
    memset(internalBlock, 0, BLOCK);
    const uint32_t start = micros();
    ok = read(fd, internalBlock, BLOCK) == static_cast<ssize_t>(BLOCK);
    const uint32_t us = micros() - start;
    totalUs += us;
    t.longestUs = max(t.longestUs, us);
    ok = ok && matches(internalBlock, b);
  }
  t.ok = close(fd) == 0 && ok;
  t.megabytesPerSecond = static_cast<float>(blocks) * BLOCK / totalUs;
  return t;
}

static void show(const char *name, const Timing &t) {
  out("%s: %.2f MB/s, longest block %.1f ms\n", name, t.megabytesPerSecond,
      t.longestUs / 1000.0f);
}

// Collects frames in the internal block and writes full blocks only.
struct Recorder {
  int fd = -1;
  size_t used = 0;
  bool ok = false;

  void start() {
    used = 0;
    fd = open(TEST_FILE, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    ok = fd >= 0;
  }
  void add(const uint8_t *data, size_t length) {
    while (ok && length > 0) {
      const size_t part = min(length, BLOCK - used);
      memcpy(reinterpret_cast<uint8_t *>(internalBlock) + used, data, part);
      used += part;
      data += part;
      length -= part;
      if (used == BLOCK) flush();
    }
  }
  void flush() {
    ok = ok && write(fd, internalBlock, used) == static_cast<ssize_t>(used);
    used = 0;
  }
  void stop() {
    if (fd < 0) return;
    if (used > 0) flush();
    ok = close(fd) == 0 && ok;
    fd = -1;
  }
};

static volatile bool recordStop = false;
static volatile bool recordOk = false;
static SemaphoreHandle_t recordDone = nullptr;

static void recordTask(void *) {
  Recorder recorder;
  recorder.start();
  TickType_t wake = xTaskGetTickCount();
  while (!recordStop && recorder.ok) {
    recorder.add(reinterpret_cast<uint8_t *>(psramBlock), FRAME_BYTES);
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(FRAME_PERIOD_MS));
  }
  recorder.stop();
  recordOk = recorder.ok;
  xSemaphoreGive(recordDone);
  vTaskDelete(nullptr);
}

// A fixed calculation of about 2.5 s on core 1. The watchdog monitors core 0
// only.
static uint32_t calculateUs() {
  const uint32_t start = micros();
  uint32_t x = 2463534242u;
  for (uint32_t i = 0; i < 100000000; i++) {
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
  }
  const uint32_t us = micros() - start;
  // This use of the result stops the compiler from removing the loop.
  if (x == 0) out("calculation error\n");
  return us;
}

static void testProcessorCost() {
  const uint32_t alone = calculateUs();
  recordStop = false;
  recordDone = xSemaphoreCreateBinary();
  configASSERT(recordDone != nullptr);
  configASSERT(xTaskCreatePinnedToCore(recordTask, "record", 6144, nullptr, 3,
                                       nullptr, 1) == pdPASS);
  const uint32_t busy = calculateUs();
  recordStop = true;
  xSemaphoreTake(recordDone, portMAX_DELAY);
  vSemaphoreDelete(recordDone);
  out("4  recording at the video data rate takes %.1f %% of one core\n",
      (1.0f - static_cast<float>(alone) / busy) * 100.0f);
  report("the recording had no write error", recordOk);
}

static bool startCamera() {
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
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_XGA;
  c.jpeg_quality = 12;
  c.fb_count = 2;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  return esp_camera_init(&c) == ESP_OK;
}

// Captures 200 frames. Returns the frame rate, or 0 after an error.
static float capture(Recorder *recorder, uint32_t *bytes) {
  constexpr int FRAMES = 200;
  *bytes = 0;
  const uint32_t start = micros();
  for (int i = 0; i < FRAMES; i++) {
    camera_fb_t *frame = esp_camera_fb_get();
    if (frame == nullptr) return 0;
    *bytes += frame->len;
    if (recorder != nullptr) recorder->add(frame->buf, frame->len);
    esp_camera_fb_return(frame);
  }
  return FRAMES * 1e6f / (micros() - start);
}

static void testCamera() {
  if (!startCamera()) {
    report("the camera starts", false);
    return;
  }
  uint32_t bytes = 0;
  capture(nullptr, &bytes);  // the exposure becomes stable
  const float alone = capture(nullptr, &bytes);
  Recorder recorder;
  recorder.start();
  const float recording = capture(&recorder, &bytes);
  recorder.stop();
  out("5  camera at 1024x768: %.1f frames/s, %.1f frames/s with recording, "
      "%lu bytes for each frame\n",
      alone, recording, static_cast<unsigned long>(bytes / 200));
  report("recording does not decrease the frame rate (95 % or more)",
         recorder.ok && alone > 0 && recording >= 0.95f * alone);
  esp_camera_deinit();
}

// Returns null if the tests ran, or the reason why they did not.
static const char *runTests() {
  internalBlock = static_cast<uint32_t *>(
      heap_caps_malloc(BLOCK, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
  psramBlock = static_cast<uint32_t *>(ps_malloc(BLOCK));
  if (internalBlock == nullptr || psramBlock == nullptr) return "no memory";

  if (!SD_MMC.setPins(SD_PIN_CLK, SD_PIN_CMD, SD_PIN_D0)) return "pin error";
  int clockKhz = SDMMC_FREQ_HIGHSPEED;
  if (!SD_MMC.begin("/sdcard", true, false, clockKhz)) {
    clockKhz = SDMMC_FREQ_DEFAULT;
    if (!SD_MMC.begin("/sdcard", true, false, clockKhz)) {
      return "no card answered, or the card is not FAT32";
    }
  }
  const uint64_t total = SD_MMC.totalBytes();
  const uint64_t used = SD_MMC.usedBytes();
  out("card: %.1f GB, %.1f GB free, 1 data line, clock limit %d MHz\n",
      total / 1e9, (total - used) / 1e9, clockKhz / 1000);
  if (total - used < 64ULL * 1024 * 1024) return "less than 64 MB is free";

  const Timing direct = writeFile(psramBlock, nullptr, DIRECT_BLOCKS);
  show("1  write from PSRAM directly", direct);
  report("the write from PSRAM is correct",
         direct.ok && readFile(DIRECT_BLOCKS).ok);

  const Timing copied = writeFile(psramBlock, internalBlock, FAST_BLOCKS);
  show("2  write from PSRAM through internal memory", copied);
  report("the write is 2 times the video data rate or more",
         copied.ok && copied.megabytesPerSecond >= 2 * VIDEO_MB_S);

  const Timing readBack = readFile(FAST_BLOCKS);
  show("3  read", readBack);
  report("8 MB is read back with no error", readBack.ok);

  testProcessorCost();
  testCamera();
  report("the test file is deleted", unlink(TEST_FILE) == 0);
  return nullptr;
}

void setup() {
  Serial.begin(115200);
  delay(500);
  text.reserve(3000);
  const char *reason = runTests();
  if (reason != nullptr) {
    out("RESULT: CANNOT CHECK, %s\n", reason);
  } else if (failures > 0) {
    out("RESULT: FAIL, %d\n", failures);
  } else {
    out("RESULT: PASS\n");
  }
  SD_MMC.end();
}

void loop() {
  Serial.printf("\nBEGIN sdcard\n%s", text.c_str());
  delay(10000);
}
