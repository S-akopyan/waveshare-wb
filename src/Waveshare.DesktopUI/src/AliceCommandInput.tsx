import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import type { AliceCommand, AliceValue } from './widgets'

function colorHex(command: AliceCommand) {
  let rgb = command.value
  if (command.instance === 'hsv') {
    if (!rgb || typeof rgb !== 'object' || Array.isArray(rgb)) return
    const { h, s, v } = rgb
    if (typeof h !== 'number' || typeof s !== 'number' || typeof v !== 'number') return
    const component = (offset: number) => {
      const k = (offset + h / 60) % 6
      return Math.round(255 * v / 100 * (1 - s / 100 * Math.max(0, Math.min(k, 4 - k, 1))))
    }
    rgb = (component(5) << 16) + (component(3) << 8) + component(1)
  }
  if (typeof rgb === 'number') return '#' + rgb.toString(16).padStart(6, '0')
}

function fromHex(hex: string, model: string) {
  const rgb = parseInt(hex.slice(1), 16)
  if (model === 'rgb') return rgb
  const r = rgb >> 16, g = (rgb >> 8) & 255, b = rgb & 255
  const max = Math.max(r, g, b), delta = max - Math.min(r, g, b)
  let hue = 0
  if (delta) {
    if (r === max) hue = (g - b) / delta
    else if (g === max) hue = 2 + (b - r) / delta
    else hue = 4 + (r - g) / delta
  }
  return { h: Math.round(hue * 60 + 360) % 360, s: max ? Math.round(100 * delta / max) : 0, v: Math.round(100 * max / 255) }
}

export default function AliceCommandInput({ command, bounds, onChange }: {
  command: AliceCommand; bounds?: { min?: number; max?: number; step?: number }; onChange: (value: AliceValue) => void
}) {
  if (command.type === 'color_setting' && ['rgb', 'hsv'].includes(command.instance)) {
    return <div className="widget-custom-color"><Label htmlFor="alice-command-color">Цвет устройства</Label>
      <input id="alice-command-color" type="color" value={colorHex(command)} onChange={e => onChange(fromHex(e.target.value, command.instance))} /></div>
  }
  const kelvin = command.type === 'color_setting' && command.instance === 'temperature_k'
  if ((!kelvin && command.type !== 'range') || typeof command.value !== 'number') return null
  const min = bounds?.min ?? (kelvin ? 1 : undefined)
  const max = bounds?.max
  const step = bounds?.step ?? (kelvin ? 1 : undefined)
  return <div className="field"><Label htmlFor="alice-command-number">{kelvin ? 'Цветовая температура, К' : 'Значение команды'}</Label>
    <Input id="alice-command-number" type="number" key={JSON.stringify(command)} defaultValue={command.value} min={min} max={max} step={step ?? 'any'}
      onBlur={e => {
        const input = e.currentTarget
        let n = input.valueAsNumber
        if (!Number.isFinite(n)) { input.value = String(command.value); return }
        n = Math.min(max ?? Infinity, Math.max(min ?? -Infinity, n))
        if (step && step > 0) {
          const origin = min ?? 0
          let steps = Math.round((n - origin) / step)
          if (max != null) steps = Math.min(steps, Math.floor((max - origin) / step + 1e-10))
          n = Number((origin + steps * step).toPrecision(15))
        }
        input.value = String(n)
        onChange(n)
      }} /></div>
}
