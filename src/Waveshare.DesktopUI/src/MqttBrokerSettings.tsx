import { Button } from '@/components/ui/button'
import { Card } from '@/components/ui/card'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import { type WidgetSettings } from './widgets'

export type BrokerDraft = WidgetSettings['broker'] & { password: string; clearPassword: boolean }

export default function MqttBrokerSettings({ broker, onChange }: {
  broker: BrokerDraft
  onChange: (changes: Partial<BrokerDraft>) => void
}) {
  return <Card className="widget-broker">
    <h2>Подключение к MQTT-брокеру</h2>
    <div className="widget-profile-fields">
      <div className="field"><Label htmlFor="broker-host">Адрес брокера</Label>
        <Input id="broker-host" placeholder="192.168.1.10" value={broker.host} onChange={event => onChange({ host: event.target.value })} /></div>
      <div className="field"><Label htmlFor="broker-port">Порт MQTT</Label>
        <Input id="broker-port" type="number" min={1} max={65535} value={Number.isFinite(broker.port) ? broker.port : ''}
          onChange={event => onChange({ port: event.target.valueAsNumber })} /></div>
      <div className="field"><Label htmlFor="broker-user">Пользователь MQTT</Label>
        <Input id="broker-user" autoComplete="off" value={broker.username} onChange={event => onChange({ username: event.target.value })} /></div>
      <div className="field"><Label htmlFor="broker-password">Пароль MQTT</Label>
        <Input id="broker-password" type="password" autoComplete="off"
          placeholder={broker.passwordSet && !broker.clearPassword ? 'Пароль сохранён' : ''}
          value={broker.password} onChange={event => onChange({ password: event.target.value, clearPassword: false })} /></div>
    </div>
    {broker.passwordSet && <div><Button variant="outline" size="sm" onClick={() => onChange({ password: '', clearPassword: !broker.clearPassword })}>
      {broker.clearPassword ? 'Оставить сохранённый пароль' : 'Удалить сохранённый пароль'}
    </Button></div>}
  </Card>
}
