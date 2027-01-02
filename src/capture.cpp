#include "capture.h"

#include <Arduino.h>
#include <esp_task_wdt.h>

#include <atomic>

// Only this task takes frames from the camera driver. It does so all the time,
// so the driver never holds an old frame, and a slow viewer does not delay it.

namespace {

// The driver waits 4 s for a frame, so this is about 20 s.
constexpr int MAX_ERRORS = 5;

TaskHandle_t task = nullptr;
QueueHandle_t newest = nullptr;  // holds one frame
std::atomic<bool> deliver{false};

std::atomic<float> framesPerSecond{0};
std::atomic<uint32_t> frames{0};
std::atomic<uint32_t> discarded{0};
std::atomic<uint32_t> errorCount{0};

void emptyQueue() {
  camera_fb_t *old = nullptr;
  while (xQueueReceive(newest, &old, 0) == pdTRUE) esp_camera_fb_return(old);
}

void hand(camera_fb_t *frame) {
  if (!deliver) {
    esp_camera_fb_return(frame);
    return;
  }
  if (xQueueSend(newest, &frame, 0) == pdTRUE) return;
  camera_fb_t *old = nullptr;
  if (xQueueReceive(newest, &old, 0) == pdTRUE) {
    esp_camera_fb_return(old);
    discarded++;
  }
  // Only this task adds frames, so there is space now.
  if (xQueueSend(newest, &frame, 0) != pdTRUE) esp_camera_fb_return(frame);
}

void captureTask(void *) {
  ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
  uint32_t windowStart = millis();
  uint32_t windowFrames = 0;
  int errors = 0;
  for (;;) {
    esp_task_wdt_reset();
    camera_fb_t *frame = esp_camera_fb_get();
    if (frame == nullptr) {
      errorCount++;
      // A camera that worked before can work again after a restart. If it gave
      // no frame since the start, a restart does not help, and the control
      // port must stay available to report the fault.
      if (++errors >= MAX_ERRORS && frames > 0) {
        Serial.println("capture: FAIL, no frames, restart");
        ESP.restart();
      }
      vTaskDelay(pdMS_TO_TICKS(10));
    } else {
      errors = 0;
      frames++;
      windowFrames++;
      hand(frame);
    }
    const uint32_t elapsed = millis() - windowStart;
    if (elapsed >= 2000) {
      framesPerSecond = windowFrames * 1000.0f / elapsed;
      windowStart = millis();
      windowFrames = 0;
    }
  }
}

}  // namespace

bool captureStart() {
  newest = xQueueCreate(1, sizeof(camera_fb_t *));
  return newest != nullptr &&
         xTaskCreatePinnedToCore(captureTask, "capture", 4096, nullptr, 6, &task,
                                 1) == pdPASS;
}

void captureStartDelivery() {
  if (newest == nullptr) return;
  emptyQueue();  // one old frame can remain from the last viewer
  deliver = true;
}

void captureStopDelivery() {
  deliver = false;
  if (newest != nullptr) emptyQueue();
}

camera_fb_t *captureTake(uint32_t waitMs) {
  camera_fb_t *frame = nullptr;
  if (newest == nullptr) {
    vTaskDelay(pdMS_TO_TICKS(waitMs));
    return nullptr;
  }
  xQueueReceive(newest, &frame, pdMS_TO_TICKS(waitMs));
  return frame;
}

CaptureStatus captureStatus() {
  CaptureStatus status = {};
  status.framesPerSecond = framesPerSecond;
  status.frames = frames;
  status.discarded = discarded;
  status.errors = errorCount;
  if (task != nullptr) status.freeStack = uxTaskGetStackHighWaterMark(task);
  return status;
}
