# alice-face

Alice's physical face. Two cooperating pieces:

- **`firmware/qualia/`** — Arduino-ESP32 firmware for the Adafruit Qualia
  ESP32-S3 RGB-666 (product 5800) driving a 2.1" Round21 480x480 JD9853
  RGB666 panel (product 5792). Hosts an HTTP server on port 8080 for state
  and caption pushes. Reachable at `alice-face.local` (mDNS) or
  `10.20.30.171` on the LAN.
- **`pi-side/`** — Python CLI tools (`face_state`, `alice_push_status`)
  meant to live on a controller (the Pi at `10.20.30.170`, but any LAN
  host works) and POST to the firmware's HTTP API.
- **`legacy/tft-cpp/`** — reference-only snapshot of the older C++ TFT
  (SSD1289) variant that preceded the Qualia port. Kept for historical
  context; not built or deployed.

## Hardware

- MCU: Adafruit Qualia ESP32-S3 RGB-666 (PSRAM + RGB panel + PCA9554 + CST826 touch)
- Panel: 2.1" Round21 480x480 JD9853 RGB666
- Network: 2.4 GHz WiFi, mDNS host `alice-face`, IP `10.20.30.171`

## Quickstart

### Firmware
```sh
cd firmware/qualia
pio run -t upload
```
See `firmware/qualia/README.md` for the bounce-buffer rationale and
build details.

### Pi side
```sh
cd pi-side
./deploy.sh
face_state thinking
echo "hello" | alice_push_status
```

## HTTP API

Served by the firmware on port 8080.

| method | path      | body                                |
|--------|-----------|-------------------------------------|
| GET    | `/`       | —                                   |
| POST   | `/state`  | `{"state": "idle"}` (or raw word)   |
| POST   | `/status` | `{"status": "..."}` or raw text     |

Valid states: `idle`, `listening`, `thinking`, `speaking`, `sleeping`,
`error`. `sleep` is an alias for `sleeping`.

## Repo history

Consolidated June 2026 from three sources:
- `jcronq/alice` monorepo at `firmware/qualia-face-arduino/` (firmware).
- `cronqj@10.20.30.170:~/{face_state,alice_push_status}` (pi-side).
- `cronqj@10.20.30.170:~/alice-face-tft-cpp/` (legacy reference).

The earlier `jcronq/alice-face-esp32` repo (HD44780 + MicroPython) is
archived; that hardware is no longer in service.
