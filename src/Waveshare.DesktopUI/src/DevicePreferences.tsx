import { useEffect, useRef, useState } from 'react'
import { Button } from '@/components/ui/button'
import { Label } from '@/components/ui/label'
import { sendAsync, type Snapshot } from './bridge'

type Preferences = { sleepSeconds: number; hapticsEnabled: boolean }
export default function DevicePreferences({ connection, busy }: { connection: Snapshot['connection']; busy: boolean }) {
  const { connected, sleepSeconds, hapticsEnabled, hapticsAvailable, displaySleeping } = connection
  const [draft, setDraft] = useState<Preferences>({ sleepSeconds: 30, hapticsEnabled: false })
  const [dirty, setDirty] = useState(false)
  const [pending, setPending] = useState<Preferences | null>(null)
  const [error, setError] = useState(''), [confirmed, setConfirmed] = useState(false)
  const [actionBusy, setActionBusy] = useState(false)
  const attempt = useRef(0)
  const supported = connected && typeof sleepSeconds === 'number' && typeof hapticsEnabled === 'boolean' && typeof hapticsAvailable === 'boolean'
  useEffect(() => {
    if (!connected) {
      attempt.current++
      setPending(null); setDirty(false); setConfirmed(false); setDraft({ sleepSeconds: 30, hapticsEnabled: false })
      if (pending) setError('Связь с устройством потеряна. Настройки не подтверждены.')
      return
    }
    if (pending) {
      if (sleepSeconds === pending.sleepSeconds && hapticsEnabled === pending.hapticsEnabled) {
        setPending(null); setDirty(false); setConfirmed(true)
      }
      return
    }
    if (!dirty && supported) setDraft({ sleepSeconds, hapticsEnabled })
  }, [connected, sleepSeconds, hapticsEnabled, supported, dirty, pending])
  useEffect(() => {
    if (!pending) return
    const timeout = setTimeout(() => {
      attempt.current++
      setPending(null)
      setError('Устройство не подтвердило настройки за 5 секунд. Проверьте связь и повторите.')
    }, 5000)
    return () => clearTimeout(timeout)
  }, [pending])
  function edit(fields: Partial<Preferences>) {
    setDraft(current => ({ ...current, ...fields })); setDirty(true); setConfirmed(false); setError('')
  }
  async function save() {
    if (!supported || pending || busy) return
    const currentAttempt = ++attempt.current
    setError(''); setConfirmed(false); setPending({ ...draft })
    try { await sendAsync('deviceSettings', draft, 5000) }
    catch (failure) {
      if (attempt.current !== currentAttempt) return
      setPending(null); setError(failure instanceof Error ? failure.message : 'Не удалось отправить настройки.')
    }
  }
  async function action(name: 'wake' | 'hapticTest') {
    setError(''); setActionBusy(true)
    try { await sendAsync(name, {}, 5000) }
    catch (failure) { setError(failure instanceof Error ? failure.message : 'Не удалось выполнить команду.') }
    finally { setActionBusy(false) }
  }
  const disabled = !supported || busy || pending !== null || actionBusy
  return <section aria-label="Экран и вибрация" className="space-y-4">
    <div className="field"><Label htmlFor="sleep-seconds">Выключать экран через</Label>
      <select id="sleep-seconds" value={draft.sleepSeconds} disabled={disabled} onChange={event => edit({ sleepSeconds: Number(event.target.value) })}>
        <option value={0}>Никогда</option><option value={15}>15 секунд</option><option value={30}>30 секунд</option><option value={60}>1 минуту</option><option value={120}>2 минуты</option><option value={300}>5 минут</option>
      </select>
      <p className="help-text">{supported ? 'Касание или вращение разбудит экран. Музыка и управление домом продолжат работать.' : 'Подключите устройство с поддержкой сна и вибрации.'}</p>
    </div>
    <div className="flex items-center justify-between gap-4"><Label htmlFor="haptics-enabled">Вибрация</Label>
      <button id="haptics-enabled" type="button" role="switch" aria-checked={draft.hapticsEnabled} aria-label="Вибрация" disabled={disabled || hapticsAvailable !== true} onClick={() => edit({ hapticsEnabled: !draft.hapticsEnabled })} className="inline-flex h-6 w-11 shrink-0 items-center rounded-full border border-input bg-muted px-0.5 transition-colors aria-checked:bg-primary disabled:opacity-40">
        <span className={`h-4 w-4 rounded-full bg-background shadow-sm transition-transform ${draft.hapticsEnabled ? 'translate-x-5' : 'translate-x-0'}`} />
      </button>
    </div>
    {hapticsAvailable === false && <p className="help-text">Вибромотор не обнаружен на этом устройстве.</p>}
    <div className="settings-actions"><Button disabled={disabled || !dirty} onClick={() => void save()}>Сохранить настройки</Button>
      <Button variant="outline" disabled={!connected || hapticsAvailable !== true || hapticsEnabled !== true || busy || pending !== null || actionBusy} onClick={() => void action('hapticTest')}>Проверить вибрацию</Button></div>
    {connected && displaySleeping === true && <div className="flex items-center justify-between gap-3"><span className="help-text">Экран спит</span><Button variant="outline" disabled={!supported || busy || actionBusy} onClick={() => void action('wake')}>Разбудить экран</Button></div>}
    {pending && <p className="help-text" role="status">Ожидаем подтверждения…</p>}
    {confirmed && <p className="help-text" role="status">Настройки сохранены.</p>}
    {error && <p className="text-sm text-destructive" role="alert">{error}</p>}
  </section>
}
