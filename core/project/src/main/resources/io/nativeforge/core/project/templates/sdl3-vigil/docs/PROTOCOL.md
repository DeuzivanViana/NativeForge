# The phone and the ESP32

The phone listens on TCP port 8765 and the ESP32 connects. Under everything is TLS 1.3, or 1.2 with ephemeral keys. The ESP32
accepts exactly one certificate, whose SHA-256 is in its pairing.

## Finding the phone

The pairing has the phone's address. When it changed, the ESP32 listens on UDP port 8766 for a beacon, which the phone sends
every 3 seconds while a paired ESP32 is not connected: `VIGL`, the phone's 8-byte id and its port. A beacon only says where to
try. Whoever sends a false one does not have the certificate's key.

## Pairing

One line, made on the phone: `VIGIL1:` and in Base64 the address, port, phone id, a new random 32-byte key, the certificate's
SHA-256 and a checksum. It travels by hand through the USB cable, never by itself through the network.

## Messages

One byte of type, three bytes of length, the body. Numbers have the little end first. The longest body of each type is fixed; a
longer one ends the connection.

| Type | From | Body |
| --- | --- | --- |
| 1 Challenge | phone | version, 32 random bytes |
| 2 Hello | ESP32 | version, proof, largest picture in pixels, name |
| 3 Settings | phone | sensitivity, kinds, quiet seconds |
| 4 Frame | phone | number, time, width, height, then one byte per pixel |
| 5 Report | ESP32 | the frame's number, what was found, the alarm, memory, time, signal, heat |

The proof is HMAC-SHA-256 with the pairing key over the random bytes and the certificate, so it is of no use on another
connection. A wrong one is answered by closing the connection, and each failure doubles the wait of that address.

After the proof the phone sends Settings, which means "welcome". From then on it sends a Frame and waits for its Report before it
sends the next: a slow ESP32 gets fewer pictures, never old ones. With nothing to send, the phone repeats the Settings every 4
seconds; after 15 seconds without a word the ESP32 connects again. After 1.5 seconds without a Report the phone analyses by
itself until the ESP32 answers.

One ESP32 is served at a time, the newest.
