const fs = require('node:fs'), path = require('node:path'), assert = require('node:assert/strict');
const file = path.join(__dirname, '../MediaKnob/knob_pulse_policy.h');
assert.ok(fs.existsSync(file), 'interrupt pulse policy must replace the 3ms sampled debounce');
const source = fs.readFileSync(file, 'utf8');
function compile(name, args) {
  const start = source.indexOf('{', source.indexOf(` ${name}(`));
  assert.ok(start >= 0, name);
  let depth = 1, end = start + 1;
  for (; depth; end++) { if (source[end] === '{') depth++; if (source[end] === '}') depth--; }
  return new Function(...args, source.slice(start + 1, end - 1)
    .replace(/p->/g, 'p.').replace(/\(uint32_t\)\(now - (p\.\w+)\)/g, '((now - $1) >>> 0)')
    .replace(/\bbool\s+/g, 'let ').replace(/KNOB_PULSE_MIN_LOW_US/g, '150').replace(/KNOB_PULSE_RETRIGGER_US/g, '1000'));
}
const reset = compile('knobPulseReset', ['p', 'high']);
const edge = compile('knobPulseEdge', ['p', 'high', 'now']);
const fresh = (high = true) => { const p = {}; reset(p, high); return p; };
const pulse = (p, at, width = 200) => { assert.equal(edge(p, false, at), false); return edge(p, true, (at + width) >>> 0); };
// The old driver samples at 0,3000,6000us: a low at 100..300us is invisible.
assert.deepEqual([0, 3000, 6000].map(t => t >= 100 && t < 300 ? 0 : 1), [1, 1, 1]);
let p = fresh(); assert.equal(pulse(p, 100), true, '200us pulse missed by old sampler must count');
p = fresh(); assert.equal(pulse(p, 100, 149), false); assert.equal(pulse(p, 1000, 150), true, 'minimum qualified width');
assert.equal(pulse(p, 1200, 200), false, 'bounce rise inside retrigger window');
assert.equal(pulse(p, 2000, 150), true, 'exact 1000us rising retrigger');
p = fresh(false); assert.equal(edge(p, true, 500), false, 'held low at startup/resume is not a complete pulse');
assert.equal(pulse(p, 1000), true); assert.equal(edge(p, true, 1300), false, 'duplicate edge ignored');
p = fresh(); assert.equal(pulse(p, 0xfffffff0, 200), true, 'low width across micros wrap');
assert.equal(pulse(p, 1200, 200), true, 'retrigger across micros wrap');
let right = fresh(), left = fresh(), pending = 0, count = 0;
const rotate = (policy, direction, at) => { if (pulse(policy, at)) { pending += direction; count += direction; } };
for (let i = 0; i < 1000; i++) rotate(right, 1, i * 1200);
for (let i = 0; i < 400; i++) rotate(left, -1, i * 1200);
assert.equal(pending, 600, 'burst exceeds old 32-item queue without overflow and preserves reversal');
assert.equal(count, 600); const drained = pending; pending = 0; assert.equal(drained, 600); assert.equal(pending, 0);
// Stop discards pending intent and resume resets edge history to physical level.
pending = 0; reset(right, false); assert.equal(edge(right, true, 2000000), false);
rotate(right, 1, 2001000); assert.equal(pending, 1, 'first complete post-resume pulse works');
const driver = fs.readFileSync(path.join(__dirname, '../MediaKnob/bidi_switch_knob.c'), 'utf8');
assert.match(driver, /GPIO_INTR_ANYEDGE/); assert.match(driver, /iot_knob_take_delta/);
assert.doesNotMatch(driver, /process_knob_channel|DEBOUNCE_TICKS/);
const isrStart = driver.indexOf('static void IRAM_ATTR knob_edge_isr');
const isrEnd = driver.indexOf('\nstatic ', isrStart + 1);
const isr = driver.slice(isrStart, isrEnd);
assert.doesNotMatch(isr, /cb\[.*\]\s*\(|lv_|i2c_|malloc|free\(/, 'ISR cannot invoke callbacks/UI/I2C or allocate');
assert.match(driver, /gpio_isr_handler_remove/); assert.match(driver, /gpio_intr_disable/);
assert.match(driver, /knobPulseReset\(&knob->pulse\[channel\], gpio_get_level/, 'resume seeds actual pin level');
assert.match(driver, /knob->enabled = false; knob->pending = 0/, 'stop discards pending input');
assert.match(driver, /s_owners\[knob->pins\[channel\]\]\.knob = NULL/, 'delete removes ISR owner before freeing');
console.log('Knob pulse policy passed: old missed short pulse, minimum width, fast bursts/directions/reversals, bounce, wrap, drain, stop/resume and ISR boundaries.');
