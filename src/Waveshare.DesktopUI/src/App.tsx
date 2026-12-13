import KnobPreview from './KnobPreview'
import DevicePreferences from './DevicePreferences'
import WidgetEditor, { type WidgetPage } from './WidgetEditor'
import { type CSSProperties, useEffect, useState } from 'react'
import { Battery, BatteryLow, BatteryMedium, BatteryFull, BatteryCharging, AudioLines, Settings2, SlidersHorizontal, Wifi, Usb, Volume2, VolumeX, SkipBack, SkipForward, Play, Pause, RefreshCw, Radio, Monitor, HousePlug, Network, Music2, CircleCheck, Download } from 'lucide-react'
import { Button } from '@/components/ui/button'
import { Card } from '@/components/ui/card'
import { Badge } from '@/components/ui/badge'
import { Slider } from '@/components/ui/slider'
import { Sheet, SheetContent, SheetHeader, SheetTitle, SheetDescription } from '@/components/ui/sheet'
import { Tabs, TabsList, TabsTrigger, TabsContent } from '@/components/ui/tabs'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import { Separator } from '@/components/ui/separator'
import { Progress } from '@/components/ui/progress'
import { empty, send, sendAsync, type Channel } from './bridge'

function Level({ channel }: { channel: Channel }) {
  const [value, setValue] = useState(channel.volume ?? 0)
  const [dragging, setDragging] = useState(false)
  useEffect(() => { if (!dragging) setValue(channel.volume ?? 0) }, [channel.volume, dragging])
  return <Slider aria-label={`Громкость ${channel.name}`} value={[value]} max={100} disabled={!channel.available} onPointerDown={() => setDragging(true)} onPointerUp={() => setDragging(false)} onPointerCancel={() => setDragging(false)} onLostPointerCapture={() => setDragging(false)} onValueChange={v => setValue(v[0])} onValueCommit={v => { setDragging(false); send('volume', { target: channel.id, volume: v[0] }) }} />
}
const time = (seconds: number) => `${Math.floor(seconds / 60)}:${String(Math.floor(seconds % 60)).padStart(2, '0')}`
function Brightness({ value, enabled }: { value: number | null; enabled: boolean }) {
  const [level, setLevel] = useState(value ?? 78), [dragging, setDragging] = useState(false)
  const [pending, setPending] = useState<number | null>(null)
  useEffect(() => {
    if (pending !== null) { if (value === pending) setPending(null); return }
    if (!dragging && value !== null) setLevel(value)
  }, [value, dragging, pending])
  useEffect(() => {
    if (pending === null) return
    const timeout = setTimeout(() => setPending(null), 5000)
    return () => clearTimeout(timeout)
  }, [pending])
  return <div className="field"><Label>Яркость экрана <span className="ml-auto text-muted-foreground">{value === null ? '—' : `${level}%`}</span></Label><Slider aria-label="Яркость экрана" min={1} max={100} value={[level]} disabled={!enabled || value === null} onPointerDown={() => setDragging(true)} onPointerUp={() => setDragging(false)} onPointerCancel={() => setDragging(false)} onLostPointerCapture={() => setDragging(false)} onValueChange={v => setLevel(v[0])} onValueCommit={v => { setPending(v[0]); setDragging(false); send('brightness', { volume: v[0] }) }} /><p className="help-text">{value === null ? 'Подключите устройство с прошивкой 0.7.1 или новее.' : 'Сохраняется на устройстве после перезапуска.'}</p></div>
}
export default function App() {
  const [view, setView] = useState<'mixer' | WidgetPage>('mixer')
  const [state, setState] = useState(empty), [settings, setSettings] = useState(false), [error, setError] = useState('')
  const [host, setHost] = useState(''), [port, setPort] = useState(''), [mode, setMode] = useState('wifi'), [ssid, setSsid] = useState(''), [password, setPassword] = useState(''), [key, setKey] = useState('')
  useEffect(() => {
    const bridge = window.chrome?.webview
    if (!bridge) { setError('Откройте интерфейс через приложение MediaKnob.'); return }
    const listener: Parameters<typeof bridge.addEventListener>[1] = ({ data }) => {
      if (data.type === 'state' && data.payload) setState(data.payload)
      if (data.type === 'openSettings') setSettings(true)
      if (data.type === 'result' && !data.ok) setError(data.error ?? 'Не удалось выполнить команду')
    }
    bridge.addEventListener('message', listener); send('ready')
    return () => bridge.removeEventListener('message', listener)
  }, [])
  useEffect(() => { if (state.connection.host) setHost(state.connection.host); setMode(state.connection.mode) }, [state.connection.host, state.connection.mode])
  useEffect(() => { if (!port || !state.connection.ports.includes(port)) setPort(state.connection.port || state.connection.ports[0] || '') }, [state.connection.ports.join(','), state.connection.port, port])
  const charge=state.connection.batteryPercent
  const usb=state.connection.externalPower
  const BatteryIcon=usb ? BatteryCharging : charge==null ? Battery : charge<20 ? BatteryLow : charge<70 ? BatteryMedium : BatteryFull
  const batteryStatus=usb ? 'USB' : charge==null ? '—' : charge+' %'
  const selected = state.channels.find(c => c.id === state.selectedId), master = state.channels.find(c => c.id === 'master')
  const colors = state.mediaColors ?? '3B82F6E87987'
  const activeColor = '#' + colors.slice(0,6), mutedColor = '#' + colors.slice(6)
  const mediaCard=state.widgets?.profile.cards.find(c=>c.kind === 'media' && c.id === state.widgets?.profile.start) ?? state.widgets?.profile.cards.find(c=>c.kind === 'media')
  const [mediaSettings,setMediaSettings] = useState(false)
  const [draftColors,setDraftColors] = useState(['#3b82f6','#e87987'])
  const [savingColors,setSavingColors] = useState(false)
  const saveColors = async () => {
    setSavingColors(true)
    try {
      await sendAsync('mediaColors',{colors:draftColors.map(color=>color.slice(1)).join('').toUpperCase()})
      setMediaSettings(false)
    } catch (ex) { setError(ex instanceof Error ? ex.message : 'Не удалось сохранить цвета') }
    finally { setSavingColors(false) }
  }
  const applications = state.channels.filter(c => c.id !== 'master')
  const transport = (text: string) => send('transport', { text })
  const action = (name: string, fields = {}) => { setError(''); send(name, fields) }
  const controls = <><Button variant="ghost" size="icon" aria-label="Предыдущий трек" onClick={() => transport('previous')}><SkipBack /></Button><Button size="icon" aria-label="Пуск / пауза" onClick={() => transport('play_pause')}>{state.media.playback === 'Playing' ? <Pause /> : <Play />}</Button><Button variant="ghost" size="icon" aria-label="Следующий трек" onClick={() => transport('next')}><SkipForward /></Button></>
  const navigation = [
    { id: 'mixer', label: 'Микшер', icon: SlidersHorizontal },
    { id: 'widgets', label: 'Карточки и комнаты', icon: Monitor },
    { id: 'device', label: 'Устройство', icon: Settings2 },
    { id: 'mqtt', label: 'MQTT', icon: Network },
    { id: 'alice', label: 'Дом с Алисой', icon: HousePlug },
  ] as const
  const title = view === 'mixer' ? 'Микшер приложений' : navigation.find(item => item.id === view)?.label
  const openPage = (page: typeof view) => {
    setView(page)
    window.scrollTo({ top: 0, behavior: 'instant' })
  }
  const displayControls = <Card className="widget-broker">
    <h2>Экран и вибрация</h2>
    <Brightness value={state.connection.brightness} enabled={state.connection.connected && !state.busy} />
    <DevicePreferences connection={state.connection} busy={state.busy} />
  </Card>
  return <div className="app-shell" style={{'--volume-color':activeColor,'--mute-color':mutedColor} as CSSProperties}>
    <aside className="sidebar">
      <div className="brand"><div className="brand-icon"><AudioLines size={22} /></div><span>MediaKnob<span className="brand-sub">DESKTOP COMPANION</span></span></div>
      <nav aria-label="Разделы" className="sidebar-nav">
        {navigation.map(({ id, label, icon: Icon }) => <Button key={id} variant={view === id ? 'secondary' : 'ghost'} className="nav-button"
          aria-current={view === id ? 'page' : undefined} onClick={() => openPage(id)}><Icon />{label}</Button>)}
      </nav>
      <div className="sidebar-bottom"><span className={`status-dot ${state.connection.connected ? 'online' : ''}`} />
        <div>{state.connection.connected ? 'Устройство подключено' : 'Нет подключения'}
          <small>{state.connection.connected ? state.connection.mode.toUpperCase() : 'Управление на ПК доступно'}</small></div>
      </div>
    </aside>
    <main><header><div><div className="eyebrow">{view === 'mixer' ? 'УПРАВЛЕНИЕ ЗВУКОМ' : 'НАСТРОЙКА УСТРОЙСТВА'}</div><h1>{title}</h1></div><Button variant="outline" data-testid="settings-button" onClick={() => setSettings(true)}><Settings2 /> Настройки</Button></header>
      {(error || state.busy) && <div role="status" className="notification">{state.busy ? 'Выполняется операция…' : error}<Button size="sm" variant="ghost" onClick={() => setError('')} disabled={state.busy}>Закрыть</Button></div>}
      <div className="page-transition" hidden={view === 'mixer'}>
        <WidgetEditor page={view === 'mixer' ? 'widgets' : view} onOpenAlice={() => openPage('alice')} onOpenCards={() => openPage('widgets')}
          displayControls={displayControls} alice={state.alice} pairedWifi={state.connection.mode === 'wifi' && state.connection.paired}
          mediaColors={[activeColor,mutedColor]} settings={state.widgets} busy={state.busy} connected={state.connection.connected} />
      </div>
      {view === 'mixer' && <div className="dashboard-columns page-transition"><section className="mixer-area">
        {master && <Card className={`master-card ${selected?.id === 'master' ? 'selected-card' : ''}`} data-channel="master" data-muted={master.muted}><div className="channel-heading"><button className="channel-select" aria-label="Выбрать системный звук" onClick={() => send('select', { target: 'master' })}><div className="master-symbol"><Volume2 /></div><span><strong>Системный звук</strong><small>Основное устройство вывода</small></span></button><Badge variant="secondary">MASTER</Badge></div><div className="level-row"><Button variant="ghost" size="icon" aria-label="Звук системы" onClick={() => send('mute', { target: 'master' })}>{master.muted ? <VolumeX /> : <Volume2 />}</Button><Level channel={master} /><span className="volume-value">{master.volume ?? '—'}<small>%</small></span></div></Card>}
        <div className="section-heading"><h2>Приложения <span>{applications.length}</span></h2><span className="live-caption"><span className="status-dot online" /> В реальном времени</span></div>
        <div className="channel-grid">{applications.map(channel => <Card key={channel.id} data-channel={channel.id} data-muted={channel.muted} className={`application-card ${channel.id === selected?.id ? 'selected-card' : ''}`}><button className="app-select" aria-label={`Выбрать ${channel.name}`} onClick={() => send('select', { target: channel.id })}><img src={channel.iconUrl} alt="" /><strong>{channel.name}</strong>{channel.id === selected?.id && <CircleCheck size={16} className="selected-check" />}</button><div className="level-row"><Button variant="ghost" size="icon" aria-label={`Звук ${channel.name}`} onClick={() => send('mute', { target: channel.id })}>{channel.muted ? <VolumeX /> : <Volume2 />}</Button><Level channel={channel} /><span className="volume-value">{channel.volume ?? '—'}<small>%</small></span></div><div className="card-foot">{!channel.available ? 'Недоступно' : channel.muted ? 'Звук выключен' : channel.id === selected?.id ? 'Управляется кольцом' : 'Аудиосессия Windows'}</div></Card>)}</div>
        {!applications.length && <Card className="empty-card"><Music2 /><h3>Здесь появятся приложения</h3><p>Запустите игру, музыку или видео — активные источники звука появятся автоматически.</p></Card>}
        <Card className="now-playing"><div className="music-symbol"><Music2 /></div><div className="track-info"><div className="eyebrow">СЕЙЧАС ИГРАЕТ</div><strong>{state.media.title || 'Нет активного проигрывателя'}</strong><span>{state.media.artist || 'Запустите музыку или видео'}</span><Progress value={state.media.duration ? state.media.position / state.media.duration * 100 : 0} /><small>{time(state.media.position)} / {time(state.media.duration)}</small></div><div className="transport">{controls}</div></Card>
      </section><aside className="device-area"><Card className="device-card"><div className="section-heading"><h2>MediaKnob</h2>{state.connection.connected && <span className="battery-level" data-low={charge!=null && charge<20} title={usb ? 'Внешнее питание USB' : 'Заряд аккумулятора по напряжению'} aria-label={`Питание: ${batteryStatus}`}><BatteryIcon size={17}/>{batteryStatus}</span>}<Badge variant="outline">{state.connection.connected ? <Wifi size={12} /> : <Radio size={12} />}{state.connection.connected ? 'Онлайн' : 'Офлайн'}</Badge></div><KnobPreview selected={selected} media={state.media} card={mediaCard} color={selected?.muted ? mediaCard?.offColor || mutedColor : mediaCard?.color || activeColor} /><div className="device-source"><small>ВЫБРАННЫЙ ИСТОЧНИК</small><strong>{selected?.name ?? 'Системный звук'}</strong></div><Button variant="outline" onClick={() => {setDraftColors([activeColor,mutedColor]);setMediaSettings(true)}}><Settings2 />Настройки мультимедиа</Button></Card></aside></div>}<footer><span>{state.notice}</span><span>MediaKnob · {state.connection.firmware || '0.9.0'}</span></footer>
    </main>
    <Sheet open={mediaSettings} onOpenChange={setMediaSettings}><SheetContent className="settings-sheet"><SheetHeader>
      <SheetTitle>Настройки мультимедиа</SheetTitle><SheetDescription>Цвет шкалы громкости в микшере и на экране устройства.</SheetDescription>
    </SheetHeader><div className="settings-body media-colors">{['Звук включён','Звук выключен'].map((label,i)=>
      <label key={label}><span>{label}</span><code>{draftColors[i].toUpperCase()}</code><input aria-label={label} type="color" value={draftColors[i]}
        onChange={e=>setDraftColors(previous=>previous.map((c,index)=>index===i?e.target.value:c))}/></label>)}
      <Button disabled={savingColors} onClick={saveColors}>Сохранить цвета</Button></div></SheetContent></Sheet>
    <Sheet open={settings} onOpenChange={setSettings}><SheetContent className="settings-sheet"><SheetHeader><SheetTitle>Настройки устройства</SheetTitle><SheetDescription>Подключение, Wi-Fi и обновление устройства.</SheetDescription></SheetHeader><div className="settings-body"><Tabs defaultValue="connection"><TabsList className="w-full"><TabsTrigger value="connection">Связь</TabsTrigger><TabsTrigger value="wifi">Wi-Fi</TabsTrigger><TabsTrigger value="update">Обновление</TabsTrigger></TabsList>
      <TabsContent value="connection"><h3>Подключение к устройству</h3><div className="mode-picker"><Button variant={mode === 'wifi' ? 'secondary' : 'ghost'} onClick={() => setMode('wifi')}><Wifi /> Wi-Fi</Button><Button variant={mode === 'usb' ? 'secondary' : 'ghost'} onClick={() => setMode('usb')}><Usb /> USB</Button></div>{mode === 'wifi' ? <div className="field"><Label htmlFor="host">IP-адрес устройства</Label><Input id="host" value={host} onChange={e => setHost(e.target.value)} placeholder="192.168.1.195" /></div> : <div className="field"><Label htmlFor="port">COM-порт</Label><select id="port" value={port} onChange={e => setPort(e.target.value)}><option value="">Выберите порт</option>{state.connection.ports.map(p => <option key={p}>{p}</option>)}</select></div>}<div className="settings-actions"><Button disabled={state.busy || (mode === 'wifi' ? !host.trim() : !port)} onClick={() => action(state.connection.connected ? 'disconnect' : 'connect', { mode, host: host.trim(), port })}>{state.connection.connected ? 'Отключить' : 'Подключить'}</Button><Button variant="outline" aria-label="Обновить порты" onClick={() => action('rescan')}><RefreshCw /></Button></div><p className="help-text">{state.connection.status}</p><Separator /><p className="help-text">{state.connection.paired ? 'Сопряжение сохранено на этом компьютере.' : 'Для первого подключения откройте вкладку Wi-Fi.'}</p></TabsContent>
      <TabsContent value="wifi"><h3>Первичная настройка</h3><p className="help-text">Подключите устройство по USB и укажите сеть 2,4 ГГц.</p><div className="field"><Label htmlFor="setup-port">COM-порт</Label><select id="setup-port" value={port} onChange={e => setPort(e.target.value)}><option value="">Выберите порт</option>{state.connection.ports.map(p => <option key={p}>{p}</option>)}</select></div><div className="field"><Label htmlFor="ssid">Название сети</Label><Input id="ssid" value={ssid} maxLength={32} onChange={e => setSsid(e.target.value)} /></div><div className="field"><Label htmlFor="password">Пароль сети</Label><Input id="password" type="password" autoComplete="off" value={password} onChange={e => setPassword(e.target.value)} /></div><Button disabled={state.busy || !port || !ssid || (password.length > 0 && (password.length < 8 || password.length > 63))} onClick={() => { action('wifiConfigure', { port, ssid, password }); setPassword('') }}>Сохранить сеть и подключить</Button><Separator /><h3>Через точку доступа</h3><Button variant="outline" disabled={state.busy || !port} onClick={() => action('enableAp', { port })}>Включить точку настройки</Button><p className="help-text">Подключитесь к MediaKnob-XXXX. Пароль появится на устройстве. Откройте http://192.168.4.1:18790 и сохраните сеть.</p><div className="field"><Label htmlFor="pair-host">IP-адрес в домашней сети</Label><Input id="pair-host" value={host} onChange={e => setHost(e.target.value)} /></div><div className="field"><Label htmlFor="pair-key">Код сопряжения</Label><Input id="pair-key" type="password" autoComplete="off" maxLength={64} value={key} onChange={e => setKey(e.target.value)} /></div><Button disabled={state.busy || !host || !/^[a-fA-F0-9]{64}$/.test(key)} onClick={() => { action('wifiPair', { host: host.trim(), key }); setKey('') }}>Сопрячь устройство</Button></TabsContent>
      <TabsContent value="update"><div className="update-icon"><Download /></div><h3>Обновление по воздуху</h3><p className="help-text">Выберите файл MediaKnob.ino.bin. Во время обновления оставьте устройство включённым.</p><Badge variant="secondary">Прошивка {state.connection.firmware || '—'}</Badge><div className="settings-actions"><Button disabled={state.busy || !state.connection.connected || state.connection.mode !== 'wifi'} onClick={() => action('ota')}>Выбрать прошивку</Button></div><p className="help-text">Для OTA требуется подключение по Wi-Fi.</p></TabsContent>
    </Tabs></div></SheetContent></Sheet>
  </div>
}

