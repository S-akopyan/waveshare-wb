const fs = require('node:fs'), path = require('node:path'), assert = require('node:assert/strict');
const source = fs.readFileSync(path.join(__dirname, '../MediaKnob/widget_bsp.cpp'), 'utf8');
const motion = fs.readFileSync(path.join(__dirname, '../MediaKnob/ui_motion.h'), 'utf8');
const offset = /uiMotionOffset\([^)]*\)\s*\{([^}]+)\}/.exec(motion)[1];
const uiMotionOffset = (direction, value) => Math.trunc(new Function('direction', 'progress', offset)(direction, value));
// A moving screen-sized background exposes a square edge on the circular panel.
// Execute the production frame geometry for both axes and every alpha step.
const frame = source.slice(source.indexOf('{', source.indexOf('static void transitionFrame(')) + 1, source.indexOf('  lv_obj_t *labels[]'))
  .replace(/\b(?:int|lv_opa_t)\s+/g, 'let ');
function geometry(value, direction, vertical, crossfade) {
  const positions = {}, opacity = {};
  new Function('value', 'transitionProgress', 'transitionDirection', 'transitionVertical', 'transitionCrossfade', 'overlay', 'content', 'lv_obj_set_pos', 'lv_obj_set_style_bg_opa', 'LV_OPA_COVER', 'uiMotionOffset', frame)
    (value, 255, direction, vertical, crossfade, 'viewport', 'card',
      (name, x, y) => { positions[name] = [Math.trunc(x) || 0, Math.trunc(y) || 0]; },
      (name, alpha) => { opacity[name] = alpha; }, 255, uiMotionOffset);
  return {positions, opacity};
}
for (const direction of [-1, 1]) for (const vertical of [false, true]) for (const crossfade of [false, true]) {
  for (let value = 0; value <= 255; value++) {
    const {positions, opacity} = geometry(value, direction, vertical, crossfade);
    assert.deepEqual(positions.viewport, [0, 0], `stationary viewport axis=${vertical} frame=${value}`);
    assert.equal(positions.card[vertical ? 0 : 1], 0, 'content stays on gesture axis');
    assert.ok(Math.abs(positions.card[vertical ? 1 : 0]) <= 56, 'content never travels a screen width');
    assert.equal(opacity.viewport, crossfade ? value : 255, 'only media boundary fades background');
    if (value === 255) assert.deepEqual(positions.card, [0, 0], 'completion centers both axes');
  }
}
assert.deepEqual(geometry(0, -1, true, true).positions.card, [0, -56], 'Down enters from above');
assert.deepEqual(geometry(0, 1, true, true).positions.card, [0, 56], 'Down closes toward the bottom');
assert.deepEqual(geometry(0, 1, false, false).positions.card, [56, 0], 'Left brings next card from right');
// Run the real render/cancel lifecycle with only the LVGL boundary substituted.
// This catches restarts that mistake a half-closed overlay for a visible card.
const vm = require('node:vm');
const lifecycle = source.slice(source.indexOf('static bool transitionActive'), source.indexOf('static void navigateStart()'))
  .replace(/static bool ([^;]+);/, 'var $1;')
  .replace(/static uint32_t transitionCount;/, 'var transitionCount = 0;')
  .replace(/static int /g, 'var ')
  .replace(/static void (\w+)\([^)]*\)/g, (_, name) => name === 'render' ? 'function render(animate = false, direction = 1, vertical = false)' : name === 'transitionFrame' ? 'function transitionFrame(target, value)' : `function ${name}()`)
  .replace(/lv_obj_t \*labels\[\] = \{([^}]+)\}/g, 'const labels = [$1]')
  .replace(/for \(auto \*item : labels\)/g, 'for (const item of labels)')
  .replace(/\b(?:int|bool|uint32_t)\s+/g, 'let ')
  .replace(/lv_anim_t animation;/g, 'let animation = {};')
  .replace(/&(animation)/g, '$1');
const viewport = {hidden: true}, card = {}, context = {
  overlay: viewport, content: card, symbol: {}, leafArc: {}, heading: {}, caption: {}, readout: {}, hint: {}, uiMotionOffset,
  launcherOpen: false, media: true, sleeping: false, ota: false, LV_OPA_COVER: 255, LV_OPA_20: 51,
  LV_PART_MAIN: 0, LV_PART_INDICATOR: 1, LV_OBJ_FLAG_HIDDEN: 1,
  lv_obj_set_pos: (obj, x, y) => { obj.position = [Math.trunc(x) || 0, Math.trunc(y) || 0]; },
  lv_obj_set_style_bg_opa: (obj, alpha) => { obj.alpha = alpha; },
  lv_obj_set_style_text_opa: () => {}, lv_obj_set_style_border_opa: () => {}, lv_obj_set_style_arc_opa: () => {},
  lv_obj_get_child_cnt: () => 0,
  lv_obj_has_flag: obj => obj.hidden, lv_obj_clear_flag: obj => { obj.hidden = false; }, lv_obj_add_flag: obj => { obj.hidden = true; },
  lv_anim_del: () => { context.animation = null; }, lv_anim_init: () => {}, lv_anim_set_var: () => {},
  lv_anim_set_exec_cb: (a, callback) => { a.exec = callback; }, lv_anim_set_ready_cb: (a, callback) => { a.ready = callback; },
  lv_anim_set_values: (a, from, to) => { a.from = from; a.to = to; },
  lv_anim_set_time: () => {}, lv_anim_set_path_cb: () => {}, lv_anim_path_ease_in_out: () => {},
  uiMotionConfigure: () => {},
  lv_anim_start: a => { context.animation = a; a.exec(viewport, a.from); },
  powerDisplaySleeping: () => context.sleeping, networkOtaActive: () => context.ota,
  widgetMediaActive: () => context.media,
  renderContent: () => { viewport.hidden = !(context.launcherOpen || !context.media); },
};
vm.createContext(context); vm.runInContext(lifecycle, context);
for (let repeat = 0; repeat < 20; repeat++) {
  context.launcherOpen = true; context.render(true, -1, true);
  context.transitionFrame(viewport, 110);
  context.launcherOpen = false; context.render(true, 1, true);
  assert.equal(context.transitionCrossfade, true, 'interrupted opening still closes across media');
  context.transitionFrame(viewport, 90);
  assert.ok(card.position[1] > 0, 'closing follows Down gesture');
  context.launcherOpen = true; context.render(true, -1, true);
  assert.equal(context.transitionCrossfade, true, 'interrupted close still opens across media');
  context.render();
  assert.equal(viewport.alpha, 0, 'MQTT redraw preserves current transition alpha');
  context.finishTransition();
  assert.deepEqual(card.position, [0, 0]); assert.deepEqual(viewport.position, [0, 0]);
  assert.equal(viewport.alpha, 255); assert.equal(viewport.hidden, false);
  context.launcherOpen = false; context.render(true, 1, true); context.finishTransition();
  assert.equal(viewport.hidden, true); assert.equal(context.animation, null);
}
for (const guard of ['sleeping', 'ota']) {
  context[guard] = true; context.launcherOpen = true; context.render(true, -1, true);
  assert.equal(context.animation, null); assert.equal(context.transitionActive, false);
  assert.equal(viewport.alpha, 255); assert.deepEqual(card.position, [0, 0]);
  context[guard] = false;
}
assert.match(source, /openLauncher\(\); render\(true, -1, true\)/, 'Down selects vertical entry');
assert.match(source, /Swipe::Down \|\| direction == TouchPolicy::Swipe::Up\)\s*\{ back\(\); render\(true, direction == TouchPolicy::Swipe::Up \? -1 : widgetMediaActive\(\) \? 1 : -1, true\)/, 'launcher supports both vertical return gestures');
assert.match(source, /render\(true, widgetMediaActive\(\) \? 1 : -1, true\); result = "opened"/, 'remote navigation exposes vertical motion diagnostics');
assert.match(source, /render\(true, selected < 0 \? -1 : 1, true\)/, 'tap drilldown and Back use vertical motion');
assert.match(source, /lv_obj_set_style_bg_opa\(symbol, value, 0\)/, 'round icon fades with glyph');
assert.match(source, /lv_obj_set_style_border_opa\(symbol, LV_OPA_20 \* value \/ 255, 0\)/);
assert.match(source, /lv_obj_set_style_arc_opa\(leafArc, value, LV_PART_MAIN\)/);
assert.match(source, /lv_obj_set_style_arc_opa\(leafArc, value, LV_PART_INDICATOR\)/);
assert.doesNotMatch(source, /lv_obj_set_style_opa\((?:overlay|content|symbol)/, 'whole-object opacity allocates a compositing layer');
assert.match(motion, /lv_anim_set_time\(animation, 280\)/);
assert.match(motion, /lv_anim_set_path_cb\(animation, lv_anim_path_ease_in_out\)/);
assert.match(source, /lv_obj_clear_flag\(overlay, [^;]*LV_OBJ_FLAG_OVERFLOW_VISIBLE/);
assert.match(source, /if \(animate && transitionActive\) finishTransition\(\);\s*bool wasVisible/, 'rapid gestures finish old target before deriving next visibility');
assert.match(source, /lv_anim_del\(overlay, transitionFrame\); transitionActive = false;\s*transitionFrame\(overlay, 255\)/);
assert.match(source, /if \(changed\) \{ honeycombStatesChanged\(\); render\(\); \}/);
assert.match(source, /transitionActive && \(powerDisplaySleeping\(\) \|\| networkOtaActive\(\)\)/);
assert.match(source, /static void applyProfile[^]*?lv_anim_del\(overlay, transitionFrame\); transitionActive = false;/);
const config = fs.readFileSync(path.join(__dirname, '../config/lv_conf.h'), 'utf8');
assert.match(config, /#define LV_DISP_DEF_REFR_PERIOD 16\b/);
console.log('Widget transition tests passed: stationary viewport, both gesture axes at all 256 steps, bounded content motion, media crossfade, primitive alpha, rapid-gesture and sleep/OTA/profile cleanup.');
