const fs = require('node:fs'), path = require('node:path'), assert = require('node:assert/strict');
const firmware = path.join(__dirname, '../MediaKnob');
const source = fs.readFileSync(path.join(firmware, 'lcd_bsp.c'), 'utf8');
const toolRoot = process.env.WAVESHARE_TOOL_ROOT || path.join(__dirname, '../..');
const lvgl = path.join(toolRoot, '.tools/firmware/vendor/ESP32-S3-Knob-Touch-LCD-1.8-Demo/Arduino/libraries/lvgl/src/core');
const input = fs.readFileSync(path.join(lvgl, 'lv_indev.c'), 'utf8');
const refresh = fs.readFileSync(path.join(lvgl, 'lv_refr.c'), 'utf8');
const display = { hor_res: 360, ver_res: 360, rotated: 0, sw_rotate: 0 };
// Execute the production driver settings, then the actual bundled LVGL input
// transform. A manual reflection in the BSP would now fail as a double flip.
for (const setting of source.matchAll(/disp_drv\.(sw_rotate|rotated)\s*=\s*([^;]+);/g)) {
  display[setting[1]] = new Function('LV_DISP_ROT_180', `return ${setting[2]}`)(2);
}
const pointerBody = body(input, 'indev_pointer_proc');
const transform = new Function('disp', 'data', 'LV_DISP_ROT_180', 'LV_DISP_ROT_270', 'LV_DISP_ROT_90', pointerBody
  .slice(pointerBody.indexOf('if(disp->driver->rotated'), pointerBody.indexOf('/*Simple sanity check*/'))
  .replace(/->/g, '.').replace(/lv_coord_t /g, 'let '));
function body(text, name) {
  const declaration = new RegExp(`\\b${name}\\([^;{}]*\\)\\s*\\{`).exec(text);
  const start = declaration ? text.indexOf('{', declaration.index) : -1;
  assert.ok(start >= 0, `${name} must exist`);
  let depth = 1, end = start + 1;
  for (; depth; end++) { if (text[end] === '{') depth++; if (text[end] === '}') depth--; }
  return text.slice(start + 1, end - 1);
}
const header = path.join(firmware, 'lcd_rotation.h');
const coordinate = fs.existsSync(header) ? new Function('raw', 'extent', body(fs.readFileSync(header, 'utf8'), 'lcdTouchCoordinate')) : undefined;
const callback = new Function('drv', 'data', 'getTouch', 'powerTouchInput', 'lcdTouchCoordinate', body(source, 'example_lvgl_touch_cb')
  .replace(/#ifdef EXAMPLE_Rotate_90[\s\S]*?#else([\s\S]*?)#endif/g, '$1')
  .replace(/uint16_t tp_x,tp_y;/, 'let tp_x,tp_y;')
  .replace(/uint8_t win = getTouch\(&tp_x,&tp_y\);/, 'let [win, tpX, tpY] = getTouch(); tp_x = tpX; tp_y = tpY;')
  .replace(/data->/g, 'data.').replace(/EXAMPLE_LCD_[HV]_RES/g, '360')
  .replace(/LV_INDEV_STATE_RELEASED/g, '0').replace(/LV_INDEV_STATE_PRESSED/g, '1'));
function touch(x, y, pressed = true, allowed = true) {
  const data = { point: { x: 42, y: 73 } };
  callback(null, data, () => [Number(pressed), x, y], actual => { assert.equal(actual, pressed); return allowed; }, coordinate);
  if (data.state === 1) transform({ driver: display }, data, 2, 3, 1);
  return data;
}
for (const [x, y, wantX, wantY] of [
  [0, 0, 359, 359], [359, 0, 0, 359], [0, 359, 359, 0], [359, 359, 0, 0],
  [180, 0, 179, 359], [0, 180, 359, 179], [359, 180, 0, 179], [180, 359, 179, 0],
  [179, 180, 180, 179], [360, 360, 0, 0], [4095, 4095, 0, 0],
]) assert.deepEqual(touch(x, y), { point: { x: wantX, y: wantY }, state: 1 }, `physical (${x},${y})`);
assert.deepEqual([touch(20, 180).point, touch(180, 180).point, touch(340, 180).point],
  [{ x: 339, y: 179 }, { x: 179, y: 179 }, { x: 19, y: 179 }], 'physical left-to-right swipe becomes logical right-to-left');
assert.deepEqual([touch(180, 20).point, touch(180, 340).point],
  [{ x: 179, y: 339 }, { x: 179, y: 19 }], 'vertical swipe follows rotated display');
assert.deepEqual(touch(0, 0, true, false), { point: { x: 42, y: 73 }, state: 0 }, 'wake contact remains consumed');
assert.deepEqual(touch(0, 0, false), { point: { x: 42, y: 73 }, state: 0 }, 'release retains last coordinate');
const rotatePixels = new Function('drv', 'area', 'color_p', body(refresh, 'draw_buf_rotate_180')
  .replace(/lv_area_get_width\(area\)/g, '(area.x2 - area.x1 + 1)')
  .replace(/lv_area_get_height\(area\)/g, '(area.y2 - area.y1 + 1)')
  .replace(/\b(lv_coord_t|uint32_t|lv_color_t)\s+/g, 'let ').replace(/->/g, '.'));
const area = { x1: 10, y1: 20, x2: 11, y2: 21 }, pixels = [1, 2, 3, 4];
if (display.sw_rotate && display.rotated === 2) rotatePixels(display, area, pixels);
assert.deepEqual(area, { x1: 348, y1: 338, x2: 349, y2: 339 }, 'partial dirty rectangle rotates to opposite corner');
assert.deepEqual(pixels, [4, 3, 2, 1], 'partial DMA pixel buffer rotates in place');
console.log('Display rotation passed: corners, edge centers, center, invalid raw bounds, both swipe axes, wake filter and release.');
