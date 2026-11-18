import { useState } from 'react'
import { decodeIcon, importIcon } from './importIcon'
import catalog from './widget-icons.json'
import type { WidgetCard } from './widgets'
import { Input } from '@/components/ui/input'
import { Label } from '@/components/ui/label'
import WidgetSelect from './WidgetSelect'

const visualKind = (card: WidgetCard): WidgetCard['kind'] => {
  if (['light', 'sun'].includes(card.icon)) return 'light'
  if (['thermometer', 'fan'].includes(card.icon)) return 'climate'
  if (['music', 'speaker'].includes(card.icon)) return 'media'
  if (card.icon === 'scene') return 'scenario'
  return card.kind
}
export const widgetIconId = (card: WidgetCard) => {
  if (catalog.some(g => g.id === card.icon)) return card.icon
  const kind = visualKind(card)
  if (card.kind === 'group') return kind === 'light' ? 'i-lights' : 'i-folder'
  return ({ group: 'i-folder', light: 'i-desk-lamp', climate: 'i-thermometer', scenario: 'i-scene', media: 'i-music' } as const)[kind]
}
export const widgetColor = (card: WidgetCard) => {
  if (/^#[0-9a-f]{6}$/i.test(card.color ?? '')) return card.color!
  return ({ group: '#7C3AED', light: '#D97706', climate: '#0891B2', scenario: '#DB2777', media: '#2563EB' } as const)[visualKind(card)]
}
export function WidgetGlyph({ id, size = 24, data }: { id: string; size?: number; data?: string }) {
  const glyph = catalog.find(g => g.id === id) ?? catalog[catalog.length - 1]
  const strokes = data ? decodeIcon(data) : glyph.strokes
  const points = strokes.flat(), xs = points.map(p => p[0]), ys = points.map(p => p[1])
  const x = 24 - (Math.min(...xs) + Math.max(...xs)) / 2, y = 24 - (Math.min(...ys) + Math.max(...ys)) / 2
  return <svg data-widget-icon={data ? 'custom' : glyph.id} width={size} height={size} viewBox="0 0 48 48" fill="none" stroke="currentColor" strokeWidth="2.333333" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true"><g transform={`translate(${x} ${y})`}>{strokes.map((line, i) => <polyline key={i} points={line.map(p => p.join(',')).join(' ')} />)}</g></svg>
}
const palette = [
  ['Янтарный', '#D97706'], ['Оранжевый', '#F97316'], ['Красный', '#EF4444'], ['Розовый', '#F43F5E'],
  ['Фуксия', '#DB2777'], ['Фиолетовый', '#7C3AED'], ['Лавандовый', '#A78BFA'], ['Синий', '#3B82F6'],
  ['Голубой', '#0EA5E9'], ['Циан', '#0891B2'], ['Бирюзовый', '#14B8A6'], ['Зелёный', '#22C55E'],
  ['Лайм', '#84CC16'], ['Жёлтый', '#EAB308'], ['Песочный', '#A16207'], ['Коричневый', '#92400E'],
  ['Стальной', '#64748B'], ['Графит', '#52525B'], ['Серебристый', '#A1A1AA'], ['Белый', '#E4E4E7'],
]
const categories = ['Все', ...new Set(catalog.map(g => g.category))].map(label => ({ value: label, label }))

export default function WidgetAppearance({ card, onChange, mediaColors }: { mediaColors?: string[]; card: WidgetCard; onChange: (change: Partial<WidgetCard>) => void }) {
  const [query, setQuery] = useState(''), [category, setCategory] = useState('Все')
  const [editOff, setEditOff] = useState(false)
  const stateful = card.kind !== 'group'
  const off = stateful && editOff
  const [uploadError,setUploadError]=useState('')
  const selected = off && card.offIcon ? card.offIcon : widgetIconId(card)
  const data=off ? card.offArtData ?? (card.offIcon ? undefined : card.artData) : card.artData
  const pickIcon=(id:string) => onChange(off ? {offIcon:id,offArtData:undefined} : {icon:id,artData:undefined})
  const onColor = card.color || (card.kind === 'media' && mediaColors?.[0]) || widgetColor(card)
  const offColor = card.offColor || (card.kind === 'media' && mediaColors?.[1]) || '#52525B'
  const color = off ? offColor : onColor
  const pickColor = (hex: string) => onChange(off ? { offColor: hex } : { color: hex })
  const icons = catalog.filter(g => (category === 'Все' || g.category === category) && `${g.label} ${g.category}`.toLocaleLowerCase('ru').includes(query.toLocaleLowerCase('ru')))
  return <section className="widget-appearance" aria-label="Оформление карточки">
    <div className="widget-appearance-heading"><h3>Значок и цвет</h3></div>
      {stateful ? <div className="widget-state-picker" role="group" aria-label="Состояние карточки">{[false,true].map(inactive =>
        <button type="button" key={String(inactive)} aria-pressed={off===inactive} onClick={() => setEditOff(inactive)}>
          <i style={{background: inactive ? offColor : onColor}} />{card.kind === 'media' ? (inactive ? 'Без звука' : 'Со звуком') : (inactive ? 'Выключено' : 'Включено')}
        </button>)}</div> : null}
    <div className="widget-appearance-summary">
      <div data-testid="widget-appearance-preview" className="widget-appearance-preview" style={{ background: `linear-gradient(155deg, ${color}, color-mix(in srgb, ${color} 70%, black))` }}><WidgetGlyph id={selected} data={data} size={36} /></div>
      <strong>{data ? 'Свой значок' : catalog.find(g => g.id === selected)?.label}</strong>
    </div>
    <div className="widget-profile-fields">
      <div className="field"><Label htmlFor="icon-search">Поиск значка</Label><Input id="icon-search" value={query} onChange={e => setQuery(e.target.value)} placeholder="Свет, шторы, розетка…" /></div>
      <div className="field"><Label htmlFor="icon-category">Категория значков</Label><WidgetSelect id="icon-category" value={category} options={categories} onChange={setCategory} /></div>
    </div>
    {<div className="widget-icon-grid" aria-label="Набор значков"><button type="button" className="widget-icon-option" aria-label="Добавить SVG" title="Контурный SVG до 32 КБ, до 8 линий" onClick={() => document.getElementById('import-icon')?.click()}><span style={{fontSize:26}}>＋</span></button>{icons.map(g => <button key={g.id} type="button" title={g.label} aria-label={`Значок: ${g.label}`} aria-pressed={!data && selected === g.id} className="widget-icon-option" onClick={() => pickIcon(g.id)}><WidgetGlyph id={g.id} size={28} /><span>{g.label}</span></button>)}</div>}
    <input id="import-icon" aria-label="Загрузить свой значок" hidden type="file" accept=".svg,image/svg+xml" onChange={async event=>{
        const file=event.target.files?.[0];event.target.value='';if(!file)return
        setUploadError('')
        try{const encoded=await importIcon(file);onChange(off ? {offArtData:encoded,offIcon:undefined} : {artData:encoded})}
        catch(error){setUploadError(error instanceof Error ? error.message : 'Не удалось прочитать SVG.')}
      }}/>

      {uploadError && <span role="alert">{uploadError}</span>}
      {off && (card.offIcon || card.offArtData) && <button type="button" onClick={()=>onChange({offIcon:undefined,offArtData:undefined})}>Использовать значок включённого состояния</button>}
    <div className="widget-palette-heading">
      <h4>Цвет</h4>
      <div className="widget-custom-color"><Label htmlFor="card-color">Свой цвет</Label><input id="card-color" type="color" value={color} onChange={e => pickColor(e.target.value.toUpperCase())} /></div>
    </div>
    <div className="widget-color-grid" aria-label="Палитра">{palette.map(([name, hex]) => <button key={hex} type="button" aria-label={`Цвет: ${name}`} title={name} aria-pressed={color.toUpperCase() === hex} className="widget-color-option" style={{ backgroundColor: hex }} onClick={() => pickColor(hex)} />)}</div>
  </section>
}
