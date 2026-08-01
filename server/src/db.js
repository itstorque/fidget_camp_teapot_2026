const path = require('path');
const Database = require('better-sqlite3');

const DB_PATH = path.join(__dirname, '..', 'data', 'dares.db');

const db = new Database(DB_PATH);

db.pragma('journal_mode = WAL');

db.exec(`
  CREATE TABLE IF NOT EXISTS dares (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    filename TEXT NOT NULL,
    device_id TEXT,
    content_type TEXT,
    size_bytes INTEGER,
    duration_seconds REAL,
    transcript TEXT,
    order_index INTEGER,
    created_at TEXT NOT NULL DEFAULT (datetime('now'))
  );
`);

// Migration: add order_index to databases created before this column existed.
const columns = db.prepare("PRAGMA table_info(dares)").all();
if (!columns.some((c) => c.name === 'order_index')) {
  db.exec('ALTER TABLE dares ADD COLUMN order_index INTEGER');
}
db.exec('UPDATE dares SET order_index = -id WHERE order_index IS NULL');

module.exports = db;
