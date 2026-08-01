const express = require('express');
const fs = require('fs');
const path = require('path');
const crypto = require('crypto');
const multer = require('multer');
const db = require('../db');
const whisper = require('../whisper');
const { requireAdmin } = require('../middleware/adminAuth');

// DATA_DIR lets this point at a persistent disk (e.g. Render's /var/data).
// Defaults to server/uploads for local development.
const UPLOADS_DIR = process.env.DATA_DIR
  ? path.join(process.env.DATA_DIR, 'uploads')
  : path.join(__dirname, '..', '..', 'uploads');
fs.mkdirSync(UPLOADS_DIR, { recursive: true });

const router = express.Router();

const MIME_EXT = {
  'audio/wav': '.wav',
  'audio/x-wav': '.wav',
  'audio/wave': '.wav',
  'audio/mpeg': '.mp3',
  'audio/mp3': '.mp3',
  'audio/webm': '.webm',
  'audio/ogg': '.ogg',
};

function extForMime(mime) {
  return MIME_EXT[mime] || '.wav';
}

function randomFilename(ext) {
  return `${Date.now()}-${crypto.randomBytes(6).toString('hex')}${ext}`;
}

// Multipart upload support (e.g. from a browser <form> or curl -F)
const upload = multer({ storage: multer.memoryStorage(), limits: { fileSize: 25 * 1024 * 1024 } });

// Raw binary upload support (simplest option for an ESP32: POST the audio
// bytes directly as the request body with Content-Type: audio/wav and an
// optional X-Device-Id header).
const rawBody = express.raw({
  type: (req) => !req.is('multipart/form-data'),
  limit: '25mb',
});

/**
 * POST /api/dares
 * Upload a new audio dare. Accepts either:
 *   - multipart/form-data with a field named "audio" (+ optional "device_id")
 *   - a raw audio body (Content-Type: audio/wav, application/octet-stream, ...)
 *     with an optional "X-Device-Id" header.
 */
router.post('/', rawBody, upload.single('audio'), (req, res) => {
  let buffer;
  let mimeType;
  let deviceId;

  if (req.file) {
    buffer = req.file.buffer;
    mimeType = req.file.mimetype || 'audio/wav';
    deviceId = req.body.device_id || null;
  } else if (Buffer.isBuffer(req.body) && req.body.length > 0) {
    buffer = req.body;
    mimeType = req.headers['content-type'] || 'audio/wav';
    deviceId = req.headers['x-device-id'] || null;
  } else {
    return res.status(400).json({ error: 'No audio data received' });
  }

  const ext = extForMime(mimeType);
  const filename = randomFilename(ext);
  fs.writeFileSync(path.join(UPLOADS_DIR, filename), buffer);

  const info = db
    .prepare(
      `INSERT INTO dares (filename, device_id, content_type, size_bytes)
       VALUES (?, ?, ?, ?)`
    )
    .run(filename, deviceId, mimeType, buffer.length);

  // New dares sort to the top of the list (order_index ascending == newest first).
  db.prepare('UPDATE dares SET order_index = ? WHERE id = ?').run(-info.lastInsertRowid, info.lastInsertRowid);

  const dare = db.prepare('SELECT * FROM dares WHERE id = ?').get(info.lastInsertRowid);
  res.status(201).json(dare);

  // Fire-and-forget transcription if Whisper is configured.
  if (whisper.isConfigured()) {
    whisper
      .transcribeFile(filename)
      .then((text) => {
        db.prepare('UPDATE dares SET transcript = ? WHERE id = ?').run(text, dare.id);
      })
      .catch((err) => {
        console.error(`Transcription failed for dare ${dare.id}:`, err.message);
      });
  }
});

/** GET /api/dares — list all dares (metadata only, in display order). */
router.get('/', (req, res) => {
  const dares = db.prepare('SELECT * FROM dares ORDER BY order_index ASC').all();
  res.json(dares);
});

/** GET /api/dares/:id — metadata for a single dare. */
router.get('/:id', (req, res) => {
  const dare = db.prepare('SELECT * FROM dares WHERE id = ?').get(req.params.id);
  if (!dare) return res.status(404).json({ error: 'Dare not found' });
  res.json(dare);
});

/** GET /api/dares/:id/audio — stream/download the raw audio bytes. */
router.get('/:id/audio', (req, res) => {
  const dare = db.prepare('SELECT * FROM dares WHERE id = ?').get(req.params.id);
  if (!dare) return res.status(404).json({ error: 'Dare not found' });

  const filePath = path.join(UPLOADS_DIR, dare.filename);
  if (!fs.existsSync(filePath)) {
    return res.status(404).json({ error: 'Audio file missing on server' });
  }

  res.setHeader('Content-Type', dare.content_type || 'audio/wav');
  res.setHeader('Content-Length', dare.size_bytes);
  fs.createReadStream(filePath).pipe(res);
});

/** POST /api/dares/:id/transcribe — (re)transcribe a dare with Whisper. */
router.post('/:id/transcribe', async (req, res) => {
  const dare = db.prepare('SELECT * FROM dares WHERE id = ?').get(req.params.id);
  if (!dare) return res.status(404).json({ error: 'Dare not found' });

  try {
    const text = await whisper.transcribeFile(dare.filename);
    db.prepare('UPDATE dares SET transcript = ? WHERE id = ?').run(text, dare.id);
    res.json({ id: dare.id, transcript: text });
  } catch (err) {
    res.status(500).json({ error: err.message });
  }
});

/** DELETE /api/dares/:id — remove a dare and its audio file. (admin only) */
router.delete('/:id', requireAdmin, (req, res) => {
  const dare = db.prepare('SELECT * FROM dares WHERE id = ?').get(req.params.id);
  if (!dare) return res.status(404).json({ error: 'Dare not found' });

  const filePath = path.join(UPLOADS_DIR, dare.filename);
  if (fs.existsSync(filePath)) fs.unlinkSync(filePath);
  db.prepare('DELETE FROM dares WHERE id = ?').run(dare.id);
  res.status(204).end();
});

/**
 * POST /api/dares/:id/move — reorder a dare up or down in the list.
 * Body: { "direction": "up" | "down" } (admin only)
 */
router.post('/:id/move', requireAdmin, (req, res) => {
  const { direction } = req.body;
  if (direction !== 'up' && direction !== 'down') {
    return res.status(400).json({ error: 'direction must be "up" or "down"' });
  }

  const ordered = db.prepare('SELECT id, order_index FROM dares ORDER BY order_index ASC').all();
  const index = ordered.findIndex((d) => d.id === Number(req.params.id));
  if (index === -1) return res.status(404).json({ error: 'Dare not found' });

  const swapIndex = direction === 'up' ? index - 1 : index + 1;
  if (swapIndex < 0 || swapIndex >= ordered.length) {
    // Already at the top/bottom; nothing to do.
    return res.json(db.prepare('SELECT * FROM dares WHERE id = ?').get(req.params.id));
  }

  const current = ordered[index];
  const neighbor = ordered[swapIndex];

  const swap = db.transaction(() => {
    db.prepare('UPDATE dares SET order_index = ? WHERE id = ?').run(neighbor.order_index, current.id);
    db.prepare('UPDATE dares SET order_index = ? WHERE id = ?').run(current.order_index, neighbor.id);
  });
  swap();

  res.json(db.prepare('SELECT * FROM dares WHERE id = ?').get(req.params.id));
});

module.exports = router;
