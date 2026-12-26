# Voice

Use your Android phone as a microphone for your Windows PC. Two tiny apps with one design and no third-party libraries.

**Download:** get `Voice.exe` and `Voice.apk` from [Releases](https://github.com/iMaBoLi/Voice/releases/latest). Use the same version of both.

## Features

- One big power button on both sides.
- The phone finds the computer automatically, and finds it again if its IP changes.
- The apps stay in sync: switching off on the PC pauses the phone, and no audio leaves it.
- Live level meter, and the screen-off microphone keeps working.
- Starts with Windows, minimised to the tray (can be switched off in the app).

## One-time setup: virtual audio cable

Windows only treats sound as a microphone if it comes from an audio driver. Writing our own would need a paid Microsoft signature, so install [VB-CABLE](https://vb-audio.com/Cable/) (free and small) once:

1. Extract the download, right-click `VBCABLE_Setup_x64.exe`, *Run as administrator*.
2. Restart Windows.

## Use

1. Run `Voice.exe` from a folder where it can stay (it registers itself to start with Windows). If the firewall asks, choose **Allow**. The output should be `CABLE Input` (selected automatically). Closing the window keeps it in the tray; exit from the tray icon.
2. Put the phone and the PC on the same Wi-Fi. For a USB cable, turn on **USB tethering** on the phone.
3. Install `Voice.apk` and tap the power button.
4. In Discord, Zoom etc. choose **CABLE Output** as the microphone.

If the computer is not found, tap the *Computer* card on the phone and enter the IP address shown at the bottom of the Windows window.

Audio is not encrypted: use it only on networks you trust.

## Build

- Windows: `windows/build.sh` (MinGW-w64). Unit tests: `gcc windows/test.c -o test -lm && ./test`
- Android: `android/build.sh` (no Gradle needed; variables are described in the file), or open `android/` in Android Studio.
- Phone networking against a running `Voice.exe`: see `android/test/LinkTest.java`.
- Icons of both apps: `tools/make_icons.py` (needs Pillow).

`.github/workflows/build.yml` builds both, but GitHub Actions is currently disabled for this account.

Protocol: [`protocol/PROTOCOL.md`](protocol/PROTOCOL.md)

## Status

- Tested under Wine: the Windows app, start-with-Windows registration, and audio from the phone's networking code to the output device.
- Not yet tested on a real phone or real Windows (Android screens, microphone, latency).
