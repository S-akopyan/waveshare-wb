// Exercise the actual header algorithms in Node after erasing C++ scalar types.
// Device boot additionally executes the native C++ selfTest() after compilation.
const fs = require('node:fs');
const assert = require('node:assert/strict');
const crypto = require('node:crypto');
const source = fs.readFileSync(require('node:path').join(__dirname, '../MediaKnob/widget_codec.h'), 'utf8');
function body(name) {
  const begin = source.indexOf('{', source.indexOf(` ${name}(`));
  let depth = 1, end = begin + 1;
  for (; depth; end++) { if (source[end] === '{') depth++; if (source[end] === '}') depth--; }
  return source.slice(begin + 1, end - 1)
    .replace('static uint16_t positions[4096];', 'const positions = new Uint16Array(4096);')
    .replace('memset(positions, 255, sizeof(positions));', 'positions.fill(65535);')
    .replace(/\b(?:size_t|unsigned|int)\s+/g, 'let ')
    .replace(/\(int\)/g, '').replace(/(\d)u\b/g, '$1');
}
const encode = new Function('source', 'length', 'output', 'capacity', body('encode'));
const decode = new Function('source', 'length', 'output', 'expected', body('decode'));
function roundtrip(input, allCuts = false) {
  const packed = new Uint8Array(Math.ceil(input.length * 1.2) + 20);
  const size = encode(input, input.length, packed, packed.length);
  assert.ok(size > 0);
  const restored = new Uint8Array(input.length);
  assert.equal(decode(packed, size, restored, input.length), true);
  assert.deepEqual(Buffer.from(restored), Buffer.from(input));
  for (let cut = 0; cut < size; cut += allCuts ? 1 : Math.max(1, Math.floor(size / 100)))
    assert.equal(decode(packed, cut, restored, input.length), false, `truncation ${cut}/${size}`);
  assert.equal(encode(input, input.length, packed, 1), 0);
  assert.equal(decode(packed, 1, restored, input.length), false);
  return size;
}
for (let length of [1, 2, 3, 7, 8, 9, 18, 256, 4095, 4096, 12288]) {
  roundtrip(new Uint8Array(length).fill(97), true);
  roundtrip(crypto.randomBytes(length));
}
const malformed = [[1, 1, 0], [1, 0, 0], [2, 97, 1, 240], [0, 97, 99], [128, 97]];
for (const bytes of malformed) assert.equal(decode(Uint8Array.from(bytes), bytes.length, new Uint8Array(3), 3), false);
const profile = { v: 1, room: 'Комната', start: 'card0', cards: [], broker: {host:'192.168.1.2', port:1883, username:'user', password:'я'.repeat(64)} };
for (let i = 0; i < 48; i++) profile.cards.push({id:`card${i}`,parent:'',kind:'light',name:`Освещение ${i}`,icon:'light',device:`wb-led-${i}`,control:'brightness',min:0,max:100,step:1,unit:'%'});
const bytes = Buffer.from(JSON.stringify(profile));
assert.ok(bytes.length <= 12288);
const size = roundtrip(bytes);
assert.ok(size + 24 <= 4096, `typical maximum-card profile storage ${size + 24}`);
const packed = new Uint8Array(4072);
const highEntropy = crypto.randomBytes(12288);
assert.equal(encode(highEntropy, highEntropy.length, packed, packed.length), 0);
console.log(`Widget codec source tests passed: random/repeated roundtrips through 12288 bytes; truncations, invalid offsets, overruns, capacity rejection; 48 cards + 128-byte UTF8 password: ${bytes.length} wire bytes -> ${size + 24} persisted bytes.`);
