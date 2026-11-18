import WidgetSelect from './WidgetSelect'
import { useEffect, useState, type DragEvent } from 'react'
import { ArrowDown, ArrowUp, Check, GripVertical, Home, Pencil, Plus, Save, Send, Trash2 } from 'lucide-react'
import WidgetAppearance, { WidgetGlyph, widgetColor, widgetIconId } from './WidgetAppearance'
import WidgetChannel from './WidgetChannel'
import { Button } from '@/components/ui/button'
import { Card } from '@/components/ui/card'
import { Badge } from '@/components/ui/badge'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import { Separator } from '@/components/ui/separator'
import { send, sendAsync, type AliceAccount } from './bridge'
import AliceAccountPanel from './AliceAccountPanel'
import { planAliceImport } from './aliceImport'
import { defaultEncoderStep, defaultWidgets, maxWidgetCards as maxCards, newCard, type WidgetCard, type WidgetProfile, type WidgetSettings } from './widgets'

type Drop = { id: string; position: 'before' | 'inside' | 'after' }
const bytes = (text: string) => new TextEncoder().encode(text).length
export default function WidgetEditor({ settings = defaultWidgets, busy, connected, mediaColors, alice, pairedWifi }: { mediaColors?: string[]; settings?: WidgetSettings; busy: boolean; connected: boolean; alice?: AliceAccount; pairedWifi: boolean }) {
  const [profile, setProfile] = useState(() => structuredClone(settings.profile))
  const [broker, setBroker] = useState(() => ({ ...settings.broker, password: '', clearPassword: false }))
  const [selected, setSelected] = useState(profile.cards[0]?.id ?? ''), [dirty, setDirty] = useState(false), [error, setError] = useState('')
  const [saving, setSaving] = useState(false)
  const [rename, setRename] = useState<{ id: string; name: string }>()
  const [dragging, setDragging] = useState('')
  const [drop, setDrop] = useState<Drop>()
  useEffect(() => {
    setProfile(structuredClone(settings.profile)); setBroker({ ...settings.broker, password: '', clearPassword: false }); setSelected(settings.profile.cards[0]?.id ?? ''); setDirty(false); setRename(undefined)
  }, [settings.deviceId])
  useEffect(() => { if (!dirty) { setProfile(structuredClone(settings.profile)); setBroker(b => ({ ...b, ...settings.broker, password: '', clearPassword: false })) } }, [settings.hash])
  const card = profile.cards.find(c => c.id === selected)
  const encoderStep = profile.encoderStepPercent ?? defaultEncoderStep
  const changeCard = (fields: Partial<WidgetCard>) => { setProfile(p => ({ ...p, cards: p.cards.map(c => c.id === selected ? { ...c, ...fields } : c) })); setDirty(true); setError('') }
  const descendants = (id: string): string[] => {
    const result = new Set<string>([id]); let changed = true
    while (changed) { changed = false; for (const c of profile.cards) if (result.has(c.parent) && !result.has(c.id)) { result.add(c.id); changed = true } }
    return [...result]
  }
  const depthOf = (id: string): number => id ? 1 + depthOf(profile.cards.find(c => c.id === id)?.parent ?? '') : 0
  const add = (kind: 'group' | 'light') => {
    const parent = card?.kind === 'group' ? card.id : card?.parent ?? ''
    if (depthOf(parent) >= 6) { setError('Допустимо до шести уровней вложенности.'); return }
    const entry = kind === 'group' ? newCard(kind, parent) : { ...newCard(kind, parent), name: 'Новая карточка', mqtt: {} }
    setProfile(p => ({ ...p, cards: [...p.cards, entry] })); setSelected(entry.id); setDirty(true)
    setRename({ id: entry.id, name: entry.name }); setError('')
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
  const commitRename = () => {
    if (!rename) return
    const name = rename.name.trim()
    setRename(undefined)
    if (!name || bytes(name) > 48) { setError('Название карточки должно занимать 1–48 байт UTF-8.'); return }
    if (profile.cards.find(c => c.id === rename.id)?.name === name) return
    setProfile(p => ({ ...p, cards: p.cards.map(c => c.id === rename.id ? { ...c, name } : c) }))
    setDirty(true); setError('')
  }
  const releaseDrag = () => { setDragging(''); setDrop(undefined) }
  const dropParent = (target: Drop) => target.position === 'inside' ? target.id : profile.cards.find(c => c.id === target.id)?.parent ?? ''
  const canDrop = (source: string, target: Drop) => {
    if (!source) return false
    const tree = descendants(source)
    if (tree.includes(target.id)) return false
    const relativeDepth = Math.max(...tree.map(id => depthOf(id))) - depthOf(source)
    return depthOf(dropParent(target)) + 1 + relativeDepth <= 6
  }
  const dragTarget = (event: DragEvent, entry: WidgetCard): Drop => {
    const rect = event.currentTarget.getBoundingClientRect()
    const y = (event.clientY - rect.top) / rect.height
    return { id: entry.id, position: entry.kind === 'group' && y >= 0.25 && y <= 0.75 ? 'inside' : y < 0.5 ? 'before' : 'after' }
  }
  const previewDrop = (event: DragEvent, target: Drop) => {
    if (!canDrop(dragging, target)) { setDrop(undefined); return }
    event.preventDefault(); event.dataTransfer.dropEffect = 'move'; setDrop(target)
  }
  const placeCard = (event: DragEvent, target: Drop) => {
    event.preventDefault()
    const source = event.dataTransfer.getData('application/x-waveshare-card')
    releaseDrag()
    const entry = profile.cards.find(c => c.id === source)
    if (!entry || !canDrop(source, target)) return
    const parent = dropParent(target)
    const cards = profile.cards.filter(c => c.id !== source)
    const index = cards.findIndex(c => c.id === target.id)
    cards.splice(target.position === 'inside' ? cards.length : index + Number(target.position === 'after'), 0, { ...entry, parent })
    setProfile(p => ({ ...p, cards })); setSelected(source); setDirty(true); setError('')
  }
  const save = async (draft: WidgetProfile = profile) => {
    setError('')
    if (!Number.isInteger(broker.port) || broker.port < 1 || broker.port > 65535) { setError('Укажите порт MQTT от 1 до 65535.'); return }
    if (bytes(draft.room) < 1 || bytes(draft.room) > 48) { setError('Название комнаты должно занимать 1–48 байт UTF-8.'); return }
    for (const entry of draft.cards) {
      if (entry.alice && !entry.alice.deviceId) { setError(`Выберите устройство в Доме с Алисой для карточки «${entry.name}».`); return }
      if (entry.alice && !entry.alice.range && !entry.alice.toggle && !entry.alice.tapCommand && !entry.alice.property && !entry.alice.statusOnly && !entry.alice.holdScenario) { setError(`Выберите действие или показание для карточки «${entry.name}».`); return }
      if (!entry.name.trim() || bytes(entry.name) > 48) { setError('Название карточки должно занимать 1–48 байт UTF-8.'); return }
      if ((entry.device.length === 0) !== (entry.control.length === 0) || /[\/#\x00-\x1f+]/.test(entry.device + entry.control)) { setError('Укажите устройство и параметр вместе, без /, + и #.'); return }
      if (!Number.isFinite(entry.min) || !Number.isFinite(entry.max) || entry.max <= entry.min) { setError('Проверьте диапазон параметра.'); return }
    }
    const steps = [encoderStep, ...draft.cards.flatMap(c => c.stepPercent == null ? [] : [c.stepPercent])]
    if (steps.some(step => !Number.isFinite(step) || step < 0.01 || step > 100)) { setError('Шаг энкодера должен быть от 0,01 до 100 % диапазона.'); return }
    setSaving(true)
    try {
      await sendAsync('profileSave', { profile: { ...draft, encoderStepPercent: encoderStep }, broker: { host: broker.host, port: broker.port, username: broker.username, password: broker.password, clearPassword: broker.clearPassword } })
      setBroker(b => ({ ...b, password: '', clearPassword: false })); setDirty(false)
    } catch (failure) { setError(failure instanceof Error ? failure.message : 'Не удалось сохранить профиль.'); setDirty(true) }
    finally { setSaving(false) }
  }
  const previewImport = () => alice?.connected ? planAliceImport(profile, alice, maxCards) : undefined
  const importAlice = () => {
    const importPlan = previewImport()
    if (!importPlan || !importPlan.roomsAdded && !importPlan.devicesAdded) return
    setProfile(importPlan.profile)
    setSelected(importPlan.profile.cards[profile.cards.length]?.id ?? selected)
    setDirty(true)
    void save(importPlan.profile)
  }
  const renderTree = (parent: string, depth = 0): React.ReactNode => profile.cards.filter(c => c.parent === parent).map(entry => (
    <div key={entry.id}>
      <div className={`widget-tree-row ${selected === entry.id ? 'active' : ''} ${drop?.id === entry.id ? `drop-${drop.position}` : ''}`}
        data-testid={`card-row-${entry.id}`} style={{ paddingLeft: 8 + depth * 12 }} draggable={rename?.id !== entry.id}
        onDragStart={event => { event.dataTransfer.setData('application/x-waveshare-card', entry.id); event.dataTransfer.effectAllowed = 'move'; setDragging(entry.id) }}
        onDragEnd={releaseDrag} onDragOver={event => previewDrop(event, dragTarget(event, entry))}
        onDrop={event => placeCard(event, dragTarget(event, entry))}>
        <GripVertical className="widget-tree-grip" size={14} aria-hidden="true" />
        {rename?.id === entry.id ? <Input className="widget-inline-name" aria-label="Переименовать карточку" value={rename.name}
          ref={input => { if (input && document.activeElement !== input) { input.focus(); input.select() } }}
          onChange={e => setRename({ id: entry.id, name: e.target.value })} onBlur={commitRename}
          onKeyDown={e => { if (e.key === 'Enter') { e.preventDefault(); commitRename() } if (e.key === 'Escape') setRename(undefined) }} />
          : <button className="widget-tree-item" onClick={() => setSelected(entry.id)}
            onDoubleClick={() => setRename({ id: entry.id, name: entry.name })}>
            <span className="widget-tree-glyph" style={{ color: widgetColor(entry) }}><WidgetGlyph data={entry.artData} id={widgetIconId(entry)} size={18} /></span>
            <span>{entry.name}</span>{entry.id === profile.start && <Home size={12} className="ml-auto" />}
          </button>}
        {selected === entry.id && entry.kind === 'group' && <span className="widget-tree-selection" aria-hidden="true" />}
      </div>
      {entry.kind === 'group' && depth < 5 && renderTree(entry.id, depth + 1)}
    </div>
  ))
  const cardActions = card && <div className="widget-tree-actions">
    <Button variant="ghost" size="icon" aria-label="Переименовать" onClick={() => setRename({ id: card.id, name: card.name })}><Pencil /></Button>
    <Button variant="ghost" size="icon" aria-label="Карточку выше" onClick={() => move(-1)}><ArrowUp /></Button>
    <Button variant="ghost" size="icon" aria-label="Карточку ниже" onClick={() => move(1)}><ArrowDown /></Button>
    <Button variant="ghost" size="icon" aria-label="Удалить карточку" disabled={profile.cards.length <= 1} onClick={remove}><Trash2 /></Button>
  </div>
  return <section className="widget-editor"><fieldset disabled={busy || saving}><div className="section-heading"><div><h2>Карточки вашей комнаты</h2></div><Badge variant="outline">{dirty ? 'Есть изменения' : settings.applied ? 'На устройстве' : settings.saved ? 'На ПК' : 'Новый профиль'}</Badge></div>
    {error && <div className="notification" role="alert">{error}</div>}
    <Card className="widget-profile-card"><div className="room-settings-grid"><div className="field"><Label htmlFor="room-name">Комната</Label><Input id="room-name" value={profile.room} onChange={e => { setProfile(p => ({ ...p, room: e.target.value })); setDirty(true) }} /></div><div className="field"><Label htmlFor="start-card">Стартовый экран</Label><WidgetSelect id="start-card" value={profile.start} options={profile.cards.map(c => ({ value: c.id, label: c.name }))} onChange={start => { setProfile(p => ({ ...p, start })); setDirty(true) }} /></div><div className="field">
      <Label htmlFor="global-encoder-step">Общий шаг энкодера, % диапазона</Label>
      <Input id="global-encoder-step" type="number" min={0.01} max={100} step="any" value={Number.isFinite(encoderStep) ? encoderStep : ''}
        onChange={e => { setProfile(p => ({ ...p, encoderStepPercent: e.target.valueAsNumber })); setDirty(true) }} />
    </div><div className="field"><Label htmlFor="overview-text-size">Размер подписей на панели</Label>
      <WidgetSelect id="overview-text-size" value={String(profile.overviewTextSize ?? 18)}
        options={[{ value: '16', label: 'Компактный' }, { value: '18', label: 'Обычный' }, { value: '22', label: 'Крупный' }]}
        onChange={value => {
          const size = Number(value)
          if (size !== 16 && size !== 18 && size !== 22) return
          setProfile(p => ({ ...p, overviewTextSize: size === 18 ? undefined : size }))
          setDirty(true)
        }} />
    </div></div></Card>
    <div className="widget-editor-columns">
      <Card className="widget-tree">
        <div className="widget-tree-header"><strong>Меню устройства</strong><span>{profile.cards.length}/{maxCards}</span></div>
        <div className="widget-tree-scroll">{renderTree('')}</div>
        {dragging && <div className={`widget-root-drop ${drop?.id === '' ? 'drop-inside' : ''}`}
          onDragOver={event => previewDrop(event, { id: '', position: 'inside' })}
          onDrop={event => placeCard(event, { id: '', position: 'inside' })}>В главное меню</div>}
        <Separator />
        {cardActions}
        <div className="widget-add-actions">
          <Button variant="outline" size="sm" disabled={busy || profile.cards.length >= maxCards} onClick={() => add('group')}><Plus size={13} />Группа</Button>
          <Button variant="outline" size="sm" disabled={busy || profile.cards.length >= maxCards} onClick={() => add('light')}><Plus size={13} />Карточка</Button>
        </div>
      </Card>
      <Card className="widget-card-form">{card ? <>
        <WidgetAppearance mediaColors={mediaColors} key={card.id} card={card} onChange={changeCard} />

      </> : <p>Выберите карточку.</p>}</Card>
    </div>
    {card && card.kind !== 'group' && <Card className="widget-binding-card"><h3>{card.demoInitialOn != null ? 'Демонстрация' : card.alice ? 'Дом с Алисой' : card.kind === 'media' ? 'Управление' : 'Каналы MQTT'} · {card.name}</h3>
      <WidgetChannel key={card.id} account={alice} card={card} encoderStep={encoderStep} onChange={changeCard} /></Card>}
    <AliceAccountPanel key={settings.deviceId} account={alice} paired={pairedWifi} previewImport={previewImport} onImport={importAlice} />
    <Card className="widget-broker"><h3>Подключение к MQTT-брокеру</h3><div className="widget-profile-fields"><div className="field"><Label htmlFor="broker-host">Адрес брокера</Label><Input id="broker-host" placeholder="192.168.1.10" value={broker.host} onChange={e => { setBroker(b => ({ ...b, host: e.target.value })); setDirty(true) }} /></div><div className="field"><Label htmlFor="broker-port">Порт MQTT</Label><Input id="broker-port" type="number" min={1} max={65535} value={broker.port} onChange={e => { setBroker(b => ({ ...b, port: e.target.valueAsNumber })); setDirty(true) }} /></div></div><div className="widget-profile-fields"><div className="field"><Label htmlFor="broker-user">Пользователь MQTT</Label><Input id="broker-user" autoComplete="off" value={broker.username} onChange={e => { setBroker(b => ({ ...b, username: e.target.value })); setDirty(true) }} /></div><div className="field"><Label htmlFor="broker-password">Пароль MQTT</Label><Input id="broker-password" type="password" autoComplete="off" placeholder={settings.broker.passwordSet ? 'Сохранён · пустое поле оставит прежний' : 'Пароль'} value={broker.password} onChange={e => { setBroker(b => ({ ...b, password: e.target.value, clearPassword: false })); setDirty(true) }} /></div></div>{settings.broker.passwordSet && <Button variant="ghost" size="sm" onClick={() => { setBroker(b => ({ ...b, password: '', clearPassword: true })); setDirty(true) }}>{broker.clearPassword ? <Check /> : <Trash2 />}Удалить сохранённый пароль</Button>}</Card>
    <div className="widget-save-row"><Button variant="outline" disabled={busy || !connected || dirty} onClick={() => send('profileSend')}><Send />Передать повторно</Button><Button disabled={busy} onClick={() => void save()}><Save />{connected ? 'Сохранить и передать' : 'Сохранить на ПК'}</Button></div>
  </fieldset></section>
}
