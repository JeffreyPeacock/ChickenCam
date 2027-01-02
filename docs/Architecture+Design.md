# ChickenCam architecture and design

This document records the requirements, the architecture and each design decision with its reason. The project is in the design stage. The basic firmware with the two network ports exists.

## How to use this document

- Each decision has a number that does not change. Add a new decision at the end of the log.
- The status is one of these: proposed (the owner did not decide yet), accepted (the owner decided), on hold (the owner stopped the work but can continue it), rejected, or replaced by AD-nn.
- Only the owner can accept, reject or hold a decision.
- Do not delete a decision or change its meaning. If a decision changes, add a new one and set the status of the old one to "replaced by AD-nn".
- Hardware facts and test results are in `README.md`. This document refers to them and does not repeat them.

## Requirements from the owner

| Device | Location | Light |
|---|---|---|
| Coop camera | in the enclosed coop | always needs a lamp |
| Run camera | in the outdoor run | sun and shade by day, no chickens there at night |

The owner has three boards and plans to install all of them (2027-01-01). The location of the third board is not decided. The first goal is a prototype that operates locally. The installation comes after that.

1. The firmware must detect low light and scale the image capture to match it.
2. On hold since 2027-01-01: the coop camera detects motion, then starts the stream. The owner expects to stream all the time in its place, see AD-17.
3. Wanted: the run camera detects predators that enter the run or try to enter it.
4. The owner prefers C and C++ for all code, for performance.

## Architecture

There are two cameras with the same hardware. Each camera captures images all the time, measures the light, and serves one stream over WiFi. There is no motion detection now, see AD-17.

The cameras are intended for an isolated network that contains only IoT devices. A separate program, the uploader, reads the images of each camera and sends a live stream to YouTube. All viewers watch on YouTube. See AD-12, AD-13 and AD-20.

```text
coop camera --- one MJPEG stream ---+
                                    +--> uploader ---> YouTube ---> viewers
run camera  --- one MJPEG stream ---+
|<-- isolated network -->|
```

A camera can also operate without the uploader. The browser then connects to the camera directly, and one viewer is possible at a time.

### Example deployment

This is the deployment that the owner plans. It is an example. A person who uses this code can select a different one, for example a camera with no uploader and no internet access.

| Part | Task |
|---|---|
| `IoT` network | contains only IoT devices, which are a security risk. They have no access to the network of the laptops, tablets and desktops. |
| Cameras | capture the images and serve one stream each. They have no contact with the internet. |
| Uploader, a program on a Raspberry Pi or a computer | reads port 81 of each camera, makes H.264 video and starts the connection to YouTube |
| YouTube | serves all viewers and controls who can watch |

- The camera has a 2.4 GHz radio only. `IoT` is an example name.
- The uploader starts the connection, so the home router needs no open port.
- The uploader can be outside the camera network, if the firewall lets it connect to port 81 of each camera. It does not need port 80.

### Threads

This section gives the design. `README.md` explains the methods with code examples, see [Multithreading and multiprocessing](../README.md#multithreading-and-multiprocessing).

The chip has two cores and runs FreeRTOS, a small real-time operating system. FreeRTOS calls a thread a task. One task on each core runs at the same instant, and the tasks on one core share it by priority. When a task waits for a frame, a socket or a timer, another task runs.

There are no separate processes. All tasks share one memory space, so an error in one task can stop the whole device. The design accepts this: the watchdog restarts the device, and the gateway connects again.

#### Tasks of the system

These values come from the installed SDK (Arduino core 2.0.17). The highest possible priority is 24.

| Task | Core | Priority |
|---|---|---|
| WiFi | 0 | not read |
| Camera driver | 0 | not read |
| High-resolution timer | not read | 22 |
| System events | not read | 20 |
| TCP/IP | 0 | 18 |
| HTTP server | no fixed core by default | 5 by default |
| Arduino `setup` and `loop` | 1 | 1 |

#### Tasks of the application

The firmware has these four tasks since 2027-01-01 (AD-03). Capture takes frames all the time, also without a viewer, so the driver never holds an old frame.

Analysis measures the light once each second. It reads the exposure and the gain from the sensor and needs no frame. It does not change the camera mode yet, that is the work of [#8](https://github.com/JeffreyPeacock/ChickenCam/issues/8).

The free stack is the smallest value in a 30-second test with a slow viewer.

| Task | Core | Priority | Stack | Free stack | Waits for |
|---|---|---|---|---|---|
| Capture | 1 | 6 | 4 KB | 3216 bytes | the next frame from the driver |
| Stream | no fixed core | 5 | 4 KB | 1912 bytes | a frame in the queue, then the socket |
| Control | no fixed core | 5 | 6 KB | 2376 bytes | a request or a command on the control port |
| Analysis | 1 | 3 | 4 KB | 2968 bytes | a timer, one second |

- All priorities are below TCP/IP, so the application cannot delay the network.
- Capture is the highest, because a late capture loses a frame. It does little work, so it does not keep the other tasks waiting.
- Analysis is the lowest, because a late result is acceptable.
- Control is the task of its HTTP server instance (AD-05). The server instance of the stream has its own task for new connections, and the Stream task sends the frames.
- If the owner accepts AD-16, a fifth small task waits for the interrupt of the PIR sensor.

#### Data between the tasks

```
camera driver --> Capture --> queue of 1 frame --> Stream --> image port

control port <--> Control --- settings ---> camera sensor
                     ^                           |
                     +------ light level --- Analysis
```

1. A frame pointer moves through the queue. The image data is not copied.
2. One task owns a frame at a time. The task that receives it must return it to the driver.
3. If the queue is full, Capture discards the oldest frame (AD-04). A slow viewer gets fewer frames and never delays Capture.
4. If two tasks need the same frame, the frame needs a count of its users. The last user returns it. Prefer a design that does not need this.
5. Each access to the registers of the camera sensor uses one lock in `cam.cpp`, because Control writes and Analysis reads.
6. Values that other tasks read, such as counters, are atomic or have a lock.
7. An interrupt function only wakes a task.

The number of frame buffers must be one more than the number of frames that the tasks can hold. Capture, the queue and Stream hold one each, so there are four. With four buffers, 5.8 MB of the PSRAM is free.

#### Limits from the measurements

`tests/threads.cpp` ran on one board on 2026-12-29. `README.md` has all numbers.

| Measurement | Effect on the design |
|---|---|
| A calculation on two cores is 2.00 times as fast. | Analysis on core 1 does not take time from WiFi on core 0. |
| A PSRAM read on two cores is 1.03 times as fast. | Do not divide the processing of one frame between two cores. Read fewer bytes. |
| A busy task delays a more important task by 13 µs at most. | Priorities are sufficient to protect Capture. |
| A queue transfer takes 1.6 µs. | The cost of four separate tasks is small. |
| Two cores without a lock lost about half of the counts. | Rules 2, 5 and 6 above are necessary. |

This test did not use the camera or WiFi. The firmware then ran with both of them on 2027-01-01, at 1024x768: 17.7 frames per second at the viewer and no damaged frame in 40 s. A viewer that read two frames per second did not delay the capture, which stayed at 17.8 frames per second. Since 2027-01-02 the camera gives about 26 frames per second. The README has the radio measurements.

#### Protection against a stop

- The watchdog monitors the idle task of core 0, Capture and Analysis, with a limit of 10 s. It restarts the device. A test stopped Capture on purpose, and the board restarted and captured again.
- Register each new task on core 1 with `esp_task_wdt_add`. Each of its waits must be shorter than 10 s.
- If the camera gives no frame five times in a row, about 20 s, the device restarts. It does not restart if the camera gave no frame since the start, because the control port must then report the fault.
- The task of the camera driver needs a stack of 4096 bytes. With the default of 2048 bytes, the stack overflowed when the driver printed a warning about an incomplete image (`NO-SOI`), and the board restarted again and again.
- Each send to a socket needs a time limit. If the uploader disappears, Stream must stop its wait and accept a new connection (AD-20).

## Decision log

| Number | Decision | Status | Ticket |
|---|---|---|---|
| AD-01 | C and C++ for all application code | accepted | none |
| AD-02 | A permanent lamp in the coop | accepted | none |
| AD-03 | FreeRTOS tasks for capture, analysis, stream and control | accepted | [#4](https://github.com/JeffreyPeacock/ChickenCam/issues/4) |
| AD-04 | Discard old frames when a viewer is slow | accepted | [#5](https://github.com/JeffreyPeacock/ChickenCam/issues/5) |
| AD-05 | A second HTTP server instance for the stream | accepted | [#6](https://github.com/JeffreyPeacock/ChickenCam/issues/6) |
| AD-06 | Sensor exposure and gain as the light measurement | accepted | [#8](https://github.com/JeffreyPeacock/ChickenCam/issues/8) |
| AD-07 | Motion detection by frame comparison in the coop | on hold | [#9](https://github.com/JeffreyPeacock/ChickenCam/issues/9) |
| AD-08 | A PIR sensor and a lamp at the run | proposed | [#10](https://github.com/JeffreyPeacock/ChickenCam/issues/10) |
| AD-09 | 1024x768 for live video, 2048x1536 for still images | proposed | [#12](https://github.com/JeffreyPeacock/ChickenCam/issues/12) |
| AD-10 | Constant power at both devices, no battery | accepted | none |
| AD-11 | One application for both cameras, with a role setting | accepted | [#7](https://github.com/JeffreyPeacock/ChickenCam/issues/7) |
| AD-12 | MJPEG over HTTP as the stream method | accepted | [#6](https://github.com/JeffreyPeacock/ChickenCam/issues/6) |
| AD-13 | The cameras are on an isolated network | accepted | [#19](https://github.com/JeffreyPeacock/ChickenCam/issues/19) |
| AD-14 | One stream for each camera, and a gateway for all viewers | replaced by AD-20 | [#19](https://github.com/JeffreyPeacock/ChickenCam/issues/19) |
| AD-15 | Internet access through a VPS and a tunnel | replaced by AD-20 | [#20](https://github.com/JeffreyPeacock/ChickenCam/issues/20) |
| AD-16 | A PIR sensor for motion detection in the coop, possible later in place of AD-07 | proposed | [#9](https://github.com/JeffreyPeacock/ChickenCam/issues/9) |
| AD-17 | Live stream all the time, no motion detection | accepted | [#9](https://github.com/JeffreyPeacock/ChickenCam/issues/9) |
| AD-18 | Indoor USB-A chargers, with protection added at the installation | accepted | [#21](https://github.com/JeffreyPeacock/ChickenCam/issues/21) |
| AD-19 | Port 80 for the page, control and status, port 81 for the images | accepted | [#6](https://github.com/JeffreyPeacock/ChickenCam/issues/6) |
| AD-20 | A separate program sends the live stream to YouTube | accepted | [#19](https://github.com/JeffreyPeacock/ChickenCam/issues/19) |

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

Status: accepted, 2027-01-01. Proposed on 2026-12-28.

Decision: Divide the application into the four tasks below. Use FreeRTOS tasks, not `std::thread`.

Reason: One task can work while a different task waits. FreeRTOS tasks set the core, the priority and the stack size directly.

| Task | Core | Work |
|---|---|---|
| Capture | 1 | gets each frame and gives it to the other tasks |
| Analysis | 1, lower priority than capture | measures the light level, and selects the camera mode for it (AD-06). Motion detection can be added here if AD-07 continues. |
| Stream | no fixed core | sends frames to the viewers |
| Control | no fixed core | web page, settings, status |

A watchdog (a timer that restarts a device that stops) monitors the idle task of core 0. A task on core 0 that never waits causes a restart.

The test program `tests/threads.cpp` passed on one board on 2026-12-29. Two cores did a calculation 2.00 times as fast as one core. Two cores read the PSRAM only 1.03 times as fast as one core, because they share one connection to it. The camera frames are in the PSRAM, so a second core does not make work that is limited by frame reads faster.

### AD-04: Discard old frames when a viewer is slow

Status: accepted, 2027-01-01. Proposed on 2026-12-28.

Decision: Pass frames between tasks with a FreeRTOS queue. If the queue is full, discard the oldest frame.

Reason: A slow viewer must not make the capture or the motion detection wait.

A frame buffer must go back to the driver after the last task uses it. If it does not, the capture stops.

### AD-05: A second HTTP server instance for the stream

Status: accepted, 2026-12-29

Decision: Serve the stream from its own HTTP server instance, on a second port.

Reason: One instance runs its handlers in one task. A stream handler that does not return blocks all other pages.

The owner set these two ports as the minimum:

| Port | Direction | Use |
|---|---|---|
| Control | both directions | commands and settings to the camera, status and events from the camera |
| Image | from the camera | the MJPEG stream, AD-12 |

A WebSocket is a connection that stays open and on which both sides can send at any time. The installed SDK supports it. With a WebSocket on the control port, the camera can report an event at once and the gateway does not have to ask repeatedly. See OD-10.

The basic firmware has both ports. The control port uses HTTP requests with JSON answers. It has no WebSocket yet, because there are no events to send before motion detection exists (#9).

The handler of the image port gives the socket to a separate sender task and returns. The server task can then refuse a second client, and it sees when the client disconnects. If a client reads nothing, the sender stops after 5 s to 11 s. The control port also has a small page for a browser, which opens the stream again after a stop. The gateway page can replace it later.

### AD-06: Sensor exposure and gain as the light measurement

Status: accepted, 2027-01-01. Proposed on 2026-12-28.

Decision: Use the exposure and gain values of the sensor as the light measurement. As the light decreases, change the image size, the frame rate and night mode. Use different thresholds for the two directions, so that the mode does not change repeatedly at dusk. The thresholds must come from a test, because the datasheet gives no minimum light level.

Reason: These values are available from the sensor, so no light sensor is necessary.

This matters most for the run at dawn, at dusk and in shade. The light in the coop is almost constant.

### AD-07: Motion detection by frame comparison in the coop

Status: on hold, 2027-01-01, because of AD-17. Accepted on 2026-12-29 as the first method, because the owner has no PIR sensor.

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

Reason: 1024x768 has the same frame rate as 640x480, about 26 frames per second. 800x600 gave slow, oversized frames in tests.

An `esp32-camera` report describes incomplete images at 2048x1536 in dark scenes. A low-light test on this board can change this decision.

### AD-10: Constant power, no battery

Status: accepted, 2026-12-28

Decision: Assume that each device has constant power. Supply 5 V through the USB-C serial port. The design has no battery and no sleep mode to save power.

Reason: The owner stated that the design can assume constant power. The camera must stay on for motion detection, see AD-07.

Mains power is available at the coop and at the run. The choice of the power supplies is in [#21](https://github.com/JeffreyPeacock/ChickenCam/issues/21).

The serial port supplied the board in all tests. The native port was not tested as a power input. Do not connect the two ports to different power sources.

Battery findings, if this decision changes:

- The board probably has no LiPo charging circuit. The copied product listing and the pages of two similar boards do not mention a battery, a battery connector or charging. A schematic of this board type, found on 2027-01-02, shows no charging circuit. The version of this board can be different. An inspection of the board for a battery connector or a charger chip (for example `TP4054`, `TP4056` or `IP5306`) will settle it.
- Do not connect a LiPo cell to the `3V3` pin. A full cell is 4.2 V, and the module permits 3.6 V maximum.
- Do not connect a supply or a cell to the `5V` pin. In the schematic this pin is an output, and a USB cable can put 5 V on the cell.
- Use a separate charger board with cell protection and a 5 V output, connected to the USB-C port.

### AD-11: One application for both cameras

Status: accepted, 2026-12-28

Decision: Write one application and one firmware image. Each device stores its role, `coop` or `run`, in its non-volatile memory. The role selects the trigger, the lamp control and the thresholds.

Reason: The two devices have the same hardware. Capture, streaming, WiFi, the web page and low-light scaling are the same. Two applications would have two copies of this code to correct and test.

| Function | Coop | Run |
|---|---|---|
| Trigger | motion in the image, AD-07 | PIR sensor, AD-08 |
| Lamp | always on, not controlled by the device | switched on by the PIR sensor |
| Low-light scaling | small changes | large changes from day to night |

- Each trigger is a separate module with the same interface, so the application does not test the role in many places.
- A device with no role must not select one. It must show an error on the serial port and on the web page.
- Examine this decision again if the hardware of the two devices becomes different.

### AD-12: MJPEG over HTTP

Status: accepted, 2026-12-29

Decision: Each camera opens a TCP port and waits for a client. The stream is one HTTP response that does not end, with one JPEG image after another.

Reason: A browser and most video applications can read it, and the sensor makes the JPEG images. The same stream serves the uploader, a browser or a recorder.

Other methods that were examined:

- RTSP with RTP over UDP: a browser cannot read it, and it needs more code on the camera. A gateway can supply it to other applications.
- UDP packets in our own format: only an application that we write can read them. A 21 KB frame needs about 15 packets.
- UDP multicast: WiFi does not send lost multicast packets again, and access points usually send multicast at a low data rate.

### AD-13: Isolated network

Status: accepted, 2026-12-28

Decision: The cameras are intended for an isolated network that contains only IoT devices.

Reason: The owner set this. A fault or an attack on a camera must not reach other devices.

Do not write addresses, network names or firewall rules in this repository.

### AD-14: One stream for each camera, and a gateway

Status: replaced by AD-20, 2027-01-01. Accepted on 2026-12-28.

Decision: Each camera serves one stream client. A gateway on the isolated network connects to the cameras, serves the web page and gives all viewers the same stream. The gateway is a Raspberry Pi 4 or a similar device.

Reason: Each viewer that connects to a camera adds its own traffic, about 4.7 Mbit/s at 1024x768. With the gateway, the WiFi traffic does not increase with the number of viewers.

- The camera must refuse a second stream client with a clear HTTP error.
- If the gateway stops without closing its connection, the camera must detect this and release the connection. If it does not, the gateway cannot connect again.
- The access control for viewers moves to the gateway. The camera must still limit who can change its settings.
- AD-05 stays necessary, because the stream blocks its own server instance. The camera needs only a small endpoint for settings and status.
- AD-07 can move to the gateway, see OD-5.
- AD-01 applies to the camera application. Existing software can be sufficient for the gateway.

### AD-15: Internet access through a VPS and a tunnel

Status: replaced by AD-20, 2027-01-01. Accepted on 2026-12-28.

Decision: Viewers on the internet connect to a VPS. A WireGuard tunnel connects the VPS to the gateway.

Reason: The address of the home internet connection stays hidden from viewers, and the cameras have no contact with the internet.

- The details of the tunnel are not written yet. They follow a tunnel that is in use for a different application.
- If the VPS only forwards connections, each viewer adds one stream to the upload traffic of the home connection, about 4.7 Mbit/s at 1024x768. If the VPS receives one stream and copies it for the viewers, the upload traffic does not increase. See OD-9.

### AD-16: A PIR sensor for motion detection in the coop

Status: proposed, 2026-12-29. The owner has no PIR sensor now, so AD-07 comes first. Decide this after a sensor is available.

The code that starts and stops the stream must not depend on the method. A PIR sensor can then replace the frame comparison with no change to the stream.

Decision: Connect a PIR sensor to one GPIO of the coop camera. Its output causes an interrupt, and the interrupt wakes the task that starts the stream. If the owner accepts this, it replaces AD-07.

Reason: The owner asked for a low-cost sensor in place of image comparison. The sensor does the detection, so the chip decodes and compares no frames. The run uses the same sensor in AD-08, so both devices have the same trigger.

| Sensor | Supply | Current | Notes |
|---|---|---|---|
| AM312, PIR | 2.7 to 12 V | 0.1 mA in the datasheet | recommended. 3 to 5 m, output stays on for 2 s, -20 to 60 °C, no adjustment |
| HC-SR501, PIR | 4.5 to 20 V | not compared | adjustable. Users report false alarms near WiFi |
| RCWL-0516, microwave | 4 to 28 V | not compared | detects movement through walls, so it can react to movement outside the coop |

The data comes from seller and datasheet copies and from user reports. No sensor was tested.

- A PIR sensor detects a warm object that moves against a background of a different temperature. On a hot day it can miss a chicken.
- It does not see through glass or clear plastic. The enclosure needs an opening for it.
- It gives motion or no motion. It cannot show where the motion is, or if the animal is a chicken.
- GPIO21 is the first choice. It is probably free, it is not an ADC pin, and it can wake the chip from deep sleep. The header labels must confirm that it is available (#14).

### AD-17: Live stream all the time

Status: accepted, 2027-01-01

Decision: Each camera captures all the time and sends the stream when a viewer or the uploader connects. Motion does not start or stop the stream.

Reason: The owner expects to use only live streaming. Chickens move for most of the day, so motion detection saves little by day.

- The work on motion detection in the coop is on hold (AD-07, [#9](https://github.com/JeffreyPeacock/ChickenCam/issues/9)). The detection of predators at the run is a separate question (AD-08).
- The camera and the WiFi operate all the time. The 24-hour test of the prototype must show that the board does not restart and does not become too hot.
- One camera sends about 3 Mbit/s all the time at 1024x768 while a viewer is connected. The WiFi test at the coop and the run must use this load ([#3](https://github.com/JeffreyPeacock/ChickenCam/issues/3)).

### AD-18: Power supplies

Status: accepted, 2027-01-01

Decision: Use a common indoor charger with a USB-A port (5 V, 2 A, UL or ETL listed) and a USB-A to USB-C cable for each board. Do not use a supply that needs an adapter from micro-USB to USB-C. The owner adds protection against water, dust and animals at the installation.

Reason: A weatherproof supply costs more, and an adapter is one more connection that can fail.

- The supply must start at -18 °C (0 °F). Common chargers are specified for 0 to 40 °C.
- A charger that operates makes heat, and a closed box keeps some of it. A board uses little power, so the heat is small. The critical time is a start after a power failure, when the charger is as cold as the air.
- Test: keep one charger in a freezer at about -18 °C for some hours with no load, then connect a board and start it there.

### AD-19: Port numbers

Status: accepted, 2027-01-01

Decision: Port 80 serves the page for a browser, the control commands and the status. Port 81 serves only the images. The page on port 80 also has a menu of the commands.

Reason: With port 80, a browser needs only the address. AD-05 gives the reason for two ports.

- The camera has no password and no encryption. Each device on its network can see the images and change the settings. The isolated network (AD-13) is the protection.
- Port 80 of a camera must not be available from the internet. The uploader (AD-20) needs only port 81.

### AD-20: Live stream through YouTube

Status: accepted, 2027-01-01. It replaces AD-14 and AD-15.

Decision: A separate program, the uploader, reads the images of each camera and sends them to YouTube as a live stream. Viewers watch on YouTube.

Reason: YouTube serves all viewers, so the home connection sends each stream one time only. No VPS, no tunnel and no open port at home are necessary.

- The uploader is not part of the camera firmware. It reads any video address that FFmpeg can open, so it can also serve other cameras.
- Each camera continues to serve one stream client and to refuse a second one. The uploader is that client. While it operates, a browser cannot show the stream of the camera directly.
- The camera sends JPEG images. YouTube needs H.264 video and a sound track, so the uploader converts the images and adds sound, which can be silence.
- The camera must detect an uploader that disappears and release the connection. This works now.
- Security: the images are as private as the setting of the YouTube stream (public, unlisted or private). The stream key is a secret.
- [Alternatives.md](Alternatives.md) has the facts about YouTube and the existing software.

## Open decisions

| Number | Question | Effect | Ticket |
|---|---|---|---|
| OD-1 | Closed on 2026-12-28 by AD-14. The question was: where does the stream go? | none | [#1](https://github.com/JeffreyPeacock/ChickenCam/issues/1) |
| OD-2 | What must happen when a predator is detected: a message, a recording, a lamp or a sound? | AD-08 | [#11](https://github.com/JeffreyPeacock/ChickenCam/issues/11) |
| OD-3 | Closed on 2026-12-28 by AD-10. The question was: is there mains power at the coop and at the run? | none | none |
| OD-4 | Is the WiFi signal sufficient at both locations? Measure it there. | image size and frame rate | [#3](https://github.com/JeffreyPeacock/ChickenCam/issues/3) |
| OD-5 | Does motion detection run on the camera or on the gateway? | AD-07, WiFi traffic. On hold, see AD-17 | [#9](https://github.com/JeffreyPeacock/ChickenCam/issues/9) |
| OD-6 | Does the uploader use existing software, such as FFmpeg or go2rtc, or our own program? On which computer does it run? | AD-20 | [#19](https://github.com/JeffreyPeacock/ChickenCam/issues/19) |
| OD-7 | How does a camera report an event, such as a PIR detection, to other programs? | AD-08 | [#19](https://github.com/JeffreyPeacock/ChickenCam/issues/19) |
| OD-8 | Who can watch: is the YouTube stream public, unlisted or private? | AD-20 | [#20](https://github.com/JeffreyPeacock/ChickenCam/issues/20) |
| OD-9 | Closed on 2027-01-01 by AD-20. The question was: is the stream copied for the viewers on the gateway or on the VPS? | none | [#20](https://github.com/JeffreyPeacock/ChickenCam/issues/20) |
| OD-10 | Which protocol does the control port use? Recommended: HTTP for the settings, and one WebSocket connection for commands and events. | AD-05, OD-7 | [#6](https://github.com/JeffreyPeacock/ChickenCam/issues/6) |
| OD-11 | Does a camera record to an SD card as backup storage, and when? | AD-14, frame rate | [#17](https://github.com/JeffreyPeacock/ChickenCam/issues/17) |
