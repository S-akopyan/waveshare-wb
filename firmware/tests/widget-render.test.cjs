// Regression guards for the actual LVGL configuration and its unsafe varargs.
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const folder = path.join(__dirname, '../MediaKnob');
const widget = fs.readFileSync(path.join(folder, 'widget_bsp.cpp'), 'utf8');
const config = fs.readFileSync(path.join(__dirname, '../config/lv_conf.h'), 'utf8');
assert.match(config, /#define LV_SPRINTF_USE_FLOAT 0/);
for (const file of fs.readdirSync(folder).filter(f => /\.(cpp|ino)$/.test(f))) {
  const source = fs.readFileSync(path.join(folder, file), 'utf8');
  const calls = source.match(/lv_label_set_text_fmt\([^;]+;/g) ?? [];
  for (const call of calls) assert.doesNotMatch(call, /%[-+ #0-9.*]*[aAeEfFgG]/, `unsupported LVGL float in ${file}`);
}
assert.match(widget, /snprintf\(formatted,sizeof\(formatted\),"%.1f %s",displayedValue\(cardIndex\),card.unit\)/);
assert.match(widget, /renderCardLabels\(card.name,reading\)/);
assert.match(widget, /lv_obj_align\(label,LV_ALIGN_TOP_MID,0,top/);
assert.doesNotMatch(widget, /lv_obj_set_pos\((?:caption|readout|hint|heading),/);
assert.match(widget, /card.sensorScale && card.sensorNumeric/);
assert.match(widget, /const lv_point_t \(&points\)\[Count\]/);
assert.match(widget, /lv_line_set_points\(line, scaledPoints\[slot\], Count\)/);
assert.doesNotMatch(widget, /stroke\(symbol, \w+, \d+\)/, 'glyph array sizes must be derived, never manually supplied');
console.log('Widget render guards passed: no unsupported LVGL float varargs; libc bounded float formatting; vector point counts derived from array type.');
