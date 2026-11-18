import { useEffect, useRef, useState } from 'react'
import { Button } from '@/components/ui/button'
import { Card } from '@/components/ui/card'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import { sendAsync, type AliceAccount } from './bridge'

type AliceImportSummary = { roomsAdded: number; devicesAdded: number; skipped: number; skippedRooms: number }

export default function AliceAccountPanel({ account, paired, previewImport, onImport }: {
  account?: AliceAccount; paired: boolean; previewImport: () => AliceImportSummary | undefined; onImport: () => void
}) {
  const [clientId, setClientId] = useState(account?.clientId ?? '')
  const [pending, setPending] = useState('')
  const [error, setError] = useState('')
  const [importOpen, setImportOpen] = useState(false)
  const dialog = useRef<HTMLDialogElement>(null)
  const importSummary = importOpen ? previewImport() : undefined
  useEffect(() => { setClientId(account?.clientId ?? '') }, [account?.clientId])
  useEffect(() => {
    if (importOpen && account?.connected && !dialog.current?.open) dialog.current?.showModal()
    if (!importOpen && dialog.current?.open) dialog.current.close()
  }, [importOpen, account?.connected])
  const run = async (action: 'aliceConnect' | 'aliceDisconnect' | 'aliceCatalog') => {
    setPending(action)
    setError('')
    try {
      if (action === 'aliceConnect') {
        await sendAsync(action, { clientId: clientId.trim() }, 10 * 60_000)
        setImportOpen(true)
      }
      else await sendAsync(action)
    } catch (failure) {
      setError(failure instanceof Error ? failure.message : 'Не удалось выполнить команду.')
    } finally { setPending('') }
  }
  return <Card id="alice-account" className="widget-broker">
    <h3>Аккаунт «Дом с Алисой»</h3>
    {!paired ? <p className="help-text">Выберите сопряжённое устройство Wi-Fi в настройках MediaKnob.</p>
      : account?.connected ? <>
        <p>Аккаунт подключён · устройств {account.devices.length} · сценариев {account.scenarios.length}</p>
        <div className="flex flex-wrap gap-2">
          <Button variant="outline" disabled={!!pending} onClick={() => setImportOpen(true)}>Импортировать комнаты и устройства</Button>
          <Button variant="outline" disabled={!!pending} onClick={() => run('aliceCatalog')}>{pending === 'aliceCatalog' ? 'Обновление…' : 'Обновить каталог'}</Button>
          <Button variant="ghost" disabled={!!pending} onClick={() => run('aliceDisconnect')}>Отключить аккаунт</Button>
        </div>
      </> : <>
        <div className="field"><Label htmlFor="alice-client-id">Client ID приложения Яндекса</Label>
          <Input id="alice-client-id" autoComplete="off" spellCheck={false} maxLength={32} value={clientId} onChange={event => setClientId(event.target.value.trim())} /></div>
        <details><summary>Где взять Client ID</summary>
          <p className="help-text">На oauth.yandex.ru зарегистрируйте приложение с правами просмотра и управления устройствами (iot:view и iot:control). Укажите Redirect URI <code>https://oauth.yandex.ru/verification_code</code> и скопируйте Client ID из настроек приложения.</p>
        </details>
        <div><Button variant="outline" disabled={!!pending || !/^[a-f\d]{32}$/i.test(clientId)} onClick={() => run('aliceConnect')}>Войти через Яндекс</Button></div>
        {pending === 'aliceConnect' && <p role="status">Завершите вход в браузере и введите полученный код в окне MediaKnob.</p>}
      </>}
    {error && <p role="alert" className="notification">{error}</p>}
    <dialog ref={dialog} className="alice-import-dialog" aria-labelledby="alice-import-heading" onClose={() => setImportOpen(false)}>
      <h3 id="alice-import-heading">Импортировать комнаты и устройства?</h3>
      {importSummary && (importSummary.roomsAdded || importSummary.devicesAdded
        ? <p>Будет добавлено {importSummary.roomsAdded} групп комнат и {importSummary.devicesAdded} карточек с привязкой к Яндексу.</p>
        : <p>{importSummary.skipped || importSummary.skippedRooms ? 'В профиле не хватает места для импорта.' : 'Все комнаты и устройства из каталога уже добавлены.'}</p>)}
      {!!importSummary && !!(importSummary.skipped || importSummary.skippedRooms) &&
        <p>Из-за лимита останутся в каталоге {importSummary.skippedRooms} комнат и {importSummary.skipped} устройств.</p>}
      <div className="flex flex-wrap justify-end gap-2">
        <Button variant="outline" onClick={() => setImportOpen(false)}>Пропустить</Button>
        <Button disabled={!importSummary || !(importSummary.roomsAdded || importSummary.devicesAdded)} onClick={() => {
          setImportOpen(false)
          onImport()
        }}>Импортировать и сохранить</Button>
      </div>
    </dialog>
  </Card>
}
