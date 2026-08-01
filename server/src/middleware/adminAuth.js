/**
 * Simple shared-password admin auth. The website prompts the user for a
 * password, stores it in sessionStorage, and sends it as the
 * "X-Admin-Password" header on every admin-only request. This middleware
 * checks that header against ADMIN_PASSWORD from the environment.
 */
function requireAdmin(req, res, next) {
  const expected = process.env.ADMIN_PASSWORD;
  if (!expected) {
    return res.status(503).json({ error: 'Admin mode is not configured on the server' });
  }

  const provided = req.headers['x-admin-password'];
  if (provided !== expected) {
    return res.status(401).json({ error: 'Invalid admin password' });
  }

  next();
}

module.exports = { requireAdmin };
