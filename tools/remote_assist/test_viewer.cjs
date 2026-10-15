const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');

function element(id = '') {
  const classes = new Set();
  return {
    id, dataset: {}, style: {}, listeners: {}, attributes: {}, checked: false, value: '',
    classList: {
      add: name => classes.add(name),
      toggle: (name, on) => on ? classes.add(name) : classes.delete(name),
      contains: name => classes.has(name),
    },
    addEventListener(name, listener) { this.listeners[name] = listener; },
    setAttribute(name, value) { this.attributes[name] = value; },
  };
}

const elements = new Map();
const get = id => {
  if (!elements.has(id)) elements.set(id, element(id));
  return elements.get(id);
};
const visuals = ['A', 'UP', 'ZL', 'START'].map(name => {
  const item = element(); item.dataset.visual = name; return item;
});
const buttons = Array.from({length: 16}, () => ({pressed: false, value: 0}));
buttons[0] = {pressed: true, value: 1};
buttons[12] = {pressed: true, value: 1};
buttons[6] = {pressed: true, value: 1};
const gamepad = {connected: true, mapping: 'standard', id: 'Test Xbox', buttons, axes: [0.6, -0.8, 0.4, -0.5]};
const requests = [];
const document = {
  visibilityState: 'visible', hasFocus: () => true,
  getElementById: get, addEventListener() {},
  querySelector: selector => get(selector),
  querySelectorAll: selector => selector === '[data-visual]' ? visuals : [],
};
const context = {
  document, window: {addEventListener() {}},
  navigator: {getGamepads: () => [gamepad]},
  localStorage: {getItem: () => null, setItem() {}},
  performance: {now: () => 0}, setInterval() {},
  fetch: path => { requests.push(path); return new Promise(() => {}); },
};
vm.runInNewContext(fs.readFileSync(__dirname + '/viewer.js', 'utf8'), context);

assert.equal(get('pad-state').textContent, 'Preview only');
assert.match(get('controller-indicator').attributes['aria-label'], /local preview only/);
assert.equal(visuals.find(item => item.dataset.visual === 'A').classList.contains('active'), true);
assert.equal(visuals.find(item => item.dataset.visual === 'UP').classList.contains('active'), true);
assert.match(get('circle-pad').style.transform, /translate\(3\.57.*px,-5\.32px\)/);
assert.notEqual(get('c-stick').style.transform, 'translate(0px,0px)');
assert.deepEqual(requests, ['/api/state']);

const selector = get('device-model');
selector.value = 'original';
selector.listeners.change({target: selector});
assert.equal(get('stage-title').textContent, 'Original Nintendo 3DS');
assert.equal(visuals.find(item => item.dataset.visual === 'ZL').classList.contains('active'), false);
assert.equal(get('c-stick').style.transform, 'translate(0px,0px)');
assert.match(get('controller-indicator').attributes['aria-label'], /local preview only/);
assert.deepEqual(requests, ['/api/state']);
console.log('Offline controller preview and model mapping PASS');
