const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');

const firmware = path.join(__dirname, '../MediaKnob');
const policy = fs.readFileSync(path.join(firmware, 'touch_policy.h'), 'utf8');
const sketch = fs.readFileSync(path.join(firmware, 'MediaKnob.ino'), 'utf8');

function body(source, name) {
  const declaration = new RegExp(`\\b${name}\\([^;{}]*\\)\\s*\\{`).exec(source);
  assert.ok(declaration, name);
  const start = source.indexOf('{', declaration.index) + 1;
  let depth = 1;
  let end = start;
  while (end < source.length && depth) {
    if (source[end] === '{') depth++;
    if (source[end] === '}') depth--;
    end++;
  }
  assert.equal(depth, 0, name);
  return source.slice(start, end - 1);
}

const Swipe = { None: 'none', Left: 'left', Right: 'right', Up: 'up', Down: 'down' };
const TouchPolicy = {
  Swipe,
  moved: new Function('dx', 'dy', body(policy, 'moved')),
  tap: new Function('hasMoved', 'duration', body(policy, 'tap')),
  swipe: new Function('dx', 'dy', 'magnitude', 'Swipe', body(policy, 'swipe').replaceAll('Swipe::', 'Swipe.')),
};
const classify = (dx, dy) => TouchPolicy.swipe(dx, dy, Math.abs, Swipe);

for (let dx = -359; dx <= 359; dx++) {
  for (let dy = -359; dy <= 359; dy++) {
    const distance = Math.hypot(dx, dy);
    const dominant = Math.max(Math.abs(dx), Math.abs(dy));
    const secondary = Math.min(Math.abs(dx), Math.abs(dy));
    const expected = dominant < 32 || dominant <= secondary * 1.5 ? Swipe.None
      : Math.abs(dx) === dominant ? (dx < 0 ? Swipe.Left : Swipe.Right)
      : (dy < 0 ? Swipe.Up : Swipe.Down);
    assert.equal(classify(dx, dy), expected);
    assert.equal(TouchPolicy.moved(dx, dy), distance >= 8);
  }
}
for (let duration = 0; duration <= 1000; duration++) {
  assert.equal(TouchPolicy.tap(false, duration), duration >= 30 && duration <= 280);
  assert.equal(TouchPolicy.tap(true, duration), false);
}

// Execute the registered callbacks with only LVGL and gesture destinations
// substituted so the same test covers device cards and PC media.
const translate = text => text
  .replaceAll('TouchPolicy::Swipe::', 'TouchPolicy.Swipe.')
  .replaceAll('TouchPolicy::', 'TouchPolicy.')
  .replaceAll('->', '.')
  .replace('lv_point_t point;', 'const point = {};')
  .replace('&point', 'point')
  .replace(/\b(?:auto \*|const int |const auto )/g, 'const ')
  .replace(/\(uint32_t\)\(millis\(\) - touchStarted\)/g, '((millis() - touchStarted) >>> 0)')
  .replace('TouchPolicy.swipe(dx, dy)', 'classify(dx, dy)');

function exercise({ media, accepted = true, events }) {
  const calls = [];
  let contactHandled = false;
  let touchMoved = false;
  let touchOrigin;
  let touchStarted;
  let now = 0;
  let position = 0;
  let menuOpen = false;
  const selectionPending = false;
  const powerHaptic = () => {};
  const millis = () => now;
  const lv_indev_get_act = () => true;
  const lv_indev_get_point = (_, point) => Object.assign(point, { x: position, y: 0 });
  const lv_indev_wait_release = () => {};
  const lv_event_get_code = event => event;
  const LV_EVENT_PRESSED = 'press';
  const LV_EVENT_RELEASED = 'release';
  const LV_EVENT_SHORT_CLICKED = 'short';
  const LV_EVENT_LONG_PRESSED = 'long';
  const dispatchSwipe = direction => calls.push(direction);
  const widgetMediaActive = () => media;
  const widgetHold = () => { if (accepted) calls.push('hold'); return accepted; };
  const widgetTap = () => calls.push('tap');
  const mediaGesture = action => { if (accepted || action === 'tap') calls.push(action); return accepted || action === 'tap'; };
  const widgetMediaCard = () => ({ mediaTap: 'tap', mediaHold: 'hold' });
  const track = eval(`(event) => { ${translate(body(sketch, 'trackTouch'))} }`);
  const center = eval(`(event) => { ${translate(body(sketch, 'onCenter'))} }`);
  for (const [event, time, x = 0] of events) {
    now = time;
    position = x;
    if (event === 'short' || event === 'long' || event === 'long-repeat') center(event);
    else track(event);
  }
  return calls;
}
for (const media of [false, true]) {
  const run = (events, accepted = true) => exercise({ media, accepted, events });
  assert.deepEqual(run([['press', 0], ['pressing', 90, 6], ['short', 120], ['release', 120]]), ['tap']);
  assert.deepEqual(run([['press', 0], ['pressing', 90, 8], ['short', 120], ['release', 120]]), []);
  assert.deepEqual(run([['press', 0], ['short', 281], ['release', 281]]), []);
  assert.deepEqual(run([['press', 0], ['long', 400], ['long-repeat', 500], ['pressing', 525, 60], ['release', 600, 75]]), ['hold']);
  assert.deepEqual(run([['press', 0], ['long', 400], ['pressing', 525, 60], ['release', 600, 75]], false), ['right']);
  assert.deepEqual(run([['press', 0], ['pressing', 100, -36], ['long', 400], ['release', 600, -80]]), ['left']);
  assert.deepEqual(run([['press', 0], ['long', 400], ['release', 600], ['press', 700], ['short', 800], ['release', 800]]), ['hold', 'tap']);
}

console.log('Touch policy passed: 516,961 displacement vectors, tap boundaries, exclusive hold/swipe routing, and clean next contact.');
