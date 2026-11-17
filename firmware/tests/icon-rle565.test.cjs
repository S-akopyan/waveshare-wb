const fs = require('node:fs'), path = require('node:path'), assert = require('node:assert/strict');
const header = path.join(__dirname, '../MediaKnob/icon_rle565.h');
assert.ok(fs.existsSync(header), 'bounded RLE565 decoder must be implemented');
const source = fs.readFileSync(header, 'utf8');
const start = source.indexOf('{', source.indexOf(' iconDecodeRle565('));
let depth = 1, end = start + 1;
for (; depth; end++) { if (source[end] === '{') depth++; if (source[end] === '}') depth--; }
const decode = new Function('src', 'wireBytes', 'dst', 'rawBytes', source.slice(start + 1, end - 1)
  .replace(/\b(size_t|uint16_t)\s+/g, 'let ').replace(/\(size_t\)|\(uint16_t\)/g, ''));
function run(wire, bytes) { const dst = new Uint8Array(bytes); return [decode(wire, wire.length, dst, bytes), [...dst]]; }
assert.deepEqual(run([3, 0, 0xf8, 0], 6), [true, [0xf8, 0, 0xf8, 0, 0xf8, 0]], 'pixel bytes remain opaque, count is little endian');
assert.deepEqual(run([1, 0, 0, 0x1f, 2, 0, 0x07, 0xe0], 6), [true, [0, 0x1f, 0x07, 0xe0, 0x07, 0xe0]]);
const large = run([255, 255, 0x12, 0x34, 1, 0, 0xab, 0xcd], 131072);
assert.equal(large[0], true); assert.deepEqual(large[1].slice(-4), [0x12, 0x34, 0xab, 0xcd]);
for (const [wire, capacity] of [[[], 2], [[0, 0, 1, 2], 2], [[1, 0, 1], 2], [[2, 0, 1, 2], 2], [[1, 0, 1, 2], 4], [[1, 0, 1, 2], 1], [[1, 0, 1, 2, 99], 2]])
  assert.equal(run(wire, capacity)[0], false, `reject ${JSON.stringify(wire)} capacity ${capacity}`);
let seed = 42;
const rand = () => (seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0);
for (let trial = 0; trial < 100; trial++) {
  const wire = [], raw = [];
  for (let record = 0; record < 50; record++) {
    const count = 1 + rand() % 200, a = rand() & 255, b = rand() & 255;
    wire.push(count & 255, count >> 8, a, b);
    for (let n = 0; n < count; n++) raw.push(a, b);
  }
  assert.deepEqual(run(wire, raw.length), [true, raw], `random stream ${trial}`);
}
const receiver = fs.readFileSync(path.join(__dirname, '../MediaKnob/icon_bsp.cpp'), 'utf8');
assert.match(receiver, /expectedWireBytes - received/, 'base64 capacity follows encoded length');
assert.match(receiver, /received != expectedWireBytes/, 'end requires complete encoded stream');
assert.match(receiver, /iconDecodeRle565\(incoming, expectedWireBytes, scratch, expectedBytes\)/, 'decode remains isolated in scratch memory');
assert.match(receiver, /mbedtls_sha256\(raw, expectedBytes/, 'hash covers decoded raw bytes');
assert.ok(receiver.indexOf('if (strcmp(actual, expectedHash))') < receiver.indexOf('memcpy(pixels, raw'), 'visible image changes only after hash validation');
assert.match(receiver, /if \(strcmp\(actual, expectedHash\)\) \{ if \(scratch\) heap_caps_free\(scratch\); return true; \}/, 'bad hash frees scratch and preserves visible/cache state');
assert.match(receiver, /if \(!scratch\) return true;/, 'PSRAM exhaustion rejects transfer');
assert.match(receiver, /if \(!strcmp\(hash, currentHash\)\) \{ receiving = false; acknowledge\(fromWifi, transfer\); return true; \}/, 'cache hit preserves immediate token ACK');
assert.match(receiver, /!strcmp\(transfer, expectedTransfer\)/, 'stale transfer tokens cannot complete a new transfer');
assert.match(receiver, /if \(encodingField && \(!cJSON_IsString\(encodingField\) \|\| \(!rle && strcmp\(encoding, "raw"\)\)\)\) return true;/, 'unknown or malformed encoding is rejected');
console.log('Icon RLE565 decoder passed: opaque raw bytes, LE counts, 65535 run, random streams, zero/truncated/overflow/underfill/odd capacity.');
