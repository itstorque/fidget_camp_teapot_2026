const fs = require('fs');
const path = require('path');
const OpenAI = require('openai');

const UPLOADS_DIR = path.join(__dirname, '..', 'uploads');

let client = null;
function getClient() {
  if (!process.env.OPENAI_API_KEY) return null;
  if (!client) client = new OpenAI({ apiKey: process.env.OPENAI_API_KEY });
  return client;
}

/**
 * Transcribe an audio file on disk using the OpenAI Whisper API.
 * Returns the transcript text, or throws if no API key is configured.
 */
async function transcribeFile(filename) {
  const openai = getClient();
  if (!openai) {
    throw new Error('OPENAI_API_KEY is not configured on the server');
  }
  const filePath = path.join(UPLOADS_DIR, filename);
  const transcription = await openai.audio.transcriptions.create({
    file: fs.createReadStream(filePath),
    model: 'whisper-1',
  });
  return transcription.text;
}

module.exports = { transcribeFile, isConfigured: () => Boolean(process.env.OPENAI_API_KEY) };
