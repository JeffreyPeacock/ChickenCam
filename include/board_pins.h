// Pin map for the ESP32-S3-CAM.
//
// The camera values are CAMERA_MODEL_ESP32S3_EYE from the Arduino-ESP32
// CameraWebServer example. The diagnostic in tests/diagnostic.cpp confirmed them on
// this board on 2026-12-28: the OV3660 answered and frames arrived.
#pragma once

constexpr int CAM_PIN_PWDN = -1;
constexpr int CAM_PIN_RESET = -1;
constexpr int CAM_PIN_XCLK = 15;
constexpr int CAM_PIN_SIOD = 4;
constexpr int CAM_PIN_SIOC = 5;
constexpr int CAM_PIN_D0 = 11;
constexpr int CAM_PIN_D1 = 9;
constexpr int CAM_PIN_D2 = 8;
constexpr int CAM_PIN_D3 = 10;
constexpr int CAM_PIN_D4 = 12;
constexpr int CAM_PIN_D5 = 18;
constexpr int CAM_PIN_D6 = 17;
constexpr int CAM_PIN_D7 = 16;
constexpr int CAM_PIN_VSYNC = 6;
constexpr int CAM_PIN_HREF = 7;
constexpr int CAM_PIN_PCLK = 13;

// Do not use GPIO26 to GPIO37: the flash and the octal PSRAM use them.
