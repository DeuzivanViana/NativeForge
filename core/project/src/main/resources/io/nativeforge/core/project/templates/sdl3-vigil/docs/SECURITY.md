# Security

## What is protected

| Against | How |
| --- | --- |
| Somebody listening in the Wi-Fi | TLS 1.3 everywhere (1.2 only with ephemeral keys and authenticated ciphers). There is no unencrypted port. |
| Somebody who pretends to be the phone | The ESP32 accepts one certificate. For browsers, the app shows its fingerprint. |
| Somebody who pretends to be the ESP32 | It must prove that it has the pairing key, over random bytes that are never used twice. |
| Guessing the way in | There is no password. The phone shows a random code that works once, for five minutes, and is withdrawn after a few wrong ones. Failures double the wait. |
| Stolen session cookies | `__Host-`, `Secure`, `HttpOnly`, `SameSite=Strict`; the phone keeps only their hash; they end after 30 idle minutes unless you chose to be remembered. |
| Other web sites in your browser | Requests need a header and a token other sites cannot send, the right origin, and the phone's own address as host (against DNS rebinding). |
| Scripts slipped into the page | A strict Content Security Policy with Trusted Types. The page never builds HTML from text and loads nothing from outside. |
| The internet | Connections from addresses that are not private are refused, even if the router forwards the port. |
| Somebody who takes the phone's files | Recordings, settings, journal and keys are encrypted with AES-256-GCM under keys derived from one master key, which the Android Keystore wraps. Changed, swapped or shortened files are noticed. |
| Somebody who touches the phone | Codes, pairing, disarming and settings ask for the fingerprint, the face or the PIN. |
| Endless connections or huge requests | Limits on connections, sizes and times. |
| Covering it up | A covered or turned camera raises an alarm. Logins, refusals, deletions and changes are in the journal. |

## What is not

- **Somebody who holds the ESP32** can read its flash memory, with the Wi-Fi password and the pairing key. With that key they can
  see what the phone sends to the ESP32. Put it where the camera is, not outside. To close this, turn on flash encryption and
  secure boot in Espressif's tools (ESP-IDF); it cannot be undone and the Arduino IDE does not do it. After losing one, pair again
  or choose **Make new keys**.
- **Somebody who takes the phone** takes the recordings along. They cannot read them, but you do not have them either. Download
  what matters.
- **Cutting the power or jamming the Wi-Fi.** The phone goes on recording on its battery, without the panel.
- **A phone without a screen lock** asks nobody for anything.
- **An unlocked phone with root**, or malware with root.
- **The first visit of a browser** depends on you comparing the fingerprint. If you click the warning away without looking,
  somebody in your network could be in between.

To watch from outside your home, use a VPN into your network, such as the one many routers have. Do not forward the port: the
phone would refuse it anyway.

## Where it is

- `src/security/`: encryption, certificate, codes and sessions
- `src/net/`: which connections are taken
- `src/panel/request_guard.cpp`: which requests are taken
- `src/storage/clip.h`: the format of the recordings
- `firmware/vigil_esp32/src/shared/link/`: pairing and proof

The cryptography is Mbed TLS. Keep it up to date.
