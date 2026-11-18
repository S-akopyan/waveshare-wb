import {WidgetGlyph,widgetIconId} from './WidgetAppearance'
import type {WidgetCard} from './widgets'
import { Monitor } from 'lucide-react'
import type { Channel, Snapshot } from './bridge'

export default function KnobPreview({ selected, media, color, card }: { card?:WidgetCard; selected?: Channel; media: Snapshot['media']; color: string }) {
  const master = !selected || selected.id === 'master'
  const muted=selected?.muted
  const icon=card && (muted && card.offIcon || widgetIconId(card))
  const data=card && (muted && (card.offIcon || card.offArtData) ? card.offArtData : card.artData)
  const custom=master && card && (data || card.icon.startsWith('i-') || (muted && card.offIcon))
  const closed = media.playback === 'Closed'
  const title = closed ? 'Ничего не играет' : media.title.trim() || 'Без названия'
  const artist = closed ? '' : media.artist
  return <div className="knob-preview">
    <div key={selected?.id ?? 'master'} className={`knob-screen-content ${master ? 'knob-master' : 'knob-application'}`}>
      <div className="knob-art-viewport">
        {custom && icon ? <span className="knob-source-icon" style={{color,display:"grid",placeItems:"center"}}><WidgetGlyph id={icon} data={data} size={76}/></span> : selected?.iconUrl ? <img className="knob-source-icon" src={selected.iconUrl} alt="Выбранный источник" /> : <Monitor className="knob-source-icon knob-fallback-icon" aria-label="Выбранный источник" />}
      </div>
      {master && <><div className="knob-track-title" title={title}>{title}</div><div className="knob-track-artist" title={artist}>{artist}</div></>}
      <svg className="knob-volume-ring" viewBox="0 0 240 240" aria-hidden="true">
      <path d="M49.936 203.499 A109 109 0 1 1 190.064 203.499" className="ring-track" />
      <path d="M49.936 203.499 A109 109 0 1 1 190.064 203.499" className="ring-value" style={{stroke:color}} pathLength="100" strokeDasharray={`${selected?.volume ?? 0} 100`} />
      </svg>
    </div>
  </div>
}
