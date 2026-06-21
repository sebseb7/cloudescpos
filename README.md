# cloudpos

Development simulator for the **Epson TM-m30III** receipt printer. Listens for raw ESC/POS print data over TCP (port 9100) and logs everything to disk.

## Quick start

### C (recommended)

```bash
make -C c
./c/cloudpos
```

Uses `select()` for TCP I/O. Run from the repo root so logs land in `data/prints/`.

### Node.js

```bash
npm start
```

Configure your POS to print to one of the printed **Client IP** addresses on port **9100**.

## What gets logged

Each TCP connection creates a session folder under `data/prints/`:

| File | Contents |
|------|----------|
| `raw.bin` | All received bytes, in order |
| `receipt.png` | Rendered receipt (ESC/POS emulation, TM-m30III 80 mm) |
| `events.jsonl` | Connect, each data chunk, and close events with timestamps |
| `meta.json` | Session summary written on disconnect |

Empty connections (e.g. status probes with no print data) are ignored. `receipt.png` is generated automatically when a print session ends.

Re-render manually:

```bash
npm run render -- data/prints/<session-dir>
```

## Receipt viewer

Both implementations serve a live receipt viewer:

- `GET /` — HTML UI (`web/index.html`)
- `GET /events` — SSE stream (`event: receipt`)
- `GET /api/receipts` — JSON array with the latest receipt (0 or 1 item)
- `GET /receipts/<session>/receipt.png` — rendered PNG

Default viewer port: **9101** (`CLOUDPOS_HTTP_PORT`).

## Configuration

| Variable | Default | Description |
|----------|---------|-------------|
| `CLOUDPOS_HOST` | `0.0.0.0` | Printer bind address |
| `CLOUDPOS_PORT` | `9100` | TCP port (Epson raw printing) |
| `CLOUDPOS_HTTP_HOST` | `0.0.0.0` | Viewer bind address |
| `CLOUDPOS_HTTP_PORT` | `9101` | Viewer HTTP port |
| `CLOUDPOS_LOG_DIR` | `data/prints` | Directory for raw session logs |
| `CLOUDPOS_WEB_DIR` | `web` | Static files for the viewer |
| `CLOUDPOS_PRINTER_MODEL` | `TM-m30III` | Model name stored in session metadata |
| `CLOUDPOS_PRINTER_NAME` | `Epson TM-m30III` | Display name |

## Test

```bash
npm start &
printf '\x1B@\nHello from cloudpos\n\x1D\x56\x00' | nc -q 1 127.0.0.1 9100
ls -la data/prints/*/
```
