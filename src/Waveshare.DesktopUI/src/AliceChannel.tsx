import { Fingerprint, Gauge, Hand, SlidersHorizontal } from 'lucide-react'
import { Label } from '@/components/ui/label'
import { Switch } from '@/components/ui/switch'
import type { AliceAccount, AliceDevice, AliceRange } from './bridge'
import type { AliceBinding, AliceCommand, AliceProperty, WidgetCard } from './widgets'
import WidgetSelect from './WidgetSelect'
import AliceCommandInput from './AliceCommandInput'

const rangeNames: Record<string, string> = {
  brightness: 'Яркость', temperature: 'Температура', open: 'Открытие', volume: 'Громкость',
  humidity: 'Влажность', channel: 'Канал', thermostat: 'Термостат',
}
const rangeFields = (range?: AliceRange) => range
  ? { min: range.min, max: range.max, step: range.step, unit: range.unit }
  : { min: 0, max: 100, step: 1, unit: '' }

const commandKey = ({ type, instance, value }: AliceCommand) => JSON.stringify([type, instance, value])
const propertyKey = ({ type, instance }: AliceProperty) => JSON.stringify([type, instance])
const hasControls = (device: AliceDevice) => device.toggle || device.ranges.length > 0 || !!device.commands?.length
const unsupportedLabel = (item: string) => /^(?:devices\.capabilities\.)?video_stream(?:$| · )/.test(item)
  ? 'Видеопоток камеры (просмотр на панели недоступен)' : item
function customCommandLabel(command: AliceCommand) {
  if (command.type === 'color_setting') {
    if (command.instance === 'rgb' || command.instance === 'hsv') return 'Свой цвет устройства'
    if (command.instance === 'temperature_k') return `${command.value} К`
  }
  return `${rangeNames[command.instance] ?? command.instance} · ${command.value}`
}
function withSaved(options: { value: string; label: string }[], value?: string, fallback = `Сохранено · ${value}`) {
  if (!value || options.some(option => option.value === value)) return options
  return [...options, { value, label: fallback }]
}

export default function AliceChannel({ binding, sensor, account, onChange, onOpenAccount }: {
  binding: AliceBinding; sensor: boolean; account?: AliceAccount; onChange: (fields: Partial<WidgetCard>) => void; onOpenAccount: () => void
}) {
  const devices = account?.connected ? account.devices : []
  const scenarios = account?.connected ? account.scenarios : []
  const selected = devices.find(device => device.id === binding.deviceId)
  const range = selected?.ranges.find(item => item.instance === binding.range)
  const commands = selected?.commands ?? []
  const properties = selected?.properties ?? []
  const command = binding.tapCommand
  const commandBounds = commands.find(item => item.type === command?.type && item.instance === command.instance)
  const numericBounds = commandBounds ?? selected?.ranges.find(item => command?.type === 'range' && item.instance === command.instance)
  const property = binding.property
  const readOnly = (deviceId: string, reading?: AliceProperty): AliceBinding => ({
    deviceId, property: reading && { type: reading.type, instance: reading.instance, unit: reading.unit }, statusOnly: !reading || undefined,
  })
  const toggleLabel = selected?.powerButton || binding.powerButton ? 'Кнопка питания ТВ' : 'Включать и выключать устройство'
  return <>
    <div className="field"><Label htmlFor="alice-card-type">Тип устройства</Label>
      <WidgetSelect id="alice-card-type" value={sensor ? 'sensor' : 'control'}
        options={[{ value: 'control', label: 'Управление' }, { value: 'sensor', label: 'Датчик' }]}
        onChange={mode => mode === 'sensor'
          ? onChange({ sensor: { decimals: 1 }, alice: readOnly(binding.deviceId, property ?? properties[0]) })
          : onChange({ sensor: undefined })} /></div>
    <div className="field"><Label htmlFor="alice-device">Устройство в Доме с Алисой</Label>
      <WidgetSelect id="alice-device" value={binding.deviceId}
        options={withSaved([{ value: '', label: 'Выберите устройство' }, ...devices.map(device => ({ value: device.id, label: [device.room, device.name].filter(Boolean).join(' · ') }))], binding.deviceId)}
        onChange={id => {
          const device = devices.find(item => item.id === id)
          if (sensor) { onChange({ alice: readOnly(id, device?.properties?.[0]) }); return }
          const firstRange = device?.ranges[0]
          const statusOnly = device && !hasControls(device) && !device.properties?.length || undefined
          onChange({ alice: { deviceId: id, range: firstRange?.instance, relative:firstRange?.relative || undefined, powerButton:device?.powerButton || undefined, toggle: device?.toggle || undefined, statusOnly, holdScenario: binding.holdScenario }, ...rangeFields(firstRange) })
        }} />
      {(!account?.connected || devices.length === 0) && <p className="help-text">
        <button type="button" className="text-primary underline underline-offset-2" onClick={onOpenAccount}>
          {account?.connected ? 'Открыть каталог Алисы' : 'Подключить аккаунт Яндекса'}
        </button>
      </p>}
      {selected && !hasControls(selected) && <p className="help-text">{properties.length ? 'Устройство передаёт показания. Выберите, что вывести на экран.' : 'Карточка может показывать, доступно ли устройство. Для долгого удержания можно выбрать сценарий.'}</p>}
      {!!selected?.unsupported?.length && <p className="help-text">Недоступно для карточки: {selected.unsupported.map(unsupportedLabel).join(', ')}</p>}
    </div>
    {binding.deviceId && <>
      {!sensor && <><section className="widget-control-section"><h3><SlidersHorizontal />Поворот кольца</h3>
        <div className="field"><Label htmlFor="alice-range">Параметр устройства</Label>
          <WidgetSelect id="alice-range" value={binding.range ?? ''}
            options={withSaved([{ value: '', label: 'Без действия' }, ...(selected?.ranges ?? []).map(item => ({ value: item.instance, label: rangeNames[item.instance] ?? item.instance }))], binding.range)}
            onChange={instance => onChange({ alice: { ...binding, range: instance || undefined, relative:selected?.ranges.find(item=>item.instance===instance)?.relative || undefined }, ...rangeFields(selected?.ranges.find(item => item.instance === instance)) })} /></div>
        {range && <p className="help-text">{range.relative ? 'Поворот изменяет параметр пошагово.' : `${range.min}–${range.max} ${range.unit} · шаг устройства ${range.step} ${range.unit}`}</p>}
      </section>
      <section className="widget-control-section"><h3><Fingerprint />Касание экрана</h3>
        {commands.length || command ? <div className="field"><Label htmlFor="alice-command">Команда касания</Label>
          <WidgetSelect id="alice-command" value={command ? commandKey(command) : binding.toggle ? 'toggle' : ''}
            options={withSaved([{ value: '', label: 'Без действия' }, ...(selected?.toggle || binding.toggle ? [{ value: 'toggle', label: toggleLabel }] : []),
              ...commands.map(item => ({ value: commandKey(item), label: item.label }))], command && commandKey(command), command && customCommandLabel(command))}
            onChange={key => {
              const item = commands.find(item => commandKey(item) === key)
              onChange({ alice: { ...binding, toggle: key === 'toggle' || undefined, powerButton: key === 'toggle' && (selected?.powerButton ?? binding.powerButton) || undefined,
                tapCommand: item && { type: item.type, instance: item.instance, value: item.value } } })
            }} />
          {command && <AliceCommandInput command={command} bounds={numericBounds}
            onChange={value => onChange({ alice: { ...binding, tapCommand: { ...command, value } } })} />}</div>
          : <div className="flex items-center gap-3"><Switch id="alice-toggle" checked={!!binding.toggle} disabled={!binding.toggle && !selected?.toggle}
            onCheckedChange={checked => onChange({ alice: { ...binding, toggle: checked || undefined, powerButton: checked && (selected?.powerButton ?? binding.powerButton) || undefined } })} /><Label htmlFor="alice-toggle">{toggleLabel}</Label></div>}
      </section></>}
      <section className="widget-control-section"><h3><Gauge />Показание на экране</h3>
        <div className="field"><Label htmlFor="alice-property">Свойство устройства</Label>
          <WidgetSelect id="alice-property" value={property ? propertyKey(property) : binding.statusOnly ? 'status' : ''}
            options={withSaved([...(sensor ? [] : [{ value: '', label: 'Без показания' }]), { value: 'status', label: 'Доступность устройства' }, ...properties.map(item => ({ value: propertyKey(item), label: [item.label, item.unit].filter(Boolean).join(' · ') }))],
              property && propertyKey(property), property && `Сохранено · ${property.instance}`)}
            onChange={key => {
              const item = properties.find(item => propertyKey(item) === key)
              onChange({ alice: sensor ? readOnly(binding.deviceId, item) : { ...binding, statusOnly: key === 'status' || undefined, property: item && { type: item.type, instance: item.instance, unit: item.unit } } })
            }} /></div>
      </section>
      {!sensor && <section className="widget-control-section"><h3><Hand />Долгое удержание</h3>
        <div className="field"><Label htmlFor="alice-scenario">Сценарий Яндекса</Label>
          <WidgetSelect id="alice-scenario" value={binding.holdScenario ?? ''}
            options={withSaved([{ value: '', label: 'Без действия' }, ...scenarios.map(item => ({ value: item.id, label: item.name }))], binding.holdScenario)}
            onChange={id => onChange({ alice: { ...binding, holdScenario: id || undefined } })} /></div>
      </section>}
    </>}
  </>
}
