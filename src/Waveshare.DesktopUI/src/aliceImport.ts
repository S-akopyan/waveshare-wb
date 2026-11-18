import { aliceDeviceIcon } from './aliceIcons'
import type { AliceAccount, AliceDevice } from './bridge'
import type { AliceBinding, WidgetCard, WidgetProfile } from './widgets'
import { maxWidgetCards } from './widgets'

const encoder = new TextEncoder()
const primaryRanges = ['brightness', 'temperature', 'volume', 'open', 'humidity']

function fitText(text: string, limit: number) {
  const clean = text.replace(/\p{Cc}/gu, ' ').trim()
  let value = ''
  let bytes = 0
  for (const char of clean) {
    bytes += encoder.encode(char).length
    if (bytes > limit) break
    value += char
  }
  return value.trimEnd()
}

function importId(prefix: 'ya-room' | 'ya-dev', key: string) {
  let hash = 0xcbf29ce484222325n
  for (const byte of encoder.encode(key))
    hash = BigInt.asUintN(64, (hash ^ BigInt(byte)) * 0x100000001b3n)
  return `${prefix}-${hash.toString(16).padStart(16, '0')}`
}

function createDevice(device: AliceDevice, id: string, parent: string): WidgetCard {
  const range = primaryRanges.map(instance => device.ranges.find(item => item.instance === instance)).find(Boolean) ?? device.ranges[0]
  const sensor = device.properties?.[0]
  const power = device.commands?.find(action => action.type === 'on_off' && action.instance === 'on' && action.value === true)
  const alice: AliceBinding = { deviceId: device.id }
  if (range) {
    alice.range = range.instance
    if (range.relative) alice.relative = true
  }
  if (device.toggle) {
    alice.toggle = true
    if (device.powerButton) alice.powerButton = true
  } else if (power) {
    alice.tapCommand = { type: power.type, instance: power.instance, value: power.value }
  }
  if (sensor && !range) {
    alice.property = { type: sensor.type, instance: sensor.instance, unit: fitText(sensor.unit, 16) }
  }
  if (!range && !alice.toggle && !alice.tapCommand && !alice.property) alice.statusOnly = true
  return {
    id, parent, kind: 'light', name: fitText(device.name, 48) || 'Устройство Яндекса',
    icon: aliceDeviceIcon(device.type), device: '', control: '',
    min: range?.min ?? 0, max: range?.max ?? 100, step: range?.step ?? 1, unit: fitText(range?.unit ?? '', 48), alice,
  }
}

export function planAliceImport(profile: WidgetProfile, account: AliceAccount, limit = maxWidgetCards) {
  const cards = [...profile.cards]
  const cardsById = new Map(cards.map(card => [card.id, card]))
  const boundDevices = new Set(cards.flatMap(card => card.alice?.deviceId ? [card.alice.deviceId] : []))
  const roomNames = new Map(account.rooms?.map(room => [`id:${room.id}`, room.name]))
  const importedRooms = new Map<string, string>()
  let roomsAdded = 0
  let devicesAdded = 0
  let skipped = 0
  let skippedRooms = 0

  function add(card: WidgetCard) {
    cardsById.set(card.id, card)
    cards.push(card)
  }

  function availableId(prefix: 'ya-room' | 'ya-dev', key: string, existingGroup = false) {
    let suffix = 0
    for (;;) {
      const id = importId(prefix, suffix ? `${key}\0${suffix}` : key)
      const existing = cardsById.get(id)
      if (!existing || (existingGroup && existing.kind === 'group')) return id
      suffix++
    }
  }

  function prepareRoom(key: string, name: string) {
    const id = importedRooms.get(key) ?? availableId('ya-room', key, true)
    return {
      id, existing: cardsById.has(id),
      add() {
        if (cardsById.has(id)) return
        add({ id, parent: '', kind: 'group', name: fitText(name, 48) || 'Комната Яндекса',
          icon: 'i-room', device: '', control: '', min: 0, max: 100, step: 1, unit: '' })
        importedRooms.set(key, id)
        roomsAdded++
      },
    }
  }

  for (const device of account.devices) {
    if (boundDevices.has(device.id)) continue
    const key = device.roomId ? `id:${device.roomId}` : device.room ? `name:${device.room}` : 'unassigned'
    const room = prepareRoom(key, roomNames.get(key) || device.room || 'Без комнаты')
    if (cards.length + (room.existing ? 1 : 2) > limit) {
      skipped++
      continue
    }
    room.add()
    add(createDevice(device, availableId('ya-dev', device.id), room.id))
    boundDevices.add(device.id)
    devicesAdded++
  }
  // Import empty rooms after their populated counterparts so devices get space first.
  for (const [key, name] of roomNames) {
    const room = prepareRoom(key, name)
    if (room.existing) continue
    if (cards.length >= limit) {
      skippedRooms++
      continue
    }
    room.add()
  }
  return { profile: roomsAdded || devicesAdded ? { ...profile, cards } : profile, roomsAdded, devicesAdded, skipped, skippedRooms }
}
