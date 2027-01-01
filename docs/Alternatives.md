# Alternative devices and plans

Status on 2026-12-31: not active. The project first finds the limits of three identical ESP32-S3-CAM boards, puts them into use and learns from them. This document keeps the alternatives for a later decision. Nothing here was built or tested, unless the text says so. The accepted design is in [Architecture+Design.md](Architecture+Design.md).

## Why alternatives exist

The ESP32-S3 has no video encoder. The board sends JPEG images, and each image is compressed alone. YouTube and most video services need H.264, which also compresses the differences between images.

| Limit of the present board | Value | Source |
|---|---|---|
| Frame rate at 1024x768 | about 18 frames/s, 3.3 Mbit/s | measured |
| Frame rate at 2048x1536 | 9.1 frames/s, 7.7 Mbit/s | measured |
| H.264 in software | 11 frames/s at 320x240, 17 frames/s at 320x192 | [Espressif][h264] |
| Sound | no microphone found in the board data | not inspected, see [#14](https://github.com/JeffreyPeacock/ChickenCam/issues/14) |

## Alternative devices

| Device | H.264 in hardware | WiFi | For | Against |
|---|---|---|---|---|
| Raspberry Pi Zero 2 W with a Pi camera | [1080p at 30 frames/s][zero2] | 2.4 GHz only | runs Linux and existing streaming software | starts more slowly and uses a microSD card that can fail |
| ESP32-P4 board with a MIPI camera | [1080p at 30 frames/s][p4] | needs a second chip, such as an ESP32-C6 | the same tools and language as this project | new camera interface, new drivers |
| Luckfox Pico with the RV1106 chip | [5 megapixels at 30 frames/s][rv1106] | on some models | small, made for cameras | expect more set-up work |
| Finished IP camera with RTSP | yes, on most models | depends on the model | least work, often with a case, infrared light and a microphone | closed software, less to learn |

The remarks in the last two columns are judgments and not measurements. Make sure that an IP camera lists RTSP in its specifications before you buy it.

### Questions for the Pi Zero 2 W

- Does the picture stay stable for a day at 1080p, and how hot does the chip become in a closed case?
- Which camera module sees enough in the coop, and is a version without an infrared filter necessary?
- Is 2.4 GHz WiFi sufficient at the coop and at the run? See [#3](https://github.com/JeffreyPeacock/ChickenCam/issues/3).
- Which microphone fits? [MediaMTX][mtxpi] describes a USB microphone.

### Questions for the ESP32-P4

- Which frame rate does a complete program reach with camera, encoder and WiFi together? Users report lower rates than the specification.
- Which chip revision is on the board? Espressif documents differences between revisions.
- Which cameras have a driver, and how do they operate in low light?
- Does the second chip carry the stream without pauses?

## A general YouTube uploader

The idea: a separate program reads any camera on the local network and sends the video to YouTube. YouTube serves all viewers.

```
camera (any type) ---> uploader (computer or Pi) ---> YouTube ---> viewers
```

- The uploader starts the connection to YouTube, so the home router needs no open port.
- The uploader can be outside the camera network, if the firewall lets it connect to the image port of each camera.
- The uploader is not part of the camera firmware and needs its own repository.
- This plan would replace the VPS and the tunnel of [#20](https://github.com/JeffreyPeacock/ChickenCam/issues/20). That design stays accepted until the owner changes it.

### Interface between camera and uploader

The uploader needs one address for each camera. RTSP is a common protocol of network cameras, and one RTSP address can carry video and sound.

| Level | The camera supplies | The uploader does |
|---|---|---|
| 1, preferred | RTSP with H.264 video, and sound if it has a microphone | copies the video |
| 2, simple devices | JPEG stream over HTTP, as ChickenCam does now | converts to H.264 and adds silent sound |

The control port is not part of this interface. Motion and predator alarms must not depend on YouTube, because the video arrives there seconds late.

### Existing software

Both programs have an MIT license.

| Program | Reads a JPEG stream over HTTP | Sends to YouTube |
|---|---|---|
| [go2rtc][go2rtc] | yes | [yes][publish], H.264 and AAC |
| [MediaMTX][mtx] | not listed, needs FFmpeg before it | [yes][mtxyt] |

### Computer for the uploader

- Level 1 needs little processor time, so an older Pi can be sufficient. A test must confirm this.
- Level 2 must convert each image. The go2rtc author [does not recommend conversion on a Raspberry Pi 3][hw] and calls it "extremely slow, even with hardware acceleration". The same page says that the Pi always decodes in software, and that the author did not test the Pi 4.

### Facts about YouTube

Read on 2026-12-31.

- The channel must be verified, and the first activation can take [up to 24 hours][ytstart].
- A channel can have [10 active streams][ytlimits].
- YouTube [rejects video without a sound track][mtxyt], according to MediaMTX.
- The [minimum H.264 rate][ytrates] is 3 Mbit/s for 720p and 5 Mbit/s for 1080p at 30 frames/s. At 3 Mbit/s, one camera sends about 32 GB each day.
- The delay is [less than 10 s for most viewers][ytdelay] at the low setting and less than 5 s at the ultra-low setting.
- Streams under 12 hours are saved. A longer one [may not be saved][ytsave].
- The default for adults is public. Select unlisted or private for tests.

## A microphone on the present board

An I2S microphone, such as the INMP441, needs three free GPIO pins, 3.3 V and ground. Sound at 16 kHz and 16 bits adds about 0.26 Mbit/s. The free pins on the headers are not confirmed, see [#14](https://github.com/JeffreyPeacock/ChickenCam/issues/14). The firmware needs new code, and the JPEG stream has no place for sound. A public stream would also publish the voices of people near the camera.

## When to open this document again

Compare the alternatives again if one of these is true after the boards are in use:

- The picture or the frame rate is not sufficient to watch the chickens.
- The cameras do not see enough in the light that is available.
- People outside the home must watch, and the VPS is too much work or cost.
- Sound becomes a requirement.

[h264]: https://components.espressif.com/components/espressif/esp_h264
[zero2]: https://www.raspberrypi.com/products/raspberry-pi-zero-2-w/
[p4]: https://www.espressif.com/en/products/socs/esp32-p4
[rv1106]: https://www.cnx-software.com/2025/01/21/solderable-rockchip-rv1106-system-on-module-features-112-castellated-pins-offers-wifi-6-and-bluetooth-5-2-connectivity/
[mtxpi]: https://mediamtx.org/docs/publish/raspberry-pi-cameras
[go2rtc]: https://github.com/AlexxIT/go2rtc
[publish]: https://github.com/AlexxIT/go2rtc/blob/master/internal/streams/README.md
[hw]: https://github.com/AlexxIT/go2rtc/blob/master/internal/ffmpeg/hardware/README.md
[mtx]: https://github.com/bluenviron/mediamtx
[mtxyt]: https://mediamtx.org/docs/forward/youtube
[ytstart]: https://support.google.com/youtube/answer/2907883
[ytlimits]: https://support.google.com/youtube/answer/2474026
[ytrates]: https://support.google.com/youtube/answer/2853702
[ytdelay]: https://support.google.com/youtube/answer/7444635
[ytsave]: https://support.google.com/youtube/answer/6247592
