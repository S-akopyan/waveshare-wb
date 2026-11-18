// Run the actual sibling selection function after erasing C++ scalar types.
const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const source = fs.readFileSync(path.join(__dirname, '../MediaKnob/widget_bsp.cpp'), 'utf8');
const begin = source.indexOf('{', source.indexOf('static int siblingCard('));
let depth = 1, end = begin + 1;
for (; depth; end++) { if (source[end] === '{') depth++; if (source[end] === '}') depth--; }
const body = source.slice(begin + 1, end - 1).replace(/const char \*/g, 'const ').replace(/\bint\s+/g, 'let ')
  .replaceAll('->', '.').replaceAll('WidgetKind::', 'WidgetKind.');
const sibling = new Function('profile', 'current', 'direction', 'strcmp', 'WidgetKind', body);
const cards = [
  {id:'media',parent:'',kind:'media'}, {id:'room',parent:'',kind:'group'},
  {id:'lamp',parent:'room',kind:'light'}, {id:'nested',parent:'room',kind:'group'},
  {id:'other',parent:'elsewhere',kind:'light'}, {id:'heat',parent:'room',kind:'climate'},
  {id:'scene',parent:'room',kind:'scenario'}, {id:'rootLight',parent:'',kind:'light'},
];
const profile = {cards,count:cards.length};
const next = (index, direction) => sibling(profile, index, direction, (a,b) => a === b ? 0 : 1, {Group:'group'});
assert.equal(next(2,1),5, 'skip groups and other parents');
assert.equal(next(5,1),6);
assert.equal(next(6,1),2, 'wrap forward within group');
assert.equal(next(2,-1),6, 'wrap backward within group');
assert.equal(next(5,-1),2);
assert.equal(next(4,1),4, 'only child remains selected');
assert.equal(next(7,1),0, 'media is a valid leaf sibling');
assert.equal(next(0,-1),7);
assert.equal(next(-1,1),-1);
assert.match(source, /if \(widgetMediaActive\(\)\) return false;\s*if \(direction == TouchPolicy::Swipe::Left/, 'media swipes must pass through before sibling navigation');
assert.match(source, /activeCard = siblingCard\(activeCard, direction == TouchPolicy::Swipe::Left \? 1 : -1\)/);
console.log('Widget sibling navigation source tests passed: profile order, skip groups/other parents, both wrap directions, singleton, media sibling, media legacy swipe passthrough.');
