export type Channel = { id: string; name: string; volume: number | null; muted: boolean; available: boolean; iconUrl: string }
export type Snapshot = { selectedId: string; channels: Channel[]; connection: { connected: boolean; mode: string; host: string; port: string; ports: string[]; paired: boolean; firmware: string; status: string; brightness: number | null }; media: { title: string; artist: string; playback: string; position: number; duration: number }; busy: boolean; notice: string }
type Message = { type: string; payload?: Snapshot; requestId?: string; ok?: boolean; error?: string }
type Bridge = { postMessage: (message: unknown) => void; addEventListener: (type: string, callback: (event: { data: Message }) => void) => void; removeEventListener: (type: string, callback: (event: { data: Message }) => void) => void }
declare global { interface Window { chrome?: { webview?: Bridge } } }
export function send(action: string, fields: Record<string, unknown> = {}) { window.chrome?.webview?.postMessage({ requestId: crypto.randomUUID(), action, ...fields }) }
export const empty: Snapshot = { selectedId: 'master', channels: [], connection: { connected: false, mode: 'wifi', host: '', port: '', ports: [], paired: false, firmware: '', brightness: null, status: 'Ожидание приложения' }, media: { title: '', artist: '', playback: 'Closed', position: 0, duration: 0 }, busy: false, notice: '' }

