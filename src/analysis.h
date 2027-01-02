// The analysis task: measures the light once each second.
#pragma once

#include <stdint.h>

struct AnalysisStatus {
  bool valid;             // the last measurement had no error
  uint32_t exposureRows;  // exposure time, in rows of the image
  uint32_t frameRows;     // rows in one frame period, the limit of the exposure
  float gain;             // amplification in the sensor, 1 or more
  uint32_t freeStack;     // the smallest value since the start, in bytes
};

// Call this after camStart().
bool analysisStart();
AnalysisStatus analysisStatus();
