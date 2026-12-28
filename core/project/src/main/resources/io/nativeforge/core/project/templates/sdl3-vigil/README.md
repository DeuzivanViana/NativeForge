# Vigil

A security camera made of a phone, and if you like an ESP32 and an Arduino. In C++20 with SDL3.

- **The phone works alone.** It looks at its camera, tells people, moving things, new lights and a covered lens apart, and
  records only then, from four seconds before to a few seconds after. An old phone is enough.
- **It serves a web panel** to the browsers in your network: live picture, what the detector sees, recordings, charts,
  settings, journal.
- **An ESP32 can take over the analysis.** It connects to the phone, gets the pictures and answers with what it found. It
  runs the same detector, compiled from the same files. When it is unplugged or hangs, the phone goes on by itself.
- **An Arduino can join in** with a heat sensor, which makes the detector surer about people, and a buzzer.
- Everything that leaves the phone is encrypted, and so is everything it keeps: see [docs/SECURITY.md](docs/SECURITY.md).

## Use it

1. Press **Run** and allow the camera. Put the phone where it stands still and is plugged in. For months of watching,
   export the project as an app of its own.
2. Leave the scene alone for a few seconds, so the detector learns how it looks when it is empty.
3. Open **Access**, tap **Unlock** and then **Show an access code**.
4. In a browser on the same Wi-Fi, open the address it shows. The browser warns about the certificate, because the phone made
   it itself. Compare its SHA-256 fingerprint with the one on the phone, accept it, and type the code.

The program has to stay in front: Android takes the camera away from apps in the background. **Dark screen** saves the
display meanwhile. On an emulator or a computer, a drawn scene takes the place of the camera.

## Add an ESP32

Any ESP32 with Wi-Fi: a plain one analyses 320 × 240, one with PSRAM 640 × 480.

1. In the Arduino IDE, install **esp32** by Espressif (3.x) in the Boards Manager. No other library is needed.
2. Copy the folder `firmware/vigil_esp32` to the computer, open `vigil_esp32.ino`, choose your board and upload it.
3. Open the Serial Monitor at 115200 baud, with "New Line". Type `wifi`, then the name and the password of the network. The
   ESP32 only knows 2.4 GHz.
4. On the phone: **Access**, **Pair an ESP32**. For five minutes, the web panel shows the pairing line under **Security**.
   Paste it into the Serial Monitor.

The light on the board blinks quickly before it is paired, slowly while it looks for the phone, and gives a short flash every
three seconds while it watches. It stays on during an alarm. `status` tells more.

## Add an Arduino

Optional, for an Uno or Nano. Upload `firmware/vigil_alarm`, with the ESP32 disconnected, and wire:

| Arduino | goes to |
| --- | --- |
| 2 | OUT of a PIR heat sensor (HC-SR501; its VCC to 5V, its GND to GND) |
| 8 | + of a passive buzzer (its other leg to GND) |
| 10 | ESP32 pin 17 |
| 11 | a 1 kΩ resistor, then ESP32 pin 16; from pin 16 a 2 kΩ resistor to GND |
| GND | ESP32 GND |

The two resistors are not optional: the Arduino's pins give 5 V and the ESP32 only stands 3.3 V.

## Build

NativeForge builds it with CMake; **Run tests (CTest)** checks everything but the screen and the camera. On a computer with
SDL3, SDL3_ttf, Mbed TLS 3 and stb:

```bash
cmake -S . -B build && cmake --build build && ctest --test-dir build
```

## Read the code

Start with `src/main.cpp` and `src/station/station.h`, then:

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): the parts, and where to make each kind of change, such as giving the ESP32 its
  own camera
- [docs/DETECTION.md](docs/DETECTION.md): how it tells people, lights and leaves apart, and where it is wrong
- [docs/PROTOCOL.md](docs/PROTOCOL.md): what the phone and the ESP32 say to each other
- [docs/SECURITY.md](docs/SECURITY.md): what is protected, against whom, and what is not

Film only what you may: in many places, not the street and not other people's homes.
