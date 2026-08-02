require('dotenv').config();
const path = require('path');
const express = require('express');
const cors = require('cors');
const daresRouter = require('./routes/dares');
const adminRouter = require('./routes/admin');
const blindsRouter = require('./routes/blinds');

const app = express();
const PORT = process.env.PORT || 3000;

app.use(cors());
app.use(express.json());

app.use('/api/dares', daresRouter);
app.use('/api/admin', adminRouter);
app.use('/api/blinds', blindsRouter);

// Serve the website (static files) from ../public
app.use(express.static(path.join(__dirname, '..', '..', 'public')));

app.get('/healthz', (req, res) => res.json({ ok: true }));

app.listen(PORT, () => {
  console.log(`Dare server listening on http://localhost:${PORT}`);
});
