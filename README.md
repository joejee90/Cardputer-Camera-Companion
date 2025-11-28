# CCCOS – Cardputer Camera Companion OS

CCCOS is a photography / videography companion for the M5Stack Cardputer.

It turns the Cardputer into a standalone planning and logging tool for hybrid shooters:
- Project tracker and developer
- Text and audio notes
- Quick shot lists
- Gear checklists
- Exposure helper and scene preset logging
- Darkroom timer and video clapper
- Roll / take tracker for analogue shooters
- Backup log
- Soft sleep + deep sleep support with basic time persistence

---

## Synchronise easily

---

Text and audio notes are saved to the SD card as .txt and .wav files.

---

## Power, Sleep & Time Behaviour

CCCOS tries to keep time sensible on a device that does **not** have a proper battery-backed RTC. There are two different “sleep” modes:

### Soft Sleep (“Sleep” in the main menu, or opt + esc)
Battery saving mode to maintain the clock.

Press any key to wake.

---

### Deep Sleep (“Deep Sleep (full power off)” in Settings)
Use this before switching off to save the current time.

Press reset to wake from deep sleep.

---

## Remote Shutter – Experimental & Potentially Risky

**Remote shutter support in CCCOS is completely experimental and has not yet been tested on real cameras.**

A few important points:

- The shutter output:
  - Is meant to be used with a **custom cable** from the Cardputer’s Grove connector to your camera’s remote port.
  - Is designed around the idea of shorting a remote-release line, but **no guarantees** are made about electrical levels or compatibility.
- No wiring instructions:
  - **Deliberately**, this project does **not** provide diagrams, pin-outs, or instructions for the custom cable.
  - The assumption is:  
    If you are genuinely capable of building a safe remote shutter interface for your camera, you already know what you’re doing and don’t need hand-holding from this README.
- You can damage your camera:
  - If you wire it wrong, use the wrong voltage, or misunderstand the shutter port on your camera, you can **brick or damage the camera, lens, or other gear**.
  - You use the remote shutter features **entirely at your own risk**.

If you’re not already comfortable designing / checking the interface yourself, **do not** use the remote shutter or interval features with real hardware.

---

## Hardware

- M5Stack Cardputer (ESP32-S3)
- microSD card (formatted FAT32)
- Optional: custom remote shutter cable (see warning below)

---

## Building / Flashing

1. Install **Arduino IDE** (tested with 2.x).
2. Install **M5Stack ESP32 support** via Boards Manager.
3. Select **M5Stack Cardputer** as the board.
4. Clone or download this repository into your Arduino sketch folder.
5. Open `sketch_nov23a.ino` in Arduino IDE.
   - Make sure `Landingscreen.ino` lives in the *same* sketch folder.
6. Set the correct serial port for your Cardputer.
7. Compile and upload.

---

## Licence – Personal, Non-Commercial Use

This project is **not** under a standard open-source licence.

The intent is:

- You **may**:
  - Use CCCOS for **personal, non-commercial** use.
  - Fork the repository.
  - Modify it for your own use.
  - Share your fork or modified versions **for free**.

- You **may not**:
  - Sell CCCOS itself, or modified versions, as a product.
  - Pre-install CCCOS on devices and sell them as a commercial product.
  - Bundle CCCOS into a paid service or subscription.

In plain English:  
have fun, tinker, fork, share – but **don’t sell it** or use it as part of something you charge money for.

If you need a different licence for some reason (e.g. for inclusion in a commercial project), please contact me directly.
