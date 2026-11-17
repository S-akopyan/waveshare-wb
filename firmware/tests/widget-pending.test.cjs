// Execute actual pending-state function bodies after erasing C++ scalar types.
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const source = fs.readFileSync(path.join(__dirname, '../MediaKnob/widget_pending.h'), 'utf8');
function body(name) {
  const begin = source.indexOf('{', source.indexOf(` ${name}(`));
  let depth = 1, end = begin + 1;
  for (; depth; end++) { if (source[end] === '{') depth++; if (source[end] === '}') depth--; }
  return source.slice(begin + 1, end - 1)
    .replace('(uint32_t)(now - pending.at)', '((now - pending.at) >>> 0)')
    .replace(/\bdouble\s+/g, 'let ').replace(/\bfmax\(/g, 'Math.max(').replace(/\bfabs\(/g, 'Math.abs(');
}
const base = new Function('pending', 'confirmed', 'now', body('widgetPendingBase'));
const accept = new Function('pending', 'target', 'now', body('widgetPendingAccept'));
const confirm = new Function('pending', 'value', 'step', body('widgetPendingConfirm'));
let pending = { target: 0, at: 0, active: false }, confirmed = 40;
function step(delta, now, queueAccepted = true) {
  const target = Math.min(100, Math.max(0, base(pending, confirmed, now) + delta));
  if (queueAccepted) accept(pending, target, now);
  return target;
}
assert.equal(step(1, 100), 41);
assert.equal(step(1, 101), 42);
assert.equal(step(1, 102), 43);
assert.equal(confirmed, 40, 'queued intent must not change displayed confirmed state');
confirmed = 41; confirm(pending, confirmed, 1);
assert.equal(pending.active, true, 'intermediate echo must retain latest target');
assert.equal(step(1, 103), 44);
confirmed = 44; confirm(pending, confirmed, 1);
assert.equal(pending.active, false);
assert.equal(step(1, 104, false), 45);
assert.equal(pending.active, false, 'rejected queue submission must not create pending intent');
assert.equal(step(100, 105), 100);
assert.equal(step(100, 106), 100, 'rapid steps clamp at max');
assert.equal(step(-1, 107), 99, 'reversing direction accumulates from clamped target');
function toggle(now) { const target = base(pending, confirmed, now) > 0 ? 0 : 100; accept(pending, target, now); return target; }
assert.equal(toggle(108), 0);
assert.equal(toggle(109), 100, 'rapid toggles use pending intent');
assert.equal(base(pending, confirmed, 3109), confirmed, 'timeout returns to confirmed state');
assert.equal(pending.active, false);
accept(pending, 77, 0xfffffff0);
assert.equal(base(pending, confirmed, 20), 77, 'millis wrap must retain fresh pending intent');
assert.equal(base(pending, confirmed, 4000), confirmed, 'millis wrap timeout');
accept(pending, 55, 5000); pending = { target: 0, at: 0, active: false };
assert.equal(base(pending, confirmed, 5001), confirmed, 'disconnect/reconfiguration clear');
console.log('Widget pending-target source tests passed: rapid steps, intermediate/final echoes, no optimistic state, queue rejection, clamp/reverse, rapid toggle, timeout, millis wrap, reset.');
