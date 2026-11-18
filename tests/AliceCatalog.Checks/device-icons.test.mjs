import assert from 'node:assert/strict'
import { readFileSync } from 'node:fs'
import { test } from 'node:test'
import { aliceDeviceIcon } from '../../src/Waveshare.DesktopUI/src/aliceIcons.ts'

const fixture = JSON.parse(readFileSync(new URL('./documented-catalog.json', import.meta.url), 'utf8'))
const source = new URL('../../src/Waveshare.DesktopUI/src/widget-icons.json', import.meta.url)
const catalog = JSON.parse(readFileSync(source, 'utf8'))
const allowedIcons = new Set(catalog.map(icon => icon.id))

test('each documented Yandex device type has a dedicated local icon', () => {
  const types = [...new Set(fixture.devices.map(device => device.type).filter(type => type.startsWith('devices.types.')))]
  assert.ok(types.length >= 54)
  const icons = new Set()
  for (const type of types) {
    const icon = aliceDeviceIcon(type)
    assert.ok(allowedIcons.has(icon), `${type} refers to unknown icon ${icon}`)
    assert.ok(!icons.has(icon), `${type} reuses icon ${icon}`)
    icons.add(icon)
  }
})

test('new device variants inherit their family icon and unknown devices get a fallback', () => {
  assert.equal(aliceDeviceIcon('devices.types.smart_speaker.yandex.station'), 'i-speaker')
  assert.equal(aliceDeviceIcon('devices.types.openable.door-lock'), 'i-lock')
  assert.equal(aliceDeviceIcon('devices.types.unknown'), 'i-gear')
  assert.equal(aliceDeviceIcon(), 'i-gear')
})
