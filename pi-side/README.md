# pi-side

CLI tools that drive Alice's face from a Pi (or any host on the LAN).

## Scripts

- **`face_state`** — set the current expression.
  ```sh
  face_state idle | listening | thinking | speaking | happy | surprised | sleep
  ```
- **`alice_push_status`** — push a caption to the bottom of the face.
  ```sh
  echo "thinking about X" | alice_push_status
  alice_push_status --text "line 1\nline 2"
  ```

Both POST to the firmware's HTTP server. Default endpoint is
`http://alice-face.local:8080`, with a fallback to `http://10.20.30.171:8080`
if mDNS resolution fails. Override with `$ALICE_FACE_URL`.

## Install

```sh
./deploy.sh                       # installs into ~/bin
PREFIX=/usr/local/bin sudo -E ./deploy.sh   # system-wide
```

## Endpoint contract

| method | path      | body                              |
|--------|-----------|-----------------------------------|
| POST   | `/state`  | `{"state": "<one of valid>"}`     |
| POST   | `/status` | `{"text": "<free-form>"}`         |

See `../firmware/qualia/README.md` for the firmware side.
