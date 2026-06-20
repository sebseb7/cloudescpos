# cloudpos

Development simulator for the **Epson TM-m30III** receipt printer. Listens for raw ESC/POS print data over TCP (port 9100) and logs everything to disk.

## Quick start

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

## Configuration

| Variable | Default | Description |
|----------|---------|-------------|
| `CLOUDPOS_HOST` | `0.0.0.0` | Bind address |
| `CLOUDPOS_PORT` | `9100` | TCP port (Epson raw printing) |
| `CLOUDPOS_LOG_DIR` | `data/prints` | Directory for raw session logs |
| `CLOUDPOS_PRINTER_MODEL` | `TM-m30III` | Model name stored in session metadata |
| `CLOUDPOS_PRINTER_NAME` | `Epson TM-m30III` | Display name |

## Test

```bash
npm start &
printf '\x1B@\nHello from cloudpos\n\x1D\x56\x00' | nc -q 1 127.0.0.1 9100
ls -la data/prints/*/
```
