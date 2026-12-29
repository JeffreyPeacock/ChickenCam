// The WiFi connection. The name and password are in the non-volatile memory
// of the device. They come from the serial port, not from the source code, so
// the firmware image contains no secret.
#pragma once

// Starts the network and connects if a name is stored.
void wifiStart();

// Call this repeatedly. It reads the serial port and keeps the connection.
void wifiUpdate();
