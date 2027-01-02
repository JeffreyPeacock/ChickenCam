// The camera: start it and change its settings.
#pragma once

#include <stddef.h>
#include <stdint.h>

// Starts the camera with 1024x768 JPEG frames.
bool camStart();

// Tests one setting. If `apply` is true, also sends it to the sensor.
// Returns null, or the reason for the refusal.
const char *camSet(const char *name, const char *value, bool apply);

// Sets all settings to their start values. Returns null, or the reason for
// the failure.
const char *camSetDefaults();

// Writes the current settings as a JSON object.
void camSettingsJson(char *out, size_t size);

// Reads the exposure and the gain that the sensor uses now. Returns false if
// the sensor does not answer. See AnalysisStatus for the units.
bool camReadLight(uint32_t &exposureRows, uint32_t &frameRows, float &gain);
