import { useEffect, useState } from 'react'
import { ArrowDown, ArrowUp, Check, Circle, Folder, Home, Lightbulb, Music2, Plus, Save, Send, Sparkles, Thermometer, Trash2 } from 'lucide-react'
import { Button } from '@/components/ui/button'
import { Card } from '@/components/ui/card'
import { Badge } from '@/components/ui/badge'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import { Separator } from '@/components/ui/separator'
import { send, sendAsync } from './bridge'
import { defaultWidgets, newCard, type WidgetCard, type WidgetSettings } from './widgets'

const kindNames = { group: 'Группа', media: 'Мультимедиа', light: 'Освещение', climate: 'Климат', scenario: 'Сценарий' }
const icons = { group: Folder, media: Music2, light: Lightbulb, climate: Thermometer, scenario: Sparkles }
const bytes = (text: string) => new TextEncoder().encode(text).length
export default function WidgetEditor({ settings = defaultWidgets, busy, connected }: { settings?: WidgetSettings; busy: boolean; connected: boolean }) {
  const [profile, setProfile] = useState(() => structuredClone(settings.profile))
  const [broker, setBroker] = useState(() => ({ ...settings.broker, password: '', clearPassword: false }))
  const [selected, setSelected] = useState(profile.cards[0]?.id ?? ''), [dirty, setDirty] = useState(false), [error, setError] = useState('')
  const [saving, setSaving] = useState(false)
  useEffect(() => {
    setProfile(structuredClone(settings.profile)); setBroker({ ...settings.broker, password: '', clearPassword: false }); setSelected(settings.profile.cards[0]?.id ?? ''); setDirty(false)
  }, [settings.deviceId])
  useEffect(() => { if (!dirty) { setProfile(structuredClone(settings.profile)); setBroker(b => ({ ...b, ...settings.broker, password: '', clearPassword: false })) } }, [settings.hash])
  const card = profile.cards.find(c => c.id === selected), groups = profile.cards.filter(c => c.kind === 'group')
  const changeCard = (fields: Partial<WidgetCard>) => { setProfile(p => ({ ...p, cards: p.cards.map(c => c.id === selected ? { ...c, ...fields } : c) })); setDirty(true); setError('') }
  const descendants = (id: string): string[] => {
    const result = new Set<string>([id]); let changed = true
    while (changed) { changed = false; for (const c of profile.cards) if (result.has(c.parent) && !result.has(c.id)) { result.add(c.id); changed = true } }
    return [...result]
  }
  const add = (kind: WidgetCard['kind']) => {
    const entry = newCard(kind, card?.kind === 'group' ? card.id : card?.parent ?? '')
    setProfile(p => ({ ...p, cards: [...p.cards, entry] })); setSelected(entry.id); setDirty(true)
  }
  const remove = () => {
    if (!card || profile.cards.length === 1) return
    if (profile.cards.some(c => c.parent === card.id)) { setError('Сначала переместите или удалите карточки внутри группы.'); return }
    const rest = profile.cards.filter(c => c.id !== selected)
    setProfile(p => ({ ...p, cards: rest, start: p.start === selected ? rest[0].id : p.start })); setSelected(rest[0].id); setDirty(true)
  }
  const move = (direction: number) => {
    if (!card) return
    const siblings = profile.cards.filter(c => c.parent === card.parent), i = siblings.findIndex(c => c.id === selected), other = siblings[i + direction]
    if (!other) return
    const list = [...profile.cards], a = list.findIndex(c => c.id === card.id), b = list.findIndex(c => c.id === other.id)
    ;[list[a], list[b]] = [list[b], list[a]]; setProfile(p => ({ ...p, cards: list })); setDirty(true)
  }
  const save = async () => {
    setError('')
    if (!Number.isInteger(broker.port) || broker.port < 1 || broker.port > 65535) { setError('Укажите порт MQTT от 1 до 65535.'); return }
    if (bytes(profile.room) < 1 || bytes(profile.room) > 48) { setError('Название комнаты должно занимать 1–48 байт UTF-8.'); return }
    for (const entry of profile.cards) {
      if (!entry.name.trim() || bytes(entry.name) > 48) { setError('Название карточки должно занимать 1–48 байт UTF-8.'); return }
      if ((entry.device.length === 0) !== (entry.control.length === 0) || /[\/#\x00-\x1f+]/.test(entry.device + entry.control)) { setError('Укажите устройство и параметр вместе, без /, + и #.'); return }
      if (!Number.isFinite(entry.min) || !Number.isFinite(entry.max) || entry.max <= entry.min || !Number.isFinite(entry.step) || entry.step <= 0 || entry.step > entry.max - entry.min) { setError('Проверьте диапазон и шаг параметра.'); return }
    }
    setSaving(true)
    try {
      await sendAsync('profileSave', { profile, broker: { host: broker.host, port: broker.port, username: broker.username, password: broker.password, clearPassword: broker.clearPassword } })
      setBroker(b => ({ ...b, password: '', clearPassword: false })); setDirty(false)
    } catch (failure) { setError(failure instanceof Error ? failure.message : 'Не удалось сохранить профиль.'); setDirty(true) }
    finally { setSaving(false) }
  }
  const renderTree = (parent: string, depth = 0): React.ReactNode => profile.cards.filter(c => c.parent === parent).map(entry => {
    const Icon = icons[entry.kind]
    return <div key={entry.id}><button data-testid={`card-row-${entry.id}`} className={`widget-tree-item ${selected === entry.id ? 'active' : ''}`} style={{ paddingLeft: 12 + depth * 16 }} onClick={() => setSelected(entry.id)}><Icon size={17} /><span>{entry.name}</span>{entry.id === profile.start && <Home size={13} className="ml-auto" />}</button>{entry.kind === 'group' && depth < 6 && renderTree(entry.id, depth + 1)}</div>
  })
  return <section className="widget-editor"><fieldset disabled={busy || saving}><div className="section-heading"><div><h2>Карточки вашей комнаты</h2><p className="help-text">Группы, устройства и действия в одном меню ручки.</p></div><Badge variant="outline">{dirty ? 'Есть изменения' : settings.applied ? 'На ручке' : settings.saved ? 'На ПК' : 'Новый профиль'}</Badge></div>
    {error && <div className="notification" role="alert">{error}</div>}
    <Card className="widget-profile-card"><div className="widget-profile-fields"><div className="field"><Label htmlFor="room-name">Комната</Label><Input id="room-name" value={profile.room} onChange={e => { setProfile(p => ({ ...p, room: e.target.value })); setDirty(true) }} /></div><div className="field"><Label htmlFor="start-card">Стартовый экран</Label><select id="start-card" value={profile.start} onChange={e => { setProfile(p => ({ ...p, start: e.target.value })); setDirty(true) }}>{profile.cards.map(c => <option key={c.id} value={c.id}>{c.name} · {kindNames[c.kind]}</option>)}</select></div></div><p className="help-text">Стартовая карточка открывается при включении ручки. Можно выбрать группу или конкретное устройство.</p></Card>
    <div className="widget-editor-columns"><Card className="widget-tree"><div className="widget-tree-header"><strong>Меню ручки</strong><span>{profile.cards.length}/48</span></div>{renderTree('')}<Separator /><div className="widget-add-actions">{(Object.keys(kindNames) as WidgetCard['kind'][]).map(kind => <Button key={kind} variant="outline" size="sm" disabled={busy || profile.cards.length >= 48} onClick={() => add(kind)}><Plus size={13} />{kindNames[kind]}</Button>)}</div></Card>
    <Card className="widget-card-form">{card ? <><div className="channel-heading"><Badge variant="secondary">{kindNames[card.kind]}</Badge><div className="flex gap-1"><Button variant="ghost" size="icon" aria-label="Карточку выше" onClick={() => move(-1)}><ArrowUp /></Button><Button variant="ghost" size="icon" aria-label="Карточку ниже" onClick={() => move(1)}><ArrowDown /></Button><Button variant="ghost" size="icon" aria-label="Удалить карточку" disabled={profile.cards.length <= 1} onClick={remove}><Trash2 /></Button></div></div><div className="field"><Label htmlFor="card-name">Название карточки</Label><Input id="card-name" value={card.name} onChange={e => changeCard({ name: e.target.value })} /></div><div className="field"><Label htmlFor="card-parent">Расположение</Label><select id="card-parent" value={card.parent} onChange={e => changeCard({ parent: e.target.value })}><option value="">Главное меню</option>{groups.filter(g => !descendants(card.id).includes(g.id)).map(g => <option key={g.id} value={g.id}>{g.name}</option>)}</select></div>
      {['light', 'climate', 'scenario'].includes(card.kind) && <><Separator /><h3>Привязка Wiren Board</h3><p className="help-text">Укажите идентификаторы из каналов MQTT. Без привязки карточка останется недоступной.</p><div className="field"><Label htmlFor="wb-device">ID устройства</Label><Input id="wb-device" placeholder="wb-led_12" value={card.device} onChange={e => changeCard({ device: e.target.value })} /></div><div className="field"><Label htmlFor="wb-control">Параметр устройства</Label><Input id="wb-control" placeholder="Channel 1" value={card.control} onChange={e => changeCard({ control: e.target.value })} /></div>{card.kind !== 'scenario' && <div className="widget-range-fields">{(['min', 'max', 'step'] as const).map(field => <div className="field" key={field}><Label htmlFor={`card-${field}`}>{({ min: 'Минимум', max: 'Максимум', step: 'Шаг' })[field]}</Label><Input type="number" step="any" id={`card-${field}`} value={card[field]} onChange={e => changeCard({ [field]: e.target.valueAsNumber })} /></div>)}</div>}<div className="field"><Label htmlFor="card-unit">Единица измерения</Label><Input id="card-unit" maxLength={8} value={card.unit} onChange={e => changeCard({ unit: e.target.value })} /></div></>}
      {card.kind === 'group' && <p className="help-text">Группа открывает вложенные карточки. Здесь можно смешивать подгруппы, устройства и мультимедиа.</p>}{card.kind === 'media' && <p className="help-text">Использует микшер и проигрыватель этого ПК. Горизонтальные свайпы меняют приложение.</p>}
    </> : <p>Выберите карточку.</p>}</Card></div>
    <Card className="widget-broker"><h3>Подключение к Wiren Board</h3><p className="help-text">Ручка подключается к MQTT-брокеру напрямую по Wi-Fi. ПК можно выключить. Для локального MQTT используется порт 1883; TLS пока не поддерживается.</p><div className="widget-profile-fields"><div className="field"><Label htmlFor="broker-host">Адрес брокера</Label><Input id="broker-host" placeholder="192.168.1.10" value={broker.host} onChange={e => { setBroker(b => ({ ...b, host: e.target.value })); setDirty(true) }} /></div><div className="field"><Label htmlFor="broker-port">Порт MQTT</Label><Input id="broker-port" type="number" min={1} max={65535} value={broker.port} onChange={e => { setBroker(b => ({ ...b, port: e.target.valueAsNumber })); setDirty(true) }} /></div></div><div className="widget-profile-fields"><div className="field"><Label htmlFor="broker-user">Пользователь MQTT</Label><Input id="broker-user" autoComplete="off" value={broker.username} onChange={e => { setBroker(b => ({ ...b, username: e.target.value })); setDirty(true) }} /></div><div className="field"><Label htmlFor="broker-password">Пароль MQTT</Label><Input id="broker-password" type="password" autoComplete="off" placeholder={settings.broker.passwordSet ? 'Сохранён · пустое поле оставит прежний' : 'Пароль'} value={broker.password} onChange={e => { setBroker(b => ({ ...b, password: e.target.value, clearPassword: false })); setDirty(true) }} /></div></div>{settings.broker.passwordSet && <Button variant="ghost" size="sm" onClick={() => { setBroker(b => ({ ...b, password: '', clearPassword: true })); setDirty(true) }}>{broker.clearPassword ? <Check /> : <Trash2 />}Удалить сохранённый пароль</Button>}</Card>
    <div className="widget-save-row"><span className="help-text"><Circle size={10} />{settings.sending ? 'Передаю профиль…' : settings.applied ? 'Ручка подтвердила сохранение профиля' : 'Настройки применятся после передачи на ручку'}</span><Button variant="outline" disabled={busy || !connected || dirty} onClick={() => send('profileSend')}><Send />Передать повторно</Button><Button disabled={busy} onClick={save}><Save />{connected ? 'Сохранить и передать' : 'Сохранить на ПК'}</Button></div>
  </fieldset></section>
}
