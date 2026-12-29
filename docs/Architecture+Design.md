# ChickenCam architecture and design

This document records the requirements, the architecture and each design decision with its reason. The project is in the design stage, and no application code exists.

## How to use this document

- Each decision has a number that does not change. Add a new decision at the end of the log.
- The status is one of these: proposed (the owner did not decide yet), accepted (the owner decided), rejected, or replaced by AD-nn.
- Only the owner can accept or reject a decision.
- Do not delete a decision or change its meaning. If a decision changes, add a new one and set the status of the old one to "replaced by AD-nn".
- Hardware facts and test results are in `README.md`. This document refers to them and does not repeat them.

## Requirements from the owner

| Device | Location | Light |
|---|---|---|
| Coop camera | in the enclosed coop | always needs a lamp |
| Run camera | in the outdoor run | sun and shade by day, no chickens there at night |

1. The firmware must detect low light and scale the image capture to match it.
2. Wanted: the coop camera does not stream all the time. It detects motion with the camera, then starts the stream.
3. Wanted: the run camera detects predators that enter the run or try to enter it.
4. The owner prefers C and C++ for all code, for performance.

## Architecture

There are two devices with the same hardware. Each device captures images, measures light and motion, and serves images over WiFi. The part that receives the images is not decided, see OD-1.

### Threads

The chip has two cores and runs FreeRTOS, a small real-time operating system. FreeRTOS calls a thread a task. Tasks run in parallel on the two cores, and tasks on one core share it by priority. When a task waits for a frame, a socket or a timer, another task runs.

There are no separate processes. All tasks share one memory space, so an error in one task can stop the whole device.

These values come from the installed SDK (Arduino core 2.0.17):

| Task | Core |
|---|---|
| WiFi | 0 |
| TCP/IP | 0 |
| Camera driver | 0 |
| Arduino `setup` and `loop` | 1 |
| HTTP server | no fixed core by default |

## Decision log

| Number | Decision | Status | Ticket |
|---|---|---|---|
| AD-01 | C and C++ for all application code | accepted | none |
| AD-02 | A permanent lamp in the coop | accepted | none |
| AD-03 | FreeRTOS tasks for capture, analysis, stream and control | proposed | [#4](https://github.com/JeffreyPeacock/ChickenCam/issues/4) |
| AD-04 | Discard old frames when a viewer is slow | proposed | [#5](https://github.com/JeffreyPeacock/ChickenCam/issues/5) |
| AD-05 | A second HTTP server instance for the stream | proposed | [#6](https://github.com/JeffreyPeacock/ChickenCam/issues/6) |
| AD-06 | Sensor exposure and gain as the light measurement | proposed | [#8](https://github.com/JeffreyPeacock/ChickenCam/issues/8) |
| AD-07 | Motion detection by frame comparison in the coop | proposed | [#9](https://github.com/JeffreyPeacock/ChickenCam/issues/9) |
| AD-08 | A PIR sensor and a lamp at the run | proposed | [#10](https://github.com/JeffreyPeacock/ChickenCam/issues/10) |
| AD-09 | 1024x768 for live video, 2048x1536 for still images | proposed | [#12](https://github.com/JeffreyPeacock/ChickenCam/issues/12) |
| AD-10 | Constant power at both devices, no battery | accepted | none |
| AD-11 | One application for both cameras, with a role setting | accepted | [#7](https://github.com/JeffreyPeacock/ChickenCam/issues/7) |

### AD-01: C and C++ for all application code

Status: accepted, 2026-12-28

Decision: Write all application code in C or C++.

Reason: The owner wants performance. The camera driver, the HTTP server and FreeRTOS have C interfaces, and the current code is C++.

### AD-02: A permanent lamp in the coop

Status: accepted, 2026-12-28

Decision: The coop always has a lamp.

Reason: The coop is enclosed. The camera needs some visible light, also in night mode.

The type of lamp is not decided. An infrared lamp is possible only if a test shows that the camera can see infrared light.

### AD-03: FreeRTOS tasks

Status: proposed, 2026-12-28

Decision: Divide the application into the four tasks below. Use FreeRTOS tasks, not `std::thread`.

Reason: One task can work while a different task waits. FreeRTOS tasks set the core, the priority and the stack size directly.

| Task | Core | Work |
|---|---|---|---|
| Capture | 1 | gets each frame and gives it to the other tasks |
| Analysis | 1, lower priority than capture | motion and light level |
| Stream | no fixed core | sends frames to the viewers |
| Control | no fixed core | web page, settings, status |

A watchdog (a timer that restarts a device that stops) monitors the idle task of core 0 with a limit of 5 s. A task on core 0 that never waits causes a restart.

### AD-04: Discard old frames when a viewer is slow

Status: proposed, 2026-12-28

Decision: Pass frames between tasks with a FreeRTOS queue. If the queue is full, discard the oldest frame.

Reason: A slow viewer must not make the capture or the motion detection wait.

A frame buffer must go back to the driver after the last task uses it. If it does not, the capture stops.

### AD-05: A second HTTP server instance for the stream

Status: proposed, 2026-12-28

Decision: Serve the stream from its own HTTP server instance, on a second port.

Reason: One instance runs its handlers in one task. A stream handler that does not return blocks all other pages.

### AD-06: Sensor exposure and gain as the light measurement

Status: proposed, 2026-12-28

Decision: Use the exposure and gain values of the sensor as the light measurement. As the light decreases, change the image size, the frame rate and night mode. Use different thresholds for the two directions, so that the mode does not change repeatedly at dusk. The thresholds must come from a test, because the datasheet gives no minimum light level.

Reason: These values are available from the sensor, so no light sensor is necessary.

This matters most for the run at dawn, at dusk and in shade. The light in the coop is almost constant.

### AD-07: Motion detection by frame comparison in the coop

Status: proposed, 2026-12-28

Decision: Keep the camera on at a low frame rate and compare each frame with the previous one. The camera library can decode a JPEG at one eighth of its size, so a 1024x768 frame becomes 128x96 pixels. Start the stream when enough pixels change, and stop it after a period with no motion.

Reason: The owner wants the camera to detect motion. This method needs no added hardware.

- This saves WiFi traffic and storage. It saves less power than turning the camera off, because the camera must stay on to see motion.
- Chickens move for most of the day, so the stream will probably be on for most of the day. The saving is probably at night. A recording of the frame differences for one day will show this.
- A change of exposure or a lamp that flickers changes all pixels at the same time. The detector must ignore a change of the whole image.
- A person who opens the web page must be able to start the stream without motion.

### AD-08: A PIR sensor and a lamp at the run

Status: proposed, 2026-12-28

Decision: Use a PIR sensor, which detects the body heat of a moving animal. It turns on a lamp and starts the capture. It needs one free GPIO for the sensor and one for the lamp control.

Reason: The run is dark at night, and the camera alone cannot see a predator in the dark.

A PIR sensor can miss a slow animal and can react to objects that the sun heats. Test it at the run before the design depends on it.

### AD-09: Image sizes

Status: proposed, 2026-12-28

Decision: Use 1024x768 for live video and 2048x1536 for still images. Do not use 800x600.

Reason: 1024x768 has the same frame rate as smaller sizes, 27.8 frames per second. 800x600 gave slow, oversized frames in tests.

An `esp32-camera` report describes incomplete images at 2048x1536 in dark scenes. A low-light test on this board can change this decision.

### AD-10: Constant power, no battery

Status: accepted, 2026-12-28

Decision: Assume that each device has constant power. Supply 5 V through the USB-C serial port. The design has no battery and no sleep mode to save power.

Reason: The owner stated that the design can assume constant power. The camera must stay on for motion detection, see AD-07.

The serial port supplied the board in all tests. The native port was not tested as a power input. Do not connect the two ports to different power sources.

Battery findings, if this decision changes:

- The board probably has no LiPo charging circuit. The copied product listing and the pages of two similar boards do not mention a battery, a battery connector or charging. No schematic for this board was found. An inspection of the board for a battery connector or a charger chip (for example `TP4054`, `TP4056` or `IP5306`) will settle it.
- Do not connect a LiPo cell to the `3V3` pin. A full cell is 4.2 V, and the module permits 3.6 V maximum.
- Do not connect a bare cell to the `5V` pin. Its 3.0 to 4.2 V can be too low for the regulator, and a USB cable that is connected at the same time can put 5 V on the cell.
- Use a separate charger board with cell protection and a 5 V output, connected to the USB-C port.

### AD-11: One application for both cameras

Status: accepted, 2026-12-28

Decision: Write one application and one firmware image. Each device stores its role, `coop` or `run`, in its non-volatile memory. The role selects the trigger, the lamp control and the thresholds.

Reason: The two devices have the same hardware. Capture, streaming, WiFi, the web page and low-light scaling are the same. Two applications would have two copies of this code to correct and test.

| Function | Coop | Run |
|---|---|---|---|
| Trigger | motion in the image, AD-07 | PIR sensor, AD-08 |
| Lamp | always on, not controlled by the device | switched on by the PIR sensor |
| Low-light scaling | small changes | large changes from day to night |

- Each trigger is a separate module with the same interface, so the application does not test the role in many places.
- A device with no role must not select one. It must show an error on the serial port and on the web page.
- Examine this decision again if the hardware of the two devices becomes different.

## Open decisions

| Number | Question | Effect | Ticket |
|---|---|---|---|
| OD-1 | Does the stream go only to a browser that has the page open, or also to a computer that records it? | the whole stream design, AD-04, AD-05 and AD-07 | [#1](https://github.com/JeffreyPeacock/ChickenCam/issues/1) |
| OD-2 | What must happen when a predator is detected: a message, a recording, a lamp or a sound? | AD-08 | [#11](https://github.com/JeffreyPeacock/ChickenCam/issues/11) |
| OD-3 | Closed on 2026-12-28 by AD-10. The question was: is there mains power at the coop and at the run? | none | none |
| OD-4 | Is the WiFi signal sufficient at both locations? Measure it there. | image size and frame rate | [#3](https://github.com/JeffreyPeacock/ChickenCam/issues/3) |
