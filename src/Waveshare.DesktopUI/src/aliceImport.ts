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
    sensor: !range && !alice.toggle && !alice.tapCommand ? { decimals: 1 } : undefined,
  }
}

type Destination = 'create' | 'skip' | `group:${string}`
export type AliceRoomDestinations = Record<string, Destination>
const deviceRoomKey = (device: AliceDevice) => {
  if (device.roomId) return `id:${device.roomId}`
  const fallback = device.room ? `name:${device.room}` : 'unassigned'
  return device.householdId ? `household:${device.householdId}:${fallback}` : fallback
}

type CatalogRoom = { name: string; householdId: string; devices: AliceDevice[] }

function aliceImportRooms(account: AliceAccount) {
  const rooms = new Map<string, CatalogRoom>(account.rooms?.map(room => [
    `id:${room.id}`, { name: room.name || 'Комната без названия', householdId: room.householdId || '', devices: [] },
  ]))
  for (const device of account.devices) {
    const key = deviceRoomKey(device)
    const room = rooms.get(key) ?? { name: device.room || 'Без комнаты', householdId: '', devices: [] }
    if (!room.householdId) room.householdId = device.householdId || ''
    room.devices.push(device)
    rooms.set(key, room)
  }
  return rooms
}

export function aliceCatalogHomes(account: AliceAccount) {
  const homes = new Map<string, { name: string; rooms: [string, CatalogRoom][] }>(account.households?.map(home => [
    home.id, { name: home.name || 'Дом без названия', rooms: [] },
  ]))
  for (const [key, room] of aliceImportRooms(account)) {
    const home = homes.get(room.householdId) ?? {
      name: room.householdId ? 'Дом без названия' : homes.size ? 'Без дома' : 'Устройства Яндекса', rooms: [],
    }
    home.rooms.push([key, room])
    homes.set(room.householdId, home)
  }
  return homes
}

export function planAliceImport(profile: WidgetProfile, account: AliceAccount, limit = maxWidgetCards, destinations: AliceRoomDestinations = {}) {
  const cards = [...profile.cards]
  const cardsById = new Map(cards.map(card => [card.id, card]))
  const boundDevices = new Set(cards.flatMap(card => card.alice?.deviceId ? [card.alice.deviceId] : []))
  const roomNames = aliceImportRooms(account)
  const roomsWithoutSlots = new Set<string>()
  let roomsAdded = 0
  let devicesAdded = 0
  let skipped = 0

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
    const target = destinations[key]
    if (target === 'skip') return null
    const mapped = target?.startsWith('group:') ? cardsById.get(target.slice(6)) : undefined
    if (mapped) {
      let ancestor: WidgetCard | undefined = mapped
      let depth = 0
      while (ancestor && depth < 6) { depth++; ancestor = cardsById.get(ancestor.parent) }
      if (mapped.kind === 'group' && depth < 6) return { id: mapped.id, existing: true, add() {} }
    }
    const id = availableId('ya-room', key, true)
    return {
      id, existing: cardsById.has(id),
      add() {
        if (cardsById.has(id)) return
        add({ id, parent: '', kind: 'group', name: fitText(name, 48) || 'Комната Яндекса',
          icon: 'i-room', device: '', control: '', min: 0, max: 100, step: 1, unit: '' })
        roomsAdded++
      },
    }
  }

  for (const device of account.devices) {
    if (boundDevices.has(device.id)) continue
    const key = deviceRoomKey(device)
    const room = prepareRoom(key, roomNames.get(key)?.name || 'Без комнаты')
    if (!room) continue
    if (cards.length + (room.existing ? 1 : 2) > limit) {
      skipped++
      if (!room.existing) roomsWithoutSlots.add(key)
      continue
    }
    room.add()
    add(createDevice(device, availableId('ya-dev', device.id), room.id))
    boundDevices.add(device.id)
    devicesAdded++
  }
  // Import empty rooms after their populated counterparts so devices get space first.
  for (const [key, roomInfo] of roomNames) {
    // Rooms with devices were already considered, including when a device
    // was manually bound to a different group.
    if (roomInfo.devices.length) continue
    const room = prepareRoom(key, roomInfo.name)
    if (!room || room.existing) continue
    if (cards.length >= limit) {
      roomsWithoutSlots.add(key)
      continue
    }
    room.add()
  }
  return { profile: roomsAdded || devicesAdded ? { ...profile, cards } : profile, roomsAdded, devicesAdded, skipped, skippedRooms: roomsWithoutSlots.size }
}
