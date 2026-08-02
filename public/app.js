const API_BASE = '/api/dares';
const ADMIN_BASE = '/api/admin';
const BLINDS_BASE = '/api/blinds';
const ADMIN_PASSWORD_KEY = 'spillTheTeaAdminPassword';

const listEl = document.getElementById('dare-list');
const template = document.getElementById('dare-item-template');
const refreshBtn = document.getElementById('refresh-btn');

// ---- Admin mode -----------------------------------------------
// Logging in stores the password in sessionStorage (cleared when the tab
// closes) and sends it as "X-Admin-Password" on every admin-only request.
const adminLoginBtn = document.getElementById('admin-login-btn');
const adminLogoutBtn = document.getElementById('admin-logout-btn');
const adminRecorderEl = document.getElementById('admin-recorder');
const recordToggleBtn = document.getElementById('record-toggle-btn');
const recordStatusEl = document.getElementById('record-status');
const adminBlindsEl = document.getElementById('admin-blinds');
const blindsOpenBtn = document.getElementById('blinds-open-btn');
const blindsCloseBtn = document.getElementById('blinds-close-btn');
const blindsStatusEl = document.getElementById('blinds-status');

let isAdmin = false;

function adminHeaders() {
  return { 'X-Admin-Password': sessionStorage.getItem(ADMIN_PASSWORD_KEY) || '' };
}

async function verifyAdminPassword(password) {
  const res = await fetch(`${ADMIN_BASE}/verify`, {
    method: 'POST',
    headers: { 'X-Admin-Password': password },
  });
  return res.ok;
}

function setAdminUI(enabled) {
  isAdmin = enabled;
  adminLoginBtn.hidden = enabled;
  adminLogoutBtn.hidden = !enabled;
  adminRecorderEl.hidden = !enabled;
  adminBlindsEl.hidden = !enabled;
  document.querySelectorAll('.admin-only').forEach((el) => {
    el.hidden = !enabled;
  });
}

async function handleAdminLogin() {
  const password = prompt('Enter admin password:');
  if (!password) return;

  const ok = await verifyAdminPassword(password);
  if (!ok) {
    alert('Incorrect password');
    return;
  }

  sessionStorage.setItem(ADMIN_PASSWORD_KEY, password);
  setAdminUI(true);
}

function handleAdminLogout() {
  sessionStorage.removeItem(ADMIN_PASSWORD_KEY);
  setAdminUI(false);
}

async function setBlindsState(desiredState) {
  blindsStatusEl.textContent = 'Sending…';
  try {
    const res = await fetch(`${BLINDS_BASE}`, {
      method: 'POST',
      headers: { 'Content-Type': 'application/json', ...adminHeaders() },
      body: JSON.stringify({ state: desiredState }),
    });
    if (!res.ok) throw new Error(`Request failed (HTTP ${res.status})`);
    blindsStatusEl.textContent = `Blinds set to ${desiredState}`;
  } catch (err) {
    blindsStatusEl.textContent = `Error: ${err.message}`;
  } finally {
    setTimeout(() => {
      blindsStatusEl.textContent = '';
    }, 3000);
  }
}

blindsOpenBtn.addEventListener('click', () => setBlindsState('OPEN'));
blindsCloseBtn.addEventListener('click', () => setBlindsState('CLOSED'));

adminLoginBtn.addEventListener('click', handleAdminLogin);
adminLogoutBtn.addEventListener('click', handleAdminLogout);
recordToggleBtn.addEventListener('click', () => {
  if (mediaRecorder && mediaRecorder.state === 'recording') {
    stopRecording();
  } else {
    startRecording().catch((err) => {
      recordStatusEl.textContent = `Mic error: ${err.message}`;
    });
  }
});

// ---- Website recording (admin only) -----------------------------------------
let mediaRecorder = null;
let recordedChunks = [];

async function startRecording() {
  const stream = await navigator.mediaDevices.getUserMedia({ audio: true });
  const mimeType = MediaRecorder.isTypeSupported('audio/webm') ? 'audio/webm' : '';
  mediaRecorder = mimeType ? new MediaRecorder(stream, { mimeType }) : new MediaRecorder(stream);
  recordedChunks = [];

  mediaRecorder.addEventListener('dataavailable', (e) => {
    if (e.data.size > 0) recordedChunks.push(e.data);
  });

  mediaRecorder.addEventListener('stop', async () => {
    stream.getTracks().forEach((track) => track.stop());
    const blob = new Blob(recordedChunks, { type: mediaRecorder.mimeType || 'audio/webm' });
    await uploadRecording(blob);
  });

  mediaRecorder.start();
  recordToggleBtn.textContent = '■ Stop';
  recordToggleBtn.classList.add('recording');
  recordStatusEl.textContent = 'Recording…';
}

function stopRecording() {
  if (mediaRecorder && mediaRecorder.state !== 'inactive') {
    mediaRecorder.stop();
  }
  recordToggleBtn.textContent = '● Record';
  recordToggleBtn.classList.remove('recording');
}

async function uploadRecording(blob) {
  recordStatusEl.textContent = 'Uploading…';
  const form = new FormData();
  form.append('audio', blob, 'recording.webm');
  form.append('device_id', 'website');

  try {
    const res = await fetch(API_BASE, { method: 'POST', body: form });
    if (!res.ok) throw new Error(`Upload failed (HTTP ${res.status})`);
    recordStatusEl.textContent = 'Uploaded!';
    loadDares();
  } catch (err) {
    recordStatusEl.textContent = `Error: ${err.message}`;
  } finally {
    setTimeout(() => {
      recordStatusEl.textContent = '';
    }, 3000);
  }
}

// ---- Dare list -----------------------------------------------
async function loadDares() {
  const res = await fetch(API_BASE);
  const dares = await res.json();
  renderDares(dares);
}

function renderDares(dares) {
  listEl.innerHTML = '';

  if (dares.length === 0) {
    const empty = document.createElement('li');
    empty.className = 'empty-state';
    empty.textContent = 'No tea has been spilled yet. Grab a teapot and start spilling!';
    listEl.appendChild(empty);
    return;
  }

  dares.forEach((dare, index) => {
    const node = template.content.cloneNode(true);

    node.querySelector('.dare-id').textContent = `#${dare.id}`;
    node.querySelector('.dare-date').textContent = new Date(
      dare.created_at.replace(' ', 'T') + 'Z'
    ).toLocaleString();
    node.querySelector('.dare-device').textContent = dare.device_id
      ? `teapot: ${dare.device_id}`
      : '';

    const audio = node.querySelector('audio');
    audio.src = `${API_BASE}/${dare.id}/audio`;

    const transcriptEl = node.querySelector('.dare-transcript');
    transcriptEl.textContent = dare.transcript || '';

    const moveUpBtn = node.querySelector('.move-up-btn');
    const moveDownBtn = node.querySelector('.move-down-btn');
    moveUpBtn.disabled = index === 0;
    moveDownBtn.disabled = index === dares.length - 1;

    moveUpBtn.addEventListener('click', () => moveDare(dare.id, 'up'));
    moveDownBtn.addEventListener('click', () => moveDare(dare.id, 'down'));

    node.querySelector('.delete-btn').addEventListener('click', async () => {
      if (!confirm(`Delete dare #${dare.id}?`)) return;
      const res = await fetch(`${API_BASE}/${dare.id}`, {
        method: 'DELETE',
        headers: adminHeaders(),
      });
      if (!res.ok) {
        alert('Failed to delete (admin session may have expired)');
        return;
      }
      loadDares();
    });

    listEl.appendChild(node);
  });

  setAdminUI(isAdmin);
}

async function moveDare(id, direction) {
  const res = await fetch(`${API_BASE}/${id}/move`, {
    method: 'POST',
    headers: { 'Content-Type': 'application/json', ...adminHeaders() },
    body: JSON.stringify({ direction }),
  });
  if (!res.ok) {
    alert('Failed to move (admin session may have expired)');
    return;
  }
  loadDares();
}

refreshBtn.addEventListener('click', loadDares);

// Restore admin session (if the password stored in this tab is still valid).
const storedPassword = sessionStorage.getItem(ADMIN_PASSWORD_KEY);
if (storedPassword) {
  verifyAdminPassword(storedPassword).then((ok) => setAdminUI(ok));
}

loadDares();
setInterval(loadDares, 15000);
