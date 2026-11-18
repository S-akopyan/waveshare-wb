const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { spawnSync } = require('node:child_process');

const [headers, compiler = process.env.CXX || 'c++', ...compilerArgs] = process.argv.slice(2);
assert(headers, 'Usage: node firmware/tests/alice-integration.cjs <cJSON source directory> [compiler [compiler args]]');
const firmware = name => fs.readFileSync(path.join(__dirname, '../MediaKnob', name), 'utf8');
const between = (source, start, end) => {
  const from = source.indexOf(start), to = source.indexOf(end, from);
  assert(from >= 0 && to > from, 'Test depends on the real firmware declarations');
  return source.slice(from, to);
};
const stripIncludes = source => source.replace(/^#(?:pragma once|include .*)\r?\n/gm, '');
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'knob-alice-'));
function run(exe, args) {
  const result = spawnSync(exe, args, { stdio: 'inherit' });
  if (result.error) throw result.error;
  assert.equal(result.status, 0, `${exe} failed`);
}
try {
  const harness = fs.readFileSync(path.join(__dirname, 'alice-integration.cpp'), 'utf8');
  const declarations = [
    between(firmware('widget_bsp.h'), 'struct AliceTapCommand', 'struct WidgetCard'),
    'struct WidgetCard { AliceBinding alice; }; struct WidgetProfile { WidgetCard cards[100]; int count; char aliceCredential[1100]; };',
    stripIncludes(firmware('widget_mqtt.h')),
    stripIncludes(firmware('widget_alice.h')),
  ].join('\n');
  const source = path.join(tmp, 'alice.cpp');
  fs.writeFileSync(source, harness.replace('// ALICE_DECLARATIONS', () => declarations)
    .replace('// ALICE_IMPLEMENTATION', () => stripIncludes(firmware('widget_alice.cpp'))));
  const cjson = path.join(tmp, 'json.o');
  const exe = path.join(tmp, 'alice' + (process.platform === 'win32' ? '.exe' : ''));
  const include = path.resolve(headers);
  run(compiler, [...compilerArgs, '-x', 'c', '-c', path.join(include, 'cJSON.c'), '-o', cjson]);
  run(compiler, [...compilerArgs, '-std=c++17', '-I', include, source, cjson, '-o', exe]);
  run(exe, []);
} finally {
  fs.rmSync(tmp, { recursive: true, force: true });
}
