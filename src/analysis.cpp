#include "analysis.h"

#include <Arduino.h>
#include <esp_task_wdt.h>

#include "cam.h"

// The sensor selects its own exposure and gain: both increase when the light
// decreases. The task reads these values, so it needs no frame.

namespace {

TaskHandle_t task = nullptr;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
AnalysisStatus last = {};  // protected by `lock`

void analysisTask(void *) {
  ESP_ERROR_CHECK(esp_task_wdt_add(nullptr));
  for (;;) {
    esp_task_wdt_reset();
    AnalysisStatus now = {};
    now.valid = camReadLight(now.exposureRows, now.frameRows, now.gain);
    portENTER_CRITICAL(&lock);
    last = now;
    portEXIT_CRITICAL(&lock);
    vTaskDelay(pdMS_TO_TICKS(1000));
  }
}

}  // namespace

bool analysisStart() {
  return xTaskCreatePinnedToCore(analysisTask, "analysis", 4096, nullptr, 3,
                                 &task, 1) == pdPASS;
}

AnalysisStatus analysisStatus() {
  portENTER_CRITICAL(&lock);
  AnalysisStatus status = last;
  portEXIT_CRITICAL(&lock);
  if (task != nullptr) status.freeStack = uxTaskGetStackHighWaterMark(task);
  return status;
}
