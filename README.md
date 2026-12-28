<p align="center"><img src="docs/banner.svg" alt="VoXCam" width="800"></p>

<p align="center">
<img src="https://img.shields.io/badge/version-1.0.6-3b82f6" alt="version 1.0.6">
<img src="https://img.shields.io/badge/Android-6%2B-2563eb" alt="Android 6+">
<img src="https://img.shields.io/badge/Windows-10%2F11-1d4ed8" alt="Windows 10/11">
<img src="https://img.shields.io/badge/Wi--Fi%20%7C%20USB-22d3ee" alt="Wi-Fi or USB">
</p>

**VoXCam** turns your Android phone into a microphone and camera for your Windows PC, over Wi-Fi or a USB cable. Apps like Telegram, Zoom or a browser see the phone as the **VoXCam** camera.

## ✨ Features

### 🎙️ Audio
- AI noise removal (Off / Normal / Max) with [RNNoise](https://github.com/xiph/rnnoise)
- Voice volume (Low to Max) with automatic gain, compressor and limiter
- "Only my voice": removes ambient sound, only the voice near the phone gets through
- No whistling when playing on the PC speakers
- Voice filters: deep, thin, chipmunk, monster, robot, radio, echo, megaphone, cave, alien, helium, giant, underwater, tremolo, telephone, whisper, 8-bit, chorus, stadium
- Output to **Voice & calls** (virtual cable), **Speakers** or **Both**
- Mute from the phone, its notification, the PC window, the tray or `Ctrl+Alt+M`

### 📷 Video
- A real virtual camera named **VoXCam** on the PC: no OBS and no extra window
- On Windows 11 it also appears in the Windows **Camera** app (Media Foundation camera)
- Resolutions: 360p, 480p, 720p, 1080p, 1440p, 4K
- Frame rates: 15, 24, 30, 60, 90, 120 fps, three quality levels
- Front or back camera, flashlight, 1× / 2× / 4× zoom
- Mirror, rotate, snapshot, brightness, white balance
- Colour filters (on the PC): normal, mono, sepia, negative, warm, cool, vivid, vintage
- Video recording (AVI), live resolution and frame-rate display

> High resolutions and frame rates work only as far as the phone's camera offers them.

### ⚡ Connection
- **Wi-Fi / USB cable** switch on the home screen of both apps
- Automatic discovery and fast reconnect on Wi-Fi
- USB cable through ADB (or USB tethering)
- Every setting stays in sync between both apps

## 🔌 How it works

```mermaid
flowchart LR
  P[📱 Phone] -- "audio · UDP / TCP 50005" --> C[💻 PC]
  P -- "video · TCP 50006" --> C
  C -- "settings" --> P
  C --> V[VB-CABLE → calls]
  C --> S[Speakers]
  C --> W[VoXCam virtual camera]
```

## 🚀 Setup

1. Run `VoXCam.exe` and allow it in the firewall.
2. Install `VoXCam.apk` and tap the power button.

Optional: to use the phone as a **microphone** in calls, install [VB-CABLE](https://vb-audio.com/Cable/) (run as administrator, then restart). Hearing the phone on the speakers needs nothing.

### 🎥 Camera in Telegram, Zoom, …
1. The camera installs itself the first time the Windows app runs: accept the administrator prompt.
2. Turn the camera on.
3. Restart the other app and choose **VoXCam** as its camera.

### Wi-Fi
Choose **Wi-Fi** on the home screen of both apps and put both devices on the same network. If the PC is not found, tap the computer card and type the IP shown in the Windows window.

### USB cable
1. Enable **USB debugging** in the phone's developer options.
2. Choose **USB cable** on the home screen of both apps.
3. Plug in the cable and allow debugging on the phone.

If `adb` is missing on the PC, VoXCam downloads Google's [platform-tools](https://developer.android.com/tools/releases/platform-tools) automatically (internet needed once). Without ADB, **USB tethering** also works in Wi-Fi mode.

## 🛠️ Build

| | Command |
|---|---|
| Windows (MinGW-w64) | `windows/build.sh` |
| Android (no Gradle) | `android/build.sh`, or open `android/` in Android Studio |
| Unit tests | `gcc -O2 windows/test.c windows/rnnoise/*.c -o test -lm && ./test` |
| Icons (Pillow) | `python tools/make_icons.py` |

Protocol: [`protocol/PROTOCOL.md`](protocol/PROTOCOL.md)

> 🔒 Audio and video are **not encrypted**: use VoXCam only on networks you trust.

## 📄 Credits
- RNNoise (BSD licence) in `windows/rnnoise/`
- Virtual camera filter from [UnityCapture](https://github.com/schellingb/UnityCapture) (MIT licence) in `windows/vcam/`
