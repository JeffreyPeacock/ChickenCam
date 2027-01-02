# Project instructions

## What this project is

ChickenCam is a web camera application for one ESP32-S3-CAM board. The basic firmware in `src/` has an image port (81, MJPEG) and a control port (80, HTTP and JSON). `client/camclient.cpp` is the client. The diagnostic is `tests/diagnostic.cpp`.

This repository is self-contained. Do not add a path, a link or a dependency to a different project of the owner. This board has no LoRa radio, no display and no known battery circuit.

## Hardware facts

Read from the board on 2026-12-28. `README.md` has the full table and the method.

- Chip: ESP32-S3 (QFN56) revision v0.2. The MAC of each board is in `etc/board.local.txt`, which git ignores.
- Flash: 16 MB, quad. PSRAM: 8 MB in the package, from the eFuse. The firmware finds it and it passes the test.
- USB bridge: CH340, `1a86:7523`, on UART0. `Serial` must use UART0, so `ARDUINO_USB_CDC_ON_BOOT` is 0.
- Secure boot and flash encryption are disabled. All six eFuse key blocks are empty.
- The automatic reset through DTR and RTS works. esptool did not need the BOOT button.
- esptool reads and writes work at 460800 baud.

## Rules that prevent errors

- Identify the board by its MAC, never by USB id or `ttyUSBn`. Many boards have the same USB id, `1a86:7523`, and the CH340 on this board has no serial number. `cam-dev.sh upload` compares the MAC before it writes. Do not use `pio run -t upload` directly, because it does not.
- A by-path name identifies the USB socket, not the board. If the board moves, run `./scripts/cam-dev.sh ports` again.
- Keep `board_build.arduino.memory_type = qio_opi`. The 8 MB PSRAM of this chip is octal. The stock `esp32-s3-devkitc-1` definition has no PSRAM and 8 MB of flash, so `platformio.ini` overrides both.
- Do not use GPIO26 to GPIO37. The flash and the octal PSRAM use them.
- `esptool` and `check` reset the board. Do not run them while a test is in progress on the board.
- `ESP.getEfuseMac()` is little-endian. The low byte is octet 1 of the MAC.

## Confirmed by test on 2026-12-28

`README.md` has the numbers and the method.

- The camera is an OV3660, PID `0x3660`, and the pin map in `include/board_pins.h` is correct.
- The PSRAM works: 0 errors in 8,257,524 bytes.
- The RGB LED is on GPIO48 and its color order is RGB. `neopixelWrite` sends GRB, so exchange the red and green arguments.
- The camera clock is 16 MHz with the weakest output of its pin (`GPIO_DRIVE_CAP_0`), because the clock disturbs WiFi on this board. Do not change one of the two without a stream test. `setSensorClock()` sets about 26 frames per second. More than 30 damages images. The camera must start at 20 MHz and then change, because a start at 16 MHz selects a driver mode that gives no frames.
- Do not use 800x600 JPEG. It gives slow, oversized frames. 640x480 and 1024x768 are stable at about 26 frames per second.

## Design stage

The project is in the design stage (2026-12-28). Read `docs/Architecture+Design.md` before you propose or write application code. It has the requirements of the owner, the recommendations that the owner did not accept yet, and the open decisions. Application code is C or C++. The README starts with a disclaimer that says this. Only the owner removes it. When the owner decides something, record it in the decision log there. Only the owner can change a status to accepted or rejected.

`README.md` has the low-light facts, a reported dark-scene JPEG fault and the USB port facts. The vendor datasheets are in `docs/datasheet/`. They are published deliberately, and `docs/datasheet/README-DISCLAIMER.md` gives the reason. If you add one, add its source link to `docs/datasheet/README-DISCLAIMER.md` and its checksum to `docs/SHA256SUMS`.

## Not confirmed

Do not state these as facts until the test is done. When a test gives an answer, update this section and `README.md`.

- The SD card slot. GPIO38, GPIO39 and GPIO40 have external pull-ups, but no card answered.
- The second USB port, and which pins are on the headers.
- The other two boards of the 3-pack (FORIOT `A42_FBBA0137-008US`). Add the MAC of each one to `etc/board.local.txt`.
- The cause of the 800x600 fault.
- Operation in low light, and whether the camera can see infrared light.

## Factory firmware

The diagnostic replaced the factory demo `led_strip` on 2026-12-28. A copy is in `etc/firmware/`, which git ignores, and `README.md` has the restore command.

## Build and gates

CI (automatic remote tests, `.github/workflows/tests.yml`) runs the first three gates on each push. Run all of them locally first, because a push to this repository is public immediately:

```bash
shellcheck -x scripts/*.sh scripts/lib/*.sh scripts/hooks/*    # must print nothing
./scripts/check-public.sh                      # before each commit and push
./scripts/cam-dev.sh build                     # firmware and tests/, must end in "succeeded"
make -C client test                            # client, simulated camera
./scripts/cam-dev.sh test servers              # when the board is attached, replaces its firmware
./scripts/cam-dev.sh check                     # when the board is attached
```

- `./scripts/cam-dev.sh test <name>` runs `tests/<name>.cpp` on the board and replaces its firmware. Each test program needs an `[env:test-<name>]` section in `platformio.ini`.
- Never report a hardware result that you did not observe. If the board was not attached, say that the check did not run.
- The application environment builds ESP-IDF from source (`framework = arduino, espidf`) with `config/sdkconfig.defaults`. Do not go back to the compiled Arduino libraries: their TCP send buffer of 5760 bytes and retransmission time of 3 s stop the stream. The test programs still use these libraries. The camera driver version is in `src/idf_component.yml`.
- `pio` is on `PATH`, outside a virtual environment. The scripts get esptool from PlatformIO, so this project has no `.python-version`.
- The platform is pinned to `espressif32@7.0.1` (Arduino core 2.0.17). That core includes `esp32-camera` and `esp_http_server`, so the test programs need no external library for them.
- A utility that prints JSON to the terminal must format it: one value on each line, with an indent of two spaces. This applies to each program and script in this repository. JSON between programs, such as the answer of the control port, stays compact.
- When a hardware, driver, WiFi or camera problem occurs, look for prior art before you make your own experiments. Search GitHub first (issues of `espressif/esp32-camera` and `espressif/arduino-esp32`, then similar projects), then the web. `README.md` has a list of related projects and their licenses. Put the links that helped into the ticket.
- In scripts, do not use `... | grep -q` with `set -o pipefail`. `grep -q` exits at the first match and the pipeline can return 141. Read the output into a variable first.

## Repository

- PUBLIC repository and PUBLIC board: `JeffreyPeacock/ChickenCam`. Commits, pushes, tickets, comments and board items must not contain personal data, secrets or network identification. That includes MAC and IP addresses, WiFi names, host names, email addresses, home paths, locations and camera images of the property. Read the full text before you send it.
- Board and field identifiers, labels and views: `docs/board-config.md`.
- The hook `scripts/hooks/pre-push` runs `check-public.sh` and refuses the push if it fails. In a new clone, run `git config core.hooksPath scripts/hooks`. Do not use `--no-verify`.
- `check-public.sh` finds only fixed patterns. It cannot find a WiFi name, a location or an image, and it does not read tickets.
- The commit author must use the GitHub no-reply address. `git config user.email` is set for this repository.
- GitHub account: `JeffreyPeacock`, for every GitHub operation. The default `gh` account can be a different one. Run each command as `GH_TOKEN=$(gh auth token --user JeffreyPeacock) gh ...`, and do not run `gh auth switch`, because all sessions share that setting. For a remote, use the SSH host alias `github-jeffreypeacock`. Before a push, make sure that the remote and the commit author belong to this account.
- Put WiFi names and passwords in `etc/secrets/`, never in a tracked file. `cam-dev.sh wifi` sends them to the board, which keeps them in its flash. Do not read `etc/secrets/wifi.txt` into the conversation and do not compile it into the firmware. A copy of the flash of a board contains the password, so do not publish one.
- No AI attribution in commits.
