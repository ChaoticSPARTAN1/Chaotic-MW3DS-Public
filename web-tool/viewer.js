// Pure input state shared by mouse, touch pointers and both game presets.
class PointerPad {
  constructor() { this.inputs = new Map(); }
  stick(id, side, x, y) {
    const length = Math.max(1, Math.hypot(x, y));
    const input = {side, x: Number((x / length).toFixed(2)), y: Number((y / length).toFixed(2))};
    this.inputs.set(id, input);
    return input;
  }
  button(id, name) {
    const input = {button: name};
    this.inputs.set(id, input);
    return input;
  }
  release(id, expected) {
    if (!expected || this.inputs.get(id) === expected) this.inputs.delete(id);
  }
  clear() { this.inputs.clear(); }
  snapshot() {
    const result = {moveX: 0, moveY: 0, lookX: 0, lookY: 0,
      hasMove: false, hasLook: false, buttons: new Set(), active: this.inputs.size > 0};
    for (const input of this.inputs.values()) {
      if (input.button) result.buttons.add(input.button);
      else {
        result[`${input.side}X`] = input.x;
        result[`${input.side}Y`] = input.y;
        result[input.side === 'move' ? 'hasMove' : 'hasLook'] = true;
      }
    }
    return result;
  }
}

function mergePointerPad(hardware, pointer, limitedOriginal, mapping) {
  const buttons = new Set((hardware.buttons || 'NONE').split(',').filter(name => name !== 'NONE'));
  for (const name of pointer.buttons) buttons.add(name);
  if (limitedOriginal) { buttons.delete('ZL'); buttons.delete('ZR'); }
  let padMask = hardware.padMask || 0;
  for (const [index, name] of Object.entries(mapping))
    if (buttons.has(name)) padMask |= 1 << Number(index);
  if (limitedOriginal) padMask &= ~((1 << 6) | (1 << 7));
  return {...hardware, frames: 30, buttons: [...buttons].join(',') || 'NONE', padMask,
    moveX: pointer.hasMove ? pointer.moveX : hardware.moveX,
    moveY: pointer.hasMove ? pointer.moveY : hardware.moveY,
    lookX: limitedOriginal ? 0 : pointer.hasLook ? pointer.lookX : hardware.lookX,
    lookY: limitedOriginal ? 0 : pointer.hasLook ? pointer.lookY : hardware.lookY,
    lt: limitedOriginal ? 0 : Math.max(hardware.lt || 0, buttons.has('ZL') ? 1 : 0),
    rt: limitedOriginal ? 0 : Math.max(hardware.rt || 0, buttons.has('ZR') ? 1 : 0)};
}

function hasPadInput(payload) {
  return payload.buttons !== 'NONE' || ['moveX', 'moveY', 'lookX', 'lookY', 'lt', 'rt']
    .some(name => Math.abs(payload[name] || 0) > 0);
}

function perfGraphMax(history) {
  return Math.max(33.3, ...history.flatMap(point => [point.frame, point.work])) * 1.12;
}

function bottomTouchPoint(box, clientX, clientY) {
  return {x: Math.max(0, Math.min(319, Math.floor((clientX - box.left) * 320 / box.width))),
    y: Math.max(0, Math.min(239, Math.floor((clientY - box.top) * 240 / box.height)))};
}

class TouchPad {
  constructor() { this.press = null; }
  begin(id, point, now) {
    if (this.press) return null;
    this.press = {id, ...point, now}; return this.press;
  }
  move(id, point) { if (this.press?.id === id) Object.assign(this.press, point); }
  release(expected) { if (this.press === expected) this.press = null; }
  clear() { this.press = null; }
  sample() { return this.press ? {x:this.press.x,y:this.press.y,down:true} : {x:0,y:0,down:false}; }
}

const $ = (id) => document.getElementById(id);
const offlineTheme = {background: '#100e0b', surface: '#2c251c', surface2: '#211b14',
  line: '#8a7148', text: '#dfc99f', muted: '#b9aa8a', accent: '#9b7d4e',
  accent2: '#ead8ae', glow: '#a6894f'};
let presets = [];
let selectedPreset = '';
let previewSelectedTheme = false;
let previewMapId = '';
let perfLastTimestamp = null;
let perfHistory = [];
let perfScale = 33.4;
let perfRequestAt = 0;
let perfChanging = false;
function activePreset() { return presets.find(item => item.id === selectedPreset); }

function renderPreset() {
  cancelChord();
  const preset = activePreset();
  const example = selectedPreset === 'example';
  document.querySelector('.connect-bar').hidden = false;
  $('capture-note').hidden = false;
  $('enable-pad').disabled = example;
  document.querySelector('.enable-line').hidden = false;
  if (example) $('enable-pad').checked = false;
  try {
    const saved = localStorage.getItem(`remote-pilot-preview-rate-${selectedPreset}`) ||
      (selectedPreset === 'morrowind' ? localStorage.getItem('remote-pilot-preview-rate') : null);
    $('preview-rate').value = ['1000', '500', '333', '200', '125', '83', '42'].includes(saved) ? saved :
      selectedPreset === 'halo' ? '500' : '42';
  } catch (_) { $('preview-rate').value = selectedPreset === 'halo' ? '500' : '42'; }
  $('game-label').textContent = 'Remote Pilot';
  $('brand-mark').textContent = preset?.mark || 'R';
  $('game-preset').value = selectedPreset;
  document.body.dataset.preset = selectedPreset;
  const showPresetTheme = Boolean(preset);
  const theme = showPresetTheme ? {...offlineTheme, ...preset.theme} : offlineTheme;
  for (const [name, color] of Object.entries(theme))
    document.documentElement.style.setProperty(`--rp-${name}`, color);
  document.body.dataset.theme = showPresetTheme ? selectedPreset : 'offline';
  if (showPresetTheme && preset.style === 'heritage') document.body.dataset.themeHeritage = 'true';
  else delete document.body.dataset.themeHeritage;
  const capabilities = new Set(preset?.capabilities || []);
  $('intro').textContent = capabilities.has('controller') ?
    'View both screens and test the game from this PC. Controller input is opt in; physical device controls take priority.' :
    'View both screens and test the game from this PC. Manual controls are bounded; physical device controls take priority.';
  if (example) $('intro').textContent = 'Example preset: try the device and controller previews locally. This preset has no device connection.';
  document.querySelector('.top-screen .screen-placeholder').textContent = example ? 'Example top screen' : 'Awaiting screen image';
  document.querySelector('.bottom-screen .screen-placeholder').textContent = example ? 'Example touch screen' : 'Awaiting screen image';
  for (const selector of ['.capture-actions', '.controls', '.pilot', '.activity']) {
    document.querySelector(selector).hidden = false;
  }
  $('sound').hidden = false;
  $('console-form').hidden = false;
  $('perf-section').hidden = false;
  $('catalog-section').hidden = false;
  $('request-report').hidden = false;
  $('request-device-log').hidden = false;
  document.querySelectorAll('[data-button]').forEach(button => {
    button.hidden = false;
  });
  document.querySelectorAll('.motion,.advanced').forEach(element => {
    element.hidden = false;
  });
  for (const field of ['background', 'surface', 'accent', 'text'])
    $(`theme-${field}`).value = preset?.theme?.[field] || offlineTheme[field];
  $('model-detail').textContent = deviceModel === 'original' ?
    (preset?.controllerOriginalFull ? 'Original model: remote controller sticks and triggers use this game preset’s mappings.' :
      'Original model: no second stick or ZL/ZR input.') :
    'New model: right stick controls the second stick; triggers control ZL/ZR.';
  updateFeatureControls();
}

function updateFeatureControls() {
  const preset = activePreset();
  const capabilities = new Set(preset?.capabilities || []);
  const example = selectedPreset === 'example';
  const ready = !example && connected && sessionOn && linkEnabled;
  const set = (element, supported) => {
    element.disabled = !supported || !ready;
    element.title = example ? 'Example is a local preview with no device connection.' :
      !supported ? 'This feature is unavailable for the selected preset.' :
      !ready ? 'Connect the selected game to use this feature.' : '';
  };
  for (const id of ['shot', 'auto']) set($(id), capabilities.has('screenshot'));
  for (const id of ['live', 'preview-rate']) set($(id), capabilities.has('stream'));
  set($('sound'), capabilities.has('audio'));
  set($('enable-pad'), capabilities.has('controller'));
  set($('request-report'), preset?.remoteReport === true);
  set($('request-device-log'), preset?.remoteLog === true);
  $('link-toggle').disabled = example;
  for (const element of document.querySelectorAll('#console-form input,#console-form button'))
    set(element, capabilities.has('console'));
  for (const button of document.querySelectorAll('[data-button]'))
    set(button, buttonInputAllowed(button.dataset.button) || buttonPadAllowed(button.dataset.button));
  for (const element of document.querySelectorAll('.motion button,#motion-form input,#motion-form button'))
    set(element, capabilities.has('input') && preset?.analogInput !== false &&
      (deviceModel !== 'original' || !['lookX', 'lookY'].includes(element.name) &&
       !['turn-left', 'turn-right'].includes(element.dataset.motion)));
  $('controls-note').textContent = example ? 'Offline stub: drag the device and controller previews to try local input.' :
    !capabilities.has('console') ? 'Bounded device input is available when connected. Game console is unavailable for this preset.' :
    'Single, bounded presses and game console commands are available when connected.';
  $('capture-note').textContent = example ? 'Offline stub: capture, streaming, sound and device logs require a connected game preset.' :
    'Full screens and available logs stay in the private receiver folder. Live preview shows its measured delivery rate.';
}

async function loadPresets() {
  const response = await fetch('/api/presets', {cache: 'no-store'});
  if (!response.ok) throw new Error('Preset list unavailable');
  const state = await response.json();
  presets = state.presets || [];
  for (const preset of presets) {
    if (preset.styleSheet && !document.querySelector(`link[data-preset-style="${preset.id}"]`)) {
      const style = document.createElement('link');
      style.rel = 'stylesheet'; style.href = preset.styleSheet;
      style.dataset.presetStyle = preset.id;
      document.head.append(style);
    }
  }
  selectedPreset = state.selected || presets[0]?.id || '';
  $('game-preset').replaceChildren();
  for (const preset of presets) {
    const option = document.createElement('option');
    option.value = preset.id;
    option.textContent = preset.name;
    $('game-preset').append(option);
  }
  renderPreset();
  loadCatalog();
}

async function loadCatalog() {
  const section = $('catalog-section');
  const preset = activePreset();
  section.hidden = false;
  if (!preset?.capabilities?.includes('catalog')) {
    $('catalog-groups').replaceChildren();
    $('catalog-note').textContent = selectedPreset === 'example' ?
      'Offline stub: game maps and 3D previews appear here when supplied by a preset.' :
      'This preset does not provide a map or 3D preview catalog.';
    return;
  }
  try {
    const response = await fetch('/api/catalog', {cache: 'no-store'});
    if (!response.ok) throw new Error('Catalog unavailable');
    const catalog = await response.json();
    if (preset.id !== selectedPreset) return;
    const groups = $('catalog-groups');
    groups.replaceChildren();
    const previewSupported = preset.capabilities.includes('preview');
    const pcMaps = (catalog.multiplayer || []).filter(item => item.sources?.includes('pc'));
    if (!pcMaps.some(item => item.id === previewMapId)) previewMapId = pcMaps.find(item => item.id === 'bloodgulch')?.id || pcMaps[0]?.id || '';
    const addPreviewButton = (row, kind, id, map) => {
      const button = document.createElement('button');
      button.type = 'button'; button.className = 'preview-button secondary';
      button.textContent = '3D preview';
      button.title = 'Open the game’s installed 3D preview at its main menu and capture both screens';
      button.addEventListener('click', () => post('/api/preview', {kind, id, map: map || previewMapId}));
      row.append(button);
    };
    for (const [heading, items] of [['Campaign', catalog.campaign], ['Multiplayer', catalog.multiplayer]]) {
      const group = document.createElement('div'); group.className = 'catalog-group';
      const title = document.createElement('h3'); title.textContent = `${heading} · ${items?.length || 0}`;
      group.append(title);
      for (const item of items || []) {
        const row = document.createElement('div'); row.className = 'catalog-row';
        const name = document.createElement('strong'); name.textContent = item.name;
        const detail = document.createElement('span');
        detail.textContent = `${item.id}${item.sources ? ` · ${item.sources.join(' / ')}` : ''}`;
        row.append(name, detail);
        if (previewSupported && heading === 'Multiplayer' && item.sources?.includes('pc'))
          addPreviewButton(row, 'map', item.id);
        group.append(row);
      }
      groups.append(group);
    }
    const preview = catalog.preview || {};
    if (previewSupported && pcMaps.length) {
      const picker = document.createElement('label'); picker.className = 'preview-map-picker';
      picker.textContent = 'Model source map ';
      const select = document.createElement('select'); select.setAttribute('aria-label', 'Model preview source map');
      for (const map of pcMaps) {
        const option = document.createElement('option'); option.value = map.id; option.textContent = map.name;
        select.append(option);
      }
      select.value = previewMapId;
      select.addEventListener('change', () => { previewMapId = select.value; });
      picker.append(select); groups.append(picker);
      for (const [heading, kind, items] of [['Weapons', 'weapon', preview.weapon3d], ['Vehicles', 'vehicle', preview.vehicle3d]]) {
        const group = document.createElement('div'); group.className = 'catalog-group';
        const title = document.createElement('h3'); title.textContent = `${heading} · ${items?.length || 0}`; group.append(title);
        for (const id of items || []) {
          const row = document.createElement('div'); row.className = 'catalog-row';
          const name = document.createElement('strong'); name.textContent = id.replaceAll('_', ' ');
          row.append(name); addPreviewButton(row, kind, id); group.append(row);
        }
        groups.append(group);
      }
    }
    $('catalog-note').textContent = `Game modes: ${(catalog.gameModes || []).join(', ')}. ` +
      `3D previews use the device’s installed PC map data and require its main menu. Campaign entries are catalog information.`;
    updatePreviewControls();
    section.hidden = false;
  } catch (error) { if (preset?.id === selectedPreset) $('catalog-note').textContent = error.message; }
}
function updatePreviewControls() {
  document.querySelectorAll('.preview-button').forEach(button => {
    button.disabled = !(connected && sessionOn && linkEnabled);
  });
}
let captureVersion = null;
let captureTimeMs = null;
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
let discoveryStatus = '';
let sessionOn = false;
let linkEnabled = true;
let stateBusy = false;
let streamBusy = false;
let padBusy = false;
let pendingPad = null;
let wasDriving = false;
let nextPadSend = 0;
let chordUntil = 0;
const chordButtons = new Set();
let lastPadError = '';
let deviceModel = 'new-xl';
try { if (localStorage.getItem('remote-pilot-device-model') === 'original') deviceModel = 'original'; } catch (_) {}
const neutral = {buttons: 'NONE', frames: 1, moveX: 0, moveY: 0, lookX: 0, lookY: 0,
  padMask: 0, lt: 0, rt: 0};
const buttonMap = {0: 'A', 1: 'B', 2: 'X', 3: 'Y', 4: 'L', 5: 'R', 6: 'ZL', 7: 'ZR',
  8: 'SELECT', 9: 'START', 12: 'UP', 13: 'DOWN', 14: 'LEFT', 15: 'RIGHT'};
const pointerPad = new PointerPad();
const pointerGestures = new Map();
const touchPad = new TouchPad();
let touchBusy = false, pendingTouch = null, wasTouching = false, nextTouchSend = 0;

function chordAllowed(name) {
  return connected && sessionOn && linkEnabled &&
    (buttonInputAllowed(name) || buttonPadAllowed(name));
}

function buttonInputAllowed(name) {
  const preset = activePreset();
  return Boolean(preset?.capabilities.includes('input') &&
    (!preset.inputButtons || preset.inputButtons.includes(name)) &&
    (deviceModel !== 'original' || preset.controllerOriginalFull || !['ZL', 'ZR'].includes(name)));
}

function buttonPadAllowed(name) {
  const preset = activePreset();
  return Boolean(preset?.capabilities.includes('controller') &&
    Object.values(buttonMap).includes(name) &&
    (deviceModel !== 'original' || preset.controllerOriginalFull || !['ZL', 'ZR'].includes(name)));
}

function padMaskFor(names) {
  return Object.entries(buttonMap).reduce((mask, [bit, name]) =>
    names.includes(name) ? mask | (1 << Number(bit)) : mask, 0);
}

async function pressPadButtons(names) {
  chordUntil = performance.now() + 350;
  try {
    await request('/api/gamepad', {padMask: padMaskFor(names), frames: 8});
    feedback(`Pressed ${names.join(' + ')} together.`);
  } catch (error) { feedback(error.message || 'Controller press failed.', true); }
}

function cancelChord() {
  chordButtons.clear();
  document.querySelectorAll('[data-button],[data-visual]').forEach(element =>
    element.classList.remove('chord-selected'));
  const status = $('chord-status');
  if (status) status.textContent = 'Hold Ctrl, click buttons, then release Ctrl to press them together.';
}

function stageChord(name) {
  if (!chordAllowed(name)) { feedback('This button is unavailable for the selected device.', true); return; }
  if (chordButtons.has(name)) chordButtons.delete(name); else chordButtons.add(name);
  document.querySelectorAll('[data-button],[data-visual]').forEach(element => {
    const selected = chordButtons.has(element.dataset.button || element.dataset.visual);
    element.classList.toggle('chord-selected', selected);
  });
  $('chord-status').textContent = chordButtons.size ?
    `Queued together: ${[...chordButtons].join(' + ')}. Release Ctrl to press.` :
    'No buttons queued. Keep Ctrl held and click a button.';
}

function releaseChord() {
  const names = [...chordButtons];
  cancelChord();
  if (!names.length || !names.every(chordAllowed)) return;
  if (names.every(buttonInputAllowed)) {
    chordUntil = performance.now() + 250;
    post('/api/input', {buttons: names.join(','), frames: 2});
  } else pressPadButtons(names);
}

async function pumpTouch() {
  touchBusy = true;
  while (pendingTouch) {
    const sample = pendingTouch; pendingTouch = null;
    try { await request('/api/touch', sample); }
    catch (error) {
      lastPadError = error.message || 'Touch request failed';
      touchPad.clear(); wasTouching = false; pendingTouch = null;
      document.querySelector('[data-touch-controls]').classList.remove('touch-held');
      break;
    }
  }
  touchBusy = false;
}

function queueTouch(sample) { pendingTouch = sample; if (!touchBusy) pumpTouch(); }
function stopTouch() {
  touchPad.clear();
  document.querySelector('[data-touch-controls]').classList.remove('touch-held');
  if (wasTouching) { wasTouching = false; queueTouch({x:0,y:0,down:false}); }
  nextTouchSend = 0;
}
function tickTouch() {
  const screen = document.querySelector('[data-touch-controls]');
  const sample = touchPad.sample();
  screen.classList.toggle('touch-held', sample.down);
  if (sample.down) {
    screen.style.setProperty('--touch-x', `${sample.x * 100 / 320}%`);
    screen.style.setProperty('--touch-y', `${sample.y * 100 / 240}%`);
  }
  const ready = $('enable-pad').checked && controlsFocused() && connected && sessionOn && linkEnabled;
  if (!ready) { if (wasTouching) stopTouch(); return; }
  if (!sample.down) { if (wasTouching) stopTouch(); return; }
  if (performance.now() < nextTouchSend) return;
  wasTouching = true; nextTouchSend = performance.now() + 100;
  queueTouch(sample);
}

function controlsFocused() {
  return document.visibilityState === 'visible' && document.hasFocus();
}

function pointerChanged() {
  nextPadSend = 0;
  tickPad();
}

function clearPointers() {
  stopTouch();
  pointerPad.clear();
  for (const gesture of pointerGestures.values()) gesture.element.classList.remove('dragging');
  pointerGestures.clear();
}

function installPointerControls() {
  const touchScreen = document.querySelector('[data-touch-controls]');
  touchScreen.title = 'Tap or drag the actual bottom touch screen';
  touchScreen.addEventListener('pointerdown', event => {
    if (event.button !== 0) return;
    event.preventDefault();
    const point = bottomTouchPoint(touchScreen.getBoundingClientRect(), event.clientX, event.clientY);
    if (!touchPad.begin(event.pointerId, point, performance.now())) return;
    touchScreen.setPointerCapture(event.pointerId); nextTouchSend = 0; tickTouch();
  });
  touchScreen.addEventListener('pointermove', event => {
    touchPad.move(event.pointerId, bottomTouchPoint(touchScreen.getBoundingClientRect(), event.clientX, event.clientY));
    tickTouch();
  });
  for (const type of ['pointerup', 'pointercancel', 'lostpointercapture'])
    touchScreen.addEventListener(type, event => {
      const press = touchPad.press;
      if (!press || press.id !== event.pointerId) return;
      const release = () => { touchPad.release(press); tickTouch(); };
      const left = type === 'pointerup' || type === 'lostpointercapture' ? 200 - (performance.now() - press.now) : 0;
      if (left > 0) setTimeout(release, left); else release();
    });
  touchScreen.addEventListener('dragstart', event => event.preventDefault());
  touchScreen.addEventListener('contextmenu', event => event.preventDefault());
  // The original device buttons and the controller visualization share one state.
  for (const element of document.querySelectorAll('[data-visual]')) {
    const name = element.dataset.visual;
    element.removeAttribute('aria-hidden');
    element.setAttribute('role', 'button');
    element.tabIndex = 0;
    element.setAttribute('aria-label', `${name} remote button`);
    element.title = `Hold ${name}`;
    const begin = id => {
      const input = pointerPad.button(id, name);
      pointerChanged();
      return {input, started: performance.now()};
    };
    const finish = (id, press) => {
      // Preserve a quick click long enough for one device polling interval.
      setTimeout(() => { pointerPad.release(id, press.input); pointerChanged(); },
        Math.max(0, 120 - (performance.now() - press.started)));
    };
    element.addEventListener('pointerdown', event => {
      if (event.button !== 0) return;
      if (event.ctrlKey) { event.preventDefault(); return; }
      event.preventDefault();
      element.focus({preventScroll: true});
      element.setPointerCapture(event.pointerId);
      pointerGestures.set(event.pointerId, {element, press: begin(event.pointerId)});
    });
    for (const type of ['pointerup', 'pointercancel', 'lostpointercapture']) {
      element.addEventListener(type, event => {
        const gesture = pointerGestures.get(event.pointerId);
        if (!gesture || gesture.element !== element) return;
        pointerGestures.delete(event.pointerId);
        if (type === 'pointercancel') { pointerPad.release(event.pointerId); pointerChanged(); }
        else finish(event.pointerId, gesture.press);
      });
    }
    const keyboard = new Map();
    element.addEventListener('keydown', event => {
      if (![' ', 'Enter'].includes(event.key)) return;
      event.preventDefault();
      if (!event.repeat) {
        const id = `key:${name}:${event.key}`;
        keyboard.set(event.key, {id, press: begin(id)});
      }
    });
    const releaseKeys = () => {
      for (const {id, press} of keyboard.values()) finish(id, press);
      keyboard.clear();
    };
    element.addEventListener('keyup', event => {
      const held = keyboard.get(event.key);
      if (!held) return;
      event.preventDefault();
      keyboard.delete(event.key);
      finish(held.id, held.press);
    });
    element.addEventListener('blur', releaseKeys);
    element.addEventListener('click', event => {
      if (event.ctrlKey) { event.preventDefault(); stageChord(name); }
    });
    element.addEventListener('contextmenu', event => event.preventDefault());
  }
  for (const element of document.querySelectorAll('[data-stick], [data-preview-controls]')) {
    element.title = element.dataset.stick === 'move' ? 'Drag to move' :
      element.dataset.stick === 'look' ? 'Drag to look' : 'Drag left half to move; right half to look';
    element.addEventListener('pointerdown', event => {
      if (event.button !== 0) return;
      event.preventDefault();
      const box = element.getBoundingClientRect();
      const preview = element.hasAttribute('data-preview-controls');
      const side = preview ? (event.clientX < box.left + box.width / 2 ? 'move' : 'look') : element.dataset.stick;
      const gesture = {element, side, x: preview ? event.clientX : box.left + box.width / 2,
        y: preview ? event.clientY : box.top + box.height / 2,
        radius: preview ? Math.max(24, Math.min(box.width, box.height) / 4) : Math.max(12, box.width / 3)};
      element.setPointerCapture(event.pointerId);
      element.classList.add('dragging');
      pointerGestures.set(event.pointerId, gesture);
      pointerPad.stick(event.pointerId, side, (event.clientX - gesture.x) / gesture.radius,
        -(event.clientY - gesture.y) / gesture.radius);
      pointerChanged();
    });
    element.addEventListener('pointermove', event => {
      const gesture = pointerGestures.get(event.pointerId);
      if (!gesture || gesture.element !== element) return;
      pointerPad.stick(event.pointerId, gesture.side, (event.clientX - gesture.x) / gesture.radius,
        -(event.clientY - gesture.y) / gesture.radius);
      pointerChanged();
    });
    for (const type of ['pointerup', 'pointercancel', 'lostpointercapture']) {
      element.addEventListener(type, event => {
        const gesture = pointerGestures.get(event.pointerId);
        if (!gesture || gesture.element !== element) return;
        pointerGestures.delete(event.pointerId);
        pointerPad.release(event.pointerId);
        element.classList.remove('dragging');
        pointerChanged();
      });
    }
    element.addEventListener('dragstart', event => event.preventDefault());
    element.addEventListener('contextmenu', event => event.preventDefault());
  }
}

function feedback(message, error = false) {
  $('feedback').textContent = message;
  $('feedback').classList.toggle('error', error);
}

async function request(path, payload = {}, keepalive = false) {
  const response = await fetch(path, {
    method: 'POST', cache: 'no-store', keepalive,
    headers: {'Content-Type': 'application/json', 'X-Remote-Pilot-Viewer': '1'},
    body: JSON.stringify(payload),
  });
  if (!response.ok) throw new Error((await response.text()).trim() || `Request failed (${response.status})`);
  return response.json();
}

async function post(path, payload = {}) {
  try {
    const result = await request(path, payload);
    feedback(result.capture ? `Capture #${result.capture}: screens and available build logs queued.` : `Queued request #${result.id}.`);
    refresh();
  } catch (error) { feedback(error.message || 'Request failed.', true); }
}

function taskRows(container, tasks, captures) {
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
    for (const capture of captures) {
      const item = capture.items.find(item => item.task === task.id);
      if (!item) continue;
      const label = document.createElement('span'); label.textContent = ` · Capture #${capture.id} `;
      result.append(label);
      if (item.file) {
        const link = document.createElement('a'); link.href = `/captures/${encodeURIComponent(item.file)}`;
        link.textContent = item.kind === 'shot' ? 'Download screens' : 'Download logs'; link.download = item.file;
        result.append(link);
      }
    }
    row.append(id, state, result); container.append(row);
  }
}

function showTasks(tasks, captures = []) {
  $('queue-count').textContent = `${tasks.filter(t => t.state === 'queued' || t.state === 'sent').length} pending`;
  taskRows($('tasks'), tasks, captures);
  taskRows($('dialog-tasks'), tasks, captures);
}

function showImage(path) {
  if (displayedPath === path) return;
  displayedPath = path;
  $('top-image').src = path;
  $('bottom-image').src = path;
  document.querySelectorAll('.screen').forEach(el => el.classList.add('has-image'));
}

function clearImage() {
  displayedPath = '';
  $('top-image').removeAttribute('src');
  $('bottom-image').removeAttribute('src');
  document.querySelectorAll('.screen').forEach(el => el.classList.remove('has-image'));
}

function captureAge() {
  if (!captureTimeMs) return 'saved earlier';
  const minutes = Math.max(0, Math.floor((Date.now() - captureTimeMs) / 60000));
  if (minutes < 1) return 'just now';
  if (minutes < 60) return `${minutes}m ago`;
  const hours = Math.floor(minutes / 60);
  return hours < 24 ? `${hours}h ago` : `${Math.floor(hours / 24)}d ago`;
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
    $('video-status').textContent = `Saved capture · ${captureAge()}${connected ? '' : ' · offline'}`;
  } else if (!streamVersion) {
    clearImage();
    $('video-status').textContent = 'No image';
  }
}

function updateVideoStatus() {
  if (selectedPreset === 'example') { clearImage(); $('video-status').textContent = 'Local example'; return; }
  if (!sessionOn || !connected || !linkEnabled) {
    if (captureVersion) displayCapture();
    else { clearImage(); $('video-status').textContent = selectedPreset === 'halo' ?
      'Halo live preview waits for the armed 3DS link' : 'No current image'; }
    return;
  }
  if (!$('live').checked) {
    if (captureVersion) $('video-status').textContent = `Saved capture · ${captureAge()}`;
    return;
  } else if (!streamVersion) {
    $('video-status').textContent = 'Waiting for preview';
  } else if (Date.now() - streamSeenAt > 4000) {
    if (captureVersion) showImage(`/latest.bmp?v=${captureVersion}`);
    $('video-status').textContent = captureVersion ? `Saved capture · ${captureAge()} · preview delayed` : 'Preview delayed';
  } else {
    const recent = streamTimes.filter(time => Date.now() - time < 5000);
    $('video-status').textContent = recent.length > 1 ? `Live · ${((recent.length - 1) * 1000 / (recent[recent.length - 1] - recent[0])).toFixed(1)} fps` : 'Live preview';
  }
}

function updatePerf(perf) {
  if (!$('perf-toggle').checked) {
    perfLastTimestamp = null;
    perfHistory = [];
    perfScale = 33.4;
    $('perf-summary').textContent = 'Performance capture off';
    return;
  }
  if (!perf) {
    $('perf-summary').textContent = selectedPreset === 'example' ?
      'Offline stub · no device timing samples' : !connected ? 'Waiting for a connected device' :
      'Waiting for device timing · older builds may not provide telemetry';
    perfLastTimestamp = null;
    perfHistory = [];
    drawPerfGraph();
    return;
  }
  const fps = Number.isFinite(perf.fps) ? `${perf.fps.toFixed(1)} fps` : 'FPS pending';
  const work = Number.isFinite(perf.workMs) && perf.workMs >= 0 ? perf.workMs : null;
  const frame = Number.isFinite(perf.frameMs) && perf.frameMs >= 0 ? perf.frameMs : work;
  const map = typeof perf.map === 'string' && perf.map ? perf.map : 'menu';
  $('perf-summary').textContent = `${fps} · ${work === null ? 'work pending' : `${work.toFixed(1)} ms work`} · ${map} · device timing`;
  if (work === null || frame === null) return;
  const stamp = Number.isFinite(perf.timestampMs) ? perf.timestampMs : `${fps}:${work}:${frame}:${map}`;
  if (stamp === perfLastTimestamp) return;
  perfLastTimestamp = stamp;
  perfHistory.push({work, frame});
  perfHistory = perfHistory.slice(-90);
  if (!$('perf-toggle').checked) return;
  drawPerfGraph();
}

function drawPerfGraph() {
  const canvas = $('perf-graph');
  const context = canvas.getContext('2d');
  const width = canvas.width, height = canvas.height;
  context.clearRect(0, 0, width, height);
  const theme = getComputedStyle(document.documentElement);
  context.strokeStyle = theme.getPropertyValue('--rp-muted').trim() || '#5c7894'; context.lineWidth = 1;
  while (perfScale < perfGraphMax(perfHistory)) perfScale *= 2;
  const max = perfScale;
  const guideY = height - 16.67 / max * height;
  context.beginPath(); context.moveTo(0, guideY); context.lineTo(width, guideY); context.stroke();
  for (const [key, color] of [['frame', theme.getPropertyValue('--rp-accent2').trim() || '#8ee6ff'],
    ['work', theme.getPropertyValue('--rp-accent').trim() || '#37a9ff']]) {
    context.strokeStyle = color; context.lineWidth = 2; context.beginPath();
    perfHistory.forEach((point, index) => {
      const x = perfHistory.length < 2 ? 0 : index * width / (perfHistory.length - 1);
      const y = height - Math.min(point[key], max) / max * height;
      if (index) context.lineTo(x, y); else context.moveTo(x, y);
    });
    context.stroke();
  }
  context.fillStyle = theme.getPropertyValue('--rp-muted').trim() || '#b9aa8a';
  context.font = '11px system-ui';
  context.fillText(`${(max / 1.12).toFixed(1)} ms`, 6, 13);
  context.fillText('16.7 ms guide', 6, Math.max(25, guideY - 4));
}

function setConnection(kind, label) {
  const badge = $('connection');
  badge.className = `status ${kind}`;
  badge.innerHTML = '<i aria-hidden="true"></i>';
  badge.append(document.createTextNode(label));
  $('device-network').className = `network-indicator ${kind}`;
  $('device-network').setAttribute('aria-label', label);
}

function updateConnectControl() {
  const active = connected && sessionOn && linkEnabled;
  const game = activePreset()?.name || 'the game';
  const gameHint = selectedPreset === 'halo' ? 'In Halo3DS, press SELECT+X at the main or pause menu for Bug It / PC Link.' :
    selectedPreset === 'morrowind' ? 'In Morrowind, open Options > Bug It / PC Link.' :
    'Check the game\'s PC link screen.';
  const button = $('link-toggle');
  if (selectedPreset === 'example') {
    button.textContent = 'Local preview only';
    button.classList.remove('connected');
    $('connect-title').textContent = 'Example · offline preview';
    $('connect-detail').textContent = 'All shared panels are shown. Device actions are disabled; preview controls work locally.';
    updateFeatureControls();
    return;
  }
  button.textContent = active ? 'Disconnect' : linkEnabled && sessionOn ? 'Retry connection' : 'Connect to device';
  button.classList.toggle('connected', active);
  $('connect-title').textContent = active ? 'Your device is connected' : 'Connect to your device';
  $('connect-detail').textContent = active ? 'The paired device is responding. Screen capture and controls are available.' :
    !sessionOn ? `Remote session is off for ${game}. ${gameHint}` :
    !linkEnabled ? 'Connection paused on this PC. Press Connect to resume.' :
    discoveryStatus === 'scanning' || discoveryStatus === 'retrying' ?
      `Scanning the private network for ${game}. ${gameHint}` :
      `No paired ${game} device is responding yet. Retry connection starts a fresh scan. ${gameHint}`;
  updateFeatureControls();
}

async function refresh() {
  if (stateBusy) return;
  stateBusy = true;
  const started = performance.now();
  try {
    const response = await fetch('/api/state', {cache: 'no-store'});
    if (!response.ok) throw new Error('Viewer status unavailable');
    const state = await response.json();
    const wasConnected = connected;
    connected = Boolean(state.connected);
    discoveryStatus = state.discovery || '';
    if (state.preset && state.preset !== selectedPreset) {
      stopDriving();
      selectedPreset = state.preset;
      perfLastTimestamp = null; perfHistory = [];
      renderPreset();
      loadCatalog();
    }
    if (state.deviceMeta?.deviceModel) {
      const model = state.deviceMeta.deviceModel === 'original' ? 'original' : 'new-xl';
      if (model !== deviceModel) { deviceModel = model; applyModel(); }
    }
    sessionOn = Boolean(state.session);
    linkEnabled = state.linkEnabled !== false;
    setConnection(!linkEnabled ? 'off' : !sessionOn ? 'off' : connected ? 'connected' : 'waiting',
      !linkEnabled ? 'Disconnected by PC' : !sessionOn ?
      (selectedPreset === 'halo' ? 'Arm the Halo link on SD, then reboot the 3DS' : 'Remote session off') :
      connected ? 'Device connected' : selectedPreset === 'halo' ?
      'Waiting for Halo; check 3DS Wi-Fi and SD session=on' : 'Waiting for device');
    if (selectedPreset === 'example') setConnection('off','Example · local preview');
    if (wasConnected !== connected) renderPreset();
    updateConnectControl();
    updatePreviewControls();
    $('latency').textContent = `Viewer ${Math.round(performance.now() - started)} ms`;
    showTasks(state.tasks || [], state.captures || []);
    if (state.captureVersion !== captureVersion) {
      captureVersion = state.captureVersion;
      captureTimeMs = state.captureAtMs;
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
    if (!perfChanging) $('perf-toggle').checked = state.perfEnabled === true;
    $('perf-graph').hidden = !$('perf-toggle').checked;
    updatePerf(state.perf);
    if ($('perf-toggle').checked && selectedPreset === 'morrowind' && connected && sessionOn && linkEnabled &&
      document.visibilityState === 'visible' && performance.now() >= perfRequestAt) {
      perfRequestAt = performance.now() + 1000;
      request('/api/perf', {}).catch(() => {});
    }
    if (state.controllerError && $('enable-pad').checked) {
      lastPadError = state.controllerError;
      $('enable-pad').checked = false;
      stopDriving(false);
    }
    if ((!connected || !sessionOn || !linkEnabled) && selectedPreset !== 'example') stopDriving(false, wasConnected);
  } catch (_) {
    const wasConnected = connected;
    connected = false;
    if (wasConnected) renderPreset();
    setConnection('error', 'Viewer offline');
    updateConnectControl();
    updatePreviewControls();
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
  const fullOriginal = activePreset()?.controllerOriginalFull === true;
  const limitedOriginal = deviceModel === 'original' && !fullOriginal;
  const buttons = Object.entries(buttonMap)
    .filter(([index, name]) => (!limitedOriginal || (name !== 'ZL' && name !== 'ZR')) &&
      (gamepad.buttons[Number(index)]?.pressed || (Number(index) === 6 || Number(index) === 7) && gamepad.buttons[Number(index)]?.value >= .5))
    .map(([, name]) => name);
  const padMask = Array.from(gamepad.buttons).slice(0, 16).reduce((mask, button, index) =>
    mask | ((button?.pressed || ((index === 6 || index === 7) && button?.value >= .5)) ? 1 << index : 0), 0);
  return {buttons: buttons.join(',') || 'NONE', frames: 30,
    moveX: axis(gamepad.axes[0]), moveY: -axis(gamepad.axes[1]),
    lookX: limitedOriginal ? 0 : axis(gamepad.axes[2]),
    lookY: limitedOriginal ? 0 : -axis(gamepad.axes[3]), padMask,
    lt: Math.max(0, Math.min(1, gamepad.buttons[6]?.value || 0)),
    rt: Math.max(0, Math.min(1, gamepad.buttons[7]?.value || 0))};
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
  $('stage-title').textContent = original ? 'Original model' : 'New model';
  $('device').classList.toggle('original', original);
  $('device').classList.toggle('new-xl', !original);
  $('device').setAttribute('aria-label', `Simulated ${original ? 'original' : 'new'} dual screen device`);
  document.querySelector('.pilot').classList.toggle('original', original);
  document.querySelector('.controls').classList.toggle('original', original);
  $('model-detail').textContent = original ? (activePreset()?.controllerOriginalFull ?
    'Original model: remote controller sticks and triggers use this game preset’s mappings.' :
    'Original model: no second stick or ZL/ZR input.') :
    'New model: right stick controls the second stick; triggers control ZL/ZR.';
  for (const name of ['lookX', 'lookY']) {
    const input = document.querySelector(`[name="${name}"]`);
    input.disabled = original;
    if (original) input.value = 0;
  }
  updateFeatureControls();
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
      clearPointers();
      visualize(neutral);
      pendingPad = null;
      break;
    }
  }
  padBusy = false;
}

function stopDriving(clearVisual = true, clearPointer = true) {
  if (clearPointer) clearPointers();
  if (wasDriving) {
    wasDriving = false;
    queuePad(neutral);
  }
  nextPadSend = 0;
  if (clearVisual) visualize(neutral);
}

function tickPad() {
  if (performance.now() < chordUntil) return;
  const gamepad = pad();
  const enabled = $('enable-pad').checked;
  const focused = controlsFocused();
  const ready = enabled && focused && connected && sessionOn && linkEnabled;
  const previewing = focused && Boolean(gamepad);
  const pointer = pointerPad.snapshot();
  const limitedOriginal = deviceModel === 'original' && !activePreset()?.controllerOriginalFull;
  const payload = focused ? mergePointerPad(previewing ? padPayload(gamepad) : neutral,
    pointer, limitedOriginal, buttonMap) : neutral;
  const activeInput = focused && (pointer.active || previewing &&
    (gamepad.buttons.some(button => button && (button.pressed || button.value > .35)) ||
      gamepad.axes.some(value => Math.abs(value) > .18)));
  visualize(payload);
  $('controller-indicator').className = `controller-indicator ${activeInput ? 'active' : previewing ? 'detected' : ''}`;
  $('controller-indicator').setAttribute('aria-label', activeInput ?
    `Controller input active${ready ? '; sent to device' : '; local preview only'}` : previewing ?
    'Controller detected; no input' : 'Mouse controls ready');
  $('pad-state').textContent = ready ? activeInput ? 'Active' : 'Ready' : !focused ? 'Paused' : 'Preview only';
  $('pad-state').classList.toggle('active', ready);
  $('pad-detail').textContent = lastPadError || (!enabled ? 'Drag sticks or hold buttons to preview; enable remote controls to send' :
    !focused ? 'Paused while this tab is out of focus' : !linkEnabled ? 'PC link disconnected' : !sessionOn ? 'Remote session is off' :
    !connected ? 'Waiting for device connection' : gamepad ? `${gamepad.id} + mouse · sending latest state` :
      'Mouse controls ready · drag sticks or hold buttons');
  if (selectedPreset === 'example') $('pad-detail').textContent = 'Local controls preview · no device connection';
  // One owner for this mode label. Focus pauses input; the enabled link mode
  // stays stable while refresh and controller polling run at different rates.
  const mode = enabled && connected && sessionOn && linkEnabled ? 'REMOTE' : 'LOCAL';
  if ($('pilot-light').textContent !== mode) $('pilot-light').textContent = mode;
  if (!ready) { stopDriving(false, false); return; }
  // Idle mouse controls should not take Wi-Fi polling slots from live video.
  if (!hasPadInput(payload)) { stopDriving(false, false); return; }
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

$('shot').addEventListener('click', () => post('/api/capture'));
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
  if (!$('live').checked) {
    $('live').checked = true;
    $('live').dispatchEvent(new Event('change'));
  }
  audioPlayedVersion = audioVersion || 0;
  $('sound').textContent = 'Mute sound';
  $('sound').setAttribute('aria-pressed', 'true');
});
$('preview-rate').addEventListener('change', () => {
  nextStreamRequest = 0;
  try { localStorage.setItem(`remote-pilot-preview-rate-${selectedPreset}`, $('preview-rate').value); } catch (_) {}
});
$('link-toggle').addEventListener('click', async () => {
  const shouldConnect = !(connected && sessionOn && linkEnabled);
  if (!shouldConnect) stopDriving();
  $('link-toggle').disabled = true;
  try {
    if (shouldConnect && linkEnabled && sessionOn) {
      await request('/api/retry', {});
      feedback('Fresh device search requested. Check the selected game\'s PC link status.');
    } else {
      const state = await request('/api/link', {connected: shouldConnect});
      linkEnabled = Boolean(state.linkEnabled);
      feedback(linkEnabled ? 'Connecting to the paired device on your local network.' :
        selectedPreset === 'halo' ? 'PC link disconnected; the 3DS badge switches to LINK shortly. Bug It transfer resumes on reconnect.' :
        'PC link disconnected; reports can still transfer.');
    }
    await refresh();
  } catch (error) { feedback(error.message || 'Could not change the PC link.', true); }
  finally { updateFeatureControls(); }
});
$('live').addEventListener('change', () => {
  if ($('live').checked) { updateVideoStatus(); requestStream(); }
  else displayCapture();
});
$('enable-pad').addEventListener('change', () => { if (!$('enable-pad').checked) stopDriving(); tickPad(); });
$('device-model').addEventListener('change', event => {
  stopDriving();
  deviceModel = event.target.value === 'original' ? 'original' : 'new-xl';
  try { localStorage.setItem('remote-pilot-device-model', deviceModel); } catch (_) {}
  applyModel();
  tickPad();
});
window.addEventListener('blur', () => { cancelChord(); stopDriving(); });
document.addEventListener('visibilitychange', () => { if (document.hidden) { cancelChord(); stopDriving(); } else { tickPad(); requestStream(); } });
window.addEventListener('gamepaddisconnected', () => { stopDriving(); tickPad(); });
window.addEventListener('gamepadconnected', tickPad);
window.addEventListener('pagehide', () => {
  if (wasTouching) request('/api/touch', {x:0,y:0,down:false}, true).catch(() => {});
  if (wasDriving) request('/api/gamepad', neutral, true).catch(() => {});
});
$('console-form').addEventListener('submit', event => {
  event.preventDefault();
  const text = $('console').value.trim();
  if (text) post('/api/console', {text});
});
for (const button of document.querySelectorAll('[data-button]')) {
  button.addEventListener('click', event => {
    if (event.ctrlKey) { event.preventDefault(); stageChord(button.dataset.button); }
    else if (buttonInputAllowed(button.dataset.button))
      post('/api/input', {buttons: button.dataset.button, frames: 1});
    else if (buttonPadAllowed(button.dataset.button))
      pressPadButtons([button.dataset.button]);
  });
}
document.addEventListener('keyup', event => { if (event.key === 'Control') releaseChord(); });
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
$('request-report').addEventListener('click', () => post('/api/report'));
$('request-device-log').addEventListener('click', () => post('/api/log'));
$('perf-toggle').addEventListener('change', async () => {
  const preset = selectedPreset;
  const enabled = $('perf-toggle').checked;
  perfChanging = true;
  $('perf-toggle').disabled = true;
  $('perf-graph').hidden = !enabled;
  perfRequestAt = 0;
  updatePerf(null);
  try { await request('/api/performance', {preset, enabled}); }
  catch (error) { feedback(error.message, true); }
  finally { perfChanging = false; $('perf-toggle').disabled = false; refresh(); }
});
for (const field of ['background', 'surface', 'accent', 'text']) {
  $(`theme-${field}`).addEventListener('change', async () => {
    try {
      const colors = Object.fromEntries(['background', 'surface', 'accent', 'text']
        .map(name => [name, $(`theme-${name}`).value]));
      await request('/api/theme', {id: selectedPreset, colors});
      await loadPresets();
    } catch (error) { feedback(error.message || 'Could not save color.', true); }
  });
}
$('theme-reset').addEventListener('click', async () => {
  try { await request('/api/theme', {id: selectedPreset, colors: {}}); await loadPresets(); }
  catch (error) { feedback(error.message || 'Could not restore colors.', true); }
});
$('game-preset').addEventListener('change', async event => {
  stopDriving();
  try {
    const result = await request('/api/preset', {id: event.target.value});
    selectedPreset = result.selected;
    $('live').checked = false;
    if (audioContext) { await audioContext.close(); audioContext = null; audioNextTime = 0; audioPlayedVersion = 0;
      $('sound').textContent = 'Enable sound'; $('sound').setAttribute('aria-pressed', 'false'); }
    previewSelectedTheme = true;
    captureVersion = streamVersion = null;
    captureTimeMs = null;
    displayedPath = '';
    document.querySelectorAll('.screen').forEach(el => el.classList.remove('has-image'));
    updatePerf(null);
    renderPreset();
    loadCatalog();
    await refresh();
  } catch (error) { feedback(error.message || 'Could not select preset.', true); renderPreset(); }
});
$('log-dialog').addEventListener('click', event => { if (event.target === $('log-dialog')) $('log-dialog').close(); });
setInterval(() => { if ($('auto').checked && connected && sessionOn && linkEnabled) post('/api/capture'); }, 15000);
setInterval(requestStream, 10);
// Sampling status only four times a second made the displayed preview appear
// stuck at 4 fps even when the receiver had newer frames ready.
setInterval(() => { if ($('live').checked && document.visibilityState === 'visible') refresh(); }, 30);
setInterval(() => { if (!$('live').checked || document.visibilityState !== 'visible') refresh(); }, 250);
setInterval(tickPad, 33);
setInterval(tickTouch, 33);
installPointerControls();
applyModel();
loadPresets().then(refresh).catch(error => { feedback(error.message || 'Preset list unavailable.', true); refresh(); });
tickPad();
