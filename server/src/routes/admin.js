const express = require('express');
const { requireAdmin } = require('../middleware/adminAuth');

const router = express.Router();

/**
 * POST /api/admin/verify
 * Checks the "X-Admin-Password" header against ADMIN_PASSWORD. Used by the
 * website to validate a password before showing admin controls.
 */
router.post('/verify', requireAdmin, (req, res) => {
  res.json({ ok: true });
});

module.exports = router;
