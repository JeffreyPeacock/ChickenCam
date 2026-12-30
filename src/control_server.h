// The control port. Each answer is JSON, except the page.
//
//   GET  /                                a page that shows the stream
//   GET  /status                          the state of the device
//   POST /set?size=1024x768&quality=12    change camera settings
//   POST /restart                         restart the device
#pragma once

#include <stdint.h>

constexpr uint16_t CONTROL_PORT = 80;

bool controlServerStart();

// True after a client asked for a restart.
bool restartRequested();
