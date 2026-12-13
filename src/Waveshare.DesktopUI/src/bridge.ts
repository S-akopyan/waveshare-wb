import type { AliceCommand, AliceProperty, WidgetSettings } from './widgets'
export type Channel = { id: string; name: string; volume: number | null; muted: boolean; available: boolean; iconUrl: string }
export type AliceRange = { instance: string; relative?: boolean; min: number; max: number; step: number; unit: string }
export type AliceDevice = {
  id: string; name: string; room: string; roomId?: string; householdId?: string; type?: string; toggle: boolean; powerButton?: boolean; ranges: AliceRange[]
  commands?: (AliceCommand & { label: string; min?: number; max?: number; step?: number })[]
  properties?: (AliceProperty & { label: string })[]
  unsupported?: string[]
}
export type AliceAccount = {
  connected: boolean; clientId: string
  devices: AliceDevice[]
  rooms?: { id: string; name: string; householdId?: string }[]
  households?: { id: string; name: string }[]
  scenarios: { id: string; name: string }[]
}
export type Snapshot = { alice?: AliceAccount; mediaColors?: string; selectedId: string; channels: Channel[]; connection: { batteryPercent?: number | null; externalPower?: boolean | null; connected: boolean; mode: string; host: string; port: string; ports: string[]; paired: boolean; firmware: string; status: string; brightness: number | null; sleepSeconds: number | null; hapticsEnabled: boolean | null; hapticsAvailable: boolean | null; displaySleeping: boolean | null }; media: { title: string; artist: string; playback: string; position: number; duration: number }; widgets?: WidgetSettings; busy: boolean; notice: string }
type Message = { type: string; payload?: Snapshot; requestId?: string; ok?: boolean; error?: string }
type Bridge = { postMessage: (message: unknown) => void; addEventListener: (type: string, callback: (event: { data: Message }) => void) => void; removeEventListener: (type: string, callback: (event: { data: Message }) => void) => void }
declare global { interface Window { chrome?: { webview?: Bridge } } }
export function send(action: string, fields: Record<string, unknown> = {}) { window.chrome?.webview?.postMessage({ requestId: crypto.randomUUID(), action, ...fields }) }
export function sendAsync(action: string, fields: Record<string, unknown> = {}, timeoutMs = 25000): Promise<void> {
  const bridge = window.chrome?.webview
  if (!bridge) return Promise.reject(new Error('Откройте интерфейс через приложение MediaKnob.'))
  const requestId = crypto.randomUUID()
  return new Promise((resolve, reject) => {
    const done = (error?: string) => { clearTimeout(timeout); bridge.removeEventListener('message', listener); if (error) reject(new Error(error)); else resolve() }
    const listener: Parameters<typeof bridge.addEventListener>[1] = ({ data }) => {
      if (data.type === 'result' && data.requestId === requestId) done(data.ok ? undefined : data.error || 'Не удалось выполнить команду.')
    }
    const timeout = setTimeout(() => done('Нет подтверждения от приложения. Проверьте подключение.'), timeoutMs)
    bridge.addEventListener('message', listener)
    try { bridge.postMessage({ requestId, action, ...fields }) } catch { done('Не удалось отправить команду.') }
  })
}
export const empty: Snapshot = { selectedId: 'master', channels: [], connection: { connected: false, mode: 'wifi', host: '', port: '', ports: [], paired: false, firmware: '', brightness: null, sleepSeconds: null, hapticsEnabled: null, hapticsAvailable: null, displaySleeping: null, status: 'Ожидание приложения' }, media: { title: '', artist: '', playback: 'Closed', position: 0, duration: 0 }, busy: false, notice: '' }
