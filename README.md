# ChickenCam

[DISCLAIMER:  The project is still in early Design & Development.  Until this notice is removed everything here reflects early thinking and limited, or no implementation.]

ChickenCam is a web camera application for an ESP32-S3-CAM board. The board serves camera images over WiFi to a web browser.

The web application does not exist yet. The repository contains the build configuration, a script for the board, and a diagnostic firmware. The diagnostic tests the PSRAM (extra RAM in the chip package) and the camera.

## Quick start

You need PlatformIO (`pio`) on your `PATH`. PlatformIO supplies esptool, so you do not need a Python virtual environment.

1. Connect the board to the computer with its CH340 USB port.
2. Write the MAC of your board to `etc/board.local.txt`, in lower case, one MAC per line. `./scripts/cam-dev.sh chip-id` prints it. Git ignores this file.
3. Run `./scripts/cam-dev.sh check`. It tests access to the port and compares the MAC of the board.
4. Run `./scripts/cam-dev.sh flash`. It builds the firmware, writes it to the board and opens the serial monitor.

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

An eFuse is permanent memory in the chip that can be written one time. The PSRAM size comes from there, so it shows what the chip contains. The PSRAM test is in [Test results](#test-results).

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

These tests ran on one board on 2026-12-28. The first three rows come from the diagnostic in `src/main.cpp`. The other rows come from a temporary probe firmware that is not in the repository.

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

Do not connect the two ports to different power sources. It is not known if the board isolates them from each other.

## Planned use

One device goes in the enclosed coop and one goes in the outdoor run. The project is in the design stage. The requirements, the recommendations and the open decisions are in [docs/Architecture+Design.md](docs/Architecture+Design.md).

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
| Are the other two boards the same? | Run the diagnostic on each one. | [#15](https://github.com/JeffreyPeacock/ChickenCam/issues/15) |

## Layout

| Path | Contents |
|---|---|
| `platformio.ini` | build configuration: 16 MB flash, octal PSRAM, two application partitions |
| `include/board_pins.h` | camera pin map |
| `src/main.cpp` | diagnostic firmware |
| `scripts/cam-dev.sh` | build, upload, monitor and board check |
| `docs/Architecture+Design.md` | requirements, recommendations and open decisions |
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
