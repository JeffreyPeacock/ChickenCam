// The image port: GET /stream sends MJPEG over HTTP to one client.
#pragma once

#include <stdint.h>

constexpr uint16_t STREAM_PORT = 81;

struct StreamStatus {
  bool active;
  float framesPerSecond;
  uint32_t frames;        // since the start of the device
  uint32_t kilobytes;     // since the start of the device
  uint32_t freeStack;     // the smallest value since the start, in bytes
};

bool streamServerStart();
StreamStatus streamStatus();
