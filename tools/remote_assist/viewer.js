const $ = (id) => document.getElementById(id);
let captureVersion = null;
let streamVersion = null;
let audioVersion = null;
let audioPlayedVersion = 0;
let audioContext = null;
let audioNextTime = 0;
let audioBusy = false;
let streamSeenAt = 0;
let streamTimes = [];
let nextStreamRequest = 0;
let displayedPath = '';
let connected = false;
let sessionOn = false;
let linkEnabled = true;
let stateBusy = false;
let streamBusy = false;
let padBusy = false;
let pendingPad = null;
let wasDriving = false;
let nextPadSend = 0;
let lastPadError = '';
let deviceModel = 'new-xl';
try { if (localStorage.getItem('mw3ds-device-model') === 'original') deviceModel = 'original'; } catch (_) {}
try {
  const rate = localStorage.getItem('mw3ds-preview-rate');
  if (['1000', '500', '333', '200', '125', '83', '42'].includes(rate)) $('preview-rate').value = rate;
} catch (_) {}
const neutral = {buttons: 'NONE', frames: 1, moveX: 0, moveY: 0, lookX: 0, lookY: 0};
const buttonMap = {0: 'A', 1: 'B', 2: 'X', 3: 'Y', 4: 'L', 5: 'R', 6: 'ZL', 7: 'ZR',
  8: 'SELECT', 9: 'START', 12: 'UP', 13: 'DOWN', 14: 'LEFT', 15: 'RIGHT'};

function feedback(message, error = false) {
  $('feedback').textContent = message;
  $('feedback').classList.toggle('error', error);
}

async function request(path, payload = {}, keepalive = false) {
  const response = await fetch(path, {
    method: 'POST', cache: 'no-store', keepalive,
    headers: {'Content-Type': 'application/json', 'X-MW3DS-Viewer': '1'},
    body: JSON.stringify(payload),
  });
  if (!response.ok) throw new Error((await response.text()).trim() || `Request failed (${response.status})`);
  return response.json();
}

async function post(path, payload = {}) {
  try {
    const result = await request(path, payload);
    feedback(`Queued request #${result.id}.`);
    refresh();
  } catch (error) { feedback(error.message || 'Request failed.', true); }
}

function taskRows(container, tasks) {
  container.replaceChildren();
  if (!tasks.length) {
    const row = document.createElement('div');
    row.className = 'task empty'; row.textContent = 'No requests yet.';
    container.append(row); return;
  }
  for (const task of tasks) {
    const row = document.createElement('div'); row.className = 'task';
    const id = document.createElement('strong'); id.textContent = `#${task.id} ${task.kind}`;
    const state = document.createElement('span'); state.className = 'state'; state.textContent = task.state;
    const result = document.createElement('span'); result.className = 'result';
    result.textContent = task.result || task.payload || 'Awaiting result';
    row.append(id, state, result); container.append(row);
  }
}

function showTasks(tasks) {
  $('queue-count').textContent = `${tasks.filter(t => t.state === 'queued' || t.state === 'sent').length} pending`;
  taskRows($('tasks'), tasks);
  taskRows($('dialog-tasks'), tasks);
}

function showImage(path) {
  if (displayedPath === path) return;
  displayedPath = path;
  $('top-image').src = path;
  $('bottom-image').src = path;
  document.querySelectorAll('.screen').forEach(el => el.classList.add('has-image'));
}

async function playPendingAudio() {
  if (!audioContext || audioBusy || !audioVersion || audioVersion <= audioPlayedVersion) return;
  audioBusy = true;
  try {
    const response = await fetch(`/live-audio.pcm?since=${audioPlayedVersion}`, {cache: 'no-store'});
    if (!response.ok) return;
    const bytes = await response.arrayBuffer();
    if (bytes.byteLength < 4 || bytes.byteLength % 2) return;
    const pcm = new DataView(bytes);
    const deliveredVersion = pcm.getUint32(0, true);
    if (deliveredVersion < audioPlayedVersion) {
      audioPlayedVersion = deliveredVersion;
      audioNextTime = 0;
      return;
    }
    audioPlayedVersion = deliveredVersion;
    const samples = (bytes.byteLength - 4) / 2;
    if (!samples) return;
    const buffer = audioContext.createBuffer(1, samples, 16364);
    const channel = buffer.getChannelData(0);
    for (let i = 0; i < samples; i++) channel[i] = pcm.getInt16(4 + i * 2, true) / 32768;
    const source = audioContext.createBufferSource();
    source.buffer = buffer;
    source.connect(audioContext.destination);
    const now = audioContext.currentTime;
    if (audioNextTime < now || audioNextTime > now + .5) audioNextTime = now + .06;
    source.start(audioNextTime);
    audioNextTime += buffer.duration;
  } catch (_) { /* The next preview can resume after a transient Wi-Fi gap. */ }
  finally {
    audioBusy = false;
    if (audioContext && audioVersion > audioPlayedVersion) setTimeout(playPendingAudio, 0);
  }
}

function displayCapture() {
  if (captureVersion) {
    showImage(`/latest.bmp?v=${captureVersion}`);
    $('video-status').textContent = 'Full capture';
  } else if (!streamVersion) {
    $('video-status').textContent = 'No image';
  }
}

function updateVideoStatus() {
  if (!$('live').checked) return;
  if (!sessionOn || !connected || !linkEnabled) {
    $('video-status').textContent = 'Preview paused';
  } else if (!streamVersion) {
    $('video-status').textContent = 'Waiting for preview';
  } else if (Date.now() - streamSeenAt > 4000) {
    if (captureVersion) showImage(`/latest.bmp?v=${captureVersion}`);
    $('video-status').textContent = captureVersion ? 'Full capture · preview delayed' : 'Preview delayed';
  } else {
    const recent = streamTimes.filter(time => Date.now() - time < 5000);
    $('video-status').textContent = recent.length > 1 ? `Live · ${((recent.length - 1) * 1000 / (recent[recent.length - 1] - recent[0])).toFixed(1)} fps` : 'Live preview';
  }
}

function setConnection(kind, label) {
  const badge = $('connection');
  badge.className = `status ${kind}`;
  badge.innerHTML = '<i aria-hidden="true"></i>';
  badge.append(document.createTextNode(label));
  $('device-network').className = `network-indicator ${kind}`;
  $('device-network').setAttribute('aria-label', label);
  $('pilot-light').textContent = kind === 'connected' && $('enable-pad').checked ? 'REMOTE' : 'LOCAL';
}

function updateConnectControl() {
  const active = connected && sessionOn && linkEnabled;
  const button = $('link-toggle');
  button.textContent = active ? 'Disconnect' : 'Connect to 3DS';
  button.classList.toggle('connected', active);
  $('connect-title').textContent = active ? 'Your 3DS is connected' : 'Connect to your 3DS';
  $('connect-detail').textContent = active ? 'The paired console is responding. Screen capture and controls are available.' :
    !sessionOn ? 'Remote session is off. Enable it in the paired 3DS configuration.' :
    !linkEnabled ? 'Connection paused on this PC. Press Connect to resume.' :
    'Looking for the paired 3DS. If its PC LINK screen says OFFLINE, tap Connect to PC there.';
}

async function refresh() {
  if (stateBusy) return;
  stateBusy = true;
  const started = performance.now();
  try {
    const response = await fetch('/api/state', {cache: 'no-store'});
    if (!response.ok) throw new Error('Viewer status unavailable');
    const state = await response.json();
    connected = Boolean(state.connected);
    sessionOn = Boolean(state.session);
    linkEnabled = state.linkEnabled !== false;
    setConnection(!linkEnabled ? 'off' : !sessionOn ? 'off' : connected ? 'connected' : 'waiting',
      !linkEnabled ? 'Disconnected by PC' : !sessionOn ? 'Remote session off' : connected ? '3DS connected' : 'Waiting for 3DS');
    updateConnectControl();
    $('latency').textContent = `Viewer ${Math.round(performance.now() - started)} ms`;
    showTasks(state.tasks || []);
    if (state.captureVersion !== captureVersion) {
      captureVersion = state.captureVersion;
      if (!$('live').checked || !streamVersion || Date.now() - streamSeenAt > 4000) displayCapture();
    }
    if (state.streamVersion !== streamVersion) {
      streamVersion = state.streamVersion;
      if (streamVersion) {
        streamSeenAt = Date.now();
        streamTimes.push(streamSeenAt);
        streamTimes = streamTimes.filter(time => streamSeenAt - time < 5000);
        if ($('live').checked) showImage(`/live.bmp?v=${streamVersion}`);
      }
    }
    if (state.audioVersion !== audioVersion) {
      audioVersion = state.audioVersion;
      if (audioVersion < audioPlayedVersion) audioPlayedVersion = audioVersion;
      playPendingAudio();
    }
    updateVideoStatus();
    if (!connected || !sessionOn || !linkEnabled) stopDriving(false);
  } catch (_) {
    connected = false;
    setConnection('error', 'Viewer offline');
    updateConnectControl();
    $('latency').textContent = 'Link —';
    updateVideoStatus();
    stopDriving(false);
  } finally { stateBusy = false; }
}

function pad() {
  if (!navigator.getGamepads) return null;
  return Array.from(navigator.getGamepads()).find(gamepad => gamepad && gamepad.connected && gamepad.mapping === 'standard') || null;
}

function axis(value) {
  const deadzone = 0.18;
  const v = Math.max(-1, Math.min(1, Number(value) || 0));
  if (Math.abs(v) <= deadzone) return 0;
  return Number((Math.sign(v) * (Math.abs(v) - deadzone) / (1 - deadzone)).toFixed(2));
}

function padPayload(gamepad) {
  const buttons = Object.entries(buttonMap)
    .filter(([index, name]) => (deviceModel !== 'original' || (name !== 'ZL' && name !== 'ZR')) &&
      (gamepad.buttons[Number(index)]?.pressed || (Number(index) === 6 || Number(index) === 7) && gamepad.buttons[Number(index)]?.value > .35))
    .map(([, name]) => name);
  return {buttons: buttons.join(',') || 'NONE', frames: 30,
    moveX: axis(gamepad.axes[0]), moveY: -axis(gamepad.axes[1]),
    lookX: deviceModel === 'original' ? 0 : axis(gamepad.axes[2]),
    lookY: deviceModel === 'original' ? 0 : -axis(gamepad.axes[3])};
}

function visualize(payload) {
  const pressed = new Set(payload.buttons.split(','));
  document.querySelectorAll('[data-visual]').forEach(el => el.classList.toggle('active', pressed.has(el.dataset.visual)));
  $('left-stick').style.transform = `translate(${payload.moveX * 13}px,${-payload.moveY * 13}px)`;
  $('right-stick').style.transform = `translate(${payload.lookX * 13}px,${-payload.lookY * 13}px)`;
  $('circle-pad').style.transform = `translate(${payload.moveX * 7}px,${-payload.moveY * 7}px)`;
  $('c-stick').style.transform = `translate(${payload.lookX * 5}px,${-payload.lookY * 5}px)`;
}

function applyModel() {
  const original = deviceModel === 'original';
  $('device-model').value = deviceModel;
  $('stage-title').textContent = original ? 'Original Nintendo 3DS' : 'New Nintendo 3DS XL';
  $('device').classList.toggle('original', original);
  $('device').classList.toggle('new-xl', !original);
  $('device').setAttribute('aria-label', `Simulated ${original ? 'Original Nintendo 3DS' : 'New Nintendo 3DS XL'} with top and bottom screens`);
  document.querySelector('.pilot').classList.toggle('original', original);
  document.querySelector('.controls').classList.toggle('original', original);
  $('model-detail').textContent = original ? 'Original 3DS: no C-stick or ZL/ZR input.' :
    'New 3DS XL: right stick controls the C-stick; triggers control ZL/ZR.';
	for (const name of ['lookX', 'lookY']) {
    const input = document.querySelector(`[name="${name}"]`);
    input.disabled = original;
    if (original) input.value = 0;
  }
}

function queuePad(payload) {
  pendingPad = payload;
  if (!padBusy) pumpPad();
}

async function pumpPad() {
  padBusy = true;
  while (pendingPad) {
    const payload = pendingPad;
    pendingPad = null;
    try {
      await request('/api/gamepad', payload);
      lastPadError = '';
    } catch (error) {
      lastPadError = error.message || 'Controller request failed';
      $('enable-pad').checked = false;
      wasDriving = false;
      pendingPad = null;
      break;
    }
  }
  padBusy = false;
}

function stopDriving(clearVisual = true) {
  if (wasDriving) {
    wasDriving = false;
    queuePad(neutral);
  }
  nextPadSend = 0;
  if (clearVisual) visualize(neutral);
}

function tickPad() {
  const gamepad = pad();
  const enabled = $('enable-pad').checked;
  const focused = document.visibilityState === 'visible' && document.hasFocus();
  const ready = enabled && focused && connected && sessionOn && linkEnabled && Boolean(gamepad);
  const previewing = focused && Boolean(gamepad);
  const payload = previewing ? padPayload(gamepad) : neutral;
  const activeInput = previewing && (gamepad.buttons.some(button => button && (button.pressed || button.value > .35)) ||
    gamepad.axes.some(value => Math.abs(value) > .18));
  visualize(payload);
  $('controller-indicator').className = `controller-indicator ${activeInput ? 'active' : previewing ? 'detected' : ''}`;
  $('controller-indicator').setAttribute('aria-label', activeInput ?
    `Xbox input active${ready ? '; sent to 3DS' : '; local preview only'}` : previewing ?
    'Xbox controller detected; no input' : 'Xbox controller not detected');
  $('pad-state').textContent = !gamepad ? 'Not detected' : ready ? 'Active' : previewing ? 'Preview only' : 'Paused';
  $('pad-state').classList.toggle('active', ready);
  $('pad-detail').textContent = lastPadError || (!gamepad ? 'Press a controller button to pair with Chrome' : !enabled ? 'Local preview; enable to send controls' :
    !focused ? 'Paused while this tab is out of focus' : !linkEnabled ? 'PC link disconnected' : !sessionOn ? 'Remote session is off' :
    !connected ? 'Waiting for 3DS connection' : `${gamepad.id} · sending latest state`);
  $('pilot-light').textContent = ready ? 'REMOTE' : 'LOCAL';
  if (!ready) { stopDriving(false); return; }
  wasDriving = true;
  const now = performance.now();
  if (now >= nextPadSend) {
    queuePad(payload);
    nextPadSend = now + 100;
  }
}

async function requestStream() {
  if (streamBusy || !$('live').checked || !connected || !sessionOn || !linkEnabled || document.visibilityState !== 'visible') return;
  const now = performance.now();
  if (now < nextStreamRequest) return;
  nextStreamRequest = now + Number($('preview-rate').value);
  streamBusy = true;
  try { await request('/api/stream'); }
  catch (error) {
    // Brief Wi-Fi gaps should not turn off a preview the user chose to leave on.
    // Refresh updates the connection badge; retry at a slower rate until it returns.
    nextStreamRequest = performance.now() + 1000;
    $('video-status').textContent = 'Preview reconnecting';
    refresh();
  }
  finally { streamBusy = false; }
}

$('shot').addEventListener('click', () => post('/api/shot'));
$('sound').addEventListener('click', async () => {
  if (audioContext) {
    await audioContext.close();
    audioContext = null;
    audioNextTime = 0;
    audioPlayedVersion = 0;
    $('sound').textContent = 'Enable sound';
    $('sound').setAttribute('aria-pressed', 'false');
    return;
  }
  const Context = window.AudioContext || window.webkitAudioContext;
  if (!Context) { feedback('This browser cannot play live audio.', true); return; }
  audioContext = new Context();
  await audioContext.resume();
  audioPlayedVersion = audioVersion || 0;
  $('sound').textContent = 'Mute sound';
  $('sound').setAttribute('aria-pressed', 'true');
});
$('preview-rate').addEventListener('change', () => {
  nextStreamRequest = 0;
  try { localStorage.setItem('mw3ds-preview-rate', $('preview-rate').value); } catch (_) {}
});
$('link-toggle').addEventListener('click', async () => {
  const shouldConnect = !(connected && sessionOn && linkEnabled);
  if (!shouldConnect) stopDriving();
  $('link-toggle').disabled = true;
  try {
    const state = await request('/api/link', {connected: shouldConnect});
    linkEnabled = Boolean(state.linkEnabled);
    feedback(linkEnabled ? 'Connecting to the paired 3DS on your local network.' : 'PC link disconnected; reports can still transfer.');
    await refresh();
  } catch (error) { feedback(error.message || 'Could not change the PC link.', true); }
  finally { $('link-toggle').disabled = false; }
});
$('live').addEventListener('change', () => {
  if ($('live').checked) { updateVideoStatus(); requestStream(); }
  else displayCapture();
});
$('enable-pad').addEventListener('change', tickPad);
$('device-model').addEventListener('change', event => {
  stopDriving();
  deviceModel = event.target.value === 'original' ? 'original' : 'new-xl';
  try { localStorage.setItem('mw3ds-device-model', deviceModel); } catch (_) {}
  applyModel();
  tickPad();
});
window.addEventListener('blur', stopDriving);
document.addEventListener('visibilitychange', () => { if (document.hidden) stopDriving(); else { tickPad(); requestStream(); } });
window.addEventListener('gamepaddisconnected', () => { stopDriving(); tickPad(); });
window.addEventListener('gamepadconnected', tickPad);
window.addEventListener('pagehide', () => {
  if (wasDriving) request('/api/gamepad', neutral, true).catch(() => {});
});
$('console-form').addEventListener('submit', event => {
  event.preventDefault();
  const text = $('console').value.trim();
  if (text) post('/api/console', {text});
});
for (const button of document.querySelectorAll('[data-button]')) {
  button.addEventListener('click', () => post('/api/input', {buttons: button.dataset.button, frames: 1}));
}
const moves = {forward: {moveY: 1}, back: {moveY: -1}, 'turn-left': {lookX: -1}, 'turn-right': {lookX: 1}};
for (const button of document.querySelectorAll('[data-motion]')) {
  button.addEventListener('click', () => post('/api/input', {buttons: 'NONE', frames: 15, ...moves[button.dataset.motion]}));
}
$('motion-form').addEventListener('submit', event => {
  event.preventDefault();
  const data = new FormData(event.currentTarget);
  post('/api/input', {buttons: 'NONE', frames: Number(data.get('frames')),
    moveX: Number(data.get('moveX')), moveY: Number(data.get('moveY')),
    lookX: Number(data.get('lookX')), lookY: Number(data.get('lookY'))});
});
$('open-log').addEventListener('click', () => $('log-dialog').showModal());
$('close-log').addEventListener('click', () => $('log-dialog').close());
$('log-dialog').addEventListener('click', event => { if (event.target === $('log-dialog')) $('log-dialog').close(); });
setInterval(() => { if ($('auto').checked && connected && sessionOn && linkEnabled) post('/api/shot'); }, 15000);
setInterval(requestStream, 10);
// Sampling status only four times a second made the displayed preview appear
// stuck at 4 fps even when the receiver had newer frames ready.
setInterval(() => { if ($('live').checked && document.visibilityState === 'visible') refresh(); }, 30);
setInterval(() => { if (!$('live').checked || document.visibilityState !== 'visible') refresh(); }, 250);
setInterval(tickPad, 33);
applyModel();
refresh();
tickPad();
