import { useEffect, useState } from 'react'
import { House, RefreshCw } from 'lucide-react'
import { Button } from '@/components/ui/button'
import { Card } from '@/components/ui/card'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import { sendAsync, type AliceAccount } from './bridge'
import { aliceDeviceIcon } from './aliceIcons'
import { aliceCatalogHomes, type AliceRoomDestinations } from './aliceImport'
import WidgetSelect from './WidgetSelect'
import { WidgetGlyph } from './WidgetAppearance'

type AliceImportSummary = { roomsAdded: number; devicesAdded: number; skipped: number; skippedRooms: number }

export default function AliceAccountPanel({ account, paired, rooms, boundDevices, previewImport, onImport }: {
  account?: AliceAccount; paired: boolean; rooms: { id: string; name: string }[]; boundDevices: Set<string>
  previewImport: (destinations: AliceRoomDestinations) => AliceImportSummary | undefined
  onImport: (destinations: AliceRoomDestinations) => void
}) {
  const [clientId, setClientId] = useState(account?.clientId ?? '')
  const [pending, setPending] = useState('')
  const [error, setError] = useState('')
  const [destinations, setDestinations] = useState<AliceRoomDestinations>({})
  useEffect(() => { setClientId(account?.clientId ?? '') }, [account?.clientId])
  const run = async (action: 'aliceConnect' | 'aliceDisconnect' | 'aliceCatalog') => {
    setPending(action)
    setError('')
    try {
      if (action === 'aliceConnect') await sendAsync(action, { clientId: clientId.trim() }, 10 * 60_000)
      else await sendAsync(action)
      if (action === 'aliceDisconnect') setDestinations({})
    } catch (failure) {
      setError(failure instanceof Error ? failure.message : 'Не удалось выполнить команду.')
    } finally { setPending('') }
  }
  if (paired && account?.connected) {
    const summary = previewImport(destinations)
    const hasImport = !!(summary?.roomsAdded || summary?.devicesAdded)
    const homes = [...aliceCatalogHomes(account)]
    const roomOptions = [
      { value: 'create', label: 'Создать группу' },
      ...rooms.map(room => ({ value: `group:${room.id}`, label: room.name })),
      { value: 'skip', label: 'Пропустить' },
    ]
    return <section id="alice-account" className="alice-catalog" aria-label="Каталог устройств Яндекса">
      <div className="alice-catalog-toolbar">
        <h2>Дома и устройства</h2>
        <Button variant="outline" size="sm" disabled={!!pending} onClick={() => run('aliceCatalog')}>
          <RefreshCw className={pending === 'aliceCatalog' ? 'animate-spin motion-reduce:animate-none' : undefined} />
          {pending === 'aliceCatalog' ? 'Обновляем…' : 'Обновить'}
        </Button>
      </div>
      {error && <p role="alert" className="notification">{error}</p>}
      {homes.length === 0 && <p className="alice-empty">Каталог пока пуст.</p>}
      {homes.map(([homeId, home], homeIndex) => <section key={homeId} className="alice-home" aria-labelledby={`alice-house-${homeIndex}`}>
        <h3 id={`alice-house-${homeIndex}`}><House size={18} aria-hidden="true" />{home.name}</h3>
        {home.rooms.length === 0 && <p className="alice-empty">В этом доме пока нет комнат и устройств.</p>}
        {home.rooms.map(([key, room], roomIndex) => {
          const id = `alice-room-${homeIndex}-${roomIndex}`
          const saved = destinations[key]
          const destination = roomOptions.some(option => option.value === saved) ? saved : 'create'
          return <Card key={key} className="alice-room" aria-labelledby={`${id}-name`}>
            <div className="alice-room-header">
              <h4 id={`${id}-name`}>{room.name}</h4>
              <div className="alice-destination">
                <Label htmlFor={`${id}-destination`}>Группа на панели</Label>
                <WidgetSelect id={`${id}-destination`} value={destination} options={roomOptions}
                  onChange={value => setDestinations(previous => ({ ...previous, [key]: value as AliceRoomDestinations[string] }))} />
              </div>
            </div>
            {room.devices.length ? <ul className="alice-device-list">
              {room.devices.map(device => <li key={device.id}>
                <span className="alice-device-icon"><WidgetGlyph id={aliceDeviceIcon(device.type)} size={17} /></span>
                <span>{device.name || 'Устройство Яндекса'}</span>
                {boundDevices.has(device.id) && <small>В карточках</small>}
              </li>)}
            </ul> : <p className="alice-empty">Нет устройств</p>}
          </Card>
        })}
      </section>)}
      <div className="alice-catalog-footer">
        <Button variant="ghost" size="sm" disabled={!!pending} onClick={() => run('aliceDisconnect')}>Отключить аккаунт</Button>
        {homes.some(([, home]) => home.rooms.length > 0) && <div className="alice-import-actions">
          {hasImport && summary && <span>Новых групп {summary.roomsAdded} · карточек {summary.devicesAdded}</span>}
          <Button disabled={!!pending || !hasImport} onClick={() => onImport(destinations)}>Добавить в черновик</Button>
        </div>}
      </div>
      {!!(summary?.skipped || summary?.skippedRooms) &&
        <p className="alice-empty">Из-за лимита останутся в каталоге комнаты ({summary.skippedRooms}) и устройства ({summary.skipped}).</p>}
    </section>
  }
  return <Card id="alice-account" className="widget-broker">
    <h3>Аккаунт «Дом с Алисой»</h3>
    {!paired ? <p className="help-text">Выберите сопряжённое устройство Wi-Fi в настройках MediaKnob.</p>
      : <>
        <div className="field"><Label htmlFor="alice-client-id">Client ID приложения Яндекса</Label>
          <Input id="alice-client-id" autoComplete="off" spellCheck={false} maxLength={32} value={clientId} onChange={event => setClientId(event.target.value.trim())} /></div>
        <details><summary>Где взять Client ID</summary>
          <p className="help-text">На oauth.yandex.ru зарегистрируйте приложение с правами просмотра и управления устройствами (iot:view и iot:control). Укажите Redirect URI <code>https://oauth.yandex.ru/verification_code</code> и скопируйте Client ID из настроек приложения.</p>
        </details>
        <div><Button variant="outline" disabled={!!pending || !/^[a-f\d]{32}$/i.test(clientId)} onClick={() => run('aliceConnect')}>Войти через Яндекс</Button></div>
        {pending === 'aliceConnect' && <p role="status">Завершите вход в браузере и введите полученный код в окне MediaKnob.</p>}
      </>}
    {error && <p role="alert" className="notification">{error}</p>}
  </Card>
}
