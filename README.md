# Voice

Use your Android phone as a microphone for your Windows PC. Two small apps with one design. The only third-party code is [RNNoise](https://github.com/xiph/rnnoise) (v0.2, BSD licence) in `windows/rnnoise/`.

**Download:** get `Voice.exe` and `Voice.apk` from [Releases](https://github.com/iMaBoLi/Voice/releases/latest). Use the same version of both (1.2.1 does not connect to older versions).

## Features

- AI noise removal (Off / Normal / Max) with RNNoise: fans, hiss, traffic and keyboard are filtered out, pauses are silent.
- Voice boost (Normal / Loud / Max): automatic gain, compressor, presence boost and a look-ahead limiter; as loud as possible without clipping.
- Voice filters: deep, thin, chipmunk, monster, robot, radio and echo.
- Ambient removal: only the voice close to the phone gets through.
- Three output modes, chosen on either side: **Voice & calls**, **Speakers** or **Both**.
- Mute from the phone screen, its notification, the PC window, the tray or `Ctrl+Alt+M`.
- All of these stay in sync between the two apps.
- Automatic discovery of the computer, live waveform, session timer, weak network warning.
- Starts with Windows (in the tray); the phone can start the microphone when the app opens.
- One big power button on both sides, animated controls and matching menus.

## Output modes

| Mode | Where the voice goes |
|------|----------------------|
| Voice & calls | Into the virtual cable. While the phone is connected, `CABLE Output` is made the default Windows microphone, so voice messages in Telegram Desktop and calls record it. Your own microphone is restored when the phone leaves, the mode changes or the app exits. |
| Speakers | Out of the speakers (the Windows default, or the device you pick). Keep the phone away from them to avoid echo. |
| Both | Both of the above. |

An app that has a particular microphone selected in its own settings ignores the Windows default: choose *Default* or `CABLE Output` there.

## One-time setup: virtual audio cable

Windows only treats sound as a microphone if it comes from an audio driver. Writing our own would need a paid Microsoft signature, so install [VB-CABLE](https://vb-audio.com/Cable/) (free and small) once:

1. Extract the download, right-click `VBCABLE_Setup_x64.exe`, *Run as administrator*.
2. Restart Windows.

## Use

1. Run `Voice.exe` from a folder where it can stay (it registers itself to start with Windows). If the firewall asks, choose **Allow**. The cable should be `CABLE Input` (selected automatically). Closing the window keeps it in the tray; exit from the tray icon.
2. Put the phone and the PC on the same Wi-Fi. For a USB cable, turn on **USB tethering** on the phone.
3. Install `Voice.apk` and tap the power button.
4. Keep the **Voice & calls** mode. Apps set to the default microphone (Telegram Desktop) use it; in others choose **CABLE Output**.

If the computer is not found, tap the *Computer* card on the phone and enter the IP address shown at the bottom of the Windows window.

Audio is not encrypted: use it only on networks you trust.

## Build

- Windows: `windows/build.sh` (MinGW-w64). Unit tests: `gcc -O2 windows/test.c windows/rnnoise/*.c -o test -lm && ./test`
- Android: `android/build.sh` (no Gradle needed; variables are described in the file), or open `android/` in Android Studio.
- Phone networking against a running `Voice.exe`: see `android/test/LinkTest.java`.
- Icons of both apps: `tools/make_icons.py` (needs Pillow).

`.github/workflows/build.yml` builds both, but GitHub Actions is currently disabled for this account.

Protocol: [`protocol/PROTOCOL.md`](protocol/PROTOCOL.md)

## Status

- Unit tests of the audio processing (noise, ambient removal, filters, limiter, jitter buffer, packets) and a run on computer-generated English speech with added noise pass.
- `Voice.exe` 1.2.1 was run under Wine: the window, mode switching, a popup menu and a session with the phone's networking code. The Android screens were rendered with Robolectric.
- Not yet tried on a real phone or real Windows; switching the default Windows microphone and playing through a real VB-CABLE are untested.
