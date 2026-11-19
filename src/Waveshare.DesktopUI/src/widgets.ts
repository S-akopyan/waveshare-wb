export type MqttBinding = {
  commandState?: boolean
  controlType?: 'range' | 'switch'
  rangeState?: string; rangeCommand?: string; quantum?: number
  tapMode?: 'none' | 'toggle' | 'action' | 'range'
  tapState?: string; onTopic?: string; offTopic?: string; onPayload?: string; offPayload?: string
  holdTopic?: string; holdPayload?: string
  onState?: string; offState?: string
}
export type AliceValue = string | number | boolean | null | AliceValue[] | { [key: string]: AliceValue }
export type AliceCommand = { type: string; instance: string; value: AliceValue }
export type AliceProperty = { type: string; instance: string; unit: string }
export type AliceBinding = { deviceId: string; relative?: boolean; powerButton?: boolean; range?: string; toggle?: boolean; tapCommand?: AliceCommand; property?: AliceProperty; statusOnly?: boolean; holdScenario?: string }
export type WidgetSensor = { decimals: number; demoValue?: string; scale?: boolean }
export type WidgetCard = { id: string; parent: string; kind: 'group' | 'media' | 'light' | 'climate' | 'scenario'; name: string; icon: string; color?: string; offColor?: string; mediaTap?: string; mediaHold?: string; offIcon?: string; artData?: string; offArtData?: string; device: string; control: string; min: number; max: number; step: number; unit: string; mqtt?: MqttBinding; alice?: AliceBinding; demoInitialOn?: boolean; stepPercent?: number; sensor?: WidgetSensor; demoBrightness?: number; thermostat?: { current: number; target: number } }
export type WidgetProfile = { v: number; room: string; start: string; cards: WidgetCard[]; encoderStepPercent?: number; overviewTextSize?: 16 | 18 | 22 }
export const maxWidgetCards = 100
export const defaultEncoderStep = 2
export type WidgetSettings = { profile: WidgetProfile; broker: { host: string; port: number; username: string; passwordSet: boolean }; saved: boolean; sending: boolean; applied: boolean; hash: string; deviceId: string }
export const newCard = (kind: WidgetCard['kind'], parent = ''): WidgetCard => ({ id: `card-${crypto.randomUUID().slice(0, 8)}`, parent, kind, name: ({ group: 'Новая группа', media: 'Мультимедиа', light: 'Освещение', climate: 'Климат', scenario: 'Сценарий' })[kind], icon: ({ group: 'folder', media: 'music', light: 'light', climate: 'thermometer', scenario: 'scene' })[kind], device: '', control: '', min: kind === 'climate' ? 10 : 0, max: kind === 'climate' ? 35 : 100, step: kind === 'climate' ? 0.5 : 1, unit: kind === 'climate' ? '°C' : '%' })
export const defaultWidgets: WidgetSettings = { profile: { v: 1, room: 'Комната', start: 'media', cards: [{ ...newCard('media'), id: 'media' }, { ...newCard('group'), id: 'lighting', name: 'Освещение', icon: 'light' }, { ...newCard('group'), id: 'climate', name: 'Климат', icon: 'thermometer' }] }, broker: { host: '', port: 1883, username: '', passwordSet: false }, saved: false, sending: false, applied: false, hash: '', deviceId: '' }
