import { useEffect, useState } from 'react'
import { Button } from '@/components/ui/button'
import { Card } from '@/components/ui/card'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import { sendAsync, type AliceAccount } from './bridge'

export default function AliceAccountPanel({ account, paired }: { account?: AliceAccount; paired: boolean }) {
  const [clientId, setClientId] = useState(account?.clientId ?? '')
  const [pending, setPending] = useState('')
  const [error, setError] = useState('')
  useEffect(() => { setClientId(account?.clientId ?? '') }, [account?.clientId])
  const run = async (action: 'aliceConnect' | 'aliceDisconnect' | 'aliceCatalog') => {
    setPending(action)
    setError('')
    try {
      if (action === 'aliceConnect') await sendAsync(action, { clientId: clientId.trim() }, 10 * 60_000)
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
  </Card>
}
