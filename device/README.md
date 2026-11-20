# BirdLU on a board

The bird voice running on its own, on a Waveshare ESP32-S3-Touch-ePaper-1.54 (ESP32-S3, 8 MB flash, 8 MB PSRAM,
ES8311 audio codec and speaker, 200×200 e-paper with touch, battery). The first prototype, 20 Nov 2026.

What it does:
- At power-on it builds the voice from its numbers (the D letters with Gab's version 9 on top, and the nightingale
  calls of `birds/draw/frames.json`): the same sounds as the Draw page, read back 0 of 267 wrong by the v9 decoder.
- It makes its own Wi-Fi, `BirdLU-xxxx`. The screen has three faces, a tap moves to the next: the bird, a QR code to
  listen (the Listen page, on the website), a QR code to join the Wi-Fi and send (captive portal, Send page).
- A message sent is sung at once, then kept in the board's memory for ever; every 5 to 15 minutes the board sings
  one message of its history at random, like a forest.
- PWR starts it; a long press switches it off (on battery). Green light: on. Red light: charging.

## Files

| | |
|---|---|
| `birdlu_epaper/` | the program (Arduino sketch): `synth.cpp` the synthesizer (a port of `js/synth.js` and `js/birdsong.js` `sing`), `net.cpp` Wi-Fi and pages, `screen.cpp` e-paper, `history.cpp` the kept messages, `partitions.csv` the 8 MB layout |
| `make_voice.py` | writes `birdlu_epaper/voice_data.h` from the voice's numbers (run again when the letters change) |
| `make_bird.py` | writes `birdlu_epaper/bird_image.h` from Gab's bird picture, redrawn in a circle |
| `host/sing_wav.cpp` | the same synthesizer built on the laptop, to check it with `lab/real_test_any.py` before flashing |
| `say.py` | talk to the board over USB (opening the port can restart the board) |

## Build and flash

Needs `arduino-cli` with the esp32 core (4.0.0) and the Adafruit GFX library:

```
FQBN=esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashMode=qio,FlashSize=8M,PartitionScheme=custom,PSRAM=opi
arduino-cli compile --fqbn $FQBN --build-path device/out/build device/birdlu_epaper
arduino-cli upload -p /dev/ttyACM0 --fqbn $FQBN --input-dir device/out/build device/birdlu_epaper
```

## Borrowed code

- `birdlu_epaper/src/esp_codec_dev` and `src/codec_board`: Espressif's audio codec code (licences in their folders),
  as shipped in Waveshare's examples, with `lcd_init.c` and `audio_codec_ctrl_spi.c` left out (unused, and they do
  not build with the esp32 core 4.0.0).
- `birdlu_epaper/src/display`: Waveshare's e-paper driver, from github.com/waveshareteam/ESP32-S3-ePaper-1.54
  (`02_Example/Arduino`). That repository states no licence.
- Pins, power and wiring: Waveshare's examples and schematic.
