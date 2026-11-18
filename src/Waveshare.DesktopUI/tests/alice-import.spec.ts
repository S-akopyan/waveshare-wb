import { expect, test } from '@playwright/test'
import { planAliceImport } from '../src/aliceImport'
import type { AliceAccount } from '../src/bridge'
import type { WidgetCard, WidgetProfile } from '../src/widgets'

const account: AliceAccount = {
  connected: true, clientId: '', scenarios: [],
  rooms: [{ id: 'room-one', name: 'Кухня' }, { id: 'room-two', name: 'Кухня' }, { id: 'room-empty', name: 'Кабинет' }],
  devices: [
    { id: 'sensor', room: 'Кухня', roomId: 'room-one', name: 'Датчик', type: 'devices.types.sensor.climate',
      toggle: false, ranges: [], properties: [{ type: 'float', instance: 'temperature', label: 'Температура', unit: '°C' }] },
    { id: 'light', room: 'Кухня', roomId: 'room-two', name: 'Свет', type: 'devices.types.light', toggle: true,
      ranges: [{ instance: 'brightness', min: 1, max: 100, step: 1, unit: '%' }] },
    { id: 'camera', room: '', name: '📷'.repeat(24), type: 'devices.types.camera', toggle: false, ranges: [] },
  ],
}
const media: WidgetCard = { id: 'media', parent: '', kind: 'media', name: 'Музыка', icon: 'music', device: '', control: '', min: 0, max: 100, step: 1, unit: '%' }
const profile: WidgetProfile = { v: 1, room: 'Дом', start: 'media', cards: [media] }

test('imports stable room groups and bound devices with matching icons', () => {
  const result = planAliceImport(profile, account)
  expect(result).toMatchObject({ roomsAdded: 4, devicesAdded: 3, skipped: 0 })
  expect(result.profile.start).toBe('media')
  const sensor = result.profile.cards.find(card => card.alice?.deviceId === 'sensor')!
  const light = result.profile.cards.find(card => card.alice?.deviceId === 'light')!
  const camera = result.profile.cards.find(card => card.alice?.deviceId === 'camera')!
  expect(sensor.parent).not.toBe(light.parent)
  expect(sensor.alice?.property).toEqual({ type: 'float', instance: 'temperature', unit: '°C' })
  expect(light.alice).toEqual({ deviceId: 'light', range: 'brightness', toggle: true })
  expect(camera.alice?.statusOnly).toBeTruthy()
  expect(camera.icon).toBe('i-camera')
  expect(new TextEncoder().encode(camera.name)).toHaveLength(48)
  expect(result.profile.cards.find(card => card.id === camera.parent)?.name).toBe('Без комнаты')
  expect(planAliceImport(result.profile, account)).toEqual({ profile: result.profile, roomsAdded: 0, devicesAdded: 0, skipped: 0, skippedRooms: 0 })
})

test('preserves a manually bound card and fills only available slots', () => {
  const manual: WidgetCard = { ...media, id: 'manual', kind: 'light', name: 'Мой датчик', alice: { deviceId: 'sensor', statusOnly: true } }
  const withManual = { ...profile, cards: [media, manual] }
  const result = planAliceImport(withManual, account, 4)
  expect(result).toMatchObject({ roomsAdded: 1, devicesAdded: 1, skipped: 1, skippedRooms: 2 })
  expect(result.profile.cards).toHaveLength(4)
  expect(result.profile.cards[1]).toBe(manual)
  expect(result.profile.cards.filter(card => card.alice?.deviceId === 'sensor')).toHaveLength(1)
  expect(result.profile.cards.some(card => card.alice?.deviceId === 'camera')).toBeFalsy()
})

test('fills a 100-card profile and imports the remaining devices when slots free up', () => {
  const largeAccount = {
    ...account, rooms: account.rooms!.slice(0, 1),
    devices: Array.from({ length: 105 }, (_, index) => ({ ...account.devices[0], id: `sensor-${index}` })),
  }
  const first = planAliceImport(profile, largeAccount)
  expect(first.profile.cards).toHaveLength(100)
  expect(first).toMatchObject({ roomsAdded: 1, devicesAdded: 98, skipped: 7 })
  const next = planAliceImport({ ...first.profile, cards: first.profile.cards.filter(card => card.id !== 'media'), start: first.profile.cards[1].id }, largeAccount)
  expect(next).toMatchObject({ roomsAdded: 0, devicesAdded: 1, skipped: 6 })
})
