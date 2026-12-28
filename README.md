<p align="center"><img src="docs/banner.svg" alt="VoXCam" width="800"></p>

<p align="center">
<img src="https://img.shields.io/badge/version-1.0.1-ff4d6d" alt="version 1.0.1">
<img src="https://img.shields.io/badge/Android-6%2B-3ddc84" alt="Android 6+">
<img src="https://img.shields.io/badge/Windows-10%2F11-0078d4" alt="Windows 10/11">
<img src="https://img.shields.io/badge/Wi--Fi%20%7C%20USB-ffb03a" alt="Wi-Fi or USB">
</p>

**VoXCam** turns your Android phone into a microphone and camera for your Windows PC, over Wi-Fi or a USB cable.

## ✨ Features

### 🎙️ Audio
- AI noise removal (Off / Normal / Max) with [RNNoise](https://github.com/xiph/rnnoise)
- Voice boost with automatic gain, compressor and limiter, plus manual gain
- Ambient removal: only the voice near the phone gets through
- Voice filters: deep, thin, chipmunk, monster, robot, radio, echo, megaphone, cave, alien
- Output to **Voice & calls** (virtual cable), **Speakers** or **Both**
- Mute from the phone, its notification, the PC window, the tray or `Ctrl+Alt+M`

### 📷 Video
- Live camera in its own resizable window on the PC
- 480p / 720p / 1080p, 15 / 30 / 60 fps, three quality levels
- Front or back camera, torch, 1× / 2× / 4× zoom
- Mirror, rotate, fullscreen, always on top, snapshot
- Brightness, white balance, colour filters (mono, sepia, negative)
- Video recording (AVI), live resolution and frame-rate display

### ⚡ Connection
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
  C --> W[Video window]
```

## 🚀 Setup

1. Install [VB-CABLE](https://vb-audio.com/Cable/) on the PC (run as administrator, then restart).
2. Run `VoXCam.exe` and allow it in the firewall.
3. Install `VoXCam.apk` and tap the power button.

### Wi-Fi
Put both devices on the same network. If the PC is not found, tap the computer card and type the IP shown in the Windows window.

### USB cable
1. Enable **USB debugging** in the phone's developer options.
2. Nothing to install on the PC: if `adb` is missing, VoXCam downloads Google's [platform-tools](https://developer.android.com/tools/releases/platform-tools) automatically (internet needed once).
3. Plug in the cable, allow debugging on the phone, and turn on **Settings → USB cable** in the phone app.

Without ADB, turning on **USB tethering** also works with the Wi-Fi mode.

### Using the camera in Telegram, Zoom, …
VoXCam does not install a virtual webcam driver. Add the video window as a *Window Capture* source in [OBS](https://obsproject.com/) and press **Start Virtual Camera**.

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
RNNoise (BSD licence) in `windows/rnnoise/`.
