# Spill the Tea 🫖

Record audio "tea" (dares) on an ESP32-powered teapot, upload it over WiFi,
and listen to it on a website. Optional automatic transcription via the
OpenAI Whisper API.

## Project layout

- `server/` — Node.js/Express API + static file host, backed by SQLite.
- `public/` — the website (list of spilled tea, play button).
- `esp32/dare_box/` — Arduino sketch for recording (mic → server) and
  playback (server → speaker) from an ESP32.

## 1. Run the server

```bash
cd server
cp .env.example .env      # optionally add OPENAI_API_KEY for transcription
npm install
npm start
```

The website is served at `http://localhost:3000/`. Find your machine's LAN
IP (e.g. `ipconfig getifaddr en0` on macOS) so the ESP32 can reach it, e.g.
`http://192.168.1.50:3000`.

### Deploying to Render

Render's filesystem is ephemeral, so the SQLite DB and uploaded audio would
normally be wiped on every redeploy. To persist them:

1. Set **Root Directory** to `server` in the Render service settings.
2. Add a [persistent disk](https://render.com/docs/disks) mounted at
   `/var/data` (e.g. 5 GB).
3. In the Render dashboard's Environment settings (not `.env`, which isn't
   deployed), set `DATA_DIR=/var/data`. The server will store `dares.db` and
   the `uploads/` folder there automatically.

**Storage math:** ESP32 recordings are uploaded as uncompressed 16 kHz,
16-bit mono WAV (32 KB/sec). A 5 GB disk holds roughly:

$$
\frac{5 \times 1024^3 \text{ bytes}}{32{,}000 \text{ bytes/sec}} \approx 167{,}772 \text{ sec} \approx 46.6 \text{ hours}
$$

Recordings made from the website (via the browser's microphone) are
compressed WebM/Opus and take up far less space per second.

## 2. API reference

| Method | Path                        | Description                                   |
| ------ | --------------------------- | ---------------------------------------------- |
| POST   | `/api/dares`                | Upload a new audio clip                        |
| GET    | `/api/dares`                | List all dares (newest first)                  |
| GET    | `/api/dares/:id`             | Metadata for one dare                          |
| GET    | `/api/dares/:id/audio`       | Download/stream the raw audio                  |
| POST   | `/api/dares/:id/transcribe`  | (Re)run Whisper transcription on a dare         |
| POST   | `/api/dares/:id/move`        | Reorder a dare up/down (**admin only**)         |
| DELETE | `/api/dares/:id`             | Delete a dare (**admin only**)                  |
| POST   | `/api/admin/verify`          | Check an admin password                        |

Admin-only endpoints require an `X-Admin-Password` header matching
`ADMIN_PASSWORD` from `server/.env`.

Upload accepts either:
- **Raw binary body** (simplest for embedded devices): `Content-Type: audio/wav`
  (or `application/octet-stream`) with the audio bytes as the body, plus an
  optional `X-Device-Id` header.
- **`multipart/form-data`**: a file field named `audio` and an optional
  `device_id` field (handy for testing with `curl -F` or a browser form).

Example manual test:
```bash
curl -X POST http://localhost:3000/api/dares \
  -H "Content-Type: audio/wav" -H "X-Device-Id: test" \
  --data-binary @clip.wav
```

## 3. ESP32 firmware

See [esp32/dare_box/dare_box.ino](esp32/dare_box/dare_box.ino).

1. Copy `esp32/dare_box/config.example.h` to `esp32/dare_box/config.h` and
   fill in your WiFi SSID/password and the server's base URL.
2. Wire up an INMP441 I2S microphone (for recording) and a MAX98357A I2S
   amplifier + speaker (for playback) per the pinout comments at the top of
   the sketch, plus two push buttons (record / play).
3. Install the `ArduinoJson` library in the Arduino IDE / arduino-cli.
4. Flash the sketch. Hold the record button to capture and upload a clip;
   tap the play button to fetch and play the newest dare on the server.

## 4. Whisper transcription

Set `OPENAI_API_KEY` in `server/.env` to enable transcription:
- New uploads are transcribed automatically in the background.
- The website's "Transcribe" button re-runs transcription for any dare.

If the key isn't set, transcription is skipped and the rest of the app works
normally.

## 5. Admin mode

Set `ADMIN_PASSWORD` in `server/.env` to enable admin mode on the website.
Click "Admin login" and enter the password (checked against
`/api/admin/verify`). While logged in (password kept in `sessionStorage` for
the tab) you can:
- Record a new dare directly from the browser's microphone.
- Delete any dare.
- Reorder dares with the ▲/▼ move buttons.

If `ADMIN_PASSWORD` isn't set, admin mode is disabled entirely (login always
fails with a 503).
