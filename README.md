# ChickenCam

[DISCLAIMER:  The project is still in early Design & Development.  Until this notice is removed everything here reflects early thinking and limited, or no implementation.]

ChickenCam is a web camera application for an ESP32-S3-CAM board. The board sends camera images over WiFi.

The basic firmware has two ports: one sends the images, and one receives control commands. A client program for a computer connects to both. See [The two network ports](#the-two-network-ports) and [The client](#the-client). There is no program yet that sends the stream to YouTube.

## Quick start

You need PlatformIO (`pio`) on your `PATH`. PlatformIO supplies esptool, so you do not need a Python virtual environment.

1. Connect the board to the computer with its CH340 USB port.
2. Write the MAC of your board to `etc/board.local.txt`, in lower case, one MAC per line. `./scripts/cam-dev.sh chip-id` prints it. Git ignores this file.
3. Run `./scripts/cam-dev.sh check`. It tests access to the port and compares the MAC of the board.
4. Run `./scripts/cam-dev.sh upload`. It builds the firmware and writes it to the board.
5. Write two lines to `etc/secrets/wifi.txt`: `WIFI_SSID=` with the name of your WiFi network, and `WIFI_PASSWD=` with its password. Git ignores this file. The network must be a 2.4 GHz network.
6. Run `./scripts/cam-dev.sh wifi`. It sends the two values to the board over USB and shows the address of the board.
7. Build the client with `make -C client`, then run `client/camclient ADDRESS view`. As an alternative, open `http://ADDRESS` in a browser.

The board keeps the WiFi values in its flash memory, which is not encrypted. A person who has the board can read them. The firmware image does not contain them.

Step 4 replaces the firmware on the board. On a new board, that is the factory demo. To put the demo back, see [Factory firmware](#factory-firmware).

`./scripts/cam-dev.sh help` lists all subcommands. To use a different board one time, set `CAM_MAC` to its MAC.

## The board

These values were read from the board on 2026-12-28 with esptool 5.3.1, the boot log and the Linux USB data.

| Item | Value | Source |
|---|---|---|
| Chip | ESP32-S3 (QFN56), revision v0.2 | esptool |
| Processor | dual core, 240 MHz maximum | esptool |
| Crystal | 40 MHz | esptool |
| Radios | 2.4 GHz WiFi, Bluetooth 5 LE | esptool |
| Flash | 16 MB, Boya, manufacturer `68`, device `4018`, quad, 3.3 V | esptool, boot log |
| PSRAM | 8 MB in the chip package, 3.3 V (`AP_3v3`) | eFuse, read by esptool |
| USB bridge | CH340, `1a86:7523`, no serial number, driver `ch341` | Linux |
| Secure boot | disabled | esptool |
| Flash encryption | disabled | esptool |
| eFuse key blocks | all six empty | esptool |
| Camera | OV3660, 3 megapixels | diagnostic firmware |
| Board | GOOUUU ESP32-S3-CAM, V1.5 | label on the board |
| Radio module | GOOUUU ESP32-S3-N16R8, with a printed antenna and a socket for an external antenna | label on the module |

An eFuse is permanent memory in the chip that can be written one time. The PSRAM size comes from there, so it shows what the chip contains. The PSRAM test is in [Test results](#test-results).

### Facts from a schematic

The project [zhuhai-esp/ESP32-S3-Goouuu-Cam](https://github.com/zhuhai-esp/ESP32-S3-Goouuu-Cam) contains a schematic of the GOOUUU ESP32-S3-CAM from 2024. It agrees with the tests of this board for the camera pins, the CH340, the RGB LED and the pull-ups on GPIO38 to GPIO40. It does not show a version, so V1.5 can be different. The schematic gives these facts:

- The circuit board is 62.7 mm by 28.0 mm. The antenna end of the module extends past it by about 5 mm.
- One LED connects directly to 3.3 V. It is always on, and software cannot turn it off.
- The `5V` pin is an output. A diode blocks current from this pin to the board. A user on [the Arduino forum](https://forum.arduino.cc/t/chinese-esp32-s3-cam/1318290) could not supply the board through it.
- Each USB-C port has the resistors that a USB-C charger looks for.
- The camera clock has no series resistor, and it also goes to a header pin.

It is not known how to select the external antenna. The schematic does not show the parts inside the module. R6 and R7 on the schematic belong to the serial port, not to the antenna.

## How the board was identified

1. The kernel log showed one new USB device at 20:18, a CH340 serial bridge. Linux gave it the name `/dev/ttyUSB0`.
2. esptool connected through the bridge and reported an ESP32-S3. The automatic reset into the bootloader worked each time.
3. The flash and PSRAM sizes, 16 MB and 8 MB, matched an N16R8 module.
4. The boot log and the partition table identified the factory firmware.
5. The owner identified the board as an ESP32-S3-CAM. esptool cannot detect a camera, and the factory demo does not use one.

## Factory firmware

The board arrived with a demo named `led_strip`. The diagnostic replaced it on 2026-12-28. It was compiled on 2021-08-17 with ESP-IDF `v4.4-dev-2594-ga20df743f1-dirty`. It runs an LED rainbow, starts the native USB of the chip as `303a:4001`, and prints test lines every 1.5 s.

The demo is built for 2 MB of flash, and its partition table has one application partition:

| Name | Offset | Size |
|---|---|---|
| `nvs` | `0x9000` | 24 KB |
| `phy_init` | `0xf000` | 4 KB |
| `factory` | `0x10000` | 1 MB |

A copy of the first 1.06 MB of the flash is in `etc/firmware/factory-led_strip-0x0-0x110000.bin`. It contains the bootloader, the partition table and the application. Git ignores that directory, so a clone does not have the file. The whole file matched the flash immediately before the demo was replaced. The restore procedure was not tested.

To put the demo back, run this command from the project directory. The command replaces the firmware on the board.

```bash
pio pkg exec -p tool-esptoolpy -- esptool.py --chip esp32s3 --port <port> \
    write_flash 0x0 etc/firmware/factory-led_strip-0x0-0x110000.bin
```

`./scripts/cam-dev.sh ports` prints the value for `<port>`.

## Test results

These tests ran on one board on 2026-12-28. The first three rows come from the diagnostic, which is now `tests/diagnostic.cpp`. The other rows come from a temporary probe firmware that is not in the repository.

| Test | Result |
|---|---|
| Camera sensor | OV3660, PID `0x3660`, address `0x3c`, maximum 2048x1536, JPEG encoder in the sensor |
| Camera pin map | correct, frames arrive |
| PSRAM size | 8 MB, found by the firmware |
| PSRAM, 8,257,524 bytes, 4 patterns | 0 errors, 34.8 MB/s write, 39.6 MB/s read in a loop of 32-bit words |
| Internal RAM | 356,076 bytes of heap, 321,768 free before the camera and WiFi start |
| WiFi | a scan found networks |
| RGB LED | on GPIO48. The color order is RGB, not GRB. |
| SD card | not confirmed. A mount on GPIO38, GPIO39 and GPIO40 got no answer from a card. |

The core function `neopixelWrite` sends GRB, so it exchanges red and green on this LED. The camera image became greener for red and redder for green, in each of six repeats.

GPIO38, GPIO39 and GPIO40 stayed high against the internal pull-down, so each one has an external pull-up. That agrees with an SD card slot on these pins.

### Camera frame rates

The settings were JPEG quality 12, a 20 MHz camera clock and two frame buffers in PSRAM. Frames went to memory only, so these numbers do not include WiFi.

| Size | Frames per second | Average frame | Data rate |
|---|---|---|---|
| 320x240 | 27.8 | 3 KB | 0.7 Mbit/s |
| 640x480 | 27.8 | 9 KB | 2.0 Mbit/s |
| 800x600 | 10.6 to 27.8, unstable | 15 to 38 KB | do not use |
| 1024x768 | 27.8 | 21 KB | 4.7 Mbit/s |
| 1280x720 | 17.4 | 31 KB | 4.3 Mbit/s |
| 1280x1024 | 14.7 | 46 KB | 5.4 Mbit/s |
| 1600x1200 | 13.9 | 68 KB | 7.6 Mbit/s |
| 1920x1080 | 17.4 | 76 KB | 10.5 Mbit/s |
| 2048x1536 | 11.1 | 106 KB | 9.4 Mbit/s |

One 2048x1536 image was sent to the computer. Its CRC matched and it decoded correctly. A more detailed scene gives larger frames.

At 800x600, eight of eight repeat trials were slow, and some frames were up to seven times the normal size. The cause is not known, see [#18](https://github.com/JeffreyPeacock/ChickenCam/issues/18).

## Low light

The sensor has a night mode, but it needs some visible light. These values come from the OV3660 datasheet, a preliminary specification from 2011. A copy is in [docs/datasheet](docs/datasheet/README-DISCLAIMER.md).

| Item | Value |
|---|---|
| Sensitivity | 670 mV/lux-sec |
| Signal-to-noise ratio | 34 dB maximum |
| Dynamic range | 70 dB at 8x gain |
| Dark current (a source of noise in the dark) | "TBD" |
| Minimum light level | not given |

In night mode, the sensor decreases the frame rate when exposure and gain reach their limits. Each frame then gets a longer exposure. The image is brighter, but movement blurs. Register `0x3A00[2]` enables this mode, and the camera driver sets it with `set_aec2`.

[Issue 866](https://github.com/espressif/esp32-camera/issues/866) of `esp32-camera` reports a fault with an OV3660 on a different ESP32-S3 board. In dark scenes at 2048x1536, the sensor sent incomplete JPEG images. The author turned night mode off, and the fault stayed. This fault was not tested on the ChickenCam board.

The datasheet does not mention infrared light. Many camera lenses have a filter that blocks it.

## The two USB-C ports

The board has two ports because each one does a task that the other cannot do.

| | Serial port ("TTL") | Native port ("OTG") |
|---|---|---|
| Connects to | the CH340, then UART0 | the USB controller in the ESP32-S3, GPIO19 and GPIO20 |
| The computer sees | always a serial port | the device that the firmware selects |
| Use | upload, log output, automatic reset | upload, JTAG (step-by-step debugging), USB device or USB host |

The serial port stays available when the firmware crashes, because the CH340 does not depend on the ESP32-S3. ChickenCam needs only this port. All tests used it. The description of the native port comes from the chip datasheet and the product listing.

Do not connect the two ports to different power sources. In the schematic, the 5 V lines of the two ports connect directly to each other.

## Planned use

One device goes in the enclosed coop and one goes in the outdoor run. The project is in the design stage. The requirements, the recommendations and the open decisions are in [docs/Architecture+Design.md](docs/Architecture+Design.md).

The project first finds the limits of this board. A separate program will later send the streams to YouTube. Its plan, and other devices that are not active now, are in [docs/Alternatives.md](docs/Alternatives.md).

## The product

The owner bought a pack of three boards. The vendor is FORIOT, the model is `A42_FBBA0137-008US` and the Amazon ASIN is `B0GD2BZ9B1`. The listing names an ESP32-S3-WROOM N16R8 module, an OV3660 camera and two USB-C ports. Only one of the three boards was tested.

These limits come from the Espressif module datasheet, version 1.8:

- The ambient temperature range of the N16R8 module is -40 to 65 °C.
- The module needs 3.0 to 3.6 V, from a supply that can deliver at least 0.5 A.
- The WiFi transmit current has a peak of 355 mA. The camera current is additional.
- WiFi is 2.4 GHz only. Bluetooth is LE only.

## GPIO use

| GPIO | Use |
|---|---|
| 4 to 13, 15 to 18 | camera |
| 26 to 37 | flash and PSRAM, do not use |
| 38, 39, 40 | probably the SD card: CMD, CLK, D0 |
| 43, 44 | UART0, to the CH340 |
| 19, 20 | native USB of the chip |
| 48 | RGB LED |
| 0, 3, 45, 46 | read at reset to select the boot mode, use with care |
| 1, 2, 14, 21, 41, 42, 47 | no strong load found, so probably free |

Of the pins that are probably free, only GPIO1 and GPIO2 are on ADC1. GPIO14 is on ADC2, which WiFi also uses.

## Not known yet

| Question | Test | Ticket |
|---|---|---|
| Does the SD card slot work? | Put a FAT32 card in the slot and mount it on GPIO38, GPIO39 and GPIO40. | [#17](https://github.com/JeffreyPeacock/ChickenCam/issues/17) |
| At what light level do images fail, and at which sizes? | Decrease the light in steps. Record the exposure, the gain, the frame rate and the incomplete images at each size. | [#2](https://github.com/JeffreyPeacock/ChickenCam/issues/2) |
| Can the camera see infrared light? | Point a TV remote at the camera and press a button. A bright spot in the image means yes. | [#13](https://github.com/JeffreyPeacock/ChickenCam/issues/13) |
| Does the second USB-C port work? | Connect it to the computer. The chip must appear as an Espressif device, `303a`. | [#16](https://github.com/JeffreyPeacock/ChickenCam/issues/16) |
| Can the native USB-C port supply the board? | Disconnect the serial port. Connect the native port to a 5 V USB supply. The power LED must come on. | [#16](https://github.com/JeffreyPeacock/ChickenCam/issues/16) |
| Which free pins are on the headers? | Read the labels on the board. | [#14](https://github.com/JeffreyPeacock/ChickenCam/issues/14) |
| What is the WiFi range and data rate? | Serve images over WiFi at the final location. | [#3](https://github.com/JeffreyPeacock/ChickenCam/issues/3) |
| Are the other two boards the same? | Run `cam-dev.sh test diagnostic` on each one. | [#15](https://github.com/JeffreyPeacock/ChickenCam/issues/15) |

## The two network ports

Both ports use HTTP, so a browser or `curl` can also connect to them. In the examples, replace `ADDRESS` with the address of the board.

| Port | Request | Result |
|---|---|---|
| 81, images | `GET /` or `GET /stream` | MJPEG: one HTTP answer that does not end, with one JPEG image after another |
| 80, control | `GET /` | a page for a browser that shows the stream and has a menu of the commands |
| 80, control | `GET /status` | the state of the device, the camera settings and the stream, in JSON |
| 80, control | `POST /set?size=640x480&quality=20` | changes one or more settings and returns all of them |
| 80, control | `POST /defaults` | sets all settings to their start values and returns them |
| 80, control | `POST /restart` | restarts the device |

To see the images in a browser, open `http://ADDRESS`. Close the client first, because the camera serves one viewer. If the stream stops, this page connects again. The address `http://ADDRESS:81` shows only the stream, and a browser then keeps the last image when the stream stops.

```bash
curl http://ADDRESS/status
curl -X POST 'http://ADDRESS/set?size=640x480&quality=20'
```

| Setting | Values | Meaning |
|---|---|---|
| `size` | 320x240, 640x480, 1024x768, 1280x720, 1600x1200, 2048x1536 | image size, 1024x768 at the start |
| `quality` | 8 to 63 | JPEG quality, 12 at the start. A lower number is a better image and a larger frame. The page calls it "Compression". |
| `brightness` | -2 to 2 | brightness |
| `mirror`, `flip` | 0 or 1 | exchanges left and right, or top and bottom |
| `lamp` | 0 to 100 | white light from the color LED of the board, in percent. 0 at the start. |
| `night` | 0 or 1 | permits the longest exposure and the highest gain of the sensor in the dark. The frame rate decreases and the image has more noise. |

- The image port serves one client. A second client gets the HTTP error 503.
- If one value in a `/set` request is incorrect, the camera changes nothing and returns the HTTP error 400.
- The settings return to the start values after a restart.
- There is no password and no encryption. Each device on the same network can see the images and change the settings. Use an isolated network.

## The client

`client/camclient` is a C++ program for Linux. Build it with `make -C client`. The `view` command needs `ffplay`, which is part of FFmpeg.

| Command | Result |
|---|---|
| `camclient ADDRESS view` | shows the images in a window and reads commands from the terminal at the same time. If the stream stops, it connects again. |
| `camclient ADDRESS stream --seconds 10` | measures the frame rate and the data rate, and counts damaged frames |
| `camclient ADDRESS stream --save DIR` | writes each frame to a file |
| `camclient ADDRESS status` | shows the state of the camera |
| `camclient ADDRESS set quality=20 flip=1` | changes settings |
| `camclient ADDRESS defaults` | sets all settings to their start values |
| `camclient ADDRESS restart` | restarts the camera |

`make -C client test` tests the client with a simulated camera.

## Multithreading and multiprocessing

This section explains how to do more than one thing at a time on this chip. The plan for the application is in [docs/Architecture+Design.md](docs/Architecture+Design.md#threads).

### What the chip can do

| Method | Available | Meaning |
|---|---|---|
| Multithreading | yes | Several threads share one program and one memory. FreeRTOS, the small operating system on the chip, calls a thread a task. |
| Two processors | yes | The chip has two equal cores at 240 MHz. One task on each core runs at the same instant. This is symmetric multiprocessing (SMP). |
| Separate processes | no | Each process on a computer has its own protected memory. This chip does not have that. An error in one task can damage the data of a different task or restart the device. |

### How FreeRTOS selects a task

- Each task has a priority from 0 to 24. A higher number is more important.
- Each core runs the task with the highest priority that is ready and permitted on that core.
- If a task with a higher priority becomes ready, it interrupts the task that runs. In the test, the longest delay was 13 µs.
- If two ready tasks have the same priority, they share the core in turns of 1 ms.
- A task that waits for a queue, a notification, a socket or a timer uses almost no processor time.
- A task that never waits stops all tasks of lower priority on its core.

A task can be fixed to core 0 or core 1, or it can run on either core. WiFi, TCP/IP and the camera driver are fixed to core 0, and `setup` and `loop` run on core 1. Put long calculations on core 1.

### Create a task

`xTaskCreatePinnedToCore` starts a task. The stack size is in bytes. Each task is a function that does not return.

```cpp
static void blinkTask(void *) {
  for (;;) {
    // Do the work here.
    vTaskDelay(pdMS_TO_TICKS(500));  // Other tasks run during this time.
  }
}

void startBlink() {
  const BaseType_t created = xTaskCreatePinnedToCore(
      blinkTask, "blink", 4096, nullptr, /* priority */ 2, nullptr, /* core */ 1);
  if (created != pdPASS) Serial.println("cannot create the task");
}
```

`uxTaskGetStackHighWaterMark(nullptr)` gives the smallest free stack of the current task since it started, in bytes. Measure it during a long test, then select the stack size.

### Send data between tasks

Use a queue. It copies each item and needs no other lock. For a large object, such as a camera frame, send the pointer. The receiver then owns the object and must release it.

This sender never waits. If the queue is full, it discards the oldest frame:

```cpp
static QueueHandle_t frames = xQueueCreate(1, sizeof(camera_fb_t *));

static void captureTask(void *) {
  for (;;) {
    camera_fb_t *frame = esp_camera_fb_get();  // waits for the camera
    if (frame == nullptr) {
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }
    while (xQueueSend(frames, &frame, 0) != pdTRUE) {
      camera_fb_t *oldest = nullptr;
      if (xQueueReceive(frames, &oldest, 0) == pdTRUE) {
        esp_camera_fb_return(oldest);
      }
    }
  }
}

static void sendTask(void *) {
  camera_fb_t *frame = nullptr;
  for (;;) {
    if (xQueueReceive(frames, &frame, portMAX_DELAY) == pdTRUE) {
      // Send frame->buf, frame->len bytes, to the viewer here.
      esp_camera_fb_return(frame);
    }
  }
}
```

The driver needs enough frame buffers. In this example, the sender can hold one frame, the queue one and the capture task one, so set `fb_count` to 4.

### Protect shared data

If two tasks change the same variable, use a lock. In the test, two cores added to one variable without a lock, and about half of the counts were lost. `volatile` does not prevent this.

```cpp
static SemaphoreHandle_t settingsLock = xSemaphoreCreateMutex();
static int jpegQuality = 12;

void setQuality(int value) {
  xSemaphoreTake(settingsLock, portMAX_DELAY);
  jpegQuality = value;
  xSemaphoreGive(settingsLock);
}
```

Hold a lock for a short time only. Do not send data to the network or write to the SD card while you hold it. For one number or flag, `std::atomic` is sufficient.

### React to an interrupt

An interrupt function runs at once and stops the task on its core. Keep it short: wake a task, and do the work in the task. This example is for a motion sensor on GPIO21. It was compiled, but no sensor was connected.

```cpp
constexpr int MOTION_PIN = 21;
static TaskHandle_t motionHandle = nullptr;

static void IRAM_ATTR onMotion() {
  BaseType_t wake = pdFALSE;
  vTaskNotifyGiveFromISR(motionHandle, &wake);
  portYIELD_FROM_ISR(wake);
}

static void motionTask(void *) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);  // waits for the sensor
    Serial.println("motion");
  }
}

void startMotion() {
  pinMode(MOTION_PIN, INPUT_PULLDOWN);
  if (xTaskCreatePinnedToCore(motionTask, "motion", 4096, nullptr, 4,
                              &motionHandle, 1) == pdPASS) {
    attachInterrupt(digitalPinToInterrupt(MOTION_PIN), onMotion, RISING);
  }
}
```

In an interrupt function, use only the FreeRTOS functions with names that end in `FromISR`. Do not use `Serial`, `malloc` or a lock there.

### When a second core helps

| Work | Gain from the second core | Reason |
|---|---|---|
| Calculation on data in the cache | 2.00 times as fast | each core has its own work |
| Reads of large data in the PSRAM | 1.03 times as fast | both cores share one connection of about 60 MB/s |
| Work that waits for the network, the SD card or the camera | not measured | one core can already do other work during the wait |

Camera frames are in the PSRAM. To process a frame faster, read less of it, for example a smaller image.

### Common faults

| Symptom | Probable cause | Correction |
|---|---|---|
| Restart with `Task watchdog got triggered` | A task on core 0 did not wait for 5 s. | Move the work to core 1, or add a wait. |
| Restart with `Stack canary watchpoint triggered` | The stack of a task is too small. | Increase the stack size. Do not put large arrays on the stack. |
| Capture stops | A task did not return a frame buffer. | Call `esp_camera_fb_return` on each path, also after an error. |
| Two tasks wait forever | Each task holds a lock that the other one needs. | Always take the locks in the same order. |
| Wrong values that occur rarely | Shared data has no lock. | Use a queue or a lock. |

`tests/threads.cpp` proves the parallel work, the priorities, the queue and the lock. See [Test programs](#test-programs).

## Test programs

Each file in `tests/` is a small firmware that proves one idea. Connect one board to the computer, then run a program by its name:

```bash
./scripts/cam-dev.sh test threads
```

The command compares the MAC, writes the program to the board and shows one run. The program replaces the firmware on the board. To write the ChickenCam firmware again, run `./scripts/cam-dev.sh upload`. The WiFi values stay on the board.

| Program | What it proves | Result |
|---|---|---|
| `diagnostic` | The PSRAM and the camera work. | passed on 2026-12-29 on one board |
| `servers` | Both ports work at the same time, and the image port recovers when a client disappears. | passed on 2026-12-29 on one board |
| `threads` | Tasks run in parallel on two cores. | passed on 2026-12-29 on one board |
| `sdcard` | The SD card is fast enough for video, and recording does not decrease the frame rate. | did not run on 2026-12-29, because no card answered |

Measurements from `threads`:

| Measurement | Result |
|---|---|
| Two blocks of calculation, one core and two cores | 503.7 ms and 252.3 ms, 2.00 times as fast |
| PSRAM read, one core and two cores | 60.2 MB/s and 62.2 MB/s, 1.03 times as fast |
| Longest delay of a high-priority task while its core is busy | 13 µs |
| Queue from core 1 to core 0 | 20,000 items, 0 errors, 1.6 µs for each item |
| Slow receiver, queue that discards the oldest item | longest send 6 µs, 73 of 100 items discarded |
| Two cores that add to one variable with no lock | 100,412 of 200,000 counts, so shared data needs a lock |

`servers` connects the board to its own ports, so it needs no WiFi and does not measure the WiFi data rate:

| Measurement | Result |
|---|---|
| Stream at 1024x768 | 100 of 100 frames complete, 18.1 frames per second with a camera clock of 16 MHz |
| Answer of the control port during the stream | about 200 ms |
| Client that stays connected but reads nothing | released after 10.8 s |
| 20 connections one after another | no memory lost |

`camclient` measured the stream over WiFi on 2026-12-29. The signal was -46 dBm, and the computer was on a different network behind a router and its own WiFi:

| Image size | Frames per second | Data rate |
|---|---|---|
| 640x480 | 18.0 | 1.7 Mbit/s |
| 1024x768 | 18.3 | 3.3 Mbit/s |
| 2048x1536 | 9.1 | 7.7 Mbit/s |

No frame was damaged. The longest pause between two frames was 0.16 s in 15 s. A change of the image size was visible after 0.15 s to 0.26 s. At 1024x768 the camera is now the limit, because the board reads 18.1 frames per second without WiFi.

### The network values of the build

The first firmware used the compiled Arduino libraries, and its stream often stopped for 1 s to 2 s or ended. Two values in these libraries cause that, and a program cannot change them:

| Value | Arduino libraries | This firmware |
|---|---|---|
| TCP send buffer | 5760 bytes | 65534 bytes |
| First wait before a lost packet is sent again | 3 s | 0.3 s, and 1.5 s in the test below |
| 1024x768 stream over the same network | 8.2 to 9.9 frames/s, pauses to 1.6 s | 17.9 to 18.3 frames/s, pauses to 0.16 s |

The application therefore builds the ESP-IDF libraries from source, with the values in `config/sdkconfig.defaults`. Espressif uses the same buffer size in its [streaming examples](https://github.com/espressif/esp-adf/blob/master/adf_examples/protocols/rtsp_cli/sdkconfig.defaults).

### The camera clock disturbs WiFi

The camera needs a clock signal from the chip, on GPIO15. This clock disturbs the WiFi radio of this board, and the stream then becomes slow or stops. Three values of the firmware prevent it:

| Value | Usual | This firmware |
|---|---|---|
| Camera clock | 20 MHz | 16 MHz |
| Output strength of the clock pin | 2 (of 0 to 3) | 0, the weakest |
| Clock multiplier in the sensor at 16 MHz | 17.8 frames/s | about 26 frames/s |

A test firmware changed these values on 2027-01-02, at 1024x768 and with a signal of about -48 dBm. Each block was 45 s, and the settings alternated. The first two rows used the previous multiplier:

| Setting | First wait for a lost packet | Frames received | Pauses over 0.3 s for each minute | Longest pause |
|---|---|---|---|---|
| Usual pin output | 1.5 s | 90 % of 17.8 frames/s | 4.4 | 4.29 s |
| Weakest pin output | 0.3 s | 99 % of 17.8 frames/s | 1.2 | 0.84 s |
| Weakest pin output | 0.3 s | 100 % of 26.5 frames/s | 0 | 0.22 s |
| Weakest pin output | 0.3 s | 100 % of 29.8 frames/s | 0.2 | 0.31 s |

The blocks of the last two rows ran later than the others, and the radio conditions change with time. No image of these blocks was damaged. With a sensor clock for 34 frames per second, 5 of 38 images were damaged, so 30 is the maximum. The compression value has little effect on the frame rate, because the sensor makes the JPEG images.

The sizes with this firmware, 5 s for each one:

| Image size | Frames per second | Data rate |
|---|---|---|
| 640x480 | 25.9 | 2.3 Mbit/s |
| 1024x768 | 25.6 | 4.9 Mbit/s |
| 1280x720 | 15.5 | 3.5 Mbit/s |
| 1600x1200 | 12.1 | 5.2 Mbit/s |
| 2048x1536 | 8.9 | 6.0 Mbit/s |

The newer camera driver of Espressif, `esp_video`, was not better. Its stream had pauses up to 3.03 s at 640x480.

Other users reported the same interference: issues [60](https://github.com/espressif/esp32-camera/issues/60), [662](https://github.com/espressif/esp32-camera/issues/662), [687](https://github.com/espressif/esp32-camera/issues/687) and [869](https://github.com/espressif/esp32-camera/issues/869) of the camera driver, and [the ESP32 forum](https://esp32.com/viewtopic.php?p=17021).

The camera must start at 20 MHz and change to 16 MHz after that. If it starts at 16 MHz, the driver selects an experimental transfer mode, and no frame arrives. The driver project describes [that mode](https://github.com/espressif/esp32-camera/issues/574) and [a fault with the OV3660 in it](https://github.com/espressif/esp32-camera/issues/853), which driver version 2.1.9 corrects. The installed driver is older.

In 1 of 25 starts, the camera did not accept its settings and sent no images. The cause is not known. The firmware now tries the settings up to five times and prints the reason on the serial port.

`sdcard` needs a FAT32 card in the slot and 64 MB of free space. It does not format the card. It writes one file, `cctest.bin`, and deletes it.

At 1024x768 and 27.8 frames per second, one camera makes about 0.59 MB/s. That is about 2.1 GB for each hour and 51 GB for each day. A 32 GB card holds about 15 hours, and a 128 GB card holds about 60 hours. These numbers are calculated from the measured frame size.

## Related projects

Look here before you solve a problem with the camera, WiFi or motion detection again.

| Project | License | Use for ChickenCam |
|---|---|---|
| [espressif/esp32-camera](https://github.com/espressif/esp32-camera) | Apache-2.0 | the camera driver. Search its issues first for a camera fault. |
| [s60sc/ESP32-CAM_MJPEG2SD](https://github.com/s60sc/ESP32-CAM_MJPEG2SD) | AGPL-3.0 | the nearest project: motion detection by image or PIR sensor, SD card recording, MJPEG and RTSP streams, ESP32-S3 and OV3660 |
| [easytarget/esp32-cam-webserver](https://github.com/easytarget/esp32-cam-webserver) | LGPL-2.1 | web page and camera settings |
| [rzeldent/esp32cam-rtsp](https://github.com/rzeldent/esp32cam-rtsp) | GPL-3.0 | RTSP stream and configuration page |
| [arkhipenko/esp32-cam-mjpeg-multiclient](https://github.com/arkhipenko/esp32-cam-mjpeg-multiclient) | BSD-3-Clause | one MJPEG stream for several clients, with FreeRTOS tasks |
| [profharris/GOOUUU_ESP32-S3-CAM](https://github.com/profharris/GOOUUU_ESP32-S3-CAM) | MIT | pin map and description of the same board |
| [profharris/GOOUUU-Tech-ESP32-S3-CAM-Expansion-Board](https://github.com/profharris/GOOUUU-Tech-ESP32-S3-CAM-Expansion-Board) | MIT | expansion board for the same board, and pictures of similar boards |
| [zhuhai-esp/ESP32-S3-Goouuu-Cam](https://github.com/zhuhai-esp/ESP32-S3-Goouuu-Cam) | none, do not copy | schematic and pin picture of the same board |
| [ManuelRandazzo/ESP32-S3_N16R8_DevKitC_GOOUUU](https://github.com/ManuelRandazzo/ESP32-S3_N16R8_DevKitC_GOOUUU) | CC-BY-SA-4.0 | board with a similar radio module and no camera: photo, 3D model and KiCad files |
| [AlexxIT/go2rtc](https://github.com/AlexxIT/go2rtc) | MIT | candidate for the YouTube uploader |
| [bluenviron/mediamtx](https://github.com/bluenviron/mediamtx) | MIT | candidate for the YouTube uploader |

ChickenCam has the MIT license. Do not copy code from a project with an AGPL, GPL or LGPL license into it. You can read such a project to learn the method.

## Layout

| Path | Contents |
|---|---|
| `platformio.ini` | build configuration: 16 MB flash, octal PSRAM, two application partitions |
| `config/sdkconfig.defaults` | ESP-IDF configuration of the application, with the network values |
| `config/partitions.csv` | flash layout |
| `CMakeLists.txt`, `dependencies.lock` | files that the ESP-IDF build needs in the project root |
| `src/idf_component.yml` | version of the camera driver |
| `include/board_pins.h` | camera pin map |
| `src/main.cpp` | start of the ChickenCam firmware |
| `src/cam.cpp` | camera start and settings |
| `src/capture.cpp` | capture task, takes each frame and discards old ones |
| `src/analysis.cpp` | analysis task, measures the light |
| `src/stream_server.cpp` | image port |
| `src/control_server.cpp` | control port |
| `src/wifi_link.cpp` | WiFi connection |
| `client/` | client program and its test |
| `tests/` | test programs that prove one idea each, see [Test programs](#test-programs) |
| `scripts/cam-dev.sh` | build, upload, monitor and board check |
| `docs/Architecture+Design.md` | requirements, recommendations and open decisions |
| `docs/Alternatives.md` | alternative devices (not active) and the plan for the YouTube uploader |
| `docs/board-config.md` | identifiers, fields and labels of the ticket board |
| `.github/workflows/tests.yml` | CI: script checks and firmware build |
| `docs/datasheet/` | copies of the vendor datasheets, with source links and a [disclaimer](docs/datasheet/README-DISCLAIMER.md) |
| `docs/SHA256SUMS` | checksums of the datasheets |
| `scripts/check-public.sh` | finds private data in the files and commits |
| `scripts/hooks/` | git hook that refuses a push if private data is found |
| `etc/board.local.txt` | the MAC of each board, ignored by git |
| `etc/firmware/` | factory firmware copy, ignored by git |
| `etc/secrets/` | the location for WiFi passwords, ignored by git. Create it when you need it. |

## License

MIT, see [LICENSE](LICENSE). The license does not apply to the vendor datasheets in `docs/datasheet/`, see the [disclaimer](docs/datasheet/README-DISCLAIMER.md).
