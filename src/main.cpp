// ChickenCam: one port for the images and one port for the control commands.

#include <Arduino.h>

#include "analysis.h"
#include "cam.h"
#include "capture.h"
#include "control_server.h"
#include "stream_server.h"
#include "wifi_link.h"

void setup() {
  Serial.begin(115200);
  Serial.println("\nChickenCam");
  // Without a camera, the control port still works and reports the fault.
  if (camStart()) {
    Serial.println("camera: ok");
    if (!captureStart()) Serial.println("capture: FAIL");
    if (!analysisStart()) Serial.println("analysis: FAIL");
  }
  wifiStart();  // the servers need the network layer
  if (!controlServerStart()) Serial.println("control port: FAIL");
  if (!streamServerStart()) Serial.println("image port: FAIL");
}

void loop() {
  wifiUpdate();
  if (restartRequested()) {
    delay(500);  // the answer must reach the client first
    ESP.restart();
  }
  delay(20);
}
