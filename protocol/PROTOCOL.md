# Protocol v2 (UDP, port 50005)

6-byte header: `'V' 'M'`, version (`2`), type (1 byte), sequence number (uint16, little-endian).

| Type | Direction | Payload |
|------|-----------|---------|
| 1 AUDIO    | phone → PC | 480 PCM samples (16-bit, mono, 48 kHz, little-endian) = 10 ms |
| 2 DISCOVER | phone → broadcast or unicast | empty |
| 3 OFFER    | PC → phone | flags, computer name (UTF-8) |
| 4 HELLO    | phone → PC, every 500 ms | phone name (UTF-8) |
| 5 STATUS   | PC → phone, reply to HELLO | flags, computer name (UTF-8) |
| 6 BYE      | phone → PC | empty; the phone stopped |

Flags: `1` the PC app is switched on, `2` an output device is open, `4` busy with another phone.

* The PC serves one phone at a time, until it says BYE or is silent for 2 seconds.
* The phone sends audio only while STATUS says on, ready and not busy. So switching the PC
  app off also stops the audio from leaving the phone.
* If STATUS stops arriving, the phone searches for the same computer again (its IP may have changed).

Audio is not encrypted: use it only on networks you trust.
