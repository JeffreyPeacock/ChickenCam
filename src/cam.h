// The camera: start it and change its settings.
#pragma once

#include <stddef.h>

// Starts the camera with 1024x768 JPEG frames.
bool camStart();

// Tests one setting. If `apply` is true, also sends it to the sensor.
// Returns null, or the reason for the refusal. Only the control server calls
// this, so two tasks never write to the sensor at the same time.
const char *camSet(const char *name, const char *value, bool apply);

// Writes the current settings as a JSON object.
void camSettingsJson(char *out, size_t size);
