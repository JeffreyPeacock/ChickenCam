// The capture task: takes each frame from the camera and keeps the newest one
// for the stream.
#pragma once

#include <esp_camera.h>
#include <stdint.h>

struct CaptureStatus {
  float framesPerSecond;
  uint32_t frames;     // since the start of the device
  uint32_t discarded;  // the viewer was too slow for these frames
  uint32_t errors;     // the camera gave no frame
  uint32_t freeStack;  // the smallest value since the start, in bytes
};

// Call this after camStart().
bool captureStart();

// Start before the first captureTake, and stop after the last one. Without it,
// the capture task gives each frame back to the camera at once.
void captureStartDelivery();
void captureStopDelivery();

// Waits for the next frame. Returns null after `waitMs`. The caller must give
// each frame back with esp_camera_fb_return.
camera_fb_t *captureTake(uint32_t waitMs);

CaptureStatus captureStatus();
