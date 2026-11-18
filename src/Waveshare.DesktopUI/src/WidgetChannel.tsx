import { SlidersHorizontal, Fingerprint, Hand } from 'lucide-react'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import WidgetSelect from './WidgetSelect'
import AliceChannel from './AliceChannel'
import { aliceDeviceIcon } from './aliceIcons'
import type { AliceAccount } from './bridge'
import { type MqttBinding, type WidgetCard } from './widgets'

export function bindingFor(card: WidgetCard): MqttBinding {
  if (card.mqtt) return card.mqtt
  const state = card.device && card.control ? `/devices/${card.device}/controls/${card.control}` : ''
  const command = state ? `${state}/on` : ''
  if (card.kind === 'scenario') return command ? { tapMode: 'action', onTopic: command } : {}
  return { rangeState: state, rangeCommand: command, tapMode: card.kind === 'light' && command ? 'range' : 'none' }
}

export default function WidgetChannel({ card, encoderStep, account, onChange }: {
  card: WidgetCard; encoderStep: number; account?: AliceAccount; onChange: (fields: Partial<WidgetCard>) => void
}) {
  const mqtt = bindingFor(card)
  const demo = card.demoInitialOn != null
  const tap = mqtt.tapMode ?? 'none'
  const switchOnly = (mqtt.controlType ?? (tap === 'toggle' && !mqtt.rangeState && !mqtt.rangeCommand ? 'switch' : 'range')) === 'switch'
  const toggleFields = () => {
    const command = mqtt.onTopic || mqtt.rangeCommand || ''
    const state=mqtt.tapState || mqtt.rangeState
    return { tapMode:'toggle' as const, onTopic:command, tapState:state,
      commandState:mqtt.commandState ?? Boolean(command && !state) }
  }
  const mediaActions = [{value:'play_pause',label:'Воспроизведение / пауза'}, {value:'mute',label:'Включить / выключить звук'},
    {value:'previous',label:'Предыдущий трек'}, {value:'next',label:'Следующий трек'}, {value:'none',label:'Без действия'}]
  const setMqtt = (fields: Partial<MqttBinding>) => onChange({ mqtt: { ...mqtt, ...fields } })
  const topicField = (key: 'rangeState' | 'rangeCommand' | 'tapState' | 'onTopic' | 'offTopic' | 'holdTopic', label: string, placeholder: string) =>
    <div className="field"><Label htmlFor={key}>{label}</Label><Input id={key} spellCheck={false} placeholder={placeholder}
      value={mqtt[key] ?? ''} onChange={e => setMqtt({ [key]: e.target.value || undefined })} /></div>
  const payloadField = (key: 'onPayload' | 'offPayload' | 'onState' | 'offState' | 'holdPayload', label: string, fallback: string) =>
    <div className="field"><Label htmlFor={key}>{label}</Label><textarea id={key} spellCheck={false} rows={2}
      value={mqtt[key] ?? fallback} onChange={e => setMqtt({ [key]: e.target.value })} /></div>

  return <div className="widget-channel">
    <div className="field"><Label htmlFor="card-source">Источник</Label><WidgetSelect id="card-source" value={demo ? 'demo' : card.alice ? 'alice' : card.kind === 'media' ? 'media' : 'mqtt'}
      options={[{ value: 'mqtt', label: 'Устройство MQTT' }, { value: 'media', label: 'Мультимедиа ПК' }, { value: 'alice', label: 'Дом с Алисой' }, { value: 'demo', label: 'Демонстрация' }]}
      onChange={source => {
        if (source === 'demo') onChange({ kind: 'light', demoInitialOn: true, alice: undefined, mqtt: undefined, device: '', control: '', mediaTap: undefined, mediaHold: undefined })
        else if (source === 'alice') onChange({ kind: 'light', demoInitialOn: undefined, alice: { deviceId: '' }, device: '', control: '', mqtt: undefined,
          mediaTap: undefined, mediaHold: undefined, min: 0, max: 100, step: 1, unit: '' })
        else if (source === 'media') onChange({ kind: 'media', demoInitialOn: undefined, alice: undefined, device: '', control: '', mqtt: undefined, stepPercent: undefined, step: 1, min: 0, max: 100 })
        else onChange({ kind: 'light', demoInitialOn: undefined, alice: undefined, icon: card.icon === 'music' ? 'light' : card.icon, device: '', control: '', mqtt: {} })
      }} /></div>
    {demo && <div className="field"><Label htmlFor="demo-state">Начальное состояние</Label>
      <WidgetSelect id="demo-state" value={card.demoInitialOn ? 'on' : 'off'}
        options={[{ value: 'on', label: 'Включено' }, { value: 'off', label: 'Выключено' }]}
        onChange={state => onChange({ demoInitialOn: state === 'on' })} /></div>}
    {card.alice && <AliceChannel binding={card.alice} account={account} onChange={fields => {
      const nextDevice = account?.devices.find(device => device.id === fields.alice?.deviceId)
      const previousDevice = account?.devices.find(device => device.id === card.alice?.deviceId)
      const defaultIcon = card.icon === 'light' || card.icon === 'music' || card.icon === aliceDeviceIcon(previousDevice?.type)
      onChange(nextDevice && nextDevice.id !== card.alice?.deviceId && defaultIcon && !card.artData
        ? { ...fields, icon: aliceDeviceIcon(nextDevice.type) }
        : fields)
    }} />}
    {card.kind === 'media' && <section className="widget-control-section widget-profile-fields">{(['mediaTap','mediaHold'] as const).map(key =>
      <div key={key} className="field"><Label htmlFor={key}>{key === 'mediaTap' ? 'Касание экрана' : 'Долгое удержание'}</Label>
        <WidgetSelect id={key} value={card[key] ?? (key === 'mediaTap' ? 'play_pause' : 'mute')} options={mediaActions} onChange={value => onChange({[key]:value})}/></div>)}</section>}
    {card.kind !== 'media' && !card.alice && !demo && <>
      <div className="field"><Label htmlFor="mqtt-control-type">Тип устройства</Label>
        <WidgetSelect id="mqtt-control-type" value={switchOnly ? 'switch' : 'range'}
          options={[{value:'range',label:'Регулятор'}, {value:'switch',label:'Выключатель (Вкл / Выкл)'}]}
          onChange={type => setMqtt(type === 'switch' ? {controlType:'switch',...toggleFields()} : {controlType:'range'})} />
      </div>
      {!switchOnly && <section className="widget-control-section channel-range"><h3><SlidersHorizontal />Поворот кольца</h3><div className="channel-topic-pair">
        {topicField('rangeState', 'Топик числового состояния', '/devices/устройство/controls/канал')}
        {topicField('rangeCommand', 'Топик команды поворота', '/devices/устройство/controls/канал/on')}
        </div><div className="widget-range-fields">
          {(['min', 'max'] as const).map(key => <div className="field" key={key}>
            <Label htmlFor={key}>{key === 'min' ? 'Минимум' : 'Максимум'}</Label>
            <Input type="number" step="any" id={key} value={Number.isFinite(card[key]) ? card[key] : ''}
              onChange={e => onChange({ [key]: e.target.valueAsNumber, mqtt })} />
          </div>)}
          <div className="field"><Label htmlFor="card-unit">Единица</Label><Input id="card-unit" maxLength={8}
            value={card.unit} onChange={e => onChange({ unit: e.target.value })} /></div>
        </div>
        <div className="widget-profile-fields">
          <div className="field"><Label htmlFor="card-step-mode">Шаг энкодера</Label><WidgetSelect id="card-step-mode"
            value={card.stepPercent == null ? 'global' : 'local'}
            options={[{ value: 'global', label: `Общий · ${encoderStep} %` }, { value: 'local', label: 'Свой для карточки' }]}
            onChange={mode => onChange({ stepPercent: mode === 'local' ? encoderStep : undefined })} /></div>
          {card.stepPercent != null && <div className="field"><Label htmlFor="card-step-percent">Свой шаг, % диапазона</Label>
            <Input id="card-step-percent" type="number" min={0.01} max={100} step="any" value={Number.isFinite(card.stepPercent) ? card.stepPercent : ''}
              onChange={e => onChange({ stepPercent: e.target.valueAsNumber })} /></div>}
          <div className="field"><Label htmlFor="card-quantum">Округление значения</Label>
            <Input id="card-quantum" type="number" min={0} step="any" placeholder="Без округления"
              value={Number.isFinite(mqtt.quantum) ? mqtt.quantum : ''} onChange={e => setMqtt({ quantum: e.target.value === '' ? undefined : e.target.valueAsNumber })} /></div>
        </div>
      </section>}
      <section className="widget-control-section">
        <h3><Fingerprint />Касание экрана</h3>
        {<div className="field"><Label htmlFor="tap-mode">Действие</Label><WidgetSelect id="tap-mode" value={tap}
          options={[{ value: 'none', label: 'Без действия' }, { value: 'toggle', label: 'Включить / выключить' },
            { value: 'action', label: 'Отправить сообщение' }, { value: 'range', label: 'Переключать значение канала' }].filter(option => !switchOnly || option.value !== 'range')}
          onChange={mode => setMqtt(mode === 'toggle' ? toggleFields() : { tapMode: mode as MqttBinding['tapMode'] })} /></div>}
        {tap === 'range' && <p className="help-text">При значении {card.min} касание установит {card.max}{card.unit}. При значении выше {card.min} — вернёт к {card.min}{card.unit}.</p>}
        {tap === 'toggle' && <>
          <div className="field"><Label htmlFor="switch-feedback">Источник состояния</Label><WidgetSelect id="switch-feedback"
            value={mqtt.commandState ? 'command' : 'mqtt'} options={[{value:'mqtt',label:'Топик MQTT'},{value:'command',label:'Последняя команда с экрана'}]}
            onChange={v=>setMqtt({commandState:v==='command',tapState:v==='command' ? undefined : mqtt.tapState})}/></div>
          {!mqtt.commandState && <>{topicField('tapState', 'Топик состояния Вкл / Выкл', '/devices/устройство/controls/выключатель')}
          <div className="widget-profile-fields">
            {payloadField('onState', 'Состояние «Включено»', '1')}
            {payloadField('offState', 'Состояние «Выключено»', '0')}
          </div></>}
        </>}
        {(tap === 'toggle' || tap === 'action') && <>
          {topicField('onTopic', tap === 'toggle' ? 'Топик включения' : 'Топик команды касания', '/devices/устройство/controls/канал/on')}
          {payloadField('onPayload', tap === 'toggle' ? 'Сообщение включения' : 'Сообщение', '1')}
        </>}
        {tap === 'toggle' && <>
          {topicField('offTopic', 'Топик выключения', 'Использовать топик включения')}
          {payloadField('offPayload', 'Сообщение выключения', '0')}
        </>}
      </section>
      <section className="widget-control-section">
        <h3><Hand />Долгое удержание</h3>
        <div className="field"><Label htmlFor="hold-mode">Действие удержания</Label><WidgetSelect id="hold-mode"
          value={mqtt.holdPayload != null || mqtt.holdTopic ? 'action' : 'none'}
          options={[{ value: 'none', label: 'Без действия' }, { value: 'action', label: 'Отправить сообщение' }]}
          onChange={mode => setMqtt(mode === 'none' ? { holdPayload: undefined, holdTopic: undefined } : { holdPayload: '1' })} /></div>
        {(mqtt.holdPayload != null || mqtt.holdTopic) && <>
          {topicField('holdTopic', 'Топик команды удержания', '/devices/устройство/controls/канал/on')}
          {payloadField('holdPayload', 'Сообщение удержания', '1')}
        </>}
      </section>
    </>}
  </div>
}
