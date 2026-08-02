const express = require('express');

const router = express.Router();

// In-memory desired state for the blinds. The ESP32 polls GET /api/blinds
// and rotates the motor whenever this value changes.
let state = null; // "OPEN" | "CLOSED" | null (unknown/never set)
let updatedAt = null;

/**
 * POST /api/blinds
 * Body: { "state": "OPEN" | "CLOSED" }. Sets the desired blinds state for
 * the ESP32 to pick up on its next poll.
 */
router.post('/', (req, res) => {
  let requested = req.body && req.body.state;
  if (typeof requested !== 'string') {
    return res.status(400).json({ error: 'Expected { "state": "OPEN" | "CLOSED" }' });
  }

  requested = requested.trim().toUpperCase();
  if (requested !== 'OPEN' && requested !== 'CLOSED') {
    return res.status(400).json({ error: 'state must be "OPEN" or "CLOSED"' });
  }

  state = requested;
  updatedAt = new Date().toISOString();
  res.json({ state, updatedAt });
});

/** GET /api/blinds — current desired state, polled by the ESP32. */
router.get('/', (req, res) => {
  res.json({ state, updatedAt });
});

module.exports = router;
