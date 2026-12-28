# Protocol v6 (UDP, port 50005)

6-byte header: `'V' 'M'`, version (`6`), type (1 byte), sequence number (uint16, little-endian).

| Type | Direction | Payload |
|------|-----------|---------|
| 1 AUDIO    | phone → PC | 480 PCM samples (16-bit, mono, 48 kHz, little-endian) = 10 ms |
| 2 DISCOVER | phone → broadcast or unicast | empty |
| 3 OFFER    | PC → phone | state, computer name (UTF-8) |
| 4 HELLO    | phone → PC, every 500 ms | phone name (UTF-8) |
| 5 STATUS   | PC → phone, reply to HELLO and SET | state, computer name (UTF-8) |
| 6 BYE      | phone → PC | empty; the phone stopped |
| 7 SET      | phone → PC | key, value |

**State** is 17 bytes: flags, noise removal (0 off, 1 normal, 2 max), voice boost (0 normal,
1 loud, 2 max), lost audio packets in percent, ambient removal (0/1), voice filter (0 none,
1 deep, 2 thin, 3 chipmunk, 4 monster, 5 robot, 6 radio, 7 echo, 8 megaphone, 9 cave, 10 alien, 11 helium, 12 giant, 13 underwater, 14 tremolo), output mode (0 microphone,
1 speakers, 2 both), then the values of keys `7`–`16`.

**SET keys:** `1` mute (0/1), `2` noise removal, `3` voice boost, `4` ambient removal, `5` voice
filter, `6` output mode. The phone repeats a SET with every HELLO until STATUS shows the new
value. Camera keys: `7` camera (0/1), `8` lens (0 back, 1 front), `9` torch (0/1), `10` zoom
(1×/2×/4×), `11` resolution (360p/480p/720p/1080p/1440p/4K), `12` fps (15/24/30/60/90/120), `13` quality (low/medium/high),
`14` microphone gain (50/100/150/200 %), `15` brightness
(0–4 for −2…+2), `16` white balance (auto, warm, fluorescent, daylight, cloudy).

## USB (TCP, port 50005)

`adb reverse` forwards the phone's ports 50005 and 50006 to the PC. The same packets go over
TCP, each after its length (uint16, little-endian). The PC accepts this only from itself.

## Video (TCP, port 50006)

While the camera is on, the phone connects and sends frames: JPEG length (uint32, little-endian),
rotation in clockwise quarter turns (1 byte), the JPEG. The PC accepts only the phone of the
current session and answers one byte per frame; the phone keeps at most two frames unanswered.

The settings live on the PC, so both apps always show the same.

Flags: `1` the PC app is switched on, `2` an output device is open, `4` busy with another phone, `8` muted.

* The PC serves one phone at a time, until it says BYE or is silent for 2 seconds.
* The phone sends audio only while STATUS says on, ready, not busy and not muted. So muting or
  switching off on either side also stops the audio from leaving the phone.
* If STATUS stops arriving, the phone searches for the same computer again (its IP may have changed).

Audio is not encrypted: use it only on networks you trust.
